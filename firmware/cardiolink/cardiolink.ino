/* ============================================================================
 * CardioLink - monitoramento remoto de frequência cardíaca e SpO2
 * Placa: ESP32-DevKitC V4 (Arduino IDE 2 + pacote "esp32" da Espressif)
 *
 * Sensor .....: MAX30102 (I2C 0x57, SDA=GPIO21, SCL=GPIO22, INT=GPIO19)
 * Atuador 1 ..: display OLED SSD1306 128x64 (I2C 0x3C, mesmo barramento)
 * Atuador 2 ..: buzzer ativo (sinal S no GPIO25, alimentação 5 V)
 * Internet ...: Wi-Fi do próprio ESP32 + protocolo MQTT (TCP/IP, porta 1883)
 *
 * Bibliotecas (instalar pelo Gerenciador de Bibliotecas da Arduino IDE):
 *   - "SparkFun MAX3010x Pulse and Proximity Sensor Library" (SparkFun)
 *   - "Adafruit SSD1306" e "Adafruit GFX Library" (Adafruit)
 *   - "MQTT" de Joel Gaehwiler (arduino-mqtt, 256dpi) - publica com QoS 1
 *   WiFi.h, time.h e Preferences.h já vêm no pacote do ESP32.
 *
 * Tópicos MQTT (TOPICO_BASE = "cardiolink/paciente1" em config.h):
 *   publica  .../bpm      frequência cardíaca média (texto, ex.: "78")    QoS 0
 *   publica  .../spo2     saturação média em %      (texto, ex.: "97")    QoS 0
 *   publica  .../alerta   JSON do alerta e da normalização                QoS 1
 *   publica  .../status   "online" / "offline" (Last Will), retido        QoS 1
 *   publica  .../evento   JSON de eventos do sensor (dedo posicionado)    QoS 1
 *   publica  .../ack      JSON confirmando cada comando executado         QoS 1
 *   assina   .../buzzer   "silenciar" ou "testar" (opcional: "testar:ID") QoS 1
 *   assina   .../display  texto para o OLED (opcional: "ID|texto")        QoS 1
 *   assina   .../limites  {"bpmMin":50,"bpmMax":120,"spo2Min":92}         QoS 1
 *   assina   .../ping     ID qualquer -> responde em .../ack (medir rede) QoS 1
 * ==========================================================================*/
#include <WiFi.h>
#include <Wire.h>
#include <time.h>
#include <sys/time.h>
#include <Preferences.h>
#include <MQTT.h>                 // arduino-mqtt (Joel Gaehwiler)
#include <MAX30105.h>             // SparkFun MAX3010x (serve para o MAX30102)
#include <spo2_algorithm.h>       // algoritmo de referência da Maxim
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "config.h"               // Wi-Fi, broker e TOPICO_BASE (ver config.exemplo.h)

// ---------------------------- pinos -----------------------------------------
const int PINO_SDA    = 21;
const int PINO_SCL    = 22;
const int PINO_INT    = 19;       // INT do MAX30102 (dreno aberto, ativo em nível baixo)
const int PINO_BUZZER = 25;       // base do transistor do módulo buzzer

// ---------------------------- parâmetros ------------------------------------
const uint32_t LIMIAR_DEDO     = 50000;   // IR abaixo disso = sensor sem dedo
const int      JANELA          = 100;     // 100 leituras = 4 s a 25 leituras/s
const int      PASSO           = 25;      // recalcula a cada 25 leituras (1 s)
const int      LEITURAS_ALERTA = 3;       // 3 leituras seguidas fora da faixa
const uint32_t INTERVALO_PUB   = 5000;    // publica bpm/spo2 a cada 5 s
const uint32_t BIPE_MS         = 500;     // buzzer liga/desliga a cada 500 ms
const uint32_t SILENCIO_MS     = 5UL * 60UL * 1000UL;  // "silenciar" = 5 min
const uint32_t TESTE_MS        = 1000;    // "testar" = 1 s de bipe
const uint32_t MSG_DISPLAY_MS  = 10000;   // texto remoto fica 10 s no OLED
const uint32_t RECONEXAO_MS    = 5000;    // nova tentativa de Wi-Fi/MQTT

// ---------------------------- objetos ---------------------------------------
MAX30105         sensor;
Adafruit_SSD1306 tela(128, 64, &Wire, -1);
WiFiClient       rede;
MQTTClient       mqtt(512);               // buffer de 512 bytes por mensagem
Preferences      memoria;                 // memória flash (guarda os limites)

String T_BPM, T_SPO2, T_ALERTA, T_STATUS, T_EVENTO, T_ACK, T_BUZZER, T_DISPLAY, T_LIMITES, T_PING;

// ---------------------------- estado ----------------------------------------
uint32_t bufIR[JANELA], bufRed[JANELA];   // janela de amostras (32 bits no ESP32)
int      nAmostras = 0;
bool     dedoPresente = false;
uint32_t momentoDedo = 0;                 // millis() em que o dedo foi detectado
bool     eventoDedoPendente = false;

int bpmMin = 50, bpmMax = 120, spo2Min = 92;
int histBpm[4], histSpo2[4], nHist = 0;   // média móvel das 4 últimas leituras válidas
int bpmMedio = 0, spo2Medio = 0;
int foraDaFaixa = 0;
bool emAlerta = false;
String motivoAlerta = "";

uint32_t silenciadoAte = 0, testeAte = 0, ultimoBipe = 0;
bool     buzzerLigado = false;
String   msgRemota = "";
uint32_t msgRemotaAte = 0;
uint32_t ultimaPub = 0, ultimaTentativaWifi = 0, ultimaTentativaMqtt = 0, ultimaTela = 0;

// comando recebido pelo MQTT: o callback só anota, o loop() executa
// (a biblioteca não permite publicar de dentro do callback)
struct Comando { bool pendente; String topico; String carga; uint32_t chegada; } cmd = {false, "", "", 0};

// ============================ utilidades ====================================
uint64_t agoraEpochMs() {                 // horário real (NTP) em milissegundos
  struct timeval tv; gettimeofday(&tv, nullptr);
  return (uint64_t)tv.tv_sec * 1000ULL + tv.tv_usec / 1000;
}
String horaTexto() {
  time_t t = time(nullptr); struct tm tm; localtime_r(&t, &tm);
  char s[25]; strftime(s, sizeof(s), "%Y-%m-%d %H:%M:%S", &tm); return String(s);
}
String u64(uint64_t v) { char s[21]; snprintf(s, sizeof(s), "%llu", (unsigned long long)v); return String(s); }

int numeroDoJson(const String &json, const char *chave, int padrao) {   // lê {"chave": 123}
  int i = json.indexOf(String("\"") + chave + "\"");
  if (i < 0) return padrao;
  i = json.indexOf(':', i);
  if (i < 0) return padrao;
  return json.substring(i + 1).toInt();
}

void publicar(const String &topico, const String &carga, bool retido = false, int qos = 0) {
  if (mqtt.connected()) mqtt.publish(topico, carga, retido, qos);
}

void ack(const String &id, const String &comando, const char *atuador, uint32_t chegada) {
  // confirma a execução: o programa de medição usa este retorno
  String j = "{\"id\":\"" + id + "\",\"cmd\":\"" + comando + "\",\"atuador\":\"" + atuador +
             "\",\"exec_ms\":" + String(millis() - chegada) + ",\"t\":" + u64(agoraEpochMs()) + "}";
  publicar(T_ACK, j, false, 1);
}

// ============================ display (atuador 1) ===========================
void desenharTela() {
  tela.clearDisplay();
  tela.setTextColor(SSD1306_WHITE);
  tela.setTextSize(1);
  tela.setCursor(0, 0);
  tela.print(WiFi.status() == WL_CONNECTED ? "WiFi:OK " : "WiFi:-- ");
  tela.print(mqtt.connected() ? "MQTT:OK" : "MQTT:--");
  tela.drawFastHLine(0, 10, 128, SSD1306_WHITE);

  tela.setTextSize(2);
  tela.setCursor(0, 16);
  tela.print("BPM ");  tela.print(dedoPresente && bpmMedio  ? String(bpmMedio)  : String("--"));
  tela.setCursor(0, 34);
  tela.print("SpO2 "); tela.print(dedoPresente && spo2Medio ? String(spo2Medio) + "%" : String("--"));

  tela.setTextSize(1);
  tela.setCursor(0, 55);
  if (msgRemota.length() && millis() < msgRemotaAte) tela.print(msgRemota);
  else if (!dedoPresente)                          tela.print("Posicione o dedo");
  else if (emAlerta && millis() < silenciadoAte)   tela.print("Silenciado");
  else if (emAlerta)                               tela.print("ALERTA: " + motivoAlerta);
  else if (nHist == 0)                             tela.print("Medindo...");
  tela.display();                         // envia a imagem inteira pelo I2C
}

// ============================ buzzer (atuador 2) ============================
void buzzer(bool ligar) {
  buzzerLigado = ligar;
#ifdef PINO_LED_ALERTA                    // simulador: LED acende junto com o buzzer (aparece no vídeo)
  digitalWrite(PINO_LED_ALERTA, ligar ? HIGH : LOW);
#endif
#ifdef BUZZER_PASSIVO                     // simulador Wokwi: o buzzer de lá precisa de frequência
  if (ligar) tone(PINO_BUZZER, 2300); else noTone(PINO_BUZZER);
#else                                     // módulo buzzer ativo: basta ligar/desligar o pino
  digitalWrite(PINO_BUZZER, ligar ? HIGH : LOW);
#endif
}

void atualizarBuzzer() {
  uint32_t agora = millis();
  if (agora < testeAte) { if (!buzzerLigado) buzzer(true); return; }           // comando "testar"
  bool tocar = emAlerta && dedoPresente && agora >= silenciadoAte;
  if (!tocar) { if (buzzerLigado) buzzer(false); return; }
  if (agora - ultimoBipe >= BIPE_MS) { ultimoBipe = agora; buzzer(!buzzerLigado); }  // bipes, sem delay()
}

// ============================ alarmes =======================================
void avaliarLimites() {
  String motivo = "";
  if (spo2Medio && spo2Medio < spo2Min) motivo = "SpO2 baixa";
  else if (bpmMedio && bpmMedio < bpmMin) motivo = "BPM baixo";
  else if (bpmMedio && bpmMedio > bpmMax) motivo = "BPM alto";

  if (motivo.length()) foraDaFaixa++; else foraDaFaixa = 0;

  if (!emAlerta && foraDaFaixa >= LEITURAS_ALERTA) {
    emAlerta = true; motivoAlerta = motivo;
    publicar(T_ALERTA, "{\"tipo\":\"" + motivo + "\",\"bpm\":" + bpmMedio + ",\"spo2\":" + spo2Medio +
                       ",\"hora\":\"" + horaTexto() + "\"}", false, 1);
  } else if (emAlerta && foraDaFaixa == 0) {
    emAlerta = false; silenciadoAte = 0;
    publicar(T_ALERTA, "{\"tipo\":\"normalizado\",\"bpm\":" + String(bpmMedio) + ",\"spo2\":" + spo2Medio +
                       ",\"hora\":\"" + horaTexto() + "\"}", false, 1);
  }
}

// ============================ sensor ========================================
void processarJanela() {
  int32_t spo2, bpm; int8_t spo2Ok, bpmOk;
  maxim_heart_rate_and_oxygen_saturation(bufIR, JANELA, bufRed, &spo2, &spo2Ok, &bpm, &bpmOk);
  if (bpmOk && spo2Ok && bpm >= 30 && bpm <= 220 && spo2 >= 70 && spo2 <= 100) {  // ignora leituras inválidas
    histBpm[nHist % 4] = bpm; histSpo2[nHist % 4] = spo2; nHist++;
    int n = min(nHist, 4), sb = 0, ss = 0;
    for (int i = 0; i < n; i++) { sb += histBpm[i]; ss += histSpo2[i]; }
    bpmMedio = sb / n; spo2Medio = ss / n;
    avaliarLimites();
  }
  // desloca a janela: descarta as 25 mais antigas, mantém as 75 mais novas
  memmove(bufIR,  bufIR  + PASSO, (JANELA - PASSO) * sizeof(uint32_t));
  memmove(bufRed, bufRed + PASSO, (JANELA - PASSO) * sizeof(uint32_t));
  nAmostras = JANELA - PASSO;
}

void lerSensor() {
  if (digitalRead(PINO_INT) == LOW) sensor.getINT1();   // limpa o aviso de "dados prontos"
  sensor.check();                                       // traz as amostras novas da FIFO
  while (sensor.available()) {
    uint32_t red = sensor.getFIFORed(), ir = sensor.getFIFOIR();
    sensor.nextSample();
    bool temDedo = ir >= LIMIAR_DEDO;
    if (temDedo && !dedoPresente) {                     // evento: dedo acabou de ser detectado
      momentoDedo = millis(); eventoDedoPendente = true;
    }
    if (!temDedo) {                                     // sem dedo: descarta tudo, sem alarme
      if (dedoPresente) { nAmostras = 0; nHist = 0; bpmMedio = spo2Medio = 0; foraDaFaixa = 0; emAlerta = false; }
      dedoPresente = false;
      continue;
    }
    dedoPresente = true;
    bufRed[nAmostras] = red; bufIR[nAmostras] = ir; nAmostras++;
    if (nAmostras == JANELA) processarJanela();
  }
}

// ============================ MQTT ==========================================
void aoReceber(String &topico, String &carga) {        // callback: só guarda o comando
  cmd.pendente = true; cmd.topico = topico; cmd.carga = carga; cmd.chegada = millis();
}

void executarComando() {
  if (!cmd.pendente) return;
  cmd.pendente = false;
  String c = cmd.carga; c.trim();

  if (cmd.topico == T_BUZZER) {
    String id = ""; int p = c.indexOf(':');
    if (p >= 0) { id = c.substring(p + 1); c = c.substring(0, p); }
    if (c == "testar")         { testeAte = millis() + TESTE_MS; buzzer(true); ack(id, "testar", "buzzer", cmd.chegada); }
    else if (c == "silenciar") { silenciadoAte = millis() + SILENCIO_MS; buzzer(false); ack(id, "silenciar", "buzzer", cmd.chegada); }
  } else if (cmd.topico == T_DISPLAY) {
    String id = ""; int p = c.indexOf('|');
    if (p >= 0) { id = c.substring(0, p); c = c.substring(p + 1); }
    msgRemota = c.substring(0, 21); msgRemotaAte = millis() + MSG_DISPLAY_MS;
    desenharTela();                                     // o texto aparece no OLED já aqui
    ack(id, "display", "oled", cmd.chegada);
  } else if (cmd.topico == T_LIMITES) {
    int a = numeroDoJson(c, "bpmMin", bpmMin), b = numeroDoJson(c, "bpmMax", bpmMax), s = numeroDoJson(c, "spo2Min", spo2Min);
    if (a >= 30 && b <= 220 && a < b && s >= 70 && s <= 100) {   // valida antes de aplicar
      bpmMin = a; bpmMax = b; spo2Min = s;
      memoria.putInt("bpmMin", a); memoria.putInt("bpmMax", b); memoria.putInt("spo2Min", s);
      ack("", "limites", "config", cmd.chegada);
    }
  } else if (cmd.topico == T_PING) {
    ack(c, "ping", "rede", cmd.chegada);
  }
}

void conectarMqtt() {
  String id = "cardiolink-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  mqtt.setWill(T_STATUS.c_str(), "offline", true, 1);   // Last Will: o broker avisa se cair
  if (mqtt.connect(id.c_str())) {
    publicar(T_STATUS, "online", true, 1);
    mqtt.subscribe(T_BUZZER, 1);  mqtt.subscribe(T_DISPLAY, 1);
    mqtt.subscribe(T_LIMITES, 1); mqtt.subscribe(T_PING, 1);
    Serial.println("MQTT conectado em " MQTT_BROKER);
  } else {
    Serial.printf("MQTT falhou (erro %d)\n", mqtt.lastError());
  }
}

void manterConexoes() {
  uint32_t agora = millis();
  if (WiFi.status() != WL_CONNECTED) {
    if (agora - ultimaTentativaWifi >= RECONEXAO_MS) { ultimaTentativaWifi = agora; WiFi.reconnect(); }
    return;                                             // sem Wi-Fi: o monitoramento local continua
  }
  if (!mqtt.connected() && agora - ultimaTentativaMqtt >= RECONEXAO_MS) {
    ultimaTentativaMqtt = agora; conectarMqtt();
  }
  mqtt.loop();                                          // recebe mensagens e mantém o keep-alive
}

// ============================ setup / loop ==================================
void falha(const char *msg) {
  Serial.println(msg);
  tela.clearDisplay(); tela.setTextSize(1); tela.setTextColor(SSD1306_WHITE);
  tela.setCursor(0, 0); tela.print(msg); tela.display();
  while (true) delay(1000);
}

void setup() {
  Serial.begin(115200);
  pinMode(PINO_BUZZER, OUTPUT); digitalWrite(PINO_BUZZER, LOW);   // buzzer começa desligado
#ifdef PINO_LED_ALERTA
  pinMode(PINO_LED_ALERTA, OUTPUT); digitalWrite(PINO_LED_ALERTA, LOW);
#endif
  pinMode(PINO_INT, INPUT_PULLUP);                                // INT é dreno aberto
  Wire.begin(PINO_SDA, PINO_SCL);

  if (!tela.begin(SSD1306_SWITCHCAPVCC, 0x3C)) { Serial.println("OLED (0x3C) nao encontrado"); while (true) delay(1000); }
  if (!sensor.begin(Wire, I2C_SPEED_FAST)) falha("MAX30102 (0x57) nao encontrado");
  // brilho 60, média de 4, modo 2 (vermelho+IR), 100 amostras/s, pulso 411 us, faixa 4096
  sensor.setup(60, 4, 2, 100, 411, 4096);
  sensor.enableDATARDY();                                          // INT avisa quando há dados

  memoria.begin("cardiolink", false);
  bpmMin = memoria.getInt("bpmMin", 50); bpmMax = memoria.getInt("bpmMax", 120); spo2Min = memoria.getInt("spo2Min", 92);

  String b = TOPICO_BASE;
  T_BPM = b + "/bpm"; T_SPO2 = b + "/spo2"; T_ALERTA = b + "/alerta"; T_STATUS = b + "/status";
  T_EVENTO = b + "/evento"; T_ACK = b + "/ack"; T_BUZZER = b + "/buzzer"; T_DISPLAY = b + "/display";
  T_LIMITES = b + "/limites"; T_PING = b + "/ping";

  WiFi.mode(WIFI_STA);
#ifdef WIFI_CANAL
  WiFi.begin(WIFI_SSID, WIFI_SENHA, WIFI_CANAL);                // Wokwi-GUEST usa o canal 6
#else
  WiFi.begin(WIFI_SSID, WIFI_SENHA);
#endif
  configTime(-3 * 3600, 0, "pool.ntp.org", "a.st1.ntp.br");      // horário de Brasília
  mqtt.begin(MQTT_BROKER, MQTT_PORTA, rede);
  mqtt.setKeepAlive(10);                                           // queda detectada em ~15 s
  mqtt.setTimeout(1000);
  mqtt.onMessage(aoReceber);
  desenharTela();
}

void loop() {
  lerSensor();
  manterConexoes();
  executarComando();

  if (eventoDedoPendente && mqtt.connected()) {        // sensor -> MQTT (medição de tempo)
    eventoDedoPendente = false;
    publicar(T_EVENTO, "{\"tipo\":\"dedo\",\"atraso_ms\":" + String(millis() - momentoDedo) +
                       ",\"t\":" + u64(agoraEpochMs()) + "}", false, 1);
  }
  if (dedoPresente && bpmMedio && millis() - ultimaPub >= INTERVALO_PUB) {
    ultimaPub = millis();
    publicar(T_BPM, String(bpmMedio)); publicar(T_SPO2, String(spo2Medio));
  }
  atualizarBuzzer();
  if (millis() - ultimaTela >= 250) { ultimaTela = millis(); desenharTela(); }
}
