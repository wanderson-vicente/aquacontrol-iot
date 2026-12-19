/*
 * TRANSMISSOR V12.4 - CALIBRADO & ESTÁVEL
 * - Fator de Bateria ajustado via Multímetro (Fator 2.085)
 * - Sensor: Warmup longo (800ms) com Kickstart para evitar zeros
 * - Lógica Safe Harbor (Canal 6) mantida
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
#define TEMPO_WARMUP_MS     800  // Tempo vital para o JSN acordar
#define FATOR_CALIBRACAO    2.085 // Calculado com base nas suas medições (4.68V / 2.43V)

// --- PINAGEM ---
#define PIN_BATERIA      34
#define PIN_ECHO         33
#define PIN_TRIG         32
#define PIN_SENSOR_POWER 27
#define PIN_CHAVE_MODO   26
#define PIN_LED_STATUS   25
#define TEMPO_SLEEP_SEC  30
#define CANAL_BACKUP     6 

uint8_t broadcastAddress[] = {0xA4, 0xE5, 0x7C, 0xB8, 0x57, 0x21};

typedef struct __attribute__((packed)) struct_message {
  int id;
  float nivelPercentual;
  float voltagemBateria;
} struct_message;

Preferences preferences;
struct_message myData;     
esp_now_peer_info_t peerInfo;

RTC_DATA_ATTR int canalAtual = 5; 
int configDistanciaVazio = DEFAULT_DIST_VAZIO; 
int configDistanciaCheio = DEFAULT_DIST_CHEIO;  

volatile bool entregaConfirmada = false;
volatile bool callbackChamado = false;

// --- LEITURA BATERIA (CALIBRADA) ---
float lerVoltagemReal() {
  long soma = 0;
  // Descarta leituras iniciais
  for(int i=0; i<10; i++) { analogRead(PIN_BATERIA); delay(2); } 
  
  // Média de 20 leituras
  for(int i=0; i<20; i++) { 
    soma += analogRead(PIN_BATERIA); 
    delay(2); 
  }
  
  float mediaADC = soma / 20.0;
  
  // FÓRMULA CALIBRADA
  float voltagem = (mediaADC * 3.3 / 4095.0) * FATOR_CALIBRACAO; 
  
  Serial.printf("[BAT] ADC Raw: %.1f | Calc: %.2fV (Multimetro)\n", mediaADC, voltagem);
  return voltagem;
}

// --- LEITURA SENSOR (ROBUSTA) ---
long lerDistanciaRobusta() {
  long leituraValida = 0;
  int tentativas = 0;
  
  // Tenta ler até conseguir ou estourar 20 tentativas
  while (leituraValida == 0 && tentativas < 20) {
    tentativas++;
    
    digitalWrite(PIN_TRIG, LOW); delayMicroseconds(5);
    digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(100); 
    digitalWrite(PIN_TRIG, LOW);
    
    long duracao = pulseIn(PIN_ECHO, HIGH, 60000); 
    
    if (duracao > 0) {
      long distancia = duracao * 0.034 / 2;
      // Filtro de ruído: Aceita entre 2cm e 450cm
      if (distancia > 2 && distancia < 450) {
         leituraValida = distancia;
      }
    } 
    
    if (leituraValida == 0) delay(50); // Se falhou, respira
  }

  if (leituraValida == 0) return 9999; 
  return leituraValida;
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
  callbackChamado = true;
  entregaConfirmada = (status == ESP_NOW_SEND_SUCCESS);
}

int buscarCanalRoteador(String ssidAlvo) {
  digitalWrite(PIN_LED_STATUS, HIGH);
  WiFi.mode(WIFI_STA); WiFi.disconnect(); delay(100);
  int n = WiFi.scanNetworks();
  int novoCanal = -1;
  if (n == 0) novoCanal = CANAL_BACKUP;
  else {
    for (int i = 0; i < n; ++i) {
      if (WiFi.SSID(i) == ssidAlvo) { novoCanal = WiFi.channel(i); break; }
    }
  }
  if (novoCanal == -1) novoCanal = CANAL_BACKUP;
  digitalWrite(PIN_LED_STATUS, LOW);
  return novoCanal;
}

void configurarEspNow(int canal) {
  WiFi.mode(WIFI_STA);
  esp_wifi_set_promiscuous(true); esp_wifi_set_channel(canal, WIFI_SECOND_CHAN_NONE); esp_wifi_set_promiscuous(false);
  if (esp_now_init() != ESP_OK) return;
  esp_now_register_send_cb((esp_now_send_cb_t)OnDataSent);
  memset(&peerInfo, 0, sizeof(peerInfo)); memcpy(peerInfo.peer_addr, broadcastAddress, 6);
  peerInfo.channel = canal; peerInfo.encrypt = false; peerInfo.ifidx = WIFI_IF_STA;
  esp_now_add_peer(&peerInfo);
}

void enviarDados() {
  Serial.println("\n--- INICIO CICLO ---");
  
  // 1. LIGA TRANSISTOR (Energia + GND Referência)
  digitalWrite(PIN_SENSOR_POWER, HIGH);
  Serial.printf("[POWER] ON. Warmup %dms...\n", TEMPO_WARMUP_MS);
  
  // 2. KICKSTART: Envia pulsos para acordar o sensor enquanto espera
  unsigned long startWarmup = millis();
  while(millis() - startWarmup < TEMPO_WARMUP_MS) {
     digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10); digitalWrite(PIN_TRIG, LOW);
     delay(50); 
  }

  // 3. LEITURA SENSOR
  long dist = lerDistanciaRobusta();
  
  // 4. LEITURA BATERIA (GND estabilizado pelo transistor ligado)
  myData.voltagemBateria = lerVoltagemReal();

  // 5. PROCESSAMENTO
  myData.nivelPercentual = calcularNivel(dist);
  myData.id = 1;

  // 6. DESLIGA TRANSISTOR (Economia)
  digitalWrite(PIN_SENSOR_POWER, LOW);
  digitalWrite(PIN_TRIG, LOW);

  Serial.printf(">>> DADOS: Bat: %.2fV | Dist: %ld cm\n", myData.voltagemBateria, dist);

  // 7. ENVIO
  callbackChamado = false; entregaConfirmada = false;
  esp_now_send(broadcastAddress, (uint8_t *) &myData, sizeof(myData));
  unsigned long inicio = millis();
  while (!callbackChamado && (millis() - inicio < 100)) delay(1);
}

// --- MODOS SETUP E OPERACAO ---
void executarModoSetup() {
  Serial.println("SETUP ATIVO");
  digitalWrite(PIN_LED_STATUS, HIGH); digitalWrite(PIN_SENSOR_POWER, HIGH);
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
  
  pinMode(PIN_SENSOR_POWER, OUTPUT); digitalWrite(PIN_SENSOR_POWER, LOW);
  pinMode(PIN_TRIG, OUTPUT); digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT_PULLUP);

  if (ssidAlvo == "") { ssidAlvo = "SEM_CONFIG"; canalAtual = CANAL_BACKUP; }

  configurarEspNow(canalAtual);
  enviarDados();

  if (!entregaConfirmada) {
    esp_now_deinit();
    int novoCanal = buscarCanalRoteador(ssidAlvo);
    if (novoCanal > 0) { canalAtual = novoCanal; configurarEspNow(canalAtual); enviarDados(); }
  }
  if (entregaConfirmada) { digitalWrite(PIN_LED_STATUS, HIGH); delay(50); digitalWrite(PIN_LED_STATUS, LOW); }

  digitalWrite(PIN_SENSOR_POWER, LOW); digitalWrite(PIN_TRIG, LOW);
  esp_sleep_enable_timer_wakeup(TEMPO_SLEEP_SEC * 1000000ULL); esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_CHAVE_MODO, INPUT_PULLUP); pinMode(PIN_LED_STATUS, OUTPUT); pinMode(PIN_BATERIA, INPUT);
  analogReadResolution(12);
  if (digitalRead(PIN_CHAVE_MODO) == LOW) executarModoSetup(); else executarModoOperacao();
}
void loop() {}