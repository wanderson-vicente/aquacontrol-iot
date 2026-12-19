/*
 * ======================================================================================
 * PROJETO: MONITOR CENTRAL DE NÍVEL - V16.2 (GOLD MASTER)
 * ARQUITETURA: Receptor ESP8266 + Dashboard Web + ESP-NOW + Auto-Pairing
 * ======================================================================================
 * DESENVOLVIDO POR: Wanderson Marcos de Jesus Vicente
 * DATA: Fevereiro 2026
 * ======================================================================================
 * * HARDWARE (NodeMCU v3 / Wemos D1):
 * - LCD I2C:      D1 (SCL) / D2 (SDA)
 * - BUZZER:       D8 (GPIO 15) - IMPORTANTE: Deve ter Pull-down físico (Resistor 10k p/ GND)
 * - BTN MUTE:     D3 (GPIO 0)  - Flash Button (Cuidado: Não apertar no boot)
 * - BTN INFO:     D5 (GPIO 14) - Pull-up interno ativado
 * - BTN REBOOT:   D6 (GPIO 12) - Pull-up interno ativado
 * * FUNCIONALIDADES AVANÇADAS:
 * 1. ESP-NOW Unicast: Recebe dados diretos (Alta confiabilidade).
 * 2. UDP Discovery: Responde a "WHO_IS_CENTRAL?" para parear novos transmissores.
 * 3. Failover Wi-Fi: Alterna para Canal 6 (Porto Seguro) se o Roteador cair.
 * 4. Watchdog: Reinicia automaticamente em caso de travamento crítico.
 * ======================================================================================
  *                             (WIFI RECONNECT FIX)
 * ======================================================================================
 * CORREÇÃO: Criação de uma função nova chamada tocarAlarmeMelodico() tone() antigo
 * O sistema agora libera o travamento do canal por 15 segundos a cada 2 minutos
 * para permitir que o ESP8266 encontre o roteador em outros canais.
 * ======================================================================================
 */

#include <ESP8266WiFi.h>
#include <espnow.h>
#include <ESP8266WebServer.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ArduinoOTA.h> 
#include <WiFiManager.h> 
#include <ESP8266mDNS.h>
#include <EEPROM.h>
#include <WiFiUdp.h>

// --- HARDWARE ---
#define BUZZER_PIN 15  // D8 (GPIO 15)
#define BTN_MUTE   0   // D3 (GPIO 0)
#define BTN_INFO   14  // D5
#define BTN_REBOOT 12  // D6
#define FREQ_BUZZER 2000 

// --- CONFIGURAÇÃO DE REDE ---
#define CANAL_PORTO_SEGURO 6  
#define UDP_PORT 9999         
#define MAX_CAIXAS 5 

LiquidCrystal_I2C lcd(0x27, 16, 2); 
ESP8266WebServer server(80);
WiFiUDP udp;

// --- ESTRUTURAS ---
typedef struct __attribute__((packed)) struct_message {
  int id;
  float nivelPercentual;
  float voltagemBateria;
  bool modoContinuo;
} struct_message;

struct TransmissorData {
  float nivel = 0;
  float bateria = 0;
  unsigned long lastSeen = 0;
  int rssi = 0;
  bool ativo = false;
  bool modoContinuo = false;
};

TransmissorData caixas[MAX_CAIXAS];

// --- VARIÁVEIS GLOBAIS ---
int cfgAlarmeNivel = 25;    
int cfgLcdTempo = 4000;     
bool cfgSilencioso = false; 

bool isUpdating = false;
bool modoOffline = false;
bool mostrandoInfo = false; 
int idExibicaoAtual = 1;

// --- CONTROLE DE RECONEXÃO (NOVO V16.1) ---
bool tentandoReconectar = false;
unsigned long inicioTentativaReconexao = 0;

// Timers
unsigned long lastLcdRotation = 0;
unsigned long lastWifiRetry = 0;
unsigned long lastAlarmCheck = 0;
unsigned long btnMuteStart = 0;
unsigned long infoStartTime = 0;
unsigned long wifiLostStart = 0; 

// Flags Botões
bool btnMuteHeld = false;
bool btnRebootPressed = false;
bool btnInfoPressed = false;

// --- ÍCONES ---
byte bat0[8]={0x0E,0x1B,0x11,0x11,0x11,0x11,0x11,0x1F};
byte bat3[8]={0x0E,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F};
byte sig4[8]={0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x11};
byte sig7[8]={0x04,0x04,0x0C,0x0C,0x0E,0x0E,0x0E,0x1E};
byte bellOn[8]={0x04,0x0E,0x0E,0x0E,0x1F,0x00,0x04,0x00};
byte bellOff[8]={0x00,0x11,0x0A,0x04,0x0A,0x11,0x00,0x00};

void criarIcones() { 
  lcd.createChar(0,bat0); lcd.createChar(1,bellOn); lcd.createChar(2,bellOff);
  lcd.createChar(3,bat3); lcd.createChar(4,sig4); lcd.createChar(7,sig7); 
}

// --- EEPROM ---
void carregarConfig() {
  EEPROM.begin(512);
  if (EEPROM.read(0) == 123) { 
    cfgAlarmeNivel = EEPROM.read(1);
    byte t = EEPROM.read(2); 
    cfgSilencioso = (EEPROM.read(3) == 1);
    if(t == 1) cfgLcdTempo = 6000; else if(t == 2) cfgLcdTempo = 8000; else cfgLcdTempo = 4000;
  }
}

void salvarConfig(int nivel, int tempoIdx, bool silencioso) {
  EEPROM.write(0, 123);
  EEPROM.write(1, constrain(nivel, 5, 90));
  EEPROM.write(2, constrain(tempoIdx, 0, 2));
  EEPROM.write(3, silencioso ? 1 : 0);
  EEPROM.commit();
  cfgAlarmeNivel = nivel; cfgSilencioso = silencioso;
  if(tempoIdx == 1) cfgLcdTempo = 6000; else if(tempoIdx == 2) cfgLcdTempo = 8000; else cfgLcdTempo = 4000;
}

// --- DASHBOARD WEB ---
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="pt-BR"><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Monitor V16.1</title><style>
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
input[type=number],select{width:100%;padding:10px;border-radius:5px;border:none;background:#444;color:#fff}
.btn{background:var(--accent);color:#000;padding:12px;border:none;border-radius:5px;width:100%;font-weight:bold;cursor:pointer;margin-top:10px}
.btn-danger{background:var(--danger);color:#fff;margin-top:20px;}
.status-bar{font-size:0.8rem; color:#888; margin-bottom:10px;}
</style></head><body>
<h2>CENTRAL V16.1</h2>
<div class="status-bar" id="status-line">Conectado</div>
<div class="container">
 <div class="card"><div class="gauge-row" id="caixas-grid">Aguardando dados...</div></div>
 <div class="card" style="display:flex; justify-content:space-between; align-items:center; padding: 20px;">
  <div style="text-align:left; font-weight:bold; font-size:1.1rem">Modo Silencioso<br><span style="font-size:0.8rem; color:#aaa; font-weight:normal">Desativar Alarme Sonoro</span></div>
  <label class="switch"><input type="checkbox" id="muteToggle" onchange="toggleMute(this)"><span class="slider"></span></label>
 </div>
 <div class="card">
  <button type="button" class="collapsible">⚙️ CONFIGURAÇÕES (Toque para Abrir)</button>
  <div class="content">
   <form action="/save" method="GET">
    <div class="form-group"><label>Nível Alarme (%):</label><input type="number" name="nivel" id="inNivel" min="5" max="90"></div>
    <div class="form-group"><label>Rotação Display:</label><select name="tempo" id="inTempo"><option value="0">4 Segundos</option><option value="1">6 Segundos</option><option value="2">8 Segundos</option></select></div>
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
function confirmReset() { if (confirm("ATENÇÃO: Apagar todas as configurações?")) { fetch('/factory_reset').then(r => location.reload()); } }
function loadConfig() { fetch('/status').then(r=>r.json()).then(data=>{ document.getElementById('inNivel').value = data.cfg.nivel; document.getElementById('inTempo').value = data.cfg.tempoIdx; }); }
function updateData(){
 fetch('/status').then(r=>r.json()).then(data=>{
  document.getElementById('status-line').innerText = "Alarme: " + (data.cfg.mute?"MUDO":"ATIVO") + " | IP: " + data.ip;
  var toggle = document.getElementById('muteToggle');
  if(toggle && document.activeElement !== toggle) { if(data.cfg.mute != toggle.checked) toggle.checked = data.cfg.mute; }
  const grid = document.getElementById('caixas-grid');
  let html = "";
  data.caixas.forEach(c => {
   if(c.ativo){
    const offset = 250 - (c.nivel/100)*250; let cor = 'var(--success)'; if(c.nivel<data.cfg.nivel) cor='var(--danger)'; else if(c.nivel<50) cor='#ffea00';
    html += `<div class="mini-card"><div>CX ${c.id}${c.cont?' (C)':''}</div><div class="gauge"><svg><circle cx="45" cy="45" r="40" stroke="#333"/><circle cx="45" cy="45" r="40" stroke="${cor}" style="stroke-dashoffset:${offset}"/></svg><div class="pct">${c.nivel}%</div></div><div style="font-size:0.8rem">🔋${c.bat.toFixed(2)}V 📶${c.rssi}</div></div>`;
   }
  });
  if(html!=="") grid.innerHTML = html;
 });
}
loadConfig(); setInterval(updateData, 2000); 
</script></body></html>
)rawliteral";

// --- LCD ---
void atualizarLCD() {
  if(isUpdating) return;
  if(mostrandoInfo) {
    lcd.setCursor(0,0); lcd.print("IP:             "); lcd.setCursor(4,0); lcd.print(WiFi.localIP());
    lcd.setCursor(0,1); lcd.print("REDE:           "); lcd.setCursor(6,1); lcd.print(WiFi.SSID().substring(0, 10));
    return;
  }
  int inicial = idExibicaoAtual;
  bool encontrou = false;
  for(int i=0; i<MAX_CAIXAS; i++) {
    int check = ((inicial + i - 1) % (MAX_CAIXAS - 1)) + 1;
    if(caixas[check].ativo && (millis() - caixas[check].lastSeen < 120000)) {
      idExibicaoAtual = check; encontrou = true; break;
    }
  }
  lcd.setCursor(0,0);
  if(!encontrou) {
    lcd.print("AGUARDANDO...   "); lcd.setCursor(0,1);
    lcd.print("CH:"); 
    // Mostra o canal real atual para debug
    lcd.print(wifi_get_channel());
    
    // Mostra status visual da reconexão
    if(tentandoReconectar) {
       lcd.print(" BUSCANDO..");
    } else {
       lcd.print(WiFi.status() == WL_CONNECTED ? " WiFi:OK" : " NoWiFi ");
    }
    return;
  }
  lcd.print("CX"); lcd.print(idExibicaoAtual); lcd.print(":"); 
  if(caixas[idExibicaoAtual].nivel < 100) lcd.print(" "); if(caixas[idExibicaoAtual].nivel < 10) lcd.print(" ");
  lcd.print((int)caixas[idExibicaoAtual].nivel);
  lcd.print("% CH:"); lcd.print(wifi_get_channel());
  int pos = 11; if(wifi_get_channel()>=10) pos++; while(pos<15) { lcd.print(" "); pos++; }
  lcd.setCursor(15, 0); lcd.print(caixas[idExibicaoAtual].modoContinuo ? 'C' : 'D');
  lcd.setCursor(0,1); lcd.write(caixas[idExibicaoAtual].bateria > 3.8 ? 3 : 0);
  lcd.print(" "); lcd.print(caixas[idExibicaoAtual].bateria, 1); lcd.print("V ");
  if(WiFi.status() == WL_CONNECTED) {
    lcd.write(7); lcd.print(" "); lcd.print(caixas[idExibicaoAtual].rssi); 
    if(caixas[idExibicaoAtual].rssi > -10 || caixas[idExibicaoAtual].rssi < -99) lcd.print(" "); else lcd.print("  ");
  } else { lcd.print("NoWiFi "); }
  lcd.setCursor(15,1); lcd.write(cfgSilencioso ? 2 : 1);
}

void setModoSilencioso(bool novoEstado) {
  int tIdx = 0; if(cfgLcdTempo==6000) tIdx=1; if(cfgLcdTempo==8000) tIdx=2;
  salvarConfig(cfgAlarmeNivel, tIdx, novoEstado);
  atualizarLCD();
  if(!novoEstado) { tone(BUZZER_PIN, FREQ_BUZZER, 200); } else { tone(BUZZER_PIN, 1000, 100); }
}

void factoryReset() {
  lcd.clear(); lcd.print("APAGANDO DADOS.."); tone(BUZZER_PIN, FREQ_BUZZER, 1000); 
  WiFiManager wm; wm.resetSettings();
  EEPROM.begin(512); for (int i = 0; i < 512; i++) { EEPROM.write(i, 0); } EEPROM.commit();
  lcd.setCursor(0,1); lcd.print("RESET CONCLUIDO"); delay(2000); ESP.restart();
}

void entrarModoConfiguracao() {
  server.stop(); esp_now_deinit(); WiFi.disconnect();
  lcd.clear(); lcd.print("MODO CONFIG"); lcd.setCursor(0,1); lcd.print("AP: Monitor");
  WiFiManager wm; wm.setConfigPortalTimeout(180);
  if (!wm.startConfigPortal("Monitor-Central")) { lcd.clear(); lcd.print("TIMEOUT!"); delay(2000); ESP.restart(); }
  lcd.clear(); lcd.print("SALVO!"); delay(1000); ESP.restart();
}

void handleStatus() {
  String json = "{";
  json += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  json += "\"cfg\":{\"nivel\":" + String(cfgAlarmeNivel) + ",";
  int tIdx = 0; if(cfgLcdTempo==6000) tIdx=1; if(cfgLcdTempo==8000) tIdx=2;
  json += "\"tempoIdx\":" + String(tIdx) + ",";
  json += "\"mute\":" + String(cfgSilencioso?"true":"false") + "},";
  json += "\"caixas\":[";
  for(int i=1; i<MAX_CAIXAS; i++) {
    json += "{\"id\":" + String(i) + ",\"nivel\":" + String(caixas[i].nivel) + 
            ",\"bat\":" + String(caixas[i].bateria) + ",\"rssi\":" + String(caixas[i].rssi) + 
            ",\"cont\":" + String(caixas[i].modoContinuo?"true":"false") + 
            ",\"ativo\":" + String(caixas[i].ativo?"true":"false") + "}";
    if(i < MAX_CAIXAS-1) json += ",";
  }
  json += "]}";
  server.send(200, "application/json", json);
}

void OnDataRecv(uint8_t *mac, uint8_t *data, uint8_t len) {
  if (len != sizeof(struct_message)) return;
  struct_message in; memcpy(&in, data, sizeof(in));
  if(in.id>=1 && in.id<MAX_CAIXAS) {
    caixas[in.id].nivel = in.nivelPercentual;
    caixas[in.id].bateria = in.voltagemBateria;
    caixas[in.id].modoContinuo = in.modoContinuo;
    caixas[in.id].rssi = WiFi.RSSI();
    caixas[in.id].lastSeen = millis();
    caixas[in.id].ativo = true;
    if(!mostrandoInfo) atualizarLCD();
  }
}

void handleAutoPairing() {
  int packetSize = udp.parsePacket();
  if (packetSize) {
    char incoming[64];
    int len = udp.read(incoming, 63);
    if (len > 0) incoming[len] = 0;
    if (strstr(incoming, "WHO_IS_CENTRAL?") != NULL) {
      String reply = "IAM_CENTRAL|" + WiFi.macAddress();
      udp.beginPacket(udp.remoteIP(), udp.remotePort());
      udp.print(reply);
      udp.endPacket();
      lcd.setCursor(15,0); lcd.print("*");
      tone(BUZZER_PIN, 4000, 50);
    }
  }
}

// --- FUNÇÃO DE MELODIA ---
void tocarAlarmeMelodico() {
  // Melodia "Cascata" (Nível Baixo) - 5 Notas Descendentes
  
  // Nota 1 (Aguda)
  tone(BUZZER_PIN, 2000, 100); delay(120);
  
  // Nota 2
  tone(BUZZER_PIN, 1800, 100); delay(120);
  
  // Nota 3 (Média)
  tone(BUZZER_PIN, 1600, 100); delay(120);
  
  // Nota 4
  tone(BUZZER_PIN, 1400, 100); delay(120);
  
  // Nota 5 (Grave e mais longa - Alerta final)
  tone(BUZZER_PIN, 1000, 400); delay(400);
  
  // Nota: O delay total é < 1 segundo, não atrapalha o Wi-Fi.
}

void setup() {
  Serial.begin(115200);
  // Watchdog no Receptor (Proteção básica)
  ESP.wdtDisable();
  ESP.wdtEnable(5000); 

  pinMode(BUZZER_PIN, OUTPUT); 
  pinMode(BTN_MUTE, INPUT_PULLUP);
  pinMode(BTN_INFO, INPUT_PULLUP);
  pinMode(BTN_REBOOT, INPUT_PULLUP);
  digitalWrite(BUZZER_PIN, LOW); 
  
  Wire.begin(4,5); lcd.begin(); lcd.backlight(); criarIcones();
  carregarConfig();

  WiFiManager wm; wm.setConnectTimeout(15);
  lcd.setCursor(0,0); lcd.print("CONECTANDO...");
  if(!wm.autoConnect("Monitor-Central")) {
    lcd.setCursor(0,1); lcd.print("MODO OFFLINE");
    delay(1000);
  }

  udp.begin(UDP_PORT);

  if(esp_now_init() != 0) { lcd.clear(); lcd.print("ERRO ESP-NOW"); delay(2000); ESP.restart(); }
  esp_now_set_self_role(ESP_NOW_ROLE_SLAVE);
  esp_now_register_recv_cb(OnDataRecv);

  server.on("/", [](){ server.send(200, "text/html", index_html); });
  server.on("/status", handleStatus);
  server.on("/save", [](){
    if (server.hasArg("nivel")) {
      salvarConfig(server.arg("nivel").toInt(), server.arg("tempo").toInt(), cfgSilencioso);
      server.sendHeader("Location", "/"); server.send(303); tone(BUZZER_PIN, FREQ_BUZZER, 100);
    } else server.send(400, "text/plain", "Error");
  });
  server.on("/set_mute", [](){
    if (server.hasArg("val")) { setModoSilencioso(server.arg("val") == "1"); server.send(200, "text/plain", "OK"); } 
    else server.send(400, "text/plain", "Error");
  });
  server.on("/factory_reset", [](){ server.send(200, "text/plain", "RESET..."); delay(500); factoryReset(); });
  server.begin();
  ArduinoOTA.setHostname("central-caixas"); ArduinoOTA.begin();
  lcd.clear();
}

void loop() {
  ESP.wdtFeed(); 
  ArduinoOTA.handle(); 
  server.handleClient(); 
  MDNS.update();
  handleAutoPairing(); 

  unsigned long now = millis();

  // BOTÕES
  if (digitalRead(BTN_INFO) == LOW) {
    if(!btnInfoPressed) { delay(50); if(digitalRead(BTN_INFO) == LOW) { btnInfoPressed = true; if(!mostrandoInfo) { mostrandoInfo = true; infoStartTime = now; lcd.clear(); atualizarLCD(); }}}
  } else { btnInfoPressed = false; }
  
  if (mostrandoInfo && (now - infoStartTime > 10000)) { mostrandoInfo = false; lcd.clear(); atualizarLCD(); }

  if (digitalRead(BTN_REBOOT) == LOW) {
    if(!btnRebootPressed) { delay(50); if(digitalRead(BTN_REBOOT) == LOW) { btnRebootPressed = true; tone(BUZZER_PIN, FREQ_BUZZER, 50); lcd.clear(); lcd.print("REINICIANDO..."); delay(1000); ESP.restart(); }}
  } else { btnRebootPressed = false; }

  if (digitalRead(BTN_MUTE) == LOW) {
    if (!btnMuteHeld) { delay(50); if(digitalRead(BTN_MUTE) == LOW) { btnMuteStart = now; btnMuteHeld = true; }}
    else if (now - btnMuteStart > 5000) { tone(BUZZER_PIN, FREQ_BUZZER, 100); delay(100); tone(BUZZER_PIN, FREQ_BUZZER, 100); entrarModoConfiguracao(); btnMuteHeld = false; }
  } else {
    if (btnMuteHeld) { if (now - btnMuteStart < 1000) { setModoSilencioso(!cfgSilencioso); } btnMuteHeld = false; }
  }

  if(!mostrandoInfo && (now - lastLcdRotation > cfgLcdTempo)) {
    lastLcdRotation = now; idExibicaoAtual++; if(idExibicaoAtual >= MAX_CAIXAS) idExibicaoAtual = 1;
    atualizarLCD();
  }

  // --- LÓGICA DE CONEXÃO ROBUSTA (CORRIGIDA V16.1) ---
  if (WiFi.status() != WL_CONNECTED) {
    // 1. Detecta queda inicial
    if (wifiLostStart == 0) wifiLostStart = now;
    
    // 2. Grace Period (10s): Se não voltar rápido, assume modo offline
    if (now - wifiLostStart > 10000 && !modoOffline) {
       modoOffline = true;
       // Só força canal 6 se NÃO estivermos tentando reconectar ativamente
       if (!tentandoReconectar) wifi_set_channel(CANAL_PORTO_SEGURO);
    }

    // 3. Tentativa de Reconexão (A cada 2 minutos)
    if (now - lastWifiRetry > 120000 && !tentandoReconectar) {
      lastWifiRetry = now;
      tentandoReconectar = true; // Abre a "Janela de Reconexão"
      inicioTentativaReconexao = now;
      
      // Tenta reconectar. Isso vai liberar o canal para scan.
      WiFi.reconnect(); 
    }
    
    // 4. Gerenciamento da Janela de Reconexão
    if (tentandoReconectar) {
      // Dá 15 segundos para o ESP tentar achar o roteador
      if (now - inicioTentativaReconexao > 15000) {
        // Tempo esgotado, não achou.
        tentandoReconectar = false;
        // Força a volta para o Porto Seguro (Canal 6)
        wifi_set_channel(CANAL_PORTO_SEGURO);
      }
      // NOTA: Enquanto tentandoReconectar for true, NÃO forçamos o canal 6.
    } 
    else {
      // Se não estamos tentando reconectar, garantimos o Porto Seguro para ouvir o Transmissor
      if(modoOffline && wifi_get_channel() != CANAL_PORTO_SEGURO) {
         wifi_set_channel(CANAL_PORTO_SEGURO);
      }
    }

  } else {
    // Conectado: Zera tudo
    wifiLostStart = 0;
    modoOffline = false;
    tentandoReconectar = false;
  }

  // ALARME
  if (!cfgSilencioso && (now - lastAlarmCheck > 300000)) { 
    for(int i=1; i<MAX_CAIXAS; i++) {
      if(caixas[i].ativo && caixas[i].nivel < cfgAlarmeNivel && (now - caixas[i].lastSeen < 600000)) {
        //tone(BUZZER_PIN, FREQ_BUZZER, 1000); lastAlarmCheck = now; break; 
        // Nova melodia
        tocarAlarmeMelodico(); 
        
        lastAlarmCheck = now; 
        break;        
      }
    }
  }
}