# Comunicação do CardioLink

## Camadas

| Camada | O que é usado |
|---|---|
| Interface física (sensor/atuadores) | I²C a 400 kHz (MAX30102 e OLED, mesmo barramento) e GPIO digital (buzzer) |
| Módulo de comunicação | Rádio **Wi-Fi 802.11 b/g/n (2,4 GHz)** integrado ao ESP32-WROOM-32E, com antena na placa |
| Rede / transporte | TCP/IP (pilha lwIP do ESP-IDF), cliente TCP `WiFiClient` |
| Aplicação | **MQTT 3.1.1** (biblioteca *arduino-mqtt*, de Joel Gaehwiler), porta 1883 |
| Broker | HiveMQ público, `broker.hivemq.com:1883` |
| Clientes do cuidador | Node-RED + node-red-dashboard (navegador) e app MQTT no smartphone |
| Hora | NTP (`pool.ntp.org`, `a.st1.ntp.br`), fuso -03:00, usada no horário dos alertas |

### Por que não usar Firmata
Com um Arduino Uno, que não tem rede, a ligação com a internet precisaria de um computador como *gateway*:
1. O Uno roda o firmware **Firmata** e conversa com o Node-RED pela porta USB-serial, usando o nó `node-red-node-arduino`.
2. O Node-RED converte cada leitura de pino em uma mensagem MQTT, e cada mensagem MQTT em um comando de pino.

O ESP32 tem Wi-Fi integrado e roda o cliente MQTT **no próprio dispositivo**. Assim ele publica e assina tópicos diretamente no broker, sem computador intermediário e sem conversão serial-MQTT. O Node-RED aparece só como painel do cuidador.

## Tópicos e mensagens

Prefixo: `cardiolink/paciente1` (configurável em `config.h`).

| Tópico | Direção | QoS | Retido | Conteúdo |
|---|---|---|---|---|
| `…/bpm` | ESP32 → broker | 0 | não | BPM médio, texto. Ex.: `78` (a cada 5 s, com dedo e leitura válida) |
| `…/spo2` | ESP32 → broker | 0 | não | SpO2 média em %. Ex.: `97` |
| `…/alerta` | ESP32 → broker | 1 | não | `{"tipo":"SpO2 baixa","bpm":81,"spo2":90,"hora":"2026-11-27 14:02:11"}`. Na volta ao normal, `"tipo":"normalizado"` |
| `…/status` | ESP32 → broker | 1 | **sim** | `online` ao conectar. `offline` publicado pelo broker (Last Will) se o ESP32 cair |
| `…/evento` | ESP32 → broker | 1 | não | `{"tipo":"dedo","atraso_ms":4,"t":1764252131000}`: dedo detectado (usado na medição de tempo) |
| `…/ack` | ESP32 → broker | 1 | não | `{"id":"a1b2c3","cmd":"testar","atuador":"buzzer","exec_ms":2,"t":…}`: confirmação de cada comando |
| `…/buzzer` | broker → ESP32 | 1 | não | `silenciar` (5 min) ou `testar` (1 s). Opcional: `testar:ID` |
| `…/display` | broker → ESP32 | 1 | não | Texto de até 21 caracteres mostrado por 10 s. Opcional: `ID\|texto` |
| `…/limites` | broker → ESP32 | 1 | não | `{"bpmMin":50,"bpmMax":120,"spo2Min":92}`: validado, aplicado e gravado na flash |
| `…/ping` | broker → ESP32 | 1 | não | Qualquer ID. O ESP32 responde em `…/ack` (mede a rede) |

### Por que esses níveis de QoS
- **QoS 0** nas leituras periódicas: perder uma leitura não faz falta, porque outra chega 5 s depois.
- **QoS 1** nos alertas, comandos e status: precisam chegar pelo menos uma vez.
- **Last Will retido** em `status`: quem abrir o painel depois sabe na hora se o aparelho está ligado.
- **Keep-alive de 10 s**: o broker percebe a queda em cerca de 15 s e publica `offline`.

### Sequência das mensagens
![Sequência MQTT](img/sequencia_mqtt.png)

## Como o firmware trata o MQTT

```
setup():
  configura pinos, I2C, sensor (100 amostras/s, média de 4), display
  lê limites da flash (padrão 50–120 bpm, SpO2 >= 92 %)
  inicia Wi-Fi, NTP e cliente MQTT (Last Will = status "offline", retido)

loop():
  lerSensor()            -> FIFO do MAX30102; sem dedo (IR < 50.000) descarta tudo
                            janela de 100 amostras completa -> calcula BPM/SpO2 -> média móvel
                            3 leituras seguidas fora da faixa -> alerta (QoS 1)
  manterConexoes()       -> sem Wi-Fi ou MQTT: tenta de novo a cada 5 s, sem travar
                            ao conectar: publica "online" e assina buzzer, display, limites, ping
  executarComando()      -> comando anotado pelo callback: aciona o atuador e publica o ack
  publica evento de dedo detectado
  a cada 5 s: publica bpm e spo2 (QoS 0)
  atualizarBuzzer()      -> bipes de 500 ms com millis() (sem delay)
  a cada 250 ms: redesenha o OLED
```

O callback `aoReceber()` só anota o comando, porque a biblioteca não permite publicar de dentro do callback. Quem executa é o `loop()`, logo na volta seguinte (em poucos milissegundos). O tempo entre a chegada e a execução vai no campo `exec_ms` do `ack`.

## Segurança
O broker público é só para testes: qualquer pessoa que souber o tópico pode ler e publicar nele. Para uso real com dados de saúde, use um broker próprio (por exemplo, Eclipse Mosquitto) com:
- usuário e senha;
- TLS (porta 8883);
- permissões (ACL) por tópico.
