/*
 * SIMULADOR DE CAIXA D'ÁGUA (ESP32)
 * - Hardware necessário: Apenas o ESP32 (sem sensores)
 * - Função: Gerar dados falsos para testar o Receptor V8.2
 * - Comportamento:
 * -> ID Fixo: 1
 * -> Envio: A cada 15 segundos
 * -> Alterna modo 'C' e 'D' a cada 90 segundos
 * -> Simula nível variando e bateria descarregando
 */
/*
 * SIMULADOR DE CAIXA D'ÁGUA (ESP32) - CORRIGIDO V3.0
 * - Corrige erro de compilação "invalid conversion"
 * - Compatível com ESP32 Board Manager 3.0+
 */

/*
 * SIMULADOR DE CAIXA V2.0 - AUTO CANAL
 * - Escaneia a rede Wi-Fi para encontrar o Canal correto
 * - Envia para o MAC específico do Receptor

 */

#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>

// --- CONFIGURAÇÕES DE REDE (EDITE AQUI) ---
#define SSID_REDE         "LIDIA"  // <--- COLOQUE O NOME DA SUA REDE AQUI
#define ID_SIMULADO       1        // ID que vai aparecer no visor

// --- ENDEREÇO MAC DO RECEPTOR (COPIE DO SEU TRANSMISSOR REAL) ---
uint8_t receiverMac[] = {0xA4, 0xE5, 0x7C, 0xB8, 0x57, 0x21}; 

// --- TIMERS ---
#define INTERVALO_ENVIO   15000 
#define INTERVALO_MODO    90000 

// --- ESTRUTURA (V13.3/V8.2) ---
typedef struct __attribute__((packed)) struct_message {
  int id;
  float nivelPercentual;
  float voltagemBateria;
  bool modoContinuo;
} struct_message;

struct_message myData;
esp_now_peer_info_t peerInfo;

unsigned long lastEnvio = 0;
unsigned long lastModoSwitch = 0;
bool modoSimulado = true; 
float nivelSimulado = 50.0; 
bool enchendo = true;
float bateriaSimulada = 4.20;
int canalEncontrado = 1;

// --- FUNÇÃO PARA DESCOBRIR O CANAL ---
int descobrirCanal() {
  Serial.printf("Escaneando rede '%s' para alinhar canal...\n", SSID_REDE);
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; ++i) {
    if (WiFi.SSID(i) == SSID_REDE) {
      int ch = WiFi.channel(i);
      Serial.printf("Rede encontrada no CANAL %d!\n", ch);
      return ch;
    }
  }
  Serial.println("Rede nao encontrada! Usando Canal 6 (Padrão).");
  return 6;
}

void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
  Serial.print("\r>> Envio: ");
  Serial.println(status == ESP_NOW_SEND_SUCCESS ? "SUCESSO (ACK Recebido)" : "FALHA (Receptor nao respondeu)");
}

void setup() {
  Serial.begin(115200);
  Serial.println("\n--- SIMULADOR V2.0 ---");

  // 1. Inicializa WiFi em Station
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);

  // 2. Descobre e Configura o Canal
  canalEncontrado = descobrirCanal();
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(canalEncontrado, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);

  // 3. Inicializa ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println("Erro ESP-NOW"); return;
  }
  
  // Cast para corrigir erro de versão da biblioteca ESP32 3.0+
  esp_now_register_send_cb((esp_now_send_cb_t)OnDataSent);

  // 4. Registra o Receptor
  memcpy(peerInfo.peer_addr, receiverMac, 6);
  peerInfo.channel = canalEncontrado;  
  peerInfo.encrypt = false;
  
  if (esp_now_add_peer(&peerInfo) != ESP_OK){
    Serial.println("Falha ao adicionar Peer"); return;
  }
  
  Serial.printf("Simulador pronto no Canal %d. ID: %d\n", canalEncontrado, ID_SIMULADO);
}

void loop() {
  unsigned long now = millis();

  // Troca Modo C/D
  if (now - lastModoSwitch > INTERVALO_MODO) {
    lastModoSwitch = now;
    modoSimulado = !modoSimulado; 
    Serial.printf("\n[STATUS] Alterado para: %s\n", modoSimulado ? "CONTINUO" : "SLEEP");
  }

  // Envio de Dados
  if (now - lastEnvio > INTERVALO_ENVIO) {
    lastEnvio = now;

    // Simulação Física
    if (enchendo) { nivelSimulado += 5.5; if(nivelSimulado>=100) enchendo=false; }
    else { nivelSimulado -= 5.5; if(nivelSimulado<=5) enchendo=true; }
    
    bateriaSimulada -= 0.02; 
    if(bateriaSimulada < 3.5) bateriaSimulada = 4.2;

    myData.id = ID_SIMULADO;
    myData.nivelPercentual = nivelSimulado;
    myData.voltagemBateria = bateriaSimulada;
    myData.modoContinuo = modoSimulado; 

    // Garante que o canal não mudou (trava de segurança)
    // esp_wifi_set_channel(canalEncontrado, WIFI_SECOND_CHAN_NONE); 

    Serial.printf("[%lu] ID:%d | Nvl:%.1f | Bat:%.2f | Modo:%s -> ", 
      millis()/1000, myData.id, myData.nivelPercentual, myData.voltagemBateria, myData.modoContinuo?"C":"D");
      
    esp_now_send(receiverMac, (uint8_t *) &myData, sizeof(myData));
  }
}