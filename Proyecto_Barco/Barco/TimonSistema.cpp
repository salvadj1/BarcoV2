// TimonSistema.cpp
// Control del servo de timon: proporcional puro + zona muerta + trim + rate limiting
// SPIFFS debe estar montado antes de llamar a SetupTimon()

#include "TimonSistema.h"
#include "ESCMotor.h"   // motorRunning

// ---------- OBJETO SERVO ----------
Servo servoTimon;

// ---------- VARIABLES EXPORTADAS ----------
double targetBearing  = 0;
bool   modoManual     = false;
int    joySteer       = 0;
float  trimTimon      = 0.0f;
bool   invertirTimon  = false;
int    currentTimonUs = 1500;

// ---------- SPIFFS ----------
#define TRIM_FILE    "/trim.txt"
#define INVERT_FILE  "/invert.dat"

void loadTrim() {
    if (SPIFFS.exists(TRIM_FILE)) {
        File f = SPIFFS.open(TRIM_FILE, FILE_READ);
        if (f) {
            trimTimon = constrain(f.readString().toFloat(), -15.0f, 15.0f);
            f.close();
            Serial.printf("Trim cargado: %.1f\n", trimTimon);
        }
    }
    if (SPIFFS.exists(INVERT_FILE)) {
        File f = SPIFFS.open(INVERT_FILE, FILE_READ);
        if (f) {
            invertirTimon = f.readString().toInt();
            f.close();
            Serial.printf("Inversion timon: %d\n", invertirTimon);
        }
    }
}

void saveTrim() {
    File f = SPIFFS.open(TRIM_FILE, FILE_WRITE);
    if (!f) return;
    f.print(trimTimon, 1);
    f.close();
}

void saveInvert() {
    File f = SPIFFS.open(INVERT_FILE, FILE_WRITE);
    if (!f) return;
    f.print(invertirTimon ? 1 : 0);
    f.close();
}

// ---------- CALCULO DE RUMBO ----------
double calcBearing(double lat1, double lng1, double lat2, double lng2) {
    double dLng = radians(lng2 - lng1);
    double y = sin(dLng) * cos(radians(lat2));
    double x = cos(radians(lat1)) * sin(radians(lat2)) -
               sin(radians(lat1)) * cos(radians(lat2)) * cos(dLng);
    return fmod(degrees(atan2(y, x)) + 360.0, 360.0);
}

// ---------- PARAMETROS DE CONTROL ----------
static const double Kp          = 0.40;
static const double ZONA_MUERTA = 3.0;   // grados
static const int    maxStepManual = 22;  // µs/ciclo en manual  (~2 grados/ciclo)
static const int    maxStepAuto   = 8;   // µs/ciclo en autonomo (~0.7 grados/ciclo)

// ---------- UPDATE TIMON (50 Hz) ----------
void updateTimon() {
    int targetUs;
    int maxStep;

    // --- MODO MANUAL ---
    if (modoManual) {
        float trimEfectivo = invertirTimon ? -trimTimon : trimTimon;
        float steer        = invertirTimon ? -(float)joySteer : (float)joySteer;
        float correccion   = constrain(steer * TIMON_MAX / 100.0f + trimEfectivo,
                                       -(float)TIMON_MAX, (float)TIMON_MAX);
        targetUs = 1500 + (int)(correccion * 11.1f);
        maxStep  = maxStepManual;
    }
    // --- IDLE: sin motor o sin rumbo valido ---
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
            correccion = trimEfectivo;
        } else {
            correccion = constrain((float)(Kp * error) + trimEfectivo,
                                   -(float)TIMON_MAX, (float)TIMON_MAX);
        }

        targetUs = 1500 + (int)(correccion * 11.1f);
        maxStep  = maxStepAuto;
    }

    // Rate limiting
    targetUs = constrain(targetUs, 1100, 1900);
    int diff = targetUs - currentTimonUs;
    if (abs(diff) > maxStep)
        diff = (diff > 0) ? maxStep : -maxStep;
    currentTimonUs = constrain(currentTimonUs + diff, 1100, 1900);
    servoTimon.writeMicroseconds(currentTimonUs);
}

// ---------- SETUP ----------
void SetupTimon() {
    servoTimon.attach(PIN_TIMON, 500, 2500);
    servoTimon.write(TIMON_CENTER);
    // SPIFFS ya debe estar montado (lo hace Barco.ino antes de llamar aqui)
    loadTrim();
}
