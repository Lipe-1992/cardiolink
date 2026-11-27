# CardioLink no simulador Wokwi (plano B, sem os componentes físicos)

O [Wokwi](https://wokwi.com) é um simulador gratuito de ESP32 que roda no navegador.
Esta pasta tem o mesmo firmware do protótipo físico com o circuito montado no simulador:

| Peça no Wokwi | Papel | Pinos do ESP32 |
|---|---|---|
| **MAX30102 simulado** (chip próprio, arquivos `max30102.chip.*`) | sensor de BPM e SpO2 | SDA 21, SCL 22, INT 19 |
| Display OLED SSD1306 | mostra BPM, SpO2 e mensagens | SDA 21, SCL 22 |
| Buzzer | alarme | GPIO 25 |
| LED vermelho + resistor 220 Ω | acende junto com o alarme (aparece melhor no vídeo) | GPIO 26 |

O Wokwi não tem o MAX30102 na lista de peças. Por isso foi criado um chip próprio, que
responde no I2C (endereço 0x57) como o sensor real. Ele gera o sinal do pulso, e o ESP32
calcula BPM e SpO2 com o mesmo algoritmo da Maxim usado no sensor de verdade.

A rede `Wokwi-GUEST` tem **internet real**. O ESP32 simulado conecta no broker público
`broker.hivemq.com` e conversa com o Node-RED e o MQTT Explorer do computador.

## Como montar (cerca de 10 minutos)

1. Entre em <https://wokwi.com> e faça login. A conta gratuita serve, e o login guarda o projeto.
2. Clique em **New Project** e depois em **ESP32**.
3. Na aba **sketch.ino**, apague tudo e cole o conteúdo de `sketch.ino` desta pasta.
4. Na aba **diagram.json**, apague tudo e cole o conteúdo de `diagram.json`.
5. Clique na setinha **▾** ao lado das abas, depois em **New file...**, e crie estes arquivos com
   **exatamente** estes nomes. Cole em cada um o conteúdo do arquivo desta pasta:
   - `config.h`
   - `libraries.txt`
   - `max30102.chip.json`
   - `max30102.chip.c`
6. Clique em **Save**. Ele pede um nome; use, por exemplo, `CardioLink`.
7. Clique no botão verde **▶ (Start)**. A primeira vez demora porque ele instala as bibliotecas e
   compila o chip. O **Serial Monitor** abre embaixo e mostra a conexão no Wi-Fi e no MQTT.

## Como usar durante a simulação

- **Clique no chip MAX30102** para abrir 3 controles:
  - **Batimentos (BPM)**: mude para 130, por exemplo, e o alarme dispara (taquicardia);
  - **Saturação SpO2 (%)**: baixe para 88, por exemplo, e o alarme de SpO2 baixa dispara;
  - **Dedo no sensor**: 0 tira o dedo, e o display mostra "Posicione o dedo".
- O BPM leva alguns segundos para acompanhar a mudança, porque o algoritmo usa uma janela de 4 s.
- O **Node-RED** (fluxo em `../nodered/cardiolink_flow.json`) recebe os dados e manda comandos
  (silenciar, testar buzzer, mensagem no display, novos limites) igual ao protótipo físico.
- O script `../medicoes/medir_tempos.py` também funciona com o simulador.
  Os tempos incluem a internet até o HiveMQ e o servidor do Wokwi.

## Diferenças em relação à placa física

| Item | Placa física | Wokwi |
|---|---|---|
| Rede | Wi-Fi de casa (`config.exemplo.h`) | `Wokwi-GUEST`, canal 6 (`config.h` desta pasta) |
| Buzzer | módulo ativo com transistor: liga/desliga o pino | buzzer passivo: o firmware usa `tone()` em 2300 Hz (`BUZZER_PASSIVO`) |
| Sensor | MAX30102 real lendo o dedo | chip simulado; o sinal vem dos controles |
| LED de alerta | não tem | GPIO 26 (`PINO_LED_ALERTA`) |

O `sketch.ino` é uma cópia de `../firmware/cardiolink/cardiolink.ino`. As diferenças ficam
só no `config.h`, pelas opções `WIFI_CANAL`, `BUZZER_PASSIVO` e `PINO_LED_ALERTA`.
