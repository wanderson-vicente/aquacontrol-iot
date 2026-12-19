# Changelog

Todas as mudanças notáveis do projeto **AquaControl IoT** estão documentadas neste arquivo.
O formato segue o padrão [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/) e o versionamento segue [Semantic Versioning](https://semver.org/lang/pt-BR/).

---

## [2.0.0-dev] - Em Desenvolvimento (`feat/v2.0-lora`)

### Alterado
- **Hardware do Receptor:** Migração de ESP8266 (Wemos D1 Mini) para **ESP32-WROOM-32**, eliminando gargalos de pinos e conflitos de barramento.
- **Comunicação RF:** Substituição do ESP-NOW (2.4 GHz) por **LoRa 915 MHz** com módulos UART **EBYTE E220-900T22D** (22 dBm, chip LLCC68, canal 65 / 915.125 MHz).
- **Persistência (Receptor):** Migração de `EEPROM.h` para `Preferences.h` (NVS nativa do ESP32).
- **Rede do Receptor (Dual-Mode):** Acesso ao Dashboard Web na rede local (STA + mDNS `monitor-caixas.local`) com fallback automático para Access Point (`Monitor-Central` / `192.168.4.1`) sem interromper a recepção LoRa.
- **Leitura de Bateria (Transmissor):** Uso de `analogReadMilliVolts()` no ADC1 (GPIO 34) para maior precisão na calibração de tensão.

### Adicionado
- **Segurança e Integridade LoRa:** Chave de Rede de 4 dígitos configurável via portal web nos registradores `CRYPT_H/CRYPT_L` do E220 + validação de integridade via checksum `CRC8` (polinômio `0x07`).
- **Gestão de Energia LoRa:** Entrada automática do E220 em `MODE_3_PROGRAM` (Sleep) com travamento físico de pinos (`gpio_hold_en()` / `gpio_hold_dis()` no boot) durante o Deep Sleep do ESP32.
- **Estrutura Open Source:** Organização profissional do repositório, `.gitignore` de segurança, licença MIT, identidade acadêmica (UFR) e skills modulares de arquitetura em `.antigravity/skills/`.

---

## [1.6.8] - Estabilização JSN-SR04T & Reconexão Wi-Fi (Tag `v1.6.8`)

### Corrigido
- **Transmissor (JSN-SR04T):** Correção de pinagem `TRIG/ECHO` (GPIOs 32/33), ativação obrigatória de `INPUT_PULLUP` no pino `ECHO` e implementação de *Active Warmup* (800 ms) com pulso de 100 µs e timeout de 60 ms.
- **Compatibilidade ESP32 Core 3.0+:** Chamada explícita de `esp_task_wdt_deinit()` antes da inicialização do Watchdog e ajustes de assinatura no callback ESP-NOW.
- **Receptor (Janela de Reconexão):** Implementação de janela de 15 segundos a cada 2 minutos liberando o travamento do Canal 6 ("Porto Seguro"), permitindo reconexão automática quando o roteador muda de canal.

### Adicionado
- **Alarme Sonoro Melódico:** Substituição do bip simples pela melodia "Cascata" (5 notas descendentes: 2000 → 1800 → 1600 → 1400 → 1000 Hz) a cada 5 minutos.
- **Utilitários de Bancada (`tools/`):** Inclusão dos sketches `calibracao_bateria`, `simulador_cx` e `teste_sensor`.

---

## [1.6.0] - Auto-Pairing & Parâmetros Web

### Adicionado
- Descoberta automática do endereço MAC da Central via Broadcast UDP (`WHO_IS_CENTRAL?`).
- Campos customizados no portal `WiFiManager` do Transmissor para Altura Total da Caixa e Distância do Sensor ao Nível Cheio (salvos na NVS via `Preferences`).
- Validação de tamanho de payload (`len == sizeof(struct_message)`) no Receptor.

---

## [1.5.0] - Gold Master ESP-NOW

### Adicionado
- Watchdog Timer (WDT) no Transmissor para recuperação automática contra travamentos.
- Filtro de Mediana nas leituras ultrassônicas para descarte de ruídos e ecos espúrios.
- Chaveamento físico de alimentação do sensor ultrassônico via transistor NPN (Low-Side) para redução de consumo em bateria.

---

## [1.3.3] - Baseline Funcional de Bancada (Tag `v1.3.3`)

### Adicionado
- Reporte de modo de operação (`C` = Contínuo / `D` = Deep Sleep) no payload e no display LCD.
- Rotina estabilizada de medição ultrassônica e controle via DIP switches físicos no Transmissor.

---

## [1.1.2] - Base Receptor ESP8266

### Adicionado
- Dashboard Web responsivo (Dark Mode) com gauges SVG por reservatório.
- Switch estilo Apple para Modo Silencioso, menu expansível de configurações e confirmação de Factory Reset.
- Debounce via software para botões físicos (`MUTE`, `INFO`, `REBOOT`) e lógica de "Porto Seguro" no Canal 6.
