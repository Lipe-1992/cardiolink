# CardioLink

Monitoramento remoto de **frequência cardíaca (BPM)** e **saturação de oxigênio (SpO2)** com **ESP32**, sensor **MAX30102** e protocolo **MQTT**.

Trabalho final da disciplina *Objetos Inteligentes Conectados*, Faculdade de Computação e Informática, Universidade Presbiteriana Mackenzie.
Autores: Emmannuel Felipe Nascimento de Oliveira e Stephany de Freitas Tomaz.

> Protótipo acadêmico de apoio ao cuidado. **Não substitui equipamentos médicos certificados** nem a avaliação de profissionais de saúde.

**Vídeo de demonstração:** https://youtu.be/m4a9eVHo13o
(apresentação da dupla, funcionamento no simulador Wokwi, código, comunicação MQTT com o painel Node-RED e o MQTT Explorer, alerta, comandos remotos, queda e volta da conexão, e resultados)

**Simulação online:** https://wokwi.com/projects/481905052858894337

![Arquitetura](docs/img/arquitetura.png)

## Como funciona

1. O **MAX30102** (sensor) ilumina o dedo com luz vermelha e infravermelha e mede a luz refletida (fotopletismografia).
2. O **ESP32** lê as amostras pelo barramento I²C e, a cada 1 s, calcula BPM e SpO2 sobre uma janela de 4 s. O valor mostrado é a média das 4 últimas leituras válidas.
3. O **display OLED** (atuador 1) mostra os valores, o estado da conexão e os alertas.
4. Se um valor fica fora dos limites por 3 leituras seguidas, o **buzzer** (atuador 2) toca bipes a cada 500 ms. Ao mesmo tempo, um alerta é publicado no broker MQTT.
5. A cada 5 s, o ESP32 publica BPM e SpO2 em um **broker MQTT** pela internet (TCP/IP, porta 1883).
6. O **painel Node-RED** (ou um app MQTT no celular) mostra medidores, gráficos e alertas para o cuidador. Pelo painel também dá para:
   - silenciar ou testar o buzzer;
   - mandar uma mensagem para o display;
   - mudar os limites de alarme.
7. Se o aparelho perde energia ou rede, o broker publica `offline` (*Last Will*). Mesmo sem internet, o alarme local continua funcionando.

![Fluxograma](docs/img/fluxograma.png)

## Estrutura do repositório

| Pasta | Conteúdo |
|---|---|
| [`firmware/cardiolink/`](firmware/cardiolink) | Código do ESP32 (`cardiolink.ino`) e modelo de configuração (`config.exemplo.h`) |
| [`simulacao_wokwi/`](simulacao_wokwi) | Mesmo firmware no simulador Wokwi, com MAX30102 simulado (chip próprio) e passo a passo |
| [`nodered/`](nodered) | Fluxo do painel do cuidador (`cardiolink_flow.json`) |
| [`medicoes/`](medicoes) | Programa que mede os tempos de resposta e gera a tabela e o gráfico |
| [`docs/hardware.md`](docs/hardware.md) | Componentes, ligações, esquema eletrônico e cuidados de montagem |
| [`docs/comunicacao.md`](docs/comunicacao.md) | Wi-Fi, TCP/IP, MQTT: tópicos, formato das mensagens, QoS e Last Will |
| [`docs/img/`](docs/img) | Arquitetura, montagem na protoboard, esquema eletrônico, fluxograma e sequência MQTT |

## Como reproduzir

### 1. Hardware
Monte o circuito conforme [docs/hardware.md](docs/hardware.md).

![Montagem](docs/img/montagem_protoboard.png)

### 2. Firmware (Arduino IDE 2)
1. Em *Arquivo > Preferências > URLs adicionais*, adicione o pacote da Espressif:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. Em *Ferramentas > Placa > Gerenciador de placas*, instale **esp32** (Espressif Systems).
3. Em *Ferramentas > Gerenciar bibliotecas*, instale:
   - **SparkFun MAX3010x Pulse and Proximity Sensor Library**
   - **Adafruit SSD1306** (aceite instalar também a **Adafruit GFX Library**)
   - **MQTT**, de Joel Gaehwiler
4. Na pasta `firmware/cardiolink/`, copie `config.exemplo.h` para `config.h` e preencha o nome e a senha do Wi-Fi (rede de 2,4 GHz).
5. Abra `cardiolink.ino`, escolha a placa **ESP32 Dev Module** e a porta COM, e clique em **Carregar**.
6. No Monitor Serial (115200 baud) deve aparecer `MQTT conectado em broker.hivemq.com`. No display, `WiFi:OK MQTT:OK`.

### 3. Painel Node-RED
1. Instale o [Node.js](https://nodejs.org) (versão LTS) e depois, no terminal:
   `npm install -g --unsafe-perm node-red`
2. Rode `node-red` e abra http://localhost:1880.
3. Em *Menu > Gerenciar paleta > Instalar*, instale **node-red-dashboard**.
4. Em *Menu > Importar*, escolha `nodered/cardiolink_flow.json` e clique em **Deploy**.
5. Abra o painel em http://localhost:1880/ui.

Sem Node-RED, dá para acompanhar com qualquer cliente MQTT (MQTT Explorer no PC, IoT MQTT Panel no celular). Basta assinar `cardiolink/paciente1/#` no broker `broker.hivemq.com:1883`.

### 4. Teste rápido pelos comandos
| Ação | Tópico | Mensagem |
|---|---|---|
| Testar o buzzer (1 s) | `cardiolink/paciente1/buzzer` | `testar` |
| Silenciar o alarme (5 min) | `cardiolink/paciente1/buzzer` | `silenciar` |
| Escrever no display | `cardiolink/paciente1/display` | `Ola, CardioLink` |
| Forçar um alerta (limites apertados) | `cardiolink/paciente1/limites` | `{"bpmMin":50,"bpmMax":60,"spo2Min":99}` |
| Voltar aos limites padrão | `cardiolink/paciente1/limites` | `{"bpmMin":50,"bpmMax":120,"spo2Min":92}` |

### 5. Medição dos tempos de resposta
```
pip install paho-mqtt matplotlib
python medicoes/medir_tempos.py
```
O programa mede 4 vezes cada item e gera `resultados.csv`, `tabela.md` e `grafico_tempos.png`:
- **buzzer**: do comando até a ação;
- **display OLED**: do comando até a ação;
- **sensor**: da detecção do dedo até a mensagem no broker.

Os detalhes do método estão no início do arquivo.

**Resultados obtidos** (simulador Wokwi + broker HiveMQ público, 4 medições cada; tabela completa em [`medicoes/tabela.md`](medicoes/tabela.md)):

| Sensor/atuador | Medidas | Média |
|---|---|---|
| Buzzer (atuador) | 430 · 435 · 421 · 423 ms | **427 ms** |
| Display OLED (atuador) | 472 · 448 · 427 · 501 ms | **462 ms** |
| Sensor MAX30102 | 418 · 417 · 417 · 418 ms | **418 ms** |

Quase todo o tempo é a rede (ida e volta ao broker). O ESP32 executa cada comando em poucos milissegundos.

![Tempos de resposta](medicoes/grafico_tempos.png)

## Tecnologias
ESP32-DevKitC V4 · MAX30102 · SSD1306 · buzzer ativo · Arduino IDE 2 (C/C++) · arduino-mqtt · MQTT 3.1.1 · HiveMQ (broker público) · Node-RED + node-red-dashboard · Fritzing · Python (paho-mqtt, matplotlib)
