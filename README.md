<p align="center">
  <img src="docs/assets/logo-ufr.png" alt="Universidade Federal de Rondonópolis (UFR)" width="160">
</p>

<h1 align="center">💧 AquaControl IoT</h1>
<p align="center"><strong>Do Conceito à Realidade</strong></p>
<p align="center">
  <em>Sistema de Controle de Reservatório de Água com IoT para Pequenos Agricultores<br>com Arquitetura Open-Source e Open-Hardware</em>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Hardware-ESP32%20%2B%20LoRa%20915MHz-blue" alt="ESP32 + LoRa">
  <img src="https://img.shields.io/badge/Open%20Source-MIT-green" alt="Licença MIT">
  <img src="https://img.shields.io/badge/Open%20Hardware-CERN--OHL--P-orange" alt="Open Hardware">
  <img src="https://img.shields.io/badge/Instituição-UFR-003366" alt="UFR">
  <a href="CHANGELOG.md">
    <img src="https://img.shields.io/badge/Changelog-v2.0.0--dev-blueviolet" alt="Ver Changelog">
  </a>
</p>

<p align="center">
  <a href="CHANGELOG.md"><strong>📋 Histórico de Versões (CHANGELOG)</strong></a> •
  <a href="hardware/BOM.md"><strong>📦 Lista de Materiais (BOM)</strong></a> •
  <a href="hardware/pinouts/GUIA_LIGACOES_V2.md"><strong>🛠️ Guia de Ligações V2.0</strong></a> •
  <a href="LICENSE"><strong>📄 Licença MIT</strong></a>
</p>

---

## 🎓 Contexto Acadêmico

Este repositório reúne o código-fonte, a documentação técnica e os esquemas de hardware do **AquaControl IoT**, desenvolvido no âmbito do **Projeto Integrador de Extensão** da **Universidade Federal de Rondonópolis (UFR)**.

| Item | Descrição |
| :--- | :--- |
| **Projeto** | Sistema de Controle de Reservatório de Água com IoT para Pequenos Agricultores com Arquitetura Open-Source e Open-Hardware |
| **Aplicação** | **AquaControl IoT** — *Do Conceito à Realidade* |
| **Tipo de Ação** | Desenvolvimento de Produto |
| **Instituição** | Universidade Federal de Rondonópolis (UFR) |
| **Professor da Disciplina** | Roger Resmini |

---

## 🎯 Motivação

Pequenos agricultores e propriedades rurais frequentemente enfrentam desperdício de água, falhas no abastecimento e deslocamentos desnecessários para verificar manualmente o nível de reservatórios distantes. O **AquaControl IoT** nasce como uma solução acessível, replicável e de baixo custo que opera com longo alcance e baixo consumo energético, eliminando a dependência de cobertura Wi-Fi ou internet nos pontos de medição.

---

## ✨ Principais Recursos

* **Longo Alcance (LoRa 915 MHz):** Comunicação via módulos UART **EBYTE E220-900T22D** (22 dBm) com criptografia nativa por chave de rede de 4 dígitos.
* **Ultra Baixo Consumo:** Transmissor em *Deep Sleep* (ESP32) + *Mode 3 Sleep* (LoRa) + corte físico de alimentação do sensor ultrassônico via transistor NPN.
* **Dashboard Web Integrado (Dual-Mode):** Interface responsiva (Dark Mode) acessível pelo celular tanto na rede Wi-Fi local (STA) quanto diretamente via Access Point da central (AP Fallback — funciona sem internet).
* **Configuração em Campo:** Portal web no Transmissor (ativado por DIP switch) para ajustar altura do reservatório, distância de nível cheio e chave de rede sem precisar reprogramar o firmware.
* **Leitura Robusta:** Filtro de mediana aliado à técnica de *Active Warmup* otimizada para sensores ultrassônicos à prova d'água (**JSN-SR04T**).
* **Alerta Local e Sonoro:** Display LCD 16x2 I2C com ícones customizados e alarme sonoro melódico ("Cascata") com modo silencioso físico e web.

---

## 🛠️ Arquitetura do Sistema (V2.0)

* **Unidade Transmissora (Nó Sensor):** ESP32-WROOM-32 + LoRa EBYTE E220-900T22D + Sensor Ultrassônico JSN-SR04T + Chaveamento NPN + Divisor Resistivo de Bateria + DIP Switches de configuração.
* **Unidade Receptora (Central):** ESP32-WROOM-32 + LoRa EBYTE E220-900T22D + Display LCD 16x2 I2C + Buzzer + 3 Botões físicos (Mute/Config, Info, Reboot).

---

## 📂 Estrutura do Repositório

~~~text
monitor-reservatorio-iot/
├── .antigravity/skills/          # Especificações técnicas e arquitetura V2.0
├── firmware/
│   ├── receptor/receptor.ino     # Firmware da Central (ESP32)
│   └── transmissor/transmissor.ino # Firmware do Nó Sensor (ESP32)
├── tools/                        # Utilitários de bancada (calibracao_bateria, simulador_cx, teste_sensor)
├── hardware/
│   ├── BOM.md                    # Lista de materiais (Bill of Materials V2.0)
│   └── pinouts/
│       └── GUIA_LIGACOES_V2.md   # Guia de ligações, pinagens e cuidados V2.0
├── docs/                         # Documentação técnica e assets (logo UFR)
├── CHANGELOG.md                  # Histórico de versões (v1.1.2 → v2.0.0)
├── LICENSE                       # Licença MIT
└── README.md
~~~

---

## 🚀 Como Começar

1. Instale a **Arduino IDE** com o pacote **ESP32 Core 3.0+**.
2. Instale as bibliotecas:
   * `EByte_LoRa_E220_Series_Library` (Renzo Mischianti)
   * `WiFiManager` (tzapu)
   * `LiquidCrystal_I2C`
3. Consulte o mapa de pinos e as diretrizes elétricas em `.antigravity/skills/01-arquitetura-hardware.md`.
4. Abra e grave os firmwares em `firmware/transmissor/transmissor.ino` e `firmware/receptor/receptor.ino`.

---

## 👥 Grupo Responsável

* **Elton Feitoza Centurion**
* **Roberta Trindade dos Santos**
* **Selma Helena Alves da Silva**
* **Wagno Amaral Santos**
* **Wanderson Marcos de Jesus Vicente**

**Orientação / Professor da Disciplina:** Roger Resmini — *Universidade Federal de Rondonópolis (UFR)*

---

## 📄 Licença

Este projeto é distribuído sob as licenças **MIT** (software) e **CERN-OHL-P** (hardware). Consulte o arquivo `LICENSE` para mais detalhes.
