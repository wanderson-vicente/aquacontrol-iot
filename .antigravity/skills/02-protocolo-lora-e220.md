# Skill: Protocolo de Comunicação LoRa (E220-900T22D)

## Biblioteca Padrão
- `EByte_LoRa_E220_Series_Library` (Renzo Mischianti) operando sobre `Serial2` (9600 bps).

## Configuração de Rádio e Segurança
- **Frequência:** 915 MHz (Canal 65 no E220-900: `850.125 + 65 = 915.125 MHz` — validar no datasheet do lote).
- **Segurança / Pareamento:** O usuário define uma **Chave de Rede (4 dígitos / uint16_t)** no portal web do Receptor e do Transmissor. Essa chave é gravada na NVS (`Preferences`) e aplicada nos registradores `CRYPT_H` / `CRYPT_L` do E220 + validada no campo `networkKey` do payload.
- **Modos de Operação E220:**
  - `MODE_0_NORMAL` (`M0=0, M1=0`): Transmissão e recepção.
  - `MODE_3_PROGRAM` (`M0=1, M1=1`): Configuração de registradores e **Deep Sleep** (~2-5 µA).

## Estrutura do Pacote (Payload)
Manter `__attribute__((packed))` idêntica em ambos os firmwares:

~~~cpp
typedef struct __attribute__((packed)) {
  uint16_t networkKey;     // Chave de 4 dígitos configurada pelo usuário
  uint8_t  id;             // ID da caixa (1 a 4)
  float    nivelPercentual;// 0.0 a 100.0%
  float    voltagemBateria;// Tensão em Volts
  bool     modoContinuo;   // true = C (Teste), false = D (Deep Sleep)
  uint8_t  crc8;           // Checksum simples para descartar pacotes corrompidos
} LoRaPayload;
~~~
