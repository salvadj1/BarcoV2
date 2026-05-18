#include "HW040Encoder.h"

// ─── CONFIGURACIÓN ───────────────────────────────────
#define ENCODER_CLK   18
#define ENCODER_DT    19
#define ENCODER_SW    21

#define STEPS_PER_REV 30
#define DEBOUNCE_MS   50

// ─── ESTADO GLOBAL ───────────────────────────────────
static volatile int32_t encoderSteps = 0;
static volatile int8_t  accumulator  = 0;
static volatile uint8_t lastState     = 0;
static volatile bool    buttonPressed = false;
static volatile uint32_t lastDebounce = 0;

// ─── TABLA DE ESTADOS ────────────────────────────────
static const int8_t stateTable[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

// ─── ISR ENCODER ─────────────────────────────────────
static void IRAM_ATTR isrEncoder()
{
    uint8_t clk = digitalRead(ENCODER_CLK);
    uint8_t dt  = digitalRead(ENCODER_DT);

    uint8_t newState = (clk << 1) | dt;

    accumulator += stateTable[(lastState << 2) | newState];
    lastState = newState;

    if (accumulator >= 2) {
        encoderSteps++;
        accumulator = 0;
    }
    if (accumulator <= -2) {
        encoderSteps--;
        accumulator = 0;
    }
}

// ─── ISR BOTÓN ───────────────────────────────────────
static void IRAM_ATTR isrButton()
{
    uint32_t now = millis();
    if ((now - lastDebounce) > DEBOUNCE_MS) {
        buttonPressed = true;
        lastDebounce = now;
    }
}

// ─── SETUP ───────────────────────────────────────────
void setupHW040Encoder()
{
    pinMode(ENCODER_CLK, INPUT_PULLUP);
    pinMode(ENCODER_DT,  INPUT_PULLUP);
    pinMode(ENCODER_SW,  INPUT_PULLUP);

    lastState = (digitalRead(ENCODER_CLK) << 1) | digitalRead(ENCODER_DT);

    attachInterrupt(digitalPinToInterrupt(ENCODER_CLK), isrEncoder, CHANGE);
    attachInterrupt(digitalPinToInterrupt(ENCODER_DT),  isrEncoder, CHANGE);
    attachInterrupt(digitalPinToInterrupt(ENCODER_SW),  isrButton,  FALLING);
}

// ─── LOOP (vacío, pero reservado para expansión) ────
void loopHW040Encoder()
{
    // actualmente no requiere polling
}

// ─── API ─────────────────────────────────────────────
float encoderGetDegrees()
{
    int32_t steps = encoderSteps % STEPS_PER_REV;
    if (steps < 0) steps += STEPS_PER_REV;

    return (steps * 360.0f) / STEPS_PER_REV;
}

int32_t encoderGetSteps()
{
    return encoderSteps;
}

void encoderReset()
{
    encoderSteps = 0;
}

bool encoderButtonPressed()
{
    if (buttonPressed) {
        buttonPressed = false;
        return true;
    }
    return false;
}