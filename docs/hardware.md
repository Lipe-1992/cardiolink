# Hardware do CardioLink

## Componentes

| Qtd. | Componente | Especificação | Função |
|---|---|---|---|
| 1 | ESP32-DevKitC V4 | ESP32-WROOM-32E, 2 núcleos até 240 MHz, 520 KB SRAM, 4 MB flash, **Wi-Fi 802.11 b/g/n integrado**, Bluetooth 4.2, micro-USB | Controlador e módulo de comunicação (MQTT sobre TCP/IP) |
| 1 | Módulo MAX30102 (MH-ET LIVE) | LEDs vermelho (660 nm) e IR (880 nm), ADC de 18 bits, I²C 0x57, 3,3 V | **Sensor** de frequência cardíaca e SpO2 |
| 1 | Display OLED 0,96" | 128 × 64, controlador SSD1306, I²C 0x3C, 3,3–5 V | **Atuador 1**: mostra medições e alertas |
| 1 | Módulo buzzer ativo (Keyes) | 5 V, oscilador interno (~2,3 kHz), transistor NPN de acionamento | **Atuador 2**: alarme sonoro |
| 2 | Protoboard 400 pontos | com barramentos de alimentação | Montagem sem solda |
| 20 | Cabos jumper | macho-macho e macho-fêmea | Ligações |
| 1 | Cabo micro-USB + fonte 5 V/1 A | dados e alimentação | Gravação e uso contínuo |
| 1 | Velcro ou elástico | ~2 cm | Manter o dedo firme no sensor |
| 1 | Oxímetro de dedo comercial | regularizado na Anvisa | Referência para comparar as leituras |

Não há peças impressas em 3D nem caixa: o protótipo fica montado nas duas protoboards (cerca de 17 × 6 cm lado a lado).

## Ligações

| Componente | Pino do componente | Pino do ESP32 | Função |
|---|---|---|---|
| MAX30102 | VIN / GND | 3V3 / GND | Alimentação |
| MAX30102 | SDA / SCL | GPIO21 / GPIO22 | Barramento I²C |
| MAX30102 | INT | GPIO19 | Aviso de dados prontos (ativo em nível baixo) |
| OLED SSD1306 | VCC / GND | 3V3 / GND | Alimentação |
| OLED SSD1306 | SDA / SCL | GPIO21 / GPIO22 | Barramento I²C (compartilhado) |
| Buzzer ativo | + / − | 5V / GND | Alimentação |
| Buzzer ativo | S | GPIO25 | Sinal de acionamento (base do transistor) |

### Montagem na protoboard
A placa ESP32-DevKitC é larga demais para uma protoboard só. Por isso são usadas **duas protoboards lado a lado**, com uma fileira de pinos do ESP32 em cada uma. A da esquerda leva o 5 V e o buzzer. A da direita leva o 3,3 V e o barramento I²C.

![Montagem na protoboard](img/montagem_protoboard.png)

### Esquema eletrônico
![Esquema eletrônico](img/esquema_eletrico.png)

## Cuidados
- O ESP32 trabalha com **3,3 V** e seus pinos **não aceitam 5 V**. Por isso o sensor e o display são ligados no 3V3. O buzzer usa 5 V, mas o GPIO25 só aciona a base do transistor.
- Em algumas versões do módulo MH-ET LIVE, os resistores de pull-up do I²C vêm ligados em **1,8 V** por um jumper de solda. Confira e passe para **3,3 V**.
- Todos os GND precisam estar interligados.
- Para medir, apoie o dedo sem apertar e fique parado: movimento gera leituras inválidas, que o firmware descarta.
