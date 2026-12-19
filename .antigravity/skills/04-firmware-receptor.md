# Skill: Firmware do Receptor (ESP32 + Dual-Mode Wi-Fi + WebServer)

## Arquitetura de Rede (Dual-Mode sem Conflito)
Como o LoRa opera em chip e frequência independentes do Wi-Fi, o Receptor **nunca perde pacotes LoRa** por causa do Wi-Fi.
1. **Modo Com Internet/Rede Local (STA):** Conecta no roteador via `WiFiManager`. O usuário acessa o Dashboard completo pelo IP local ou `http://monitor-caixas.local` (mDNS).
2. **Modo Sem Rede Local (AP Fallback):** Se não houver roteador configurado ou o Wi-Fi cair por >15s, o Receptor mantém ativo o Access Point **`Monitor-Central`** (`192.168.4.1`) com o mesmo Dashboard Web completo acessível direto pelo celular.

## Funcionalidades Obrigatórias
- **Recepção LoRa:** `Serial2` escutando `LoRaPayload` continuamente. Validar tamanho, `crc8` e `networkKey`.
- **Display LCD 16x2 I2C:** Rotação automática das caixas ativas (4s/6s/8s), ícones customizados de bateria/sinal/sino, indicador `C`/`D` e tela de Info (IP/AP/Chave) ao apertar `BTN_INFO`.
- **Dashboard Web:** Dark mode, gauges SVG por caixa, switch estilo Apple para Modo Silencioso, menu expansível de Configurações (Nível de Alarme, Tempo LCD, Chave de Rede LoRa de 4 dígitos, Factory Reset).
- **Alarme Sonoro:** Melodia "Cascata" (5 notas descendentes: 2000->1800->1600->1400->1000 Hz) a cada 5 minutos quando nível < mínimo e caixa vista nos últimos 60 minutos.
- **Persistência:** Usar `Preferences.h` (NVS nativa do ESP32, substituindo a antiga `EEPROM.h` do ESP8266).
