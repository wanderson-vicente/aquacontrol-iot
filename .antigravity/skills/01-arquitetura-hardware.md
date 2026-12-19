# Skill: Arquitetura de Hardware (V2.0 — ESP32 + LoRa E220)

## Diretrizes Gerais
- **Microcontrolador (Ambos):** ESP32-WROOM-32 (Core 3.0+ na Arduino IDE, estrutura padrão `.ino`).
- **Rádio LoRa:** EBYTE E220-900T22D (Chip LLCC68, 915 MHz, 22 dBm, Interface UART).
- **Regra de Ouro de Pinos:** Evitar *strapping pins* (GPIO 0, 2, 5, 12, 15) para funções críticas de boot.

## Mapa de Pinos Otimizado — TRANSMISSOR (ESP32)
| Função | GPIO | Observação |
| :--- | :--- | :--- |
| LoRa RX (liga no TXD do E220) | 16 | UART2 RX |
| LoRa TX (liga no RXD do E220) | 17 | UART2 TX |
| LoRa M0 | 18 | Controle de modo (Saída) |
| LoRa M1 | 19 | Controle de modo (Saída) |
| LoRa AUX | 23 | Status do buffer (INPUT) |
| Sensor TRIG (JSN-SR04T) | 32 | Saída digital |
| Sensor ECHO (JSN-SR04T) | 33 | **OBRIGATÓRIO:** `INPUT_PULLUP` |
| Transistor Base (Power Sensor) | 25 | Chaveamento NPN Low-Side (GND do sensor) |
| Leitura Bateria (ADC1) | 34 | Divisor resistivo 1:1 (fator 2.0) |
| DIP 1 (Modo Setup / WebServer) | 26 | `INPUT_PULLUP` (ON = LOW) |
| DIP 2 (Modo Contínuo / Teste) | 27 | `INPUT_PULLUP` (ON = LOW) |
| DIP 3 (ID Bit 0) | 14 | `INPUT_PULLUP` (ON = LOW) |
| DIP 4 (ID Bit 1) | 13 | `INPUT_PULLUP` (ON = LOW) |
| LED Status | 2 | LED Onboard |

## Mapa de Pinos Otimizado — RECEPTOR (ESP32)
| Função | GPIO | Observação |
| :--- | :--- | :--- |
| LoRa RX (liga no TXD do E220) | 16 | UART2 RX |
| LoRa TX (liga no RXD do E220) | 17 | UART2 TX |
| LoRa M0 | 18 | Mantido em LOW (Modo 0 - Normal) |
| LoRa M1 | 19 | Mantido em LOW (Modo 0 - Normal) |
| LoRa AUX | 23 | Status de recepção |
| LCD 16x2 I2C (SDA / SCL) | 21 / 22 | Barramento I2C padrão ESP32 |
| Buzzer (Melodia Cascata) | 25 | Acionamento via transistor ou direto 3.3V |
| Botão MUTE / Config (5s) | 26 | `INPUT_PULLUP` |
| Botão INFO (IP / Rede / AP) | 27 | `INPUT_PULLUP` |
| Botão REBOOT | 14 | `INPUT_PULLUP` |

## Lições Críticas de Hardware (NÃO QUEBRAR)
1. **JSN-SR04T:** Exige `INPUT_PULLUP` no pino `ECHO`, *Active Warmup* (800 ms disparando pulsos de 10 µs a cada 50 ms antes da leitura real) e pulso de Trigger de 100 µs com timeout de 60 ms.
2. **Desacoplamento E220:** Capacitor de 100 µF + 100 nF junto ao VCC/GND do módulo LoRa para suportar picos de 140 mA em TX.
3. **ESP32 Core 3.0+ Watchdog:** Sempre chamar `esp_task_wdt_deinit()` antes de `esp_task_wdt_init(&twdt_config)`. Nunca ativar WDT curto durante o portal `WiFiManager`.
