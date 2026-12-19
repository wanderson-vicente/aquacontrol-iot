/*
 * ======================================================================================
 * PROJETO: MONITOR CENTRAL DE NÍVEL - RECEPTOR V2.0 (ESP32 + LoRa E220-900T22D)
 * ======================================================================================
 * ARQUITETURA V2.0:
 * - Microcontrolador: ESP32-WROOM-32 (ESP32 Arduino Core 3.0+)
 * - Rádio LoRa: EBYTE E220-900T22D (915 MHz, Canal 65, 22 dBm, UART2 em 9600 bps)
 * - Rede Dual-Mode (sem conflito com LoRa):
 *     * STA via WiFiManager + mDNS (http://monitor-caixas.local)
 *     * AP Fallback "Monitor-Central" (192.168.4.1) se sem rede ou queda > 15s
 * - Persistência: Preferences.h (NVS nativa do ESP32)
 * - Display: LCD 16x2 I2C (SDA=21, SCL=22) + Buzzer (Melodia Cascata a cada 5 min)
 * ======================================================================================
 */

#define FREQUENCY_900

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ArduinoOTA.h>
#include <esp_task_wdt.h>
#include "LoRa_E220.h"

// ======================================================================================
// MAPA DE PINOS OTIMIZADO (ESP32)
// ======================================================================================
#define PIN_LORA_RX      16  // UART2 RX (liga no TXD do E220)
#define PIN_LORA_TX      17  // UART2 TX (liga no RXD do E220)
#define PIN_LORA_M0      18  // Mantido em LOW no Modo 0 (Normal)
#define PIN_LORA_M1      19  // Mantido em LOW no Modo 0 (Normal)
#define PIN_LORA_AUX     23  // Status de recepção

#define PIN_I2C_SDA      21  // LCD 16x2 I2C SDA
#define PIN_I2C_SCL      22  // LCD 16x2 I2C SCL
#define BUZZER_PIN       25  // Buzzer (Melodia Cascata)
#define BTN_MUTE         26  // Botão MUTE (curto) / Config Wi-Fi (5s)
#define BTN_INFO         27  // Botão INFO (IP / Rede / AP / Chave)
#define BTN_REBOOT       14  // Botão REBOOT

// ======================================================================================
// CONFIGURAÇÕES GERAIS
// ======================================================================================
#define LORA_CHANNEL            65        // 850.125 + 65 = 915.125 MHz (E220-900)
#define FREQ_BUZZER             2000      // Frequência padrão de feedback
#define MAX_CAIXAS              5         // Índices 1..4
#define WDT_TIMEOUT_MS          15000     // Watchdog 15s (Core 3.0+)
#define WIFI_CONNECT_TIMEOUT_MS 15000     // Timeout inicial STA
#define WIFI_FALLBACK_MS        15000     // Tempo de queda para ativar AP Fallback
#define WIFI_RETRY_INTERVAL_MS  60000     // Tentativa periódica de reconexão STA
#define CAIXA_TIMEOUT_MS        3600000UL // 60 minutos para considerar caixa ativa
#define ALARME_INTERVALO_MS     300000UL  // 5 minutos entre alarmes sonoros
#define INFO_DISPLAY_MS         10000UL   // Duração da tela INFO (10s)
#define AP_SSID                 "Monitor-Central"
#define MDNS_HOSTNAME           "monitor-caixas"

// ======================================================================================
// PROTOCOLO LORA (100% IDÊNTICO AO TRANSMISSOR V2.0)
// ======================================================================================
typedef struct __attribute__((packed)) {
  uint16_t networkKey;      // Chave de 4 dígitos configurada pelo usuário
  uint8_t  id;              // ID da caixa (1 a 4)
  float    nivelPercentual; // 0.0 a 100.0%
  float    voltagemBateria; // Tensão em Volts
  bool     modoContinuo;    // true = C (Teste), false = D (Deep Sleep)
  uint8_t  crc8;            // Checksum simples para descartar pacotes corrompidos
} LoRaPayload;

struct TransmissorData {
  float nivel = 0.0f;
  float bateria = 0.0f;
  unsigned long lastSeen = 0;
  bool ativo = false;
  bool modoContinuo = false;
};

// ======================================================================================
// INSTÂNCIAS E VARIÁVEIS GLOBAIS
// ======================================================================================
LoRa_E220 e220ttl(&Serial2, PIN_LORA_AUX, PIN_LORA_M0, PIN_LORA_M1);
LiquidCrystal_I2C lcd(0x27, 16, 2);
WebServer server(80);
Preferences preferences;

TransmissorData caixas[MAX_CAIXAS];

int      cfgAlarmeNivel = 25;
int      cfgLcdTempo    = 4000;
bool     cfgSilencioso  = false;
uint16_t cfgNetworkKey  = 1234;

bool isUpdating      = false;
bool apFallbackAtivo = false;
bool mdnsAtivo       = false;
bool mostrandoInfo   = false;
int  idExibicaoAtual = 1;

// Timers
unsigned long lastLcdRotation = 0;
unsigned long lastWifiRetry   = 0;
unsigned long lastAlarmCheck  = 0;
unsigned long btnMuteStart    = 0;
unsigned long infoStartTime   = 0;
unsigned long wifiLostStart   = 0;
unsigned long lastInfoPage    = 0;
uint8_t       infoPage        = 0;

// Flags Botões
bool btnMuteHeld      = false;
bool btnRebootPressed = false;
bool btnInfoPressed   = false;

// ======================================================================================
// ÍCONES CUSTOMIZADOS LCD 16x2
// ======================================================================================
byte bat0[8]    = {0x0E, 0x1B, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1F};
byte bat3[8]    = {0x0E, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F};
byte sig4[8]    = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11};
byte sig7[8]    = {0x04, 0x04, 0x0C, 0x0C, 0x0E, 0x0E, 0x0E, 0x1E};
byte bellOn[8]  = {0x04, 0x0E, 0x0E, 0x0E, 0x1F, 0x00, 0x04, 0x00};
byte bellOff[8] = {0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00, 0x00};

void criarIcones() {
  lcd.createChar(0, bat0);
  lcd.createChar(1, bellOn);
  lcd.createChar(2, bellOff);
  lcd.createChar(3, bat3);
  lcd.createChar(4, sig4);
  lcd.createChar(7, sig7);
}

// ======================================================================================
// UTILITÁRIOS (CRC8 E CONFIGURAÇÃO LORA E220)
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
    Serial.printf("[LORA] Erro ao ler configuracao: %s\n", c.status.getResponseDescription().c_str());
    c.close();
    e220ttl.setMode(MODE_0_NORMAL);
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

  aguardarAuxHigh(1000);
  e220ttl.setMode(MODE_0_NORMAL);
  digitalWrite(PIN_LORA_M0, LOW);
  digitalWrite(PIN_LORA_M1, LOW);
  delay(50);

  if (rs.code != E220_SUCCESS) {
    Serial.printf("[LORA] Falha ao gravar configuracao: %s\n", rs.getResponseDescription().c_str());
    return false;
  }

  Serial.printf("[LORA] E220 configurado! Canal=%d (915.125 MHz), CRYPT=0x%02X%02X\n",
                LORA_CHANNEL, configuration.CRYPT.CRYPT_H, configuration.CRYPT.CRYPT_L);
  return true;
}

// ======================================================================================
// PERSISTÊNCIA NVS (PREFERENCES)
// ======================================================================================
int tempoToIdx(int tempoMs) {
  if (tempoMs == 6000) return 1;
  if (tempoMs == 8000) return 2;
  return 0;
}

int idxToTempo(int idx) {
  if (idx == 1) return 6000;
  if (idx == 2) return 8000;
  return 4000;
}

void carregarConfig() {
  preferences.begin("config", true);
  cfgAlarmeNivel = constrain(preferences.getInt("nivel", 25), 5, 90);
  int tIdx       = constrain(preferences.getInt("tempoIdx", 0), 0, 2);
  cfgLcdTempo    = idxToTempo(tIdx);
  cfgSilencioso  = preferences.getBool("mute", false);
  cfgNetworkKey  = (uint16_t)preferences.getUShort("netkey", 1234);
  preferences.end();

  Serial.printf("[NVS] Config carregada: Nivel=%d%% | Tempo=%dms | Mute=%s | Key=%04u\n",
                cfgAlarmeNivel, cfgLcdTempo, cfgSilencioso ? "true" : "false", cfgNetworkKey);
}

void salvarConfig(int nivel, int tempoIdx, bool silencioso, uint16_t networkKey) {
  int nivelLimpo     = constrain(nivel, 5, 90);
  int tempoIdxLimpo  = constrain(tempoIdx, 0, 2);
  uint16_t keyLimpa  = (networkKey > 9999) ? 9999 : networkKey;
  bool chaveAlterada = (keyLimpa != cfgNetworkKey);

  preferences.begin("config", false);
  preferences.putInt("nivel", nivelLimpo);
  preferences.putInt("tempoIdx", tempoIdxLimpo);
  preferences.putBool("mute", silencioso);
  preferences.putUShort("netkey", keyLimpa);
  preferences.end();

  cfgAlarmeNivel = nivelLimpo;
  cfgLcdTempo    = idxToTempo(tempoIdxLimpo);
  cfgSilencioso  = silencioso;
  cfgNetworkKey  = keyLimpa;

  if (chaveAlterada) {
    configurarE220(cfgNetworkKey);
  }
}

// ======================================================================================
// DASHBOARD WEB (DARK MODE + GAUGES SVG + CHAVE LORA)
// ======================================================================================
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="pt-BR"><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Monitor Central V2.0 LoRa</title><style>
:root{--bg:#121212;--card:#1e1e1e;--text:#e0e0e0;--accent:#00e5ff;--danger:#ff4081;--success:#00e676}
body{font-family:sans-serif;background:var(--bg);color:var(--text);margin:0;padding:10px;display:flex;flex-direction:column;align-items:center}
.container{width:100%;max-width:600px;display:grid;grid-template-columns:1fr;gap:15px}
.card{background:var(--card);padding:15px;border-radius:15px;text-align:center;box-shadow:0 4px 10px rgba(0,0,0,0.5)}
.gauge-row{display:flex;flex-wrap:wrap;justify-content:center;gap:10px}
.mini-card{background:#252525;padding:10px;border-radius:10px;width:140px;margin-bottom:10px}
.gauge{width:90px;height:90px;margin:5px auto;position:relative}
svg{transform:rotate(-90deg);width:100%;height:100%}
circle{fill:none;stroke-width:8;stroke-dasharray:250;stroke-dashoffset:250;transition:0.5s}
.pct{position:absolute;top:50%;left:50%;transform:translate(-50%,-50%);font-size:1.4rem;font-weight:bold}
.switch {position: relative; display: inline-block; width: 60px; height: 34px; margin-top:10px;}
.switch input {opacity: 0; width: 0; height: 0;}
.slider {position: absolute; cursor: pointer; top: 0; left: 0; right: 0; bottom: 0; background-color: #ccc; transition: .4s; border-radius: 34px;}
.slider:before {position: absolute; content: ""; height: 26px; width: 26px; left: 4px; bottom: 4px; background-color: white; transition: .4s; border-radius: 50%;}
input:checked + .slider {background-color: var(--success);}
input:checked + .slider:before {transform: translateX(26px);}
.collapsible {background-color: #333;color: white;cursor: pointer;padding: 12px;width: 100%;border: none;text-align: left;outline: none;font-size: 1rem;border-radius: 5px;margin-top: 10px;font-weight: bold;}
.active, .collapsible:hover {background-color: #444;}
.content {padding: 0 10px;max-height: 0;overflow: hidden;transition: max-height 0.3s ease-out;background-color: #252525;border-radius: 0 0 5px 5px;}
.form-group{margin:15px 0;text-align:left}
label{display:block;margin-bottom:5px;font-size:0.9rem;color:#aaa}
input[type=number],select{width:100%;box-sizing:border-box;padding:10px;border-radius:5px;border:none;background:#444;color:#fff}
.btn{background:var(--accent);color:#000;padding:12px;border:none;border-radius:5px;width:100%;font-weight:bold;cursor:pointer;margin-top:10px}
.btn-danger{background:var(--danger);color:#fff;margin-top:20px;margin-bottom:15px}
.status-bar{font-size:0.8rem; color:#888; margin-bottom:10px; text-align:center}
</style></head><body>
<h2>CENTRAL V2.0 LoRa</h2>
<div class="status-bar" id="status-line">Conectado</div>
<div class="container">
 <div class="card"><div class="gauge-row" id="caixas-grid">Aguardando dados LoRa...</div></div>
 <div class="card" style="display:flex; justify-content:space-between; align-items:center; padding: 20px;">
  <div style="text-align:left; font-weight:bold; font-size:1.1rem">Modo Silencioso<br><span style="font-size:0.8rem; color:#aaa; font-weight:normal">Desativar Alarme Sonoro</span></div>
  <label class="switch"><input type="checkbox" id="muteToggle" onchange="toggleMute(this)"><span class="slider"></span></label>
 </div>
 <div class="card">
  <button type="button" class="collapsible">⚙️ CONFIGURAÇÕES (Toque para Abrir)</button>
  <div class="content">
   <form action="/save" method="GET">
    <div class="form-group"><label>Nível Alarme (%):</label><input type="number" name="nivel" id="inNivel" min="5" max="90" required></div>
    <div class="form-group"><label>Rotação Display:</label><select name="tempo" id="inTempo"><option value="0">4 Segundos</option><option value="1">6 Segundos</option><option value="2">8 Segundos</option></select></div>
    <div class="form-group"><label>Chave de Rede LoRa (4 dígitos):</label><input type="number" name="netkey" id="inNetkey" min="0" max="9999" required></div>
    <button class="btn">SALVAR PARÂMETROS</button>
   </form>
   <hr style="border:0; border-top:1px solid #444; margin: 20px 0;"><div style="text-align:left; color:#aaa; font-size:0.8rem">ZONA DE PERIGO</div>
   <button class="btn btn-danger" onclick="confirmReset()">FACTORY RESET</button>
  </div>
 </div>
</div>
<script>
var coll = document.getElementsByClassName("collapsible");
for (var i = 0; i < coll.length; i++) {
  coll[i].addEventListener("click", function() { this.classList.toggle("active"); var content = this.nextElementSibling; if (content.style.maxHeight){ content.style.maxHeight = null; } else { content.style.maxHeight = content.scrollHeight + "px"; } });
}
function toggleMute(element) { fetch('/set_mute?val=' + (element.checked ? 1 : 0)); }
function confirmReset() { if (confirm("ATENÇÃO: Apagar todas as configurações (Wi-Fi e NVS)?")) { fetch('/factory_reset').then(r => location.reload()); } }
function loadConfig() {
  fetch('/status').then(r=>r.json()).then(data=>{
    document.getElementById('inNivel').value = data.cfg.nivel;
    document.getElementById('inTempo').value = data.cfg.tempoIdx;
    document.getElementById('inNetkey').value = String(data.cfg.netkey).padStart(4, '0');
  });
}
function updateData(){
 fetch('/status').then(r=>r.json()).then(data=>{
  document.getElementById('status-line').innerText = "Alarme: " + (data.cfg.mute?"MUDO":"ATIVO") + " | Chave LoRa: " + String(data.cfg.netkey).padStart(4,'0') + " | " + data.modoRede + ": " + data.ip;
  var toggle = document.getElementById('muteToggle');
  if(toggle && document.activeElement !== toggle) { if(data.cfg.mute != toggle.checked) toggle.checked = data.cfg.mute; }
  const grid = document.getElementById('caixas-grid');
  let html = "";
  data.caixas.forEach(c => {
   if(c.ativo){
    const offset = 250 - (c.nivel/100)*250; let cor = 'var(--success)'; if(c.nivel<data.cfg.nivel) cor='var(--danger)'; else if(c.nivel<50) cor='#ffea00';
    html += `<div class="mini-card"><div>CX ${c.id}${c.cont?' (C)':' (D)'}</div><div class="gauge"><svg><circle cx="45" cy="45" r="40" stroke="#333"/><circle cx="45" cy="45" r="40" stroke="${cor}" style="stroke-dashoffset:${offset}"/></svg><div class="pct">${Math.round(c.nivel)}%</div></div><div style="font-size:0.8rem">🔋${c.bat.toFixed(2)}V 📡915MHz</div></div>`;
   }
  });
  if(html!=="") grid.innerHTML = html;
 });
}
loadConfig(); setInterval(updateData, 2000);
</script></body></html>
)rawliteral";

// ======================================================================================
// DISPLAY LCD 16x2 I2C
// ======================================================================================
void atualizarLCD() {
  if (isUpdating) return;

  if (mostrandoInfo) {
    if (infoPage == 0) {
      String ipStr = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
      String redeStr = (WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : String(AP_SSID);
      lcd.setCursor(0, 0);
      lcd.print("IP:             ");
      lcd.setCursor(3, 0);
      lcd.print(ipStr.substring(0, 13));

      lcd.setCursor(0, 1);
      lcd.print("REDE:           ");
      lcd.setCursor(5, 1);
      lcd.print(redeStr.substring(0, 11));
    } else {
      char l1[17], l2[17];
      snprintf(l1, sizeof(l1), "AP:%-13s", apFallbackAtivo ? AP_SSID : "STA Ativo");
      snprintf(l2, sizeof(l2), "CH:%d KEY:%04u   ", LORA_CHANNEL, cfgNetworkKey);
      lcd.setCursor(0, 0); lcd.print(l1);
      lcd.setCursor(0, 1); lcd.print(l2);
    }
    return;
  }

  int inicial = idExibicaoAtual;
  bool encontrou = false;
  unsigned long agora = millis();

  for (int i = 0; i < MAX_CAIXAS - 1; i++) {
    int check = ((inicial - 1 + i) % (MAX_CAIXAS - 1)) + 1;
    if (caixas[check].ativo && (agora - caixas[check].lastSeen < CAIXA_TIMEOUT_MS)) {
      idExibicaoAtual = check;
      encontrou = true;
      break;
    }
  }

  if (!encontrou) {
    lcd.setCursor(0, 0);
    lcd.print("AGUARDANDO LORA ");
    lcd.setCursor(0, 1);
    if (WiFi.status() == WL_CONNECTED) {
      lcd.print("915MHz  WiFi:OK ");
    } else if (apFallbackAtivo) {
      lcd.print("915MHz AP:192.4 ");
    } else {
      lcd.print("915MHz  NoWiFi  ");
    }
    lcd.setCursor(15, 1);
    lcd.write(cfgSilencioso ? 2 : 1);
    return;
  }

  char linha0[17];
  snprintf(linha0, sizeof(linha0), "CX%d:%3d%% CH:%d ",
           idExibicaoAtual, (int)roundf(caixas[idExibicaoAtual].nivel), LORA_CHANNEL);
  lcd.setCursor(0, 0);
  lcd.print(linha0);
  lcd.setCursor(15, 0);
  lcd.print(caixas[idExibicaoAtual].modoContinuo ? 'C' : 'D');

  lcd.setCursor(0, 1);
  lcd.write(caixas[idExibicaoAtual].bateria > 3.8f ? 3 : 0);
  lcd.print(" ");
  lcd.print(caixas[idExibicaoAtual].bateria, 1);
  lcd.print("V ");

  if (WiFi.status() == WL_CONNECTED) {
    lcd.write(7);
    lcd.print(" WiFi:OK ");
  } else if (apFallbackAtivo) {
    lcd.write(4);
    lcd.print(" AP:4.1  ");
  } else {
    lcd.print("  NoWiFi ");
  }

  lcd.setCursor(15, 1);
  lcd.write(cfgSilencioso ? 2 : 1);
}

// ======================================================================================
// ALARME SONORO (MELODIA CASCATA) E AÇÕES DO SISTEMA
// ======================================================================================
void tocarAlarmeMelodico() {
  // Melodia "Cascata" - 5 notas descendentes: 2000 -> 1800 -> 1600 -> 1400 -> 1000 Hz
  tone(BUZZER_PIN, 2000, 100); delay(120);
  tone(BUZZER_PIN, 1800, 100); delay(120);
  tone(BUZZER_PIN, 1600, 100); delay(120);
  tone(BUZZER_PIN, 1400, 100); delay(120);
  tone(BUZZER_PIN, 1000, 400); delay(400);
  noTone(BUZZER_PIN);
}

void setModoSilencioso(bool novoEstado) {
  salvarConfig(cfgAlarmeNivel, tempoToIdx(cfgLcdTempo), novoEstado, cfgNetworkKey);
  atualizarLCD();
  if (!novoEstado) {
    tone(BUZZER_PIN, FREQ_BUZZER, 200);
  } else {
    tone(BUZZER_PIN, 1000, 100);
  }
}

void factoryReset() {
  isUpdating = true;
  lcd.clear();
  lcd.print("APAGANDO DADOS..");
  tone(BUZZER_PIN, FREQ_BUZZER, 1000);

  WiFiManager wm;
  wm.resetSettings();

  preferences.begin("config", false);
  preferences.clear();
  preferences.end();

  configurarE220(1234);

  lcd.setCursor(0, 1);
  lcd.print("RESET CONCLUIDO");
  delay(2000);
  ESP.restart();
}

void entrarModoConfiguracao() {
  isUpdating = true;
  esp_task_wdt_deinit();
  server.stop();
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true);

  lcd.clear();
  lcd.print("MODO CONFIG WIFI");
  lcd.setCursor(0, 1);
  lcd.print("AP: Monitor-Cent");

  WiFiManager wm;
  wm.setConfigPortalTimeout(180);
  if (!wm.startConfigPortal(AP_SSID)) {
    lcd.clear();
    lcd.print("TIMEOUT PORTAL!");
    delay(2000);
    ESP.restart();
  }

  lcd.clear();
  lcd.print("WIFI SALVO!");
  delay(1000);
  ESP.restart();
}

// ======================================================================================
// REDE DUAL-MODE (STA + mDNS + AP FALLBACK)
// ======================================================================================
void iniciarServicosSTA() {
  if (!mdnsAtivo) {
    if (MDNS.begin(MDNS_HOSTNAME)) {
      MDNS.addService("http", "tcp", 80);
      mdnsAtivo = true;
      Serial.printf("[REDE] mDNS ativo: http://%s.local\n", MDNS_HOSTNAME);
    }
  }
  ArduinoOTA.setHostname(MDNS_HOSTNAME);
  ArduinoOTA.begin();
}

void ativarAPFallback() {
  if (!apFallbackAtivo) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(AP_SSID);
    apFallbackAtivo = true;
    Serial.printf("[REDE] AP Fallback ativo: %s (%s)\n",
                  AP_SSID, WiFi.softAPIP().toString().c_str());
  }
}

void desativarAPFallback() {
  if (apFallbackAtivo) {
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    apFallbackAtivo = false;
    Serial.println("[REDE] STA restabelecido. AP Fallback desativado.");
  }
}

void gerenciarRedeDualMode(unsigned long now) {
  if (WiFi.status() == WL_CONNECTED) {
    wifiLostStart = 0;
    if (apFallbackAtivo) {
      desativarAPFallback();
      iniciarServicosSTA();
      if (!mostrandoInfo) atualizarLCD();
    }
    return;
  }

  if (wifiLostStart == 0) {
    wifiLostStart = now;
  }

  if (!apFallbackAtivo && (now - wifiLostStart > WIFI_FALLBACK_MS)) {
    ativarAPFallback();
    if (!mostrandoInfo) atualizarLCD();
  }

  if (now - lastWifiRetry > WIFI_RETRY_INTERVAL_MS) {
    lastWifiRetry = now;
    Serial.println("[REDE] Tentando reconectar STA em segundo plano...");
    WiFi.reconnect();
  }
}

// ======================================================================================
// RECEPÇÃO LORA E220 E HANDLERS WEB
// ======================================================================================
void processarRecepcaoLoRa() {
  if (e220ttl.available() <= 0) return;

  ResponseStructContainer rsc = e220ttl.receiveMessage(sizeof(LoRaPayload));
  if (rsc.status.code != E220_SUCCESS) {
    Serial.printf("[LORA] Erro RX: %s\n", rsc.status.getResponseDescription().c_str());
    rsc.close();
    return;
  }

  LoRaPayload in;
  memcpy(&in, rsc.data, sizeof(LoRaPayload));
  rsc.close();

  uint8_t crcCalculado = calcularCRC8((const uint8_t*)&in, sizeof(LoRaPayload) - 1);
  if (in.crc8 != crcCalculado) {
    Serial.printf("[LORA] Pacote descartado: CRC invalido (rx=0x%02X, calc=0x%02X)\n",
                  in.crc8, crcCalculado);
    return;
  }

  if (in.networkKey != cfgNetworkKey) {
    Serial.printf("[LORA] Pacote descartado: Chave invalida (%04u != %04u)\n",
                  in.networkKey, cfgNetworkKey);
    return;
  }

  if (in.id >= 1 && in.id < MAX_CAIXAS) {
    caixas[in.id].nivel        = constrain(in.nivelPercentual, 0.0f, 100.0f);
    caixas[in.id].bateria      = in.voltagemBateria;
    caixas[in.id].modoContinuo = in.modoContinuo;
    caixas[in.id].lastSeen     = millis();
    caixas[in.id].ativo        = true;

    Serial.printf("[LORA RX] CX%u | Nivel=%.1f%% | Bat=%.2fV | Modo=%s\n",
                  in.id, caixas[in.id].nivel, caixas[in.id].bateria,
                  in.modoContinuo ? "C" : "D");

    if (!mostrandoInfo) {
      idExibicaoAtual = in.id;
      atualizarLCD();
    }
  }
}

void handleStatus() {
  bool staOk = (WiFi.status() == WL_CONNECTED);
  String ipAtual = staOk ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
  String modoRede = staOk ? "STA" : (apFallbackAtivo ? "AP" : "OFFLINE");

  String json = "{";
  json += "\"ip\":\"" + ipAtual + "\",";
  json += "\"modoRede\":\"" + modoRede + "\",";
  json += "\"cfg\":{\"nivel\":" + String(cfgAlarmeNivel) + ",";
  json += "\"tempoIdx\":" + String(tempoToIdx(cfgLcdTempo)) + ",";
  json += "\"netkey\":" + String(cfgNetworkKey) + ",";
  json += "\"mute\":" + String(cfgSilencioso ? "true" : "false") + "},";
  json += "\"caixas\":[";
  for (int i = 1; i < MAX_CAIXAS; i++) {
    bool ativaRecente = caixas[i].ativo && (millis() - caixas[i].lastSeen < CAIXA_TIMEOUT_MS);
    json += "{\"id\":" + String(i) +
            ",\"nivel\":" + String(caixas[i].nivel, 1) +
            ",\"bat\":" + String(caixas[i].bateria, 2) +
            ",\"cont\":" + String(caixas[i].modoContinuo ? "true" : "false") +
            ",\"ativo\":" + String(ativaRecente ? "true" : "false") + "}";
    if (i < MAX_CAIXAS - 1) json += ",";
  }
  json += "]}";
  server.send(200, "application/json", json);
}

// ======================================================================================
// SETUP
// ======================================================================================
void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n\n=== RECEPTOR V2.0 (ESP32 + LORA E220) ===");

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(BTN_MUTE, INPUT_PULLUP);
  pinMode(BTN_INFO, INPUT_PULLUP);
  pinMode(BTN_REBOOT, INPUT_PULLUP);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  lcd.begin();
  lcd.backlight();
  criarIcones();

  carregarConfig();

  // Inicializa LoRa E220 em UART2 e aplica canal 65 + CRYPT_H/CRYPT_L
  Serial2.begin(9600, SERIAL_8N1, PIN_LORA_RX, PIN_LORA_TX);
  e220ttl.begin();
  configurarE220(cfgNetworkKey);

  // Conexão Wi-Fi inicial (STA via credenciais salvas pelo WiFiManager ou AP Fallback)
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("CONECTANDO WIFI ");
  WiFi.mode(WIFI_STA);
  WiFi.begin();

  unsigned long inicioWifi = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - inicioWifi < WIFI_CONNECT_TIMEOUT_MS)) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[REDE] Conectado STA! IP: %s\n", WiFi.localIP().toString().c_str());
    lcd.setCursor(0, 1);
    lcd.print(WiFi.localIP().toString().substring(0, 16));
    iniciarServicosSTA();
  } else {
    Serial.println("[REDE] Sem rede local. Ativando AP Fallback Monitor-Central...");
    ativarAPFallback();
    lcd.setCursor(0, 1);
    lcd.print("AP:192.168.4.1  ");
  }
  delay(1200);

  // Rotas do WebServer
  server.on("/", []() { server.send(200, "text/html", index_html); });
  server.on("/status", handleStatus);
  server.on("/save", []() {
    if (server.hasArg("nivel") && server.hasArg("tempo") && server.hasArg("netkey")) {
      long keyParsed = server.arg("netkey").toInt();
      if (keyParsed < 0) keyParsed = 0;
      if (keyParsed > 9999) keyParsed = 9999;

      salvarConfig(server.arg("nivel").toInt(),
                   server.arg("tempo").toInt(),
                   cfgSilencioso,
                   (uint16_t)keyParsed);

      server.sendHeader("Location", "/");
      server.send(303);
      tone(BUZZER_PIN, FREQ_BUZZER, 100);
      atualizarLCD();
    } else {
      server.send(400, "text/plain", "Parametros invalidos");
    }
  });
  server.on("/set_mute", []() {
    if (server.hasArg("val")) {
      setModoSilencioso(server.arg("val") == "1");
      server.send(200, "text/plain", "OK");
    } else {
      server.send(400, "text/plain", "Error");
    }
  });
  server.on("/factory_reset", []() {
    server.send(200, "text/plain", "RESET...");
    delay(300);
    factoryReset();
  });
  server.begin();

  // Watchdog ESP32 Core 3.0+ (sempre chamar deinit antes do init)
  esp_task_wdt_deinit();
  esp_task_wdt_config_t twdt_config = {
    .timeout_ms     = WDT_TIMEOUT_MS,
    .idle_core_mask = (1 << 0),
    .trigger_panic  = true
  };
  esp_task_wdt_init(&twdt_config);
  esp_task_wdt_add(NULL);

  lcd.clear();
  atualizarLCD();
}

// ======================================================================================
// LOOP PRINCIPAL
// ======================================================================================
void loop() {
  esp_task_wdt_reset();

  if (WiFi.status() == WL_CONNECTED) {
    ArduinoOTA.handle();
  }
  server.handleClient();
  processarRecepcaoLoRa();

  unsigned long now = millis();
  gerenciarRedeDualMode(now);

  // BOTÃO INFO (exibe IP / Rede / AP / Chave por 10s)
  if (digitalRead(BTN_INFO) == LOW) {
    if (!btnInfoPressed) {
      delay(50);
      if (digitalRead(BTN_INFO) == LOW) {
        btnInfoPressed = true;
        mostrandoInfo = true;
        infoStartTime = now;
        lastInfoPage  = now;
        infoPage      = 0;
        lcd.clear();
        atualizarLCD();
      }
    }
  } else {
    btnInfoPressed = false;
  }

  if (mostrandoInfo) {
    if (now - lastInfoPage > 3500) {
      lastInfoPage = now;
      infoPage = (infoPage + 1) % 2;
      lcd.clear();
      atualizarLCD();
    }
    if (now - infoStartTime > INFO_DISPLAY_MS) {
      mostrandoInfo = false;
      lcd.clear();
      atualizarLCD();
    }
  }

  // BOTÃO REBOOT
  if (digitalRead(BTN_REBOOT) == LOW) {
    if (!btnRebootPressed) {
      delay(50);
      if (digitalRead(BTN_REBOOT) == LOW) {
        btnRebootPressed = true;
        tone(BUZZER_PIN, FREQ_BUZZER, 50);
        lcd.clear();
        lcd.print("REINICIANDO...");
        delay(1000);
        ESP.restart();
      }
    }
  } else {
    btnRebootPressed = false;
  }

  // BOTÃO MUTE (curto = silenciar | segurar 5s = WiFiManager)
  if (digitalRead(BTN_MUTE) == LOW) {
    if (!btnMuteHeld) {
      delay(50);
      if (digitalRead(BTN_MUTE) == LOW) {
        btnMuteStart = now;
        btnMuteHeld = true;
      }
    } else if (now - btnMuteStart > 5000) {
      tone(BUZZER_PIN, FREQ_BUZZER, 100);
      delay(100);
      tone(BUZZER_PIN, FREQ_BUZZER, 100);
      entrarModoConfiguracao();
      btnMuteHeld = false;
    }
  } else {
    if (btnMuteHeld) {
      if (now - btnMuteStart < 1000) {
        setModoSilencioso(!cfgSilencioso);
      }
      btnMuteHeld = false;
    }
  }

  // ROTAÇÃO DO LCD
  if (!mostrandoInfo && (now - lastLcdRotation > (unsigned long)cfgLcdTempo)) {
    lastLcdRotation = now;
    idExibicaoAtual++;
    if (idExibicaoAtual >= MAX_CAIXAS) idExibicaoAtual = 1;
    atualizarLCD();
  }

  // ALARME SONORO (MELODIA CASCATA A CADA 5 MINUTOS)
  if (!cfgSilencioso && (now - lastAlarmCheck > ALARME_INTERVALO_MS)) {
    for (int i = 1; i < MAX_CAIXAS; i++) {
      if (caixas[i].ativo &&
          caixas[i].nivel < cfgAlarmeNivel &&
          (now - caixas[i].lastSeen < CAIXA_TIMEOUT_MS)) {
        tocarAlarmeMelodico();
        lastAlarmCheck = now;
        break;
      }
    }
  }
}
