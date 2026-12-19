/*
 * ======================================================================================
 * PROJETO: MONITOR DE NÍVEL - TRANSMISSOR V2.0 (ESP32 + LoRa E220-900T22D)
 * ======================================================================================
 * ARQUITETURA V2.0:
 * - Microcontrolador: ESP32-WROOM-32 (ESP32 Arduino Core 3.0+)
 * - Rádio LoRa: EBYTE E220-900T22D (915 MHz, 22 dBm, UART2 em 9600 bps)
 * - Sensor: JSN-SR04T com chaveamento NPN Low-Side, INPUT_PULLUP no ECHO,
 *           Active Warmup (800 ms), Trigger de 100 us, Timeout de 60 ms e Mediana.
 * - Segurança: Chave de Rede (4 dígitos) nos registradores CRYPT_H/CRYPT_L + CRC8.
 * - Energia: E220 em MODE_3_PROGRAM com gpio_hold_en() nos pinos M0/M1 em Deep Sleep.
 * ======================================================================================
 */

#define FREQUENCY_900

#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <WiFiManager.h>
#include <esp_task_wdt.h>
#include <driver/gpio.h>
#include "LoRa_E220.h"

// ======================================================================================
// MAPA DE PINOS OTIMIZADO (ESP32)
// ======================================================================================
#define PIN_LORA_RX      16  // UART2 RX (liga no TXD do E220)
#define PIN_LORA_TX      17  // UART2 TX (liga no RXD do E220)
#define PIN_LORA_M0      18  // Controle de modo (Saída)
#define PIN_LORA_M1      19  // Controle de modo (Saída)
#define PIN_LORA_AUX     23  // Status do buffer (INPUT)

#define PIN_TRIG         32  // Sensor TRIG (JSN-SR04T)
#define PIN_ECHO         33  // Sensor ECHO (JSN-SR04T) - OBRIGATÓRIO: INPUT_PULLUP
#define PIN_TRANSISTOR   25  // Base do transistor NPN Low-Side (GND do sensor)
#define PIN_BAT          34  // Leitura Bateria (ADC1, divisor resistivo 1:1)

#define PIN_DIP_SETUP    26  // DIP 1: Modo Setup / WebServer (INPUT_PULLUP, ON = LOW)
#define PIN_DIP_CONT     27  // DIP 2: Modo Contínuo / Teste   (INPUT_PULLUP, ON = LOW)
#define PIN_DIP_ID0      14  // DIP 3: ID Bit 0                (INPUT_PULLUP, ON = LOW)
#define PIN_DIP_ID1      13  // DIP 4: ID Bit 1                (INPUT_PULLUP, ON = LOW)

#define PIN_LED           2  // LED Onboard

// ======================================================================================
// CONFIGURAÇÕES GERAIS
// ======================================================================================
#define LORA_CHANNEL            65      // 850.125 + 65 = 915.125 MHz (E220-900)
#define WDT_TIMEOUT_MS          12000   // Watchdog 12s (apenas Modo Normal)
#define TEMPO_WARMUP_MS         800     // Active Warmup do JSN-SR04T
#define TEMPO_ESTAB_SENSOR_MS   100     // Estabilização após ligar transistor
#define TEMPO_LOOP_CONTINUO_MS  5000    // Intervalo no modo contínuo (DIP 2 ON)
#define TEMPO_DEEP_SLEEP_MIN    30      // Intervalo em Deep Sleep (minutos)
#define FATOR_DIVISOR_BAT       2.0f    // Divisor resistivo 1:1
#define PORTAL_TIMEOUT_S        300     // Timeout do portal WiFiManager (5 min)

// ======================================================================================
// PROTOCOLO LORA (IDÊNTICO NO RECEPTOR E NO TRANSMISSOR)
// ======================================================================================
typedef struct __attribute__((packed)) {
  uint16_t networkKey;      // Chave de 4 dígitos configurada pelo usuário
  uint8_t  id;              // ID da caixa (1 a 4)
  float    nivelPercentual; // 0.0 a 100.0%
  float    voltagemBateria; // Tensão em Volts
  bool     modoContinuo;    // true = C (Teste), false = D (Deep Sleep)
  uint8_t  crc8;            // Checksum simples para descartar pacotes corrompidos
} LoRaPayload;

// ======================================================================================
// INSTÂNCIAS E VARIÁVEIS GLOBAIS
// ======================================================================================
LoRa_E220 e220ttl(&Serial2, PIN_LORA_AUX, PIN_LORA_M0, PIN_LORA_M1);
Preferences preferences;
WiFiManager wm;

uint16_t cfgNetworkKey    = 1234;
int      cfgAlturaTanque  = 100;
int      cfgDistanciaCheio = 10;
bool     shouldSaveConfig = false;

uint8_t idCaixa      = 1;
bool    modoSetup    = false;
bool    modoContinuo = false;

void saveConfigCallback() {
  shouldSaveConfig = true;
}

// ======================================================================================
// UTILITÁRIOS (CRC8 E CONTROLE DO MÓDULO E220)
// ======================================================================================
uint8_t calcularCRC8(const uint8_t *data, size_t len) {
  uint8_t crc = 0x00;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      if (crc & 0x80) {
        crc = (crc << 1) ^ 0x07;
      } else {
        crc <<= 1;
      }
    }
  }
  return crc;
}

void piscarLed(uint8_t vezes, uint16_t onMs, uint16_t offMs) {
  for (uint8_t i = 0; i < vezes; i++) {
    digitalWrite(PIN_LED, HIGH);
    delay(onMs);
    digitalWrite(PIN_LED, LOW);
    delay(offMs);
  }
}

bool aguardarAuxHigh(uint32_t timeoutMs) {
  unsigned long inicio = millis();
  while (digitalRead(PIN_LORA_AUX) == LOW) {
    if (millis() - inicio >= timeoutMs) {
      Serial.println("[LORA] Timeout aguardando AUX == HIGH");
      return false;
    }
    delay(2);
  }
  delay(20);
  return true;
}

bool configurarE220(uint16_t networkKey) {
  Serial.println("[LORA] Entrando em MODE_3_PROGRAM para configurar E220...");
  aguardarAuxHigh(1000);
  e220ttl.setMode(MODE_3_PROGRAM);
  delay(100);

  ResponseStructContainer c = e220ttl.getConfiguration();
  if (c.status.code != E220_SUCCESS) {
    Serial.printf("[LORA] Erro ao ler configuracao atual: %s\n", c.status.getResponseDescription().c_str());
    c.close();
    return false;
  }

  Configuration configuration = *(Configuration*) c.data;
  configuration.ADDH = 0x00;
  configuration.ADDL = 0x00;
  configuration.CHAN = LORA_CHANNEL;

  configuration.SPED.uartBaudRate = UART_BPS_9600;
  configuration.SPED.uartParity   = MODE_00_8N1;
  configuration.SPED.airDataRate  = AIR_DATA_RATE_010_24;

  configuration.OPTION.transmissionPower = POWER_22;
  configuration.TRANSMISSION_MODE.fixedTransmission = FT_TRANSPARENT_TRANSMISSION;

  configuration.CRYPT.CRYPT_H = (uint8_t)((networkKey >> 8) & 0xFF);
  configuration.CRYPT.CRYPT_L = (uint8_t)(networkKey & 0xFF);

  ResponseStatus rs = e220ttl.setConfiguration(configuration, WRITE_CFG_PWR_DWN_SAVE);
  c.close();

  if (rs.code != E220_SUCCESS) {
    Serial.printf("[LORA] Falha ao gravar configuracao: %s\n", rs.getResponseDescription().c_str());
    return false;
  }

  Serial.printf("[LORA] E220 configurado! Canal=%d (915.125 MHz), CRYPT=0x%02X%02X\n",
                LORA_CHANNEL, configuration.CRYPT.CRYPT_H, configuration.CRYPT.CRYPT_L);
  return true;
}

void colocarE220EmSleep(bool ativarHold) {
  aguardarAuxHigh(1000);
  e220ttl.setMode(MODE_3_PROGRAM);
  digitalWrite(PIN_LORA_M0, HIGH);
  digitalWrite(PIN_LORA_M1, HIGH);
  delay(20);

  if (ativarHold) {
    gpio_hold_en((gpio_num_t)PIN_LORA_M0);
    gpio_hold_en((gpio_num_t)PIN_LORA_M1);
    gpio_deep_sleep_hold_en();
  }
}

// ======================================================================================
// LEITURA DE SENSORES
// ======================================================================================
float lerBateria() {
  uint32_t somaMv = 0;
  const int amostras = 8;

  for (int i = 0; i < amostras; i++) {
    somaMv += analogReadMilliVolts(PIN_BAT);
    delay(5);
  }

  float mvMedio = (float)somaMv / amostras;
  float tensao = (mvMedio / 1000.0f) * FATOR_DIVISOR_BAT;
  Serial.printf("[BAT] Tensao lida: %.2f V\n", tensao);
  return tensao;
}

float lerNivel() {
  Serial.println("\n--- LEITURA DE SENSOR (JSN-SR04T) ---");

  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT_PULLUP);

  // Active Warmup (800 ms disparando pulsos de 10 us a cada 50 ms)
  Serial.println("[SENSOR] Aquecendo sensor (Active Warmup 800 ms)...");
  unsigned long startWarmup = millis();
  while (millis() - startWarmup < TEMPO_WARMUP_MS) {
    digitalWrite(PIN_TRIG, HIGH);
    delayMicroseconds(10);
    digitalWrite(PIN_TRIG, LOW);
    delay(50);
  }

  if (cfgAlturaTanque <= 0) cfgAlturaTanque = 100;
  if (cfgDistanciaCheio < 0) cfgDistanciaCheio = 10;
  if (cfgAlturaTanque <= cfgDistanciaCheio) cfgAlturaTanque = cfgDistanciaCheio + 10;

  float leituras[5];
  int validas = 0;

  for (int i = 0; i < 5; i++) {
    digitalWrite(PIN_TRIG, LOW);
    delayMicroseconds(5);
    digitalWrite(PIN_TRIG, HIGH);
    delayMicroseconds(100); // Pulso de Trigger de 100 us
    digitalWrite(PIN_TRIG, LOW);

    // Timeout de 60 ms
    unsigned long duration = pulseIn(PIN_ECHO, HIGH, 60000);

    if (duration > 0) {
      float cm = (duration * 0.034f) / 2.0f;
      if (cm > 2.0f && cm < 900.0f) {
        leituras[validas] = cm;
        validas++;
        Serial.printf("Amostra [%d]: %.2f cm\n", i, cm);
      } else {
        Serial.printf("Amostra [%d]: Ignorada (%.2f cm - Fora de range)\n", i, cm);
      }
    } else {
      Serial.printf("Amostra [%d]: 0 (Timeout)\n", i);
    }
    delay(40);
  }

  if (validas == 0) {
    Serial.println("[FALHA] Nenhuma leitura valida.");
    return 0.0f;
  }

  // Ordenação simples para cálculo da Mediana
  for (int i = 0; i < validas - 1; i++) {
    for (int j = i + 1; j < validas; j++) {
      if (leituras[i] > leituras[j]) {
        float temp = leituras[i];
        leituras[i] = leituras[j];
        leituras[j] = temp;
      }
    }
  }

  float distanciaCm = leituras[validas / 2];
  Serial.printf("[FINAL] Distancia Mediana: %.2f cm\n", distanciaCm);

  if (distanciaCm >= cfgAlturaTanque) return 0.0f;
  if (distanciaCm <= cfgDistanciaCheio) return 100.0f;

  float alturaUtil = (float)(cfgAlturaTanque - cfgDistanciaCheio);
  float alturaAgua = (float)cfgAlturaTanque - distanciaCm;
  float pct = (alturaAgua / alturaUtil) * 100.0f;
  return constrain(pct, 0.0f, 100.0f);
}

// ======================================================================================
// CICLO DE MEDIÇÃO E TRANSMISSÃO LORA
// ======================================================================================
void executarCicloMedicaoEEnvio() {
  Serial.println("[POWER] Ligando transistor do sensor...");
  digitalWrite(PIN_TRANSISTOR, HIGH);
  delay(TEMPO_ESTAB_SENSOR_MS);

  float nivelPct = lerNivel();
  float bateriaV = lerBateria();

  Serial.println("[POWER] Desligando transistor do sensor...");
  digitalWrite(PIN_TRANSISTOR, LOW);

  LoRaPayload payload;
  payload.networkKey      = cfgNetworkKey;
  payload.id              = idCaixa;
  payload.nivelPercentual = nivelPct;
  payload.voltagemBateria = bateriaV;
  payload.modoContinuo    = modoContinuo;
  payload.crc8            = calcularCRC8((const uint8_t*)&payload, sizeof(LoRaPayload) - 1);

  Serial.println("[LORA] Acordando E220 (MODE_0_NORMAL)...");
  e220ttl.setMode(MODE_0_NORMAL);
  aguardarAuxHigh(1000);

  Serial.printf("[LORA] Enviando ID=%u | Chave=%04u | Nivel=%.1f%% | Bat=%.2fV | Cont=%s | CRC=0x%02X\n",
                payload.id, payload.networkKey, payload.nivelPercentual,
                payload.voltagemBateria, payload.modoContinuo ? "true" : "false", payload.crc8);

  ResponseStatus rs = e220ttl.sendMessage(&payload, sizeof(LoRaPayload));
  aguardarAuxHigh(1500);

  if (rs.code == E220_SUCCESS) {
    Serial.println("[LORA] Pacote enviado com sucesso!");
    piscarLed(1, 100, 0);
  } else {
    Serial.printf("[LORA] Erro no envio: %s\n", rs.getResponseDescription().c_str());
  }

  colocarE220EmSleep(false);
}

// ======================================================================================
// SETUP
// ======================================================================================
void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n\n=== TRANSMISSOR V2.0 (ESP32 + LORA E220) ===");

  // Libera hold de Deep Sleep anterior nos pinos de modo do E220
  gpio_hold_dis((gpio_num_t)PIN_LORA_M0);
  gpio_hold_dis((gpio_num_t)PIN_LORA_M1);
  gpio_deep_sleep_hold_dis();

  // Configuração dos pinos de DIP (leitura ANTES do Watchdog)
  pinMode(PIN_DIP_SETUP, INPUT_PULLUP);
  pinMode(PIN_DIP_CONT, INPUT_PULLUP);
  pinMode(PIN_DIP_ID0, INPUT_PULLUP);
  pinMode(PIN_DIP_ID1, INPUT_PULLUP);

  // Configuração dos pinos de hardware
  pinMode(PIN_TRIG, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT_PULLUP);

  pinMode(PIN_TRANSISTOR, OUTPUT);
  digitalWrite(PIN_TRANSISTOR, LOW);

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

  pinMode(PIN_BAT, INPUT);
  analogReadResolution(12);

  // Leitura dos DIPs (ON = LOW)
  modoSetup    = (digitalRead(PIN_DIP_SETUP) == LOW);
  modoContinuo = (digitalRead(PIN_DIP_CONT)  == LOW);
  uint8_t bit0 = (digitalRead(PIN_DIP_ID0)   == LOW) ? 1 : 0;
  uint8_t bit1 = (digitalRead(PIN_DIP_ID1)   == LOW) ? 1 : 0;
  idCaixa      = (bit1 * 2) + bit0 + 1;

  Serial.printf("[DIPS] ID=%u | Setup=%s | Continuo=%s\n",
                idCaixa, modoSetup ? "ON" : "OFF", modoContinuo ? "ON" : "OFF");

  // Carrega configurações da NVS
  preferences.begin("config", true);
  cfgNetworkKey     = (uint16_t)preferences.getUShort("netkey", 1234);
  cfgAlturaTanque   = preferences.getInt("altura", 100);
  cfgDistanciaCheio = preferences.getInt("gap", 10);
  preferences.end();

  // Inicializa UART2 e módulo E220
  Serial2.begin(9600, SERIAL_8N1, PIN_LORA_RX, PIN_LORA_TX);
  e220ttl.begin();

  // ------------------------------------------------------------------------------------
  // MODO SETUP (DIP 1 ON) — SEM WATCHDOG
  // ------------------------------------------------------------------------------------
  if (modoSetup) {
    Serial.println("--- MODO SETUP (WIFIMANAGER) ---");
    WiFi.mode(WIFI_AP_STA);
    WiFi.setSleep(false);

    char strKey[6];    snprintf(strKey, sizeof(strKey), "%04u", cfgNetworkKey);
    char strAltura[6]; snprintf(strAltura, sizeof(strAltura), "%d", cfgAlturaTanque);
    char strGap[5];    snprintf(strGap, sizeof(strGap), "%d", cfgDistanciaCheio);

    WiFiManagerParameter custom_key("netkey", "Chave de Rede (4 digitos)", strKey, 4);
    WiFiManagerParameter custom_altura("altura", "Altura Total da Caixa (cm)", strAltura, 4);
    WiFiManagerParameter custom_gap("gap", "Distancia Sensor-Cheio (cm)", strGap, 3);

    wm.addParameter(&custom_key);
    wm.addParameter(&custom_altura);
    wm.addParameter(&custom_gap);
    wm.setSaveConfigCallback(saveConfigCallback);
    wm.setSaveParamsCallback(saveConfigCallback);
    wm.setBreakAfterConfig(true);
    wm.setConfigPortalTimeout(PORTAL_TIMEOUT_S);

    if (!wm.startConfigPortal("Transmissor-Config")) {
      Serial.println("[SETUP] Timeout do portal ou falha. Reiniciando...");
      delay(2000);
      ESP.restart();
    }

    if (shouldSaveConfig) {
      long keyParsed = atol(custom_key.getValue());
      if (keyParsed < 0) keyParsed = 0;
      if (keyParsed > 9999) keyParsed = 9999;

      cfgNetworkKey     = (uint16_t)keyParsed;
      cfgAlturaTanque   = atoi(custom_altura.getValue());
      cfgDistanciaCheio = atoi(custom_gap.getValue());

      if (cfgAlturaTanque <= 0) cfgAlturaTanque = 100;
      if (cfgDistanciaCheio < 0) cfgDistanciaCheio = 10;

      preferences.begin("config", false);
      preferences.putUShort("netkey", cfgNetworkKey);
      preferences.putInt("altura", cfgAlturaTanque);
      preferences.putInt("gap", cfgDistanciaCheio);
      preferences.end();

      Serial.printf("[SETUP] Salvo na NVS -> Chave=%04u, Altura=%d cm, Cheio=%d cm\n",
                    cfgNetworkKey, cfgAlturaTanque, cfgDistanciaCheio);
    }

    configurarE220(cfgNetworkKey);
    piscarLed(5, 150, 150);
    Serial.println("[SETUP] Concluido. Reiniciando...");
    delay(500);
    ESP.restart();
  }

  // ------------------------------------------------------------------------------------
  // MODO NORMAL (DIP 1 OFF) — COM WATCHDOG 12s (CORE 3.0+)
  // ------------------------------------------------------------------------------------
  Serial.println("--- MODO NORMAL ---");
  WiFi.mode(WIFI_OFF);

  esp_task_wdt_deinit();
  esp_task_wdt_config_t twdt_config = {
    .timeout_ms     = WDT_TIMEOUT_MS,
    .idle_core_mask = (1 << 0),
    .trigger_panic  = true
  };
  esp_task_wdt_init(&twdt_config);
  esp_task_wdt_add(NULL);

  executarCicloMedicaoEEnvio();

  if (modoContinuo) {
    Serial.println("[MODO] Continuo ativo (DIP 2 ON). Repetindo a cada 5s...");
    return;
  }

  Serial.printf("[SLEEP] Entrando em Deep Sleep por %d minutos...\n", TEMPO_DEEP_SLEEP_MIN);
  colocarE220EmSleep(true);
  Serial.flush();

  uint64_t tempoSleepUs = (uint64_t)TEMPO_DEEP_SLEEP_MIN * 60ULL * 1000000ULL;
  esp_sleep_enable_timer_wakeup(tempoSleepUs);
  esp_deep_sleep_start();
}

// ======================================================================================
// LOOP (APENAS NO MODO CONTÍNUO / TESTE)
// ======================================================================================
void loop() {
  esp_task_wdt_reset();
  for (int i = 0; i < 5; i++) {
    delay(TEMPO_LOOP_CONTINUO_MS / 5);
    esp_task_wdt_reset();
  }
  executarCicloMedicaoEEnvio();
}
