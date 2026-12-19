# Skill: Firmware do Transmissor (ESP32 + Deep Sleep)

## Fluxo de Operação
1. **Boot & Leitura de DIPs:** Ler `DIP_SETUP`, `DIP_CONT`, `DIP_ID0`, `DIP_ID1` ANTES de ativar o Watchdog.
2. **Se `DIP_SETUP == ON` (LOW):**
   - **NÃO ativar Watchdog.**
   - Subir `WiFiManager` com `startConfigPortal("Transmissor-Config")` (timeout 300s).
   - Campos customizados no portal:
     1. `Chave de Rede (4 digitos)` (ex: 1234)
     2. `Altura Total da Caixa (cm)`
     3. `Distancia Sensor-Cheio (cm)`
   - Salvar tudo na NVS (`Preferences`), programar o módulo E220 em `MODE_3_PROGRAM` com a chave/canal, piscar LED 5x e reiniciar.
3. **Se `DIP_SETUP == OFF` (Modo Normal):**
   - Ativar Watchdog (12s, com `esp_task_wdt_deinit()` prévio).
   - Ligar transistor (`GPIO 25 = HIGH`), executar **Active Warmup** (800 ms) e coletar 5 amostras válidas com filtro de **Mediana** (JSN-SR04T).
   - Ler tensão da bateria (`GPIO 34`).
   - Desligar transistor (`GPIO 25 = LOW`).
   - Acordar E220 (`MODE_0_NORMAL`), aguardar `AUX == HIGH`, enviar `LoRaPayload` com `crc8`, aguardar `AUX == HIGH`.
   - Colocar E220 em `MODE_3_PROGRAM` (Sleep) e manter pinos `M0`/`M1` em `HIGH` via `gpio_hold_en()` durante o Deep Sleep do ESP32.
   - Se `DIP_CONT == ON`: aguardar 5s e repetir. Se `OFF`: `esp_deep_sleep_start()` por 30 minutos (configurável).
