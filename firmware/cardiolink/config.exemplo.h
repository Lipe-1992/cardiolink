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
