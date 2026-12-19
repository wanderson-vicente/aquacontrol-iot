/*
 * ======================================================================================
 * PROJETO: MONITOR DE NÍVEL - TRANSMISSOR V16.8 (HYBRID FIX)
 * ======================================================================================
 * CORREÇÕES BASEADAS NA VERSÃO V13.3 (QUE FUNCIONAVA):
 * 1. PINAGEM CORRIGIDA: TRIG=32, ECHO=33 (Estavam invertidos na V16).
 * 2. INPUT_PULLUP: Ativado no ECHO (Essencial para JSN-SR04T).
 * 3. WARMUP ATIVO: O sensor é disparado várias vezes antes da leitura real.
 * 4. TRIGGER: Aumentado para 100us para garantir disparo.
 * ======================================================================================
 */

#include <esp_now.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_task_wdt.h>
#include <Preferences.h>
#include <WiFiManager.h> 

// --- HARDWARE (PINAGEM V13.3) ---
#define PIN_DIP_SETUP    26 
#define PIN_DIP_CONT     5  
#define PIN_DIP_ID0      14 
#define PIN_DIP_ID1      4  

// [CORREÇÃO 1] Invertendo para bater com a V13.3
#define PIN_TRIG         32  // Antes era 33
#define PIN_ECHO         33  // Antes era 32

#define PIN_TRANSISTOR   25 
#define PIN_BAT          34 
#define PIN_LED          2  

// --- CONFIGURAÇÕES ---
#define WDT_TIMEOUT_MS      12000   // Aumentado devido ao Warmup
#define TEMPO_SONECA_TESTE  30      
#define UDP_PORT            9999   
#define CANAL_PORTO_SEGURO  6      
#define TEMPO_WARMUP_MS     800     // Tempo de aquecimento do sensor

RTC_DATA_ATTR int canalAtual = 0;

Preferences preferences;
WiFiUDP udp;
WiFiManager wm; 

int cfgAlturaTanque = 100;   
int cfgDistanciaCheio = 10;  
bool shouldSaveConfig = false;

void saveConfigCallback () { shouldSaveConfig = true; }

typedef struct __attribute__((packed)) struct_message {
  int id;
  float nivelPercentual;
  float voltagemBateria;
  bool modoContinuo;
} struct_message;

struct_message myData;
esp_now_peer_info_t peerInfo;

int idCaixa = 1;
bool modoSetup = false;
bool modoContinuo = false;
volatile bool ackReceived = false;
uint8_t receiverMAC[6];

// ======================================================================================
// LEITURAS OTIMIZADAS
// ======================================================================================
float lerBateria() {
  int raw = analogRead(PIN_BAT);
  return (raw / 4095.0) * 3.3 * 2.0; 
}

float lerNivel() {
  Serial.println("\n--- LEITURA DE SENSOR (MODO V13.3) ---");
  
  // [CORREÇÃO 2] Configura Echo com Pull-up interno
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT_PULLUP);
  
  // [CORREÇÃO 3] Warmup Ativo (Exercita o sensor antes de ler)
  Serial.println("[SENSOR] Aquecendo sensor (Active Warmup)...");
  unsigned long startWarmup = millis();
  while(millis() - startWarmup < TEMPO_WARMUP_MS) {
     digitalWrite(PIN_TRIG, HIGH); 
     delayMicroseconds(10); // Pulso rápido só pra acordar
     digitalWrite(PIN_TRIG, LOW);
     delay(50); 
  }

  if (cfgAlturaTanque <= 0) cfgAlturaTanque = 100;
  if (cfgDistanciaCheio < 0) cfgDistanciaCheio = 10;

  float leituras[5]; // Reduzi para 5 amostras robustas (igual V13.3)
  int validas = 0;

  for (int i = 0; i < 5; i++) {
    // [CORREÇÃO 4] Trigger Longo (100us) igual V13.3
    digitalWrite(PIN_TRIG, LOW); delayMicroseconds(5);
    digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(100); 
    digitalWrite(PIN_TRIG, LOW);
    
    // Timeout aumentado para 60ms (igual V13.3)
    float duration = pulseIn(PIN_ECHO, HIGH, 60000); 
    
    if (duration > 0) {
      float cm = (duration * 0.034) / 2;
      // Filtro básico de range
      if(cm > 2 && cm < 900) {
        leituras[validas] = cm;
        validas++;
        Serial.printf("Amostra [%d]: %.2f cm\n", i, cm);
      } else {
        Serial.printf("Amostra [%d]: Ignorada (%.2f cm - Fora de Range)\n", i, cm);
      }
    } else {
       Serial.printf("Amostra [%d]: 0 (Timeout)\n", i);
    }
    delay(40); 
  }

  if (validas == 0) {
    Serial.println("[FALHA] Nenhuma leitura valida.");
    return 0.0;
  }

  // Ordenação Simples
  for (int i = 0; i < validas - 1; i++) {
    for (int j = i + 1; j < validas; j++) {
      if (leituras[i] > leituras[j]) {
        float temp = leituras[i]; leituras[i] = leituras[j]; leituras[j] = temp;
      }
    }
  }

  float distanciaCm = leituras[validas / 2]; // Mediana
  Serial.printf("[FINAL] Distancia Medida: %.2f cm\n", distanciaCm);

  if (distanciaCm >= cfgAlturaTanque) return 0.0; 
  if (distanciaCm <= cfgDistanciaCheio) return 100.0; 

  float alturaUtil = cfgAlturaTanque - cfgDistanciaCheio; 
  float alturaAgua = cfgAlturaTanque - distanciaCm;       
  float pct = (alturaAgua / alturaUtil) * 100.0;
  return constrain(pct, 0.0, 100.0);
}

void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
  ackReceived = (status == ESP_NOW_SEND_SUCCESS);
  Serial.printf("[CALLBACK] Entrega: %s\n", ackReceived ? "OK" : "ERRO");
}

// ======================================================================================
// UTILS
// ======================================================================================
void stringToMac(String macStr, uint8_t* macBytes) {
  for (int i = 0; i < 6; ++i) {
    macBytes[i] = strtoul(macStr.substring(i * 3, i * 3 + 2).c_str(), NULL, 16);
  }
}

bool buscarReceptorUDP() {
  Serial.println("Buscando Central via UDP...");
  udp.beginPacket(IPAddress(255,255,255,255), UDP_PORT);
  udp.print("WHO_IS_CENTRAL?");
  udp.endPacket();
  delay(100); 

  int packetSize = udp.parsePacket();
  if (packetSize) {
    char incoming[64];
    int len = udp.read(incoming, 63);
    if (len > 0) incoming[len] = 0;
    
    String msg = String(incoming);
    if (msg.startsWith("IAM_CENTRAL|")) {
      String macStr = msg.substring(12);
      Serial.println("MAC Encontrado: " + macStr);
      uint8_t tempMac[6];
      stringToMac(macStr, tempMac);
      
      preferences.begin("config", false);
      preferences.putBytes("rx_mac", tempMac, 6);
      int ch = WiFi.channel();
      if(ch > 0) preferences.putInt("saved_ch", ch);
      preferences.end();
      
      for(int i=0; i<5; i++){ digitalWrite(PIN_LED, HIGH); delay(100); digitalWrite(PIN_LED, LOW); delay(100); }
      return true;
    }
  }
  return false;
}

// ======================================================================================
// SETUP
// ======================================================================================
void setup() {
  Serial.begin(115200);
  Serial.println("\n\n=== TRANSMISSOR V16.8 (HYBRID FIX) ===");

  pinMode(PIN_DIP_SETUP, INPUT_PULLUP);
  pinMode(PIN_DIP_CONT, INPUT_PULLUP);
  pinMode(PIN_DIP_ID0, INPUT_PULLUP);
  pinMode(PIN_DIP_ID1, INPUT_PULLUP);
  
  // Configuração inicial dos pinos do sensor (Seguindo V13.3)
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT_PULLUP); // Importante!
  
  pinMode(PIN_TRANSISTOR, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BAT, INPUT);

  Serial.println("[POWER] Ligando Transistor...");
  digitalWrite(PIN_TRANSISTOR, HIGH); 
  delay(100); 

  modoSetup = !digitalRead(PIN_DIP_SETUP);
  modoContinuo = !digitalRead(PIN_DIP_CONT);
  int bit0 = !digitalRead(PIN_DIP_ID0);
  int bit1 = !digitalRead(PIN_DIP_ID1);
  idCaixa = (bit1 * 2) + bit0 + 1; 

  preferences.begin("config", false); 
  size_t len = preferences.getBytes("rx_mac", receiverMAC, 6);
  cfgAlturaTanque = preferences.getInt("altura", 100); 
  cfgDistanciaCheio = preferences.getInt("gap", 10);
  int savedChannel = preferences.getInt("saved_ch", 0); 
  preferences.end();

  // ----------------------------------------------------------------
  // MODO SETUP
  // ----------------------------------------------------------------
  if(modoSetup) {
    Serial.println("--- SETUP MODE ---");
    WiFi.mode(WIFI_AP_STA); 
    WiFi.setSleep(false); 

    char strAltura[5]; itoa(cfgAlturaTanque, strAltura, 10);
    char strGap[4];    itoa(cfgDistanciaCheio, strGap, 10);

    WiFiManagerParameter custom_altura("altura", "Altura Total (cm)", strAltura, 4);
    WiFiManagerParameter custom_gap("gap", "Dist. Cheio (cm)", strGap, 3);

    wm.addParameter(&custom_altura);
    wm.addParameter(&custom_gap);
    wm.setSaveConfigCallback(saveConfigCallback);
    wm.setConfigPortalTimeout(300); 
    
    if(!wm.startConfigPortal("Transmissor-Config")) {
      Serial.println("Timeout."); delay(3000); ESP.restart();
    }
    
    if (shouldSaveConfig) {
      cfgAlturaTanque = atoi(custom_altura.getValue());
      cfgDistanciaCheio = atoi(custom_gap.getValue());
      preferences.begin("config", false);
      preferences.putInt("altura", cfgAlturaTanque);
      preferences.putInt("gap", cfgDistanciaCheio);
      preferences.end();
    }

    udp.begin(UDP_PORT);
    while(true) {
      if(buscarReceptorUDP()) break; 
      digitalWrite(PIN_LED, !digitalRead(PIN_LED));
      delay(1000);
    }
    delay(2000); ESP.restart(); 
  }

  // ----------------------------------------------------------------
  // MODO NORMAL
  // ----------------------------------------------------------------
  Serial.println("--- NORMAL MODE ---");
  esp_task_wdt_deinit(); 
  esp_task_wdt_config_t twdt_config = {
      .timeout_ms = WDT_TIMEOUT_MS,
      .idle_core_mask = (1 << 0), 
      .trigger_panic = true
  };
  esp_task_wdt_init(&twdt_config);
  esp_task_wdt_add(NULL); 

  if (len != 6) {
    Serial.println("ERRO: Nao Configurado.");
    for(int i=0; i<3; i++) { digitalWrite(PIN_LED, HIGH); delay(500); digitalWrite(PIN_LED, LOW); delay(500); }
    esp_deep_sleep_start();
  }

  // LEITURA
  myData.id = idCaixa;
  myData.nivelPercentual = lerNivel(); 
  myData.voltagemBateria = lerBateria();
  myData.modoContinuo = modoContinuo;
  
  WiFi.mode(WIFI_STA);
  if (canalAtual == 0) {
    if (savedChannel > 0) canalAtual = savedChannel;
    else canalAtual = CANAL_PORTO_SEGURO;
  }
  
  esp_wifi_set_channel(canalAtual, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) ESP.restart();
  esp_now_register_send_cb((esp_now_send_cb_t)OnDataSent);

  memset(&peerInfo, 0, sizeof(peerInfo));
  memcpy(peerInfo.peer_addr, receiverMAC, 6);
  peerInfo.channel = canalAtual; 
  peerInfo.encrypt = false;
  esp_now_add_peer(&peerInfo);

  // ENVIO
  ackReceived = false;
  esp_now_send(receiverMAC, (uint8_t *) &myData, sizeof(myData));
  delay(100); 

  if (!ackReceived) {
    int novoCanal = (canalAtual == CANAL_PORTO_SEGURO) ? 1 : CANAL_PORTO_SEGURO;
    if (savedChannel > 0 && savedChannel != canalAtual && savedChannel != novoCanal) novoCanal = savedChannel;
    
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(novoCanal, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(false);
    
    peerInfo.channel = novoCanal;
    esp_now_mod_peer(&peerInfo); 
    esp_now_send(receiverMAC, (uint8_t *) &myData, sizeof(myData));
    delay(100);

    if (ackReceived) canalAtual = novoCanal; 
  }

  if(ackReceived) { digitalWrite(PIN_LED, HIGH); delay(100); digitalWrite(PIN_LED, LOW); }

  digitalWrite(PIN_TRANSISTOR, LOW);

  if (modoContinuo) {
    Serial.println("Loop Continuo...");
    esp_task_wdt_reset();
    delay(2000); 
    return; 
  } 
  
  Serial.println("Dormindo...");
  Serial.flush(); 
  esp_sleep_enable_timer_wakeup(TEMPO_SONECA_TESTE * 1000000ULL);
  esp_deep_sleep_start();
}

void loop() {
  esp_task_wdt_reset();
  digitalWrite(PIN_TRANSISTOR, HIGH);
  delay(100); // V13.3 nao esperava tanto aqui, mas o warmup resolve
  myData.nivelPercentual = lerNivel();
  myData.voltagemBateria = lerBateria();
  esp_now_send(receiverMAC, (uint8_t *) &myData, sizeof(myData));
  digitalWrite(PIN_TRANSISTOR, LOW);
  digitalWrite(PIN_LED, !digitalRead(PIN_LED));
  delay(2000);
}