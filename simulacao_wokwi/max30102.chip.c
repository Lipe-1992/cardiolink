// ============================================================================
// MAX30102 simulado para o Wokwi (Chips API) - CardioLink
//
// O Wokwi não tem o MAX30102 na lista de peças. Este "chip" responde no
// barramento I2C (endereço 0x57) como o sensor real responde à biblioteca da
// SparkFun: ID do chip (0x15), registradores de configuração e a FIFO de
// amostras (3 bytes de luz vermelha + 3 bytes de infravermelho por amostra).
//
// Ele gera um sinal de fotopletismografia (PPG) de 25 amostras/s, a mesma
// taxa do firmware (100 amostras/s com média de 4), a partir de 3 controles
// que aparecem ao clicar no chip durante a simulação:
//   - BPM ........ frequência do pulso
//   - SpO2 ....... saturação desejada (ajusta a razão vermelho/IR)
//   - Dedo ....... 1 = dedo no sensor, 0 = sensor descoberto (IR baixo)
// O ESP32 calcula BPM e SpO2 com o mesmo algoritmo usado no sensor real.
// ============================================================================
#include "wokwi-api.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define ENDERECO    0x57
#define REG_INT1    0x00
#define REG_WR_PTR  0x04
#define REG_OVF     0x05
#define REG_RD_PTR  0x06
#define REG_FIFO    0x07
#define REG_MODE    0x09
#define REG_REV     0xFE
#define REG_PARTID  0xFF
#define FIFO_TAM    32
#define AMOSTRA_US  40000      // 25 amostras por segundo

typedef struct {
  uint8_t  regs[256];
  uint32_t fifo_red[FIFO_TAM], fifo_ir[FIFO_TAM];
  uint8_t  wr, rd, ovf;        // ponteiros da FIFO (como no chip real)
  uint8_t  ponteiro;           // registrador atual do I2C
  bool     primeiro_byte;      // 1º byte escrito = endereço do registrador
  uint8_t  byte_amostra;       // 0..5 dentro da amostra lida (R R R IR IR IR)
  double   fase;
  uint32_t ruido;
  uint32_t attr_bpm, attr_spo2, attr_dedo;
  pin_t    pino_int;
} chip_t;

static uint32_t aleatorio(chip_t *c) { c->ruido = c->ruido * 1103515245u + 12345u; return (c->ruido >> 16) & 0x7FFF; }

// razão R = (AC_vermelho/DC_vermelho)/(AC_IR/DC_IR) que o algoritmo da Maxim
// converte em SpO2 por SpO2 = -45,060 R² + 30,354 R + 94,845
static double razao_para(double spo2) {
  if (spo2 > 99.9) spo2 = 99.9;
  double d = 30.354 * 30.354 + 4.0 * 45.060 * (94.845 - spo2);
  if (d < 0) d = 0;
  return (30.354 + sqrt(d)) / (2.0 * 45.060);
}

static void nova_amostra(void *user_data) {
  chip_t *c = (chip_t *)user_data;
  double bpm  = attr_read_float(c->attr_bpm);
  double spo2 = attr_read_float(c->attr_spo2);
  bool   dedo = attr_read_float(c->attr_dedo) >= 0.5;

  c->fase += 2.0 * M_PI * (bpm / 60.0) * (AMOSTRA_US / 1e6);
  if (c->fase > 2.0 * M_PI) c->fase -= 2.0 * M_PI;
  // forma de onda de pulso: subida rápida (sístole) e descida lenta, com nó dicrótico
  double onda = sin(c->fase) + 0.35 * sin(2.0 * c->fase - 0.6) + 0.10 * sin(3.0 * c->fase - 1.2);

  uint32_t red, ir;
  if (dedo) {
    const double dc_ir = 120000.0, dc_red = 100000.0, ac_ir = 1800.0;
    double ac_red = razao_para(spo2) * ac_ir * dc_red / dc_ir;
    ir  = (uint32_t)(dc_ir  - ac_ir  * onda + (aleatorio(c) % 40) - 20);
    red = (uint32_t)(dc_red - ac_red * onda + (aleatorio(c) % 40) - 20);
  } else {                     // sem dedo: quase nenhuma luz refletida
    ir  = 1500 + aleatorio(c) % 300;
    red = 1200 + aleatorio(c) % 300;
  }
  c->fifo_red[c->wr] = red & 0x3FFFF;
  c->fifo_ir[c->wr]  = ir  & 0x3FFFF;
  c->wr = (c->wr + 1) % FIFO_TAM;
  if (c->wr == c->rd) {        // FIFO cheia: descarta a mais antiga (rollover)
    c->rd = (c->rd + 1) % FIFO_TAM;
    if (c->ovf < 31) c->ovf++;
  }
  c->regs[REG_INT1] |= 0x40;   // PPG_RDY: há dados novos
  pin_write(c->pino_int, LOW); // INT é ativo em nível baixo
}

static uint8_t ler_registrador(chip_t *c, uint8_t reg) {
  switch (reg) {
    case REG_WR_PTR: return c->wr;
    case REG_RD_PTR: return c->rd;
    case REG_OVF:    return c->ovf;
    case REG_PARTID: return 0x15;
    case REG_REV:    return 0x03;
    case REG_INT1: {           // ler o status limpa o aviso e solta o pino INT
      uint8_t v = c->regs[REG_INT1];
      c->regs[REG_INT1] = 0;
      pin_write(c->pino_int, HIGH);
      return v;
    }
    case REG_FIFO: {
      if (c->rd == c->wr) return 0;
      uint32_t v = (c->byte_amostra < 3) ? c->fifo_red[c->rd] : c->fifo_ir[c->rd];
      int k = c->byte_amostra % 3; // MSB primeiro
      uint8_t b = (uint8_t)(v >> (16 - 8 * k));
      if (++c->byte_amostra == 6) { c->byte_amostra = 0; c->rd = (c->rd + 1) % FIFO_TAM; }
      return b;
    }
    default: return c->regs[reg];
  }
}

static void escrever_registrador(chip_t *c, uint8_t reg, uint8_t v) {
  switch (reg) {
    case REG_WR_PTR: c->wr = v % FIFO_TAM; break;
    case REG_RD_PTR: c->rd = v % FIFO_TAM; c->byte_amostra = 0; break;
    case REG_OVF:    c->ovf = v; break;
    case REG_MODE:   c->regs[REG_MODE] = v & ~0x40; break;   // reset termina na hora
    default:         c->regs[reg] = v;
  }
}

static bool ao_conectar(void *user_data, uint32_t address, bool leitura) {
  chip_t *c = (chip_t *)user_data;
  if (!leitura) c->primeiro_byte = true;
  return true;
}

static uint8_t ao_ler(void *user_data) {
  chip_t *c = (chip_t *)user_data;
  uint8_t v = ler_registrador(c, c->ponteiro);
  if (c->ponteiro != REG_FIFO) c->ponteiro++;   // a FIFO não avança o endereço
  return v;
}

static bool ao_escrever(void *user_data, uint8_t data) {
  chip_t *c = (chip_t *)user_data;
  if (c->primeiro_byte) { c->ponteiro = data; c->primeiro_byte = false; c->byte_amostra = 0; }
  else { escrever_registrador(c, c->ponteiro, data); c->ponteiro++; }
  return true;
}

static void ao_desconectar(void *user_data) {}

void chip_init(void) {
  chip_t *c = calloc(1, sizeof(chip_t));
  c->ruido = 12345;
  c->attr_bpm  = attr_init_float("bpm", 75.0);
  c->attr_spo2 = attr_init_float("spo2", 97.0);
  c->attr_dedo = attr_init_float("dedo", 1.0);
  c->pino_int = pin_init("INT", OUTPUT_HIGH);

  const i2c_config_t i2c = {
    .user_data = c, .address = ENDERECO,
    .scl = pin_init("SCL", INPUT), .sda = pin_init("SDA", INPUT),
    .connect = ao_conectar, .read = ao_ler, .write = ao_escrever, .disconnect = ao_desconectar,
  };
  i2c_init(&i2c);

  const timer_config_t t = { .callback = nova_amostra, .user_data = c };
  uint32_t timer = timer_init(&t);
  timer_start(timer, AMOSTRA_US, true);
  printf("MAX30102 simulado pronto (I2C 0x57)\n");
}
