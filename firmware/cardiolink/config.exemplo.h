// ============================================================================
// CardioLink - configuração da rede e do broker MQTT
// COPIE este arquivo com o nome "config.h" (na mesma pasta) e preencha.
// O arquivo config.h NÃO vai para o GitHub (está no .gitignore), porque
// contém a senha do Wi-Fi.
// ============================================================================
#pragma once

// Rede Wi-Fi (o ESP32 só funciona em redes de 2,4 GHz)
#define WIFI_SSID      "NOME_DA_SUA_REDE"
#define WIFI_SENHA     "SENHA_DA_SUA_REDE"

// Broker MQTT público usado nos testes (não precisa de cadastro)
#define MQTT_BROKER    "broker.hivemq.com"
#define MQTT_PORTA     1883

// Prefixo de todos os tópicos. Troque "paciente1" se houver mais de um
// aparelho. Como o broker é público, use um nome pouco comum.
#define TOPICO_BASE    "cardiolink/paciente1"

// Só para o simulador Wokwi (deixe comentado na placa de verdade):
// #define WIFI_CANAL       6     // a rede Wokwi-GUEST usa o canal 6
// #define BUZZER_PASSIVO         // o buzzer do Wokwi precisa de frequência (tone)
// #define PINO_LED_ALERTA  26    // LED que acende junto com o buzzer
