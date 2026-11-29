
#include <Wire.h>
#include "MAX30105.h"
#include "heartRate.h"
#include "spo2_algorithm.h"

// ==========================================
// CONFIGURAÇÕES
// ==========================================

#define SDA_PIN 21
#define SCL_PIN 22

MAX30105 sensor;

const uint32_t LIMIAR_DEDO = 50000;

const int TAM_BUFFER = 100;
const int PASSO_SPO2 = 25;

const int LIMITE_BPM_ALERTA = 100;

const unsigned long INTERVALO_SERIAL = 250;
const unsigned long TEMPO_BPM_VISIVEL = 5000;

// ==========================================
// VARIÁVEIS BPM
// ==========================================

float bpm = 0;
float mediaBPM = 0;

float historico[2] = {0};

byte indice = 0;
byte quantidade = 0;

unsigned long ultimoBatimento = 0;

// ==========================================
// VARIÁVEIS SPO2
// ==========================================

uint32_t bufferIR[TAM_BUFFER] = {0};
uint32_t bufferRed[TAM_BUFFER] = {0};

uint32_t tempIR[TAM_BUFFER];
uint32_t tempRed[TAM_BUFFER];

int posicaoBuffer = 0;
int amostrasBuffer = 0;
int novasAmostras = 0;

int32_t spo2 = 0;
int8_t spo2Valido = 0;

unsigned long ultimoSpO2Valido = 0;

// ==========================================
// CONTROLE
// ==========================================

bool dedoPresente = false;
bool estadoDedoAnterior = false;

unsigned long ultimaImpressao = 0;

// ==========================================
// LIMPAR LEITURAS
// ==========================================

void limparLeituras() {

  bpm = 0;
  mediaBPM = 0;

  ultimoBatimento = 0;

  indice = 0;
  quantidade = 0;

  for (int i = 0; i < 2; i++) {
    historico[i] = 0;
  }

  posicaoBuffer = 0;
  amostrasBuffer = 0;
  novasAmostras = 0;

  spo2 = 0;
  spo2Valido = 0;

  ultimoSpO2Valido = 0;
}

// ==========================================
// FILTRO BPM
// ==========================================

void adicionarBPM(float valor) {

  if (valor < 30 || valor > 220) {
    return;
  }

  historico[indice] = valor;

  indice = (indice + 1) % 2;

  if (quantidade < 2) {
    quantidade++;
  }

  float soma = 0;

  for (byte i = 0; i < quantidade; i++) {
    soma += historico[i];
  }

  mediaBPM = soma / quantidade;

  bpm = mediaBPM;
}

// ==========================================
// CÁLCULO SPO2
// ==========================================

void calcularSpO2() {

  for (int i = 0; i < TAM_BUFFER; i++) {

    int j = (posicaoBuffer + i) % TAM_BUFFER;

    tempIR[i] = bufferIR[j];
    tempRed[i] = bufferRed[j];
  }

  int32_t novoSpO2 = 0;
  int8_t novoSpO2Valido = 0;

  int32_t novoBPM = 0;
  int8_t novoBPMValido = 0;

  maxim_heart_rate_and_oxygen_saturation(
    tempIR,
    TAM_BUFFER,
    tempRed,
    &novoSpO2,
    &novoSpO2Valido,
    &novoBPM,
    &novoBPMValido
  );

  if (
    novoSpO2Valido == 1 &&
    novoSpO2 >= 70 &&
    novoSpO2 <= 100
  ) {

    spo2 = novoSpO2;
    spo2Valido = 1;

    ultimoSpO2Valido = millis();
  }
}

// ==========================================
// SETUP
// ==========================================

void setup() {

  Serial.begin(115200);

  delay(300);

  Wire.begin(SDA_PIN, SCL_PIN, 400000);

  if (!sensor.begin(Wire, I2C_SPEED_FAST)) {

    Serial.println("{\"erro\":\"sensor_nao_encontrado\"}");

    while (true) {
      delay(1000);
    }
  }

  sensor.setup(
    0x1F,
    4,
    2,
    100,
    411,
    4096
  );

  sensor.setPulseAmplitudeRed(0x1F);
  sensor.setPulseAmplitudeIR(0x1F);
  sensor.setPulseAmplitudeGreen(0);

  Serial.println("{\"status\":\"sensor_pronto\"}");
}

// ==========================================
// LOOP PRINCIPAL
// ==========================================

void loop() {

  sensor.check();

  while (sensor.available()) {

    uint32_t ir = sensor.getFIFOIR();
    uint32_t red = sensor.getFIFORed();

    dedoPresente = (ir >= LIMIAR_DEDO);

    // DETECÇÃO DO DEDO

    if (!dedoPresente) {

      if (estadoDedoAnterior) {
        limparLeituras();
      }

      estadoDedoAnterior = false;

      sensor.nextSample();

      continue;
    }

    estadoDedoAnterior = true;

    // BPM

    if (checkForBeat(ir)) {

      unsigned long agora = millis();

      if (ultimoBatimento != 0) {

        unsigned long intervalo =
          agora - ultimoBatimento;

        if (
          intervalo >= 273 &&
          intervalo <= 2000
        ) {

          float novoBPM =
            60000.0 / intervalo;

          adicionarBPM(novoBPM);
        }
      }

      ultimoBatimento = agora;
    }

    // BUFFER SPO2

    bufferIR[posicaoBuffer] = ir;
    bufferRed[posicaoBuffer] = red;

    posicaoBuffer =
      (posicaoBuffer + 1) % TAM_BUFFER;

    if (amostrasBuffer < TAM_BUFFER) {
      amostrasBuffer++;
    }

    novasAmostras++;

    if (
      amostrasBuffer == TAM_BUFFER &&
      novasAmostras >= PASSO_SPO2
    ) {

      calcularSpO2();

      novasAmostras = 0;
    }

    sensor.nextSample();
  }

  // ========================================
  // ENVIO SERIAL - SEM BPM_RECENTE
  // ========================================

  unsigned long agora = millis();

  if (agora - ultimaImpressao >= INTERVALO_SERIAL) {

    ultimaImpressao = agora;

    bool bpmValido =
      quantidade > 0 &&
      ultimoBatimento != 0 &&
      (agora - ultimoBatimento < TEMPO_BPM_VISIVEL);

    bool spo2Atual =
      spo2Valido == 1 &&
      ultimoSpO2Valido != 0 &&
      (agora - ultimoSpO2Valido < 2000);

    int bpmFinal = bpmValido
      ? (int)(bpm + 0.5)
      : 0;

    int spo2Final = spo2Atual
      ? spo2
      : 0;

    bool alerta =
      bpmValido &&
      bpmFinal > LIMITE_BPM_ALERTA;

    Serial.print("{\"bpm\":");
    Serial.print(bpmFinal);

    Serial.print(",\"spo2\":");
    Serial.print(spo2Final);

    Serial.print(",\"alerta\":");
    Serial.print(alerta ? "true" : "false");

    Serial.println("}");
  }
}
