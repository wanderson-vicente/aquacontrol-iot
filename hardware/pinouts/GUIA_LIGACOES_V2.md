# Guia de Ligações — Arquitetura V2.0 (ESP32 + LoRa E220)

Este guia descreve o mapeamento completo de pinos e os cuidados elétricos da **V2.0**, espelhando exatamente os `#define` de [`firmware/transmissor/transmissor.ino`](../../firmware/transmissor/transmissor.ino) e [`firmware/receptor/receptor.ino`](../../firmware/receptor/receptor.ino).

> [!WARNING]
> **Atenção ao arquivo legado `ELEC-WEMOS-D1-000.jpg`:**
> A imagem [`ELEC-WEMOS-D1-000.jpg`](ELEC-WEMOS-D1-000.jpg) presente nesta pasta refere-se exclusivamente à **arquitetura v1.x (ESP8266 / Wemos D1 Mini + ESP-NOW)**. **Não utilize** aquela pinagem na **V2.0 (ESP32-WROOM-32 + LoRa E220)**.

---

## 1. Tabela de Pinagem — TRANSMISSOR (`transmissor.ino`)

| Pino ESP32 | `#define` no Firmware | Destino / Periférico | Direção / Config | Observações |
| :---: | :--- | :--- | :--- | :--- |
| `GPIO 16` | `PIN_LORA_RX` | **TXD** do E220-900T22D | `UART2 RX` | **Cruzado:** RX do ESP32 liga no TXD do E220 |
| `GPIO 17` | `PIN_LORA_TX` | **RXD** do E220-900T22D | `UART2 TX` | **Cruzado:** TX do ESP32 liga no RXD do E220 |
| `GPIO 18` | `PIN_LORA_M0` | **M0** do E220-900T22D | Saída digital | Ligado direto ao GPIO 18 (`gpio_hold_en` no Deep Sleep) |
| `GPIO 19` | `PIN_LORA_M1` | **M1** do E220-900T22D | Saída digital | Ligado direto ao GPIO 19 (`gpio_hold_en` no Deep Sleep) |
| `GPIO 23` | `PIN_LORA_AUX` | **AUX** do E220-900T22D | Entrada digital | Indica módulo ocupado (`LOW`) ou pronto (`HIGH`) |
| `GPIO 32` | `PIN_TRIG` | **TRIG** do JSN-SR04T | Saída digital | Warmup `800 ms` + pulso de disparo `100 µs` |
| `GPIO 33` | `PIN_ECHO` | **ECHO** do JSN-SR04T | `INPUT_PULLUP` | Pull-up interno obrigatório; timeout de `60 ms` |
| `GPIO 25` | `PIN_TRANSISTOR` | Base do **Transistor NPN** (via resistor) | Saída digital | Chaveamento Low-Side do `GND` do JSN-SR04T |
| `GPIO 34` | `PIN_BAT` | Ponto médio do **Divisor Resistivo 1:1** | Entrada ADC1 | Somente entrada; firmware usa `FATOR_DIVISOR_BAT = 2.0f` |
| `GPIO 26` | `PIN_DIP_SETUP` | **DIP 1** (para `GND`) | `INPUT_PULLUP` | `ON (LOW)` = Portal WiFiManager (`Transmissor-Config`) |
| `GPIO 27` | `PIN_DIP_CONT` | **DIP 2** (para `GND`) | `INPUT_PULLUP` | `ON (LOW)` = Modo Contínuo (`5 s`); `OFF` = Deep Sleep (`30 min`) |
| `GPIO 14` | `PIN_DIP_ID0` | **DIP 3** (para `GND`) | `INPUT_PULLUP` | Bit 0 do ID da caixa (`1..4`) |
| `GPIO 13` | `PIN_DIP_ID1` | **DIP 4** (para `GND`) | `INPUT_PULLUP` | Bit 1 do ID da caixa (`1..4`) |
| `GPIO 2` | `PIN_LED` | LED Onboard | Saída digital | Sinaliza envio OK (1×) e fim do Setup (5×) |

### Endereçamento da Caixa pelos DIPs 3 e 4 (`ON = fechado para GND`)

| DIP 4 (`GPIO 13`) | DIP 3 (`GPIO 14`) | ID da Caixa |
| :---: | :---: | :---: |
| `OFF` (HIGH) | `OFF` (HIGH) | **CX 1** |
| `OFF` (HIGH) | `ON` (LOW) | **CX 2** |
| `ON` (LOW) | `OFF` (HIGH) | **CX 3** |
| `ON` (LOW) | `ON` (LOW) | **CX 4** |

---

## 2. Tabela de Pinagem — RECEPTOR (`receptor.ino`)

| Pino ESP32 | `#define` no Firmware | Destino / Periférico | Direção / Config | Observações |
| :---: | :--- | :--- | :--- | :--- |
| `GPIO 16` | `PIN_LORA_RX` | **TXD** do E220-900T22D | `UART2 RX` | **Cruzado:** RX do ESP32 liga no TXD do E220 |
| `GPIO 17` | `PIN_LORA_TX` | **RXD** do E220-900T22D | `UART2 TX` | **Cruzado:** TX do ESP32 liga no RXD do E220 |
| `GPIO 18` | `PIN_LORA_M0` | **M0** do E220-900T22D | Saída digital | Mantido em `LOW` no Modo 0 (Normal) |
| `GPIO 19` | `PIN_LORA_M1` | **M1** do E220-900T22D | Saída digital | Mantido em `LOW` no Modo 0 (Normal) |
| `GPIO 23` | `PIN_LORA_AUX` | **AUX** do E220-900T22D | Entrada digital | Status de recepção/configuração do E220 |
| `GPIO 21` | `PIN_I2C_SDA` | **SDA** do LCD 16x2 I2C | Barramento I2C | Endereço padrão `0x27` (alternativo `0x3F` no código) |
| `GPIO 22` | `PIN_I2C_SCL` | **SCL** do LCD 16x2 I2C | Barramento I2C | Barramento I2C padrão do ESP32 |
| `GPIO 25` | `BUZZER_PIN` | **Buzzer passivo** | Saída PWM (`tone`) | Melodia "Cascata" (`2000 → 1000 Hz`) |
| `GPIO 26` | `BTN_MUTE` | **Botão MUTE / Config** (para `GND`) | `INPUT_PULLUP` | Toque curto = Silenciar; segurar `5 s` = WiFiManager |
| `GPIO 27` | `BTN_INFO` | **Botão INFO** (para `GND`) | `INPUT_PULLUP` | Exibe IP, Rede/AP, Canal e Chave LoRa por `10 s` |
| `GPIO 14` | `BTN_REBOOT` | **Botão REBOOT** (para `GND`) | `INPUT_PULLUP` | Reinicia a Central |

---

## 3. Diagramas de Ligação

### 3.1. Módulo LoRa E220-900T22D (Transmissor e Receptor)

```text
   ESP32-WROOM-32                        EBYTE E220-900T22D
  +--------------+                      +------------------+
  |       3.3V   |---+-----+------------| VCC              |
  |              |   |     |            |                  |
  |              |  [C1]  [C2]          |                  |
  |              |  100uF 100nF         |          [ANTENA]|<-- Antena 915 MHz
  |              |   |     |            |          (OBRIG.)|    (NUNCA ligar sem!)
  |       GND    |---+-----+------------| GND              |
  |              |                      |                  |
  | GPIO 16 (RX2)|<---------------------| TXD              |
  | GPIO 17 (TX2)|--------------------->| RXD              |
  | GPIO 18 (M0) |--------------------->| M0   (sem pull-  |
  | GPIO 19 (M1) |--------------------->| M1    down forte)|
  | GPIO 23 (AUX)|<---------------------| AUX              |
  +--------------+                      +------------------+
```

### 3.2. Chaveamento NPN Low-Side do JSN-SR04T (Transmissor)

```text
  VCC_SENSOR (confirmar 3.3V ou 5V conforme placa JSN-SR04T)
       |
       +---------------------> [ VCC ]
                               [     ]  JSN-SR04T
  GPIO 32 (PIN_TRIG) --------> [TRIG ]
  GPIO 33 (PIN_ECHO) <-------- [ECHO ]  (GPIO 33 com INPUT_PULLUP no ESP32)
                               [ GND ]
                                  |
                                  +---- Coletor (C)
                                           |
  GPIO 25 (PIN_TRANSISTOR) ---[ R_base ]--- Base (B)  Transistor NPN
                                           |
                                        Emissor (E) ---> GND comum
```

### 3.3. Divisor Resistivo da Bateria (Transmissor) `[Definir/confirmar na montagem]`

```text
  VBAT (+) ----[ R1 ]----+----[ R2 ]---- GND comum
                         |
                         +----> GPIO 34 (PIN_BAT - ADC1)

  * Regra elétrica: a tensão no GPIO 34 NUNCA deve ultrapassar 3,3 V.
  * Opção A (1S/1S2P, 3,3 V): R1 = R2 (ex.: 100 kΩ + 100 kΩ -> ~2,1 V em 4,2 V)
    e mantém FATOR_DIVISOR_BAT = 2.0f no firmware.
  * Opção B (2S Li-Ion ~6,0–8,4 V): trocar divisor (ex.: R1 = 220 kΩ lado bateria,
    R2 = 100 kΩ lado GND -> ~2,63 V em 8,4 V) e ajustar FATOR_DIVISOR_BAT = 3.2f
    em firmware/transmissor/transmissor.ino.
```

---

## 4. Cuidados Elétricos Obrigatórios em Bancada

1. **Cruzamento RX/TX na UART2:** sempre ligue `GPIO 16 (RX2)` no `TXD` do E220 e `GPIO 17 (TX2)` no `RXD` do E220. Ligação direta (`RX->RX`, `TX->TX`) impede a leitura de registradores (`getConfiguration()`) e o envio de pacotes.
2. **Desacoplamento e Antena no E220:**
   - Solde os capacitores de **`100 µF` (eletrolítico, respeitando polaridade)** + **`100 nF` (cerâmico)** bem próximos aos pinos `VCC` e `GND` do E220 para sustentar os picos de `140 mA` durante a transmissão em `22 dBm`.
   - **Proibido energizar o módulo E220 sem antena 915 MHz conectada** — a reflexão de potência em TX pode danificar o estágio de RF.
3. **Pinos `M0` e `M1` sem pull-down externo forte:** mantenha `M0` (`GPIO 18`) e `M1` (`GPIO 19`) ligados diretamente ao ESP32. No Deep Sleep do Transmissor, o firmware usa `gpio_hold_en()` para travar `M0=HIGH` e `M1=HIGH` (`MODE_3_PROGRAM` / ~2–5 µA); resistores de pull-down externos fortes competiriam com o *hold* e aumentariam o consumo ou tirariam o rádio de sleep.
4. **JSN-SR04T — Tensão, Alimentação, Nível Lógico e `INPUT_PULLUP`:**
   - O `GPIO 33` (`PIN_ECHO`) **deve** operar com `INPUT_PULLUP` (já configurado em `transmissor.ino`).
   - `[Definir/confirmar na montagem]` A topologia de alimentação do Transmissor está em aberto entre duas opções:
     - **Opção A — 1S (ou 1S2P) + sensor ultrassônico de `3,3 V`:** barramento único de `3,3 V` via LDO de baixo dropout, mantendo divisor `1:1` (`100 kΩ + 100 kΩ` → `~2,1 V` em `4,2 V`) e `FATOR_DIVISOR_BAT = 2.0f`.
     - **Opção B — 2S (Li-Ion `~6,0–8,4 V`):** exige regulação para `5 V` e `3,3 V`, troca do divisor resistivo (ex.: `220 kΩ` lado bateria + `100 kΩ` lado `GND` → `~2,63 V` em `8,4 V`), ajuste de `FATOR_DIVISOR_BAT = 3.2f` em `firmware/transmissor/transmissor.ino` e atenção ao nível lógico do `ECHO` (`5 V` → `3,3 V` com proteção/divisor de nível para não exceder `3,3 V` no `GPIO 33`).
5. **Strapping Pins do ESP32:** não altere os GPIOs mapeados sem revisar os *strapping pins* (`0, 2, 5, 12, 15`). Na V2.0, `GPIO 2` é usado apenas para o LED onboard.
6. **Referência Legada:** ignore [`ELEC-WEMOS-D1-000.jpg`](ELEC-WEMOS-D1-000.jpg) ao montar a V2.0; ela documenta apenas a placa ESP8266 da v1.x.

---

## 5. Checklist Rápido para o Primeiro Teste em Bancada (Chegada dos E220-900T22D)

- [ ] **Inspeção visual e antenas:** antenas `915 MHz` rosqueadas nos dois módulos E220 **antes** de ligar qualquer alimentação.
- [ ] **Continuidade e curtos:** conferir `3,3 V` vs `GND`, polaridade do capacitor de `100 µF` e ausência de curto nos pinos da `UART2` (`16/17`) e `M0/M1/AUX` (`18/19/23`).
- [ ] **Tensões em vazio:** alimentar as placas sem os módulos E220 encaixados (se usar soquete) e confirmar `3,3 V` estáveis no barramento do rádio e tensão segura (`<= 3,3 V`) no `GPIO 34`.
- [ ] **Teste UART2 + E220 (Transmissor):** ligar com `DIP 1 (GPIO 26)` em `ON`, conectar ao AP `Transmissor-Config`, salvar uma Chave de Rede de 4 dígitos (ex.: `1234`) e confirmar no Monitor Serial (`115200 bps`) a mensagem `[LORA] E220 configurado! Canal=65 (915.125 MHz)`.
- [ ] **Teste I2C + Botões (Receptor):** confirmar se o LCD 16x2 exibe caracteres no endereço `0x27` (se não exibir, testar `0x3F` em `receptor.ino`); apertar `BTN_INFO` (`GPIO 27`) para ver IP/AP/Canal/Chave e segurar `BTN_MUTE` (`GPIO 26`) por `5 s` para validar a abertura do portal `Monitor-Central`.
- [ ] **Teste ponta a ponta:** colocar `DIP 1 = OFF` e `DIP 2 = ON` (modo contínuo `5 s`) no Transmissor e confirmar a chegada dos pacotes no Serial e no LCD/Dashboard do Receptor com a mesma Chave de Rede.
