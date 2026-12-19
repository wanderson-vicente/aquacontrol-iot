/*
 * TRANSMISSOR V13.3 - STATUS REPORT
 * - Envia o status de operação (C=Contínuo / D=Dormir) para o Receptor
 * - Mantém todas as correções de hardware anteriores (DIP 2 no GPIO 5)
 */

#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <WiFiManager.h>
#include <ArduinoOTA.h>
#include <Preferences.h> 

// --- PADRÕES ---
#define DEFAULT_DIST_VAZIO  100  
#define DEFAULT_DIST_CHEIO  25   
#define TEMPO_WARMUP_MS     800  
#define FATOR_CALIBRACAO    2.2   

// --- PINAGEM ---
#define PIN_BATERIA      34
#define PIN_ECHO         33
#define PIN_TRIG         32
#define PIN_SENSOR_POWER 25  
#define PIN_LED_STATUS   2

#define DIP_PIN_1_SETUP    26 
#define DIP_PIN_2_CONT     5  
#define DIP_PIN_3_ID0      14 
#define DIP_PIN_4_ID1      4  

#define TEMPO_SLEEP_SEC    30
#define CANAL_BACKUP       6 

uint8_t broadcastAddress[] = {0xA4, 0xE5, 0x7C, 0xB8, 0x57, 0x21};

// --- ESTRUTURA ATUALIZADA (V13.3) ---
typedef struct __attribute__((packed)) struct_message {
  int id;
  float nivelPercentual;
  float voltagemBateria;
  bool modoContinuo; // <--- NOVO CAMPO
} struct_message;

Preferences preferences;
struct_message myData;     
esp_now_peer_info_t peerInfo;

RTC_DATA_ATTR int canalAtual = 5; 
int configDistanciaVazio = DEFAULT_DIST_VAZIO; 
int configDistanciaCheio = DEFAULT_DIST_CHEIO;  

volatile bool entregaConfirmada = false;
volatile bool callbackChamado = false;

// --- GERENCIAMENTO ENERGIA ---
void ligarSensorHardware() {
  pinMode(PIN_TRIG, OUTPUT); digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT_PULLUP); 
  pinMode(PIN_SENSOR_POWER, OUTPUT); digitalWrite(PIN_SENSOR_POWER, HIGH);
}

void desligarSensorTotalmente() {
  digitalWrite(PIN_SENSOR_POWER, LOW);
  pinMode(PIN_TRIG, INPUT); pinMode(PIN_ECHO, INPUT); 
}

// --- AUXILIARES ---
int lerIDConfigurado() {
  bool sw3_on = !digitalRead(DIP_PIN_3_ID0);
  bool sw4_on = !digitalRead(DIP_PIN_4_ID1);
  int id = 1; if (sw3_on) id += 1; if (sw4_on) id += 2; return id;
}

float lerVoltagemReal() {
  long soma = 0;
  for(int i=0; i<5; i++) { analogRead(PIN_BATERIA); delay(2); } 
  for(int i=0; i<20; i++) { soma += analogRead(PIN_BATERIA); delay(2); }
  float mediaADC = soma / 20.0;
  return (mediaADC * 3.3 / 4095.0) * FATOR_CALIBRACAO; 
}

long lerDistanciaRobusta() {
  long leituras[5]; int sucessos = 0;
  for (int i = 0; i < 5; i++) {
    pinMode(PIN_TRIG, OUTPUT); digitalWrite(PIN_TRIG, LOW); delayMicroseconds(5);
    digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(100); digitalWrite(PIN_TRIG, LOW);
    long duracao = pulseIn(PIN_ECHO, HIGH, 60000); 
    if (duracao > 0) {
      long dist = duracao * 0.034 / 2;
      if(dist > 2 && dist < 450) { leituras[sucessos] = dist; sucessos++; }
    }
    delay(40);
  }
  if (sucessos == 0) return 9999;
  for (int i = 0; i < sucessos - 1; i++) {
    for (int j = i + 1; j < sucessos; j++) {
      if (leituras[i] > leituras[j]) { long temp = leituras[i]; leituras[i] = leituras[j]; leituras[j] = temp; }
    }
  }
  return leituras[sucessos / 2]; 
}

float calcularNivel(long distanciaCm) {
  if (distanciaCm > 1000) return -1.0; 
  if (distanciaCm > configDistanciaVazio) distanciaCm = configDistanciaVazio;
  if (distanciaCm < configDistanciaCheio) distanciaCm = configDistanciaCheio;
  float range = configDistanciaVazio - configDistanciaCheio;
  if (range <= 0) range = 1; 
  return 100.0 - ((distanciaCm - configDistanciaCheio) * 100.0 / range);
}

void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
  callbackChamado = true; entregaConfirmada = (status == ESP_NOW_SEND_SUCCESS);
}

void configurarEspNow(int canal) {
  WiFi.mode(WIFI_STA);
  esp_wifi_set_promiscuous(false);
  esp_wifi_set_channel(canal, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) return;
  esp_now_register_send_cb((esp_now_send_cb_t)OnDataSent);
  memset(&peerInfo, 0, sizeof(peerInfo)); 
  memcpy(peerInfo.peer_addr, broadcastAddress, 6);
  peerInfo.channel = canal; peerInfo.encrypt = false; peerInfo.ifidx = WIFI_IF_STA;
  esp_now_del_peer(broadcastAddress); esp_now_add_peer(&peerInfo);
}

void realizarCicloCompleto() {
  myData.id = lerIDConfigurado();
  // LÊ O MODO (DIP 2) E SALVA NA ESTRUTURA
  myData.modoContinuo = !digitalRead(DIP_PIN_2_CONT); 

  Serial.printf("\n--- CICLO ID %d (Mode: %s) ---\n", myData.id, myData.modoContinuo ? "CONT" : "SLEEP");
  
  esp_wifi_set_channel(canalAtual, WIFI_SECOND_CHAN_NONE);

  ligarSensorHardware();
  unsigned long startWarmup = millis();
  while(millis() - startWarmup < TEMPO_WARMUP_MS) {
     digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10); digitalWrite(PIN_TRIG, LOW);
     delay(50); 
  }

  long dist = lerDistanciaRobusta();
  myData.voltagemBateria = lerVoltagemReal();
  myData.nivelPercentual = calcularNivel(dist);

  desligarSensorTotalmente();

  callbackChamado = false; entregaConfirmada = false;
  esp_now_send(broadcastAddress, (uint8_t *) &myData, sizeof(myData));
  unsigned long inicio = millis();
  while (!callbackChamado && (millis() - inicio < 100)) delay(1);
  
  if(entregaConfirmada) { digitalWrite(PIN_LED_STATUS, HIGH); delay(50); digitalWrite(PIN_LED_STATUS, LOW); }
}

int buscarCanalRoteador(String ssidAlvo) {
  digitalWrite(PIN_LED_STATUS, HIGH); WiFi.mode(WIFI_STA); WiFi.disconnect(); delay(100);
  int n = WiFi.scanNetworks(); int novoCanal = -1;
  if (n == 0) novoCanal = CANAL_BACKUP;
  else { for (int i = 0; i < n; ++i) { if (WiFi.SSID(i) == ssidAlvo) { novoCanal = WiFi.channel(i); break; } } }
  if (novoCanal == -1) novoCanal = CANAL_BACKUP;
  digitalWrite(PIN_LED_STATUS, LOW); return novoCanal;
}

// --- SETUP ---
void executarModoSetup() {
  digitalWrite(PIN_LED_STATUS, HIGH); ligarSensorHardware();
  WiFiManager wm;
  preferences.begin("config", true);
  int v = preferences.getInt("vazio", DEFAULT_DIST_VAZIO);
  int c = preferences.getInt("cheio", DEFAULT_DIST_CHEIO);
  preferences.end();
  char v_buf[5]; sprintf(v_buf, "%d", v); char c_buf[5]; sprintf(c_buf, "%d", c);
  WiFiManagerParameter cv("vazio", "Alt. Caixa", v_buf, 4);
  WiFiManagerParameter cc("cheio", "Dist. Cheio", c_buf, 4);
  wm.addParameter(&cv); wm.addParameter(&cc);
  wm.setConfigPortalTimeout(180); 
  if (!wm.startConfigPortal("Transmissor-Config")) ESP.restart();
  preferences.begin("config", false); preferences.putString("ssid", WiFi.SSID());
  int vi = String(cv.getValue()).toInt(); int ci = String(cc.getValue()).toInt();
  if (vi > 0) preferences.putInt("vazio", vi); if (ci > 0) preferences.putInt("cheio", ci);
  preferences.end(); ESP.restart();
}

void executarModoOperacao() {
  preferences.begin("config", true);
  String ssidAlvo = preferences.getString("ssid", "");
  configDistanciaVazio = preferences.getInt("vazio", DEFAULT_DIST_VAZIO);
  configDistanciaCheio = preferences.getInt("cheio", DEFAULT_DIST_CHEIO);
  preferences.end();
  
  if (ssidAlvo == "") { ssidAlvo = "SEM_CONFIG"; canalAtual = CANAL_BACKUP; }
  configurarEspNow(canalAtual);
  
  bool modoContinuo = !digitalRead(DIP_PIN_2_CONT); 
  
  if (modoContinuo) {
    while(true) {
      realizarCicloCompleto();
      if (!entregaConfirmada) {
         int novoCanal = buscarCanalRoteador(ssidAlvo);
         if (novoCanal > 0) { canalAtual = novoCanal; configurarEspNow(canalAtual); }
      }
      delay(30000); 
    }
  } else {
    realizarCicloCompleto();
    if (!entregaConfirmada) {
      esp_now_deinit();
      int novoCanal = buscarCanalRoteador(ssidAlvo);
      if (novoCanal > 0) { canalAtual = novoCanal; configurarEspNow(canalAtual); realizarCicloCompleto(); }
    }
    desligarSensorTotalmente();
    esp_sleep_enable_timer_wakeup(TEMPO_SLEEP_SEC * 1000000ULL); esp_deep_sleep_start();
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(DIP_PIN_1_SETUP, INPUT_PULLUP); pinMode(DIP_PIN_2_CONT, INPUT_PULLUP);
  pinMode(DIP_PIN_3_ID0, INPUT_PULLUP); pinMode(DIP_PIN_4_ID1, INPUT_PULLUP);
  pinMode(PIN_LED_STATUS, OUTPUT); pinMode(PIN_BATERIA, INPUT);
  desligarSensorTotalmente();
  analogReadResolution(12);
  if (digitalRead(DIP_PIN_1_SETUP) == LOW) executarModoSetup(); else executarModoOperacao();
}
void loop() {}