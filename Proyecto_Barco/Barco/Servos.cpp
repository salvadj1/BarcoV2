#include "Servos.h"

#include "GPS_Neo_6M.h"
#include <SPIFFS.h>

// ---------- SERVOS / ESC ----------
Servo escMotor;
Servo servoTimon;
Servo servoCebo1;
Servo servoCebo2;

bool cebo1Abierto    = false;
bool cebo2Abierto    = false;
bool cebo1Disparado  = false;
bool cebo2Disparado  = false;

double targetBearing = 0;

// ---------- CONTROL MOTOR ----------
int  throttleMax  = 50;
int  throttleMin  = 6;    // velocidad minima durante freno progresivo
bool motorRunning = false;
bool modoManual   = false;
int  joySteer     = 0;
float trimTimon   = 0.0f;  // offset de alineacion en grados (resolucion 0.1°), guardado en SPIFFS
bool  invertirTimon = false; // invierte eje del timon, guardado en SPIFFS

// ---------- SPIFFS: TRIM ----------
#define TRIM_FILE "/trim.txt"

void loadTrim() {
    if (SPIFFS.exists(TRIM_FILE)) {
        File f = SPIFFS.open(TRIM_FILE, FILE_READ);
        if (f) {
            trimTimon = constrain(f.readString().toFloat(), -15.0f, 15.0f);
            f.close();
            Serial.printf("Trim cargado: %.1f\n", trimTimon);
        }
    }
    if (SPIFFS.exists("/invert.dat")) {
        File f = SPIFFS.open("/invert.dat", FILE_READ);
        if (f) { invertirTimon = f.readString().toInt(); f.close(); }
        Serial.printf("Inversion timon: %d\n", invertirTimon);
    }
}

void saveInvert() {
    File f = SPIFFS.open("/invert.dat", FILE_WRITE);
    if (!f) return;
    f.print(invertirTimon ? 1 : 0);
    f.close();
}

void saveTrim() {
    File f = SPIFFS.open(TRIM_FILE, FILE_WRITE);
    if (!f) return;
    f.print(trimTimon, 1);
    f.close();
}

// ---------- CALCULO DE RUMBO HACIA UN DESTINO ----------
double calcBearing(double lat1, double lng1, double lat2, double lng2) {
    double dLng = radians(lng2 - lng1);
    double y = sin(dLng) * cos(radians(lat2));
    double x = cos(radians(lat1)) * sin(radians(lat2)) -
               sin(radians(lat1)) * cos(radians(lat2)) * cos(dLng);
    return fmod(degrees(atan2(y, x)) + 360.0, 360.0);
}

// ---------- CONTROL TIMON ----------
// Proporcional puro + zona muerta
// Rate limiting diferente segun modo: manual rapido, autonomo lento y preciso

int currentTimonUs = 1500;   // posicion actual servo - exportada para telemetria correcta

// Parametros
static const double Kp           = 0.40;  // proporcional
static const double ZONA_MUERTA  = 3.0;   // grados - no corregir si error < 3deg
static const int    maxStepManual = 22;   // ~2 grados/ciclo en manual
static const int    maxStepAuto   = 8;    // ~0.7 grados/ciclo en autonomo - muy suave

void updateTimon() {
    int targetUs;
    int maxStep;

    // --- MODO MANUAL ---
    if (modoManual) {
        float trimEfectivo = invertirTimon ? -trimTimon : trimTimon;
        float steer = invertirTimon ? -(float)joySteer : (float)joySteer;
        float correccion = constrain(steer * TIMON_MAX / 100.0f + trimEfectivo,
                                     -(float)TIMON_MAX, (float)TIMON_MAX);
        targetUs = 1500 + (int)(correccion * 11.1f);
        maxStep  = maxStepManual;
    }
    // --- IDLE: sin motor o sin rumbo ---
    else if (!motorRunning || !courseValid) {
        float trimEfectivo = invertirTimon ? -trimTimon : trimTimon;
        targetUs = 1500 + (int)(trimEfectivo * 11.1f);
        maxStep  = maxStepManual;
    }
    // --- AUTONOMO: proporcional puro con zona muerta ---
    else {
        double error = targetBearing - currentCourse;
        while (error >  180) error -= 360;
        while (error < -180) error += 360;
        if (invertirTimon) error = -error;

        float trimEfectivo = invertirTimon ? -trimTimon : trimTimon;
        float correccion;

        if (fabs(error) < ZONA_MUERTA) {
            // Dentro de zona muerta: solo trim, no corregir
            correccion = trimEfectivo;
        } else {
            correccion = constrain((float)(Kp * error) + trimEfectivo,
                                   -(float)TIMON_MAX, (float)TIMON_MAX);
        }

        targetUs = 1500 + (int)(correccion * 11.1f);
        maxStep  = maxStepAuto;
    }

    // Rate limiting - velocidad segun modo
    targetUs = constrain(targetUs, 1100, 1900);
    int diff = targetUs - currentTimonUs;
    if (abs(diff) > maxStep)
        diff = (diff > 0) ? maxStep : -maxStep;
    currentTimonUs = constrain(currentTimonUs + diff, 1100, 1900);
    servoTimon.writeMicroseconds(currentTimonUs);
}

// ---------- CONTROL CEBO ----------
void setCebo1(bool abrir) {
    cebo1Abierto = abrir;
    servoCebo1.write(abrir ? CEBO_ABIERTO : CEBO_CERRADO);
}
void setCebo2(bool abrir) {
    cebo2Abierto = abrir;
    servoCebo2.write(abrir ? CEBO_ABIERTO : CEBO_CERRADO);
}

// ---------- MOTOR ----------
int pctToUs(int pct) {
    return ESC_STOP + (int)((ESC_MAX - ESC_STOP) * pct / 100.0);
}
int motorPctActual = 0;   // velocidad real actual del motor 0-100%

void setMotorPct(int pct) {
    pct = constrain(pct, 0, 100);
    motorPctActual = pct;
    escMotor.writeMicroseconds(pctToUs(pct));
}

void SetupServos() {
    escMotor.attach(PIN_ESC, 1000, 1900);
    servoTimon.attach(PIN_TIMON, 500, 2500);
    servoCebo1.attach(PIN_CEBO1, 500, 2500);
    servoCebo2.attach(PIN_CEBO2, 500, 2500);

    escMotor.writeMicroseconds(ESC_STOP);
    servoTimon.write(TIMON_CENTER);
    servoCebo1.write(CEBO_CERRADO);
    servoCebo2.write(CEBO_CERRADO);

    // SPIFFS ya montado desde Barco.ino
    loadTrim();    // cargar trim e invert guardados en SPIFFS
}
