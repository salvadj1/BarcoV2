// TimonSistema.h
// Control del servo de timon: proporcional puro + zona muerta + trim + rate limiting
// Wire-up: PIN_TIMON (GPIO 26), rango 500-2500 µs
// Depende de GY273_Module (currentCourse, courseValid)

#ifndef _TIMONSISTEMA_h
#define _TIMONSISTEMA_h

#include <Arduino.h>
#include <ESP32Servo.h>
#include <SPIFFS.h>
#include "GY273_Module.h"   // currentCourse, courseValid

extern Servo servoTimon;

// ---------- PIN ----------
#define PIN_TIMON   26

// ---------- LIMITES SERVO ----------
#define TIMON_CENTER  90
#define TIMON_MAX     35   // grados maximos de desviacion

// ---------- ESTADO EXPORTADO ----------
extern double targetBearing;    // rumbo objetivo (0-360°), fijado por Viajes_Logica
extern bool   modoManual;       // true cuando el joystick esta activo
extern int    joySteer;         // objetivo de angulo del timon (-100 a 100)
extern float  trimTimon;        // offset de alineacion en grados, resolucion 0.1° (-15 a +15)
extern bool   invertirTimon;    // invierte el eje del timon (persistido en SPIFFS)
extern int    currentTimonUs;   // posicion real actual del servo en microsegundos

// ---------- FUNCIONES ----------
void SetupTimon();
void updateTimon();

void saveTrim();
void loadTrim();
void saveInvert();

double calcBearing(double lat1, double lng1, double lat2, double lng2);

#endif
