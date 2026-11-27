// ============================================================================
// CardioLink - configuração para o SIMULADOR Wokwi
// A rede "Wokwi-GUEST" é a rede virtual do simulador (sem senha) e dá acesso
// real à internet, então o ESP32 simulado conversa com o broker HiveMQ de
// verdade. Não há senha aqui, por isso este arquivo pode ir para o GitHub.
// ============================================================================
#pragma once

#define WIFI_SSID      "Wokwi-GUEST"
#define WIFI_SENHA     ""
#define WIFI_CANAL     6             // a rede Wokwi-GUEST usa o canal 6 (conecta mais rápido)

#define MQTT_BROKER    "broker.hivemq.com"
#define MQTT_PORTA     1883
#define TOPICO_BASE    "cardiolink/paciente1"

#define BUZZER_PASSIVO               // o buzzer do Wokwi precisa de frequência (tone)
#define PINO_LED_ALERTA  26          // LED vermelho acende junto com o buzzer
