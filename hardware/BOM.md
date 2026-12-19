# Lista de Materiais (BOM) — Arquitetura V2.0 (ESP32 + LoRa E220)

Este documento lista os componentes necessários para replicar o **Monitor de Reservatórios IoT (V2.0)**, compatíveis com os firmwares [`firmware/transmissor/transmissor.ino`](../firmware/transmissor/transmissor.ino) e [`firmware/receptor/receptor.ino`](../firmware/receptor/receptor.ino).

> **Convenção:** Itens que admitem equivalentes comerciais ou dependem da instalação física local estão marcados explicitamente como **`[Definir/confirmar na montagem]`**. Nenhum valor financeiro ou modelo não validado foi assumido.

---

## (a) Unidade Transmissora (Nó Sensor — 1 conjunto por reservatório, até 4 caixas)

| Item | Componente / Especificação | Quantidade | Função no circuito | Observações |
| :--- | :--- | :---: | :--- | :--- |
| T1 | Placa de desenvolvimento **ESP32-WROOM-32** (DevKit 30 ou 38 pinos) | 1 | Microcontrolador principal, leitura do sensor, Deep Sleep e controle do rádio LoRa | Evitar *strapping pins* (GPIO 0, 2, 5, 12, 15) fora das funções mapeadas |
| T2 | Módulo LoRa **EBYTE E220-900T22D** (chip LLCC68, 915 MHz, 22 dBm, UART) | 1 | Transmissão de telemetria (`LoRaPayload`) em 915,125 MHz (Canal 65) | Opera em `3,3 V` com UART em `9600 bps` (8N1) e picos de até `140 mA` em TX |
| T3 | Sensor ultrassônico à prova d'água **JSN-SR04T** | 1 | Medição de nível por tempo de voo (`TRIG` GPIO 32, `ECHO` GPIO 33) | Exige `INPUT_PULLUP` no `ECHO` e *Active Warmup* de `800 ms` no firmware |
| T4 | **Transistor NPN** de uso geral para chaveamento Low-Side | 1 | Cortar o `GND` do JSN-SR04T durante o Deep Sleep (`PIN_TRANSISTOR = 25`) | `[Definir/confirmar na montagem]` (modelo ex.: BC547, 2N2222 ou equivalente compatível com a corrente do sensor) |
| T5 | **Resistor de base** para o transistor NPN | 1 | Limitar corrente da saída GPIO 25 para a base do transistor | `[Definir/confirmar na montagem]` (dimensionar para saturação do NPN escolhido) |
| T6 | **DIP Switch de 4 vias** | 1 | Seleção de Modo Setup (`DIP 1`), Modo Contínuo (`DIP 2`) e ID da Caixa `1..4` (`DIP 3` e `DIP 4`) | Ligado entre GPIO (`26, 27, 14, 13`) e `GND`; lógica `ON = LOW` via `INPUT_PULLUP` |
| T7 | **Capacitor eletrolítico `100 µF`** | 1 | Reserva de energia para picos de corrente (`140 mA`) do E220 em TX | Instalar o mais próximo possível dos pinos `VCC`/`GND` do módulo E220 |
| T8 | **Capacitor cerâmico `100 nF`** | 1 | Desacoplamento de alta frequência na alimentação do E220 | Instalar em paralelo com o capacitor de `100 µF` junto ao E220 |
| T9 | **2× Resistores do divisor resistivo da bateria** | 2 | Reduzir a tensão da bateria para faixa segura (`<= 3,3 V`) no ADC1 (`GPIO 34`) | `[Definir/confirmar na montagem]` — ver **Opção A (1:1)** vs **Opção B (2S)** abaixo |

---

## (b) Unidade Receptora (Central — 1 conjunto)

| Item | Componente / Especificação | Quantidade | Função no circuito | Observações |
| :--- | :--- | :---: | :--- | :--- |
| R1 | Placa de desenvolvimento **ESP32-WROOM-32** (DevKit 30 ou 38 pinos) | 1 | Recepção LoRa contínua, Wi-Fi Dual-Mode (STA + AP Fallback) e Dashboard Web | Compilado com ESP32 Arduino Core `3.0+` |
| R2 | Módulo LoRa **EBYTE E220-900T22D** (chip LLCC68, 915 MHz, 22 dBm, UART) | 1 | Recepção contínua de pacotes em `MODE_0_NORMAL` (Canal 65, 915,125 MHz) | Pinos `M0` (GPIO 18) e `M1` (GPIO 19) mantidos em `LOW` durante operação normal |
| R3 | **Display LCD 16x2 com módulo adaptador I2C** (PCF8574) | 1 | Exibição local de nível, bateria, modo `C`/`D`, status Wi-Fi/AP e tela `INFO` | Barramento I2C `SDA=21`, `SCL=22`; endereço padrão `0x27` (alternativo `0x3F`) |
| R4 | **Buzzer passivo** | 1 | Alarme sonoro com melodia "Cascata" (`2000 → 1000 Hz`) e bipes de confirmação | Acionado via `tone()` no `GPIO 25` (`BUZZER_PIN`); usar transistor se o modelo exigir corrente acima do limite do GPIO |
| R5 | **Botões táteis (push-button NA)** | 3 | `BTN_MUTE` (GPIO 26), `BTN_INFO` (GPIO 27) e `BTN_REBOOT` (GPIO 14) | Ligados entre GPIO e `GND` (`INPUT_PULLUP` interno habilitado no firmware) |
| R6 | **Capacitor eletrolítico `100 µF` + cerâmico `100 nF`** | 1 par | Desacoplamento da alimentação do módulo LoRa E220 do Receptor | Mesma recomendação de posicionamento junto ao `VCC`/`GND` do E220 |

---

## (c) Infraestrutura, Alimentação e Componentes Auxiliares

| Item | Componente / Especificação | Quantidade | Função no circuito | Observações |
| :--- | :--- | :---: | :--- | :--- |
| A1 | **Antena 915 MHz** (SMA / IPEX-U.FL conforme versão do módulo/conector) | 1 por módulo E220 | Irradiação e recepção RF em 915 MHz | `[Definir/confirmar na montagem]` — **nunca energizar o E220 sem antena conectada** |
| A2 | **Cabo pigtail SMA ↔ U.FL/IPEX** (se aplicável ao gabinete) | Conforme montagem | Levar o sinal RF do módulo até a antena externa da caixa hermética | `[Definir/confirmar na montagem]` |
| A3 | **Sistema de alimentação do Transmissor** (bateria + regulação) | 1 por transmissor | Alimentar ESP32, E220 (`3,3 V`) e JSN-SR04T durante os ciclos | `[Definir/confirmar na montagem]` — escolher entre **Opção A (1S/1S2P)** ou **Opção B (2S)** detalhadas abaixo |
| A4 | **Fonte de alimentação do Receptor** (`5 V` USB ou fonte externa regulada) | 1 | Alimentação contínua da Central (ESP32 + LCD 16x2 + E220) | `[Definir/confirmar na montagem]` |
| A5 | **Placa perfurada / PCB, barras de pinos, jumpers e fiação** | Conforme montagem | Interligação mecânica e elétrica dos módulos em bancada ou caixa | `[Definir/confirmar na montagem]` |
| A6 | **Caixa hermética / prensa-cabos** (especialmente para o Transmissor) | Conforme montagem | Proteção contra umidade e intempéries junto ao reservatório | `[Definir/confirmar na montagem]` |

---

## (d) Pendência de Alimentação e Divisor da Bateria (`T9` e `A3`) `[Definir/confirmar na montagem]`

Antes da montagem definitiva do Transmissor, é necessário definir uma das duas topologias de alimentação em análise:

* **Opção A — Bateria 1S (ou 1S2P) + sensor ultrassônico de `3,3 V`:**
  * Mantém o **divisor resistivo 1:1** (ex.: `100 kΩ + 100 kΩ`, resultando em `~2,1 V` no `GPIO 34` com bateria em `4,2 V`) e mantém `FATOR_DIVISOR_BAT = 2.0f` em `firmware/transmissor/transmissor.ino`.
  * Utiliza barramento único de `3,3 V` via **LDO de baixo dropout**.
* **Opção B — Bateria 2S (Li-Ion `~6,0–8,4 V`):**
  * Exige **troca do divisor resistivo** para manter o `GPIO 34 <= 3,3 V` (ex.: `220 kΩ` no lado da bateria + `100 kΩ` no lado do `GND`, resultando em `~2,63 V` em `8,4 V`) e exige ajustar `FATOR_DIVISOR_BAT = 3.2f` em `firmware/transmissor/transmissor.ino`.
  * Exige regulação para `5 V` (sensor) e `3,3 V` (ESP32/E220), além de cuidado com o nível lógico do pino `ECHO` (`GPIO 33`).
