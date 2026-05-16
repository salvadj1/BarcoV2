// Servos.h

#ifndef _SERVOS_h
#define _SERVOS_h

#include <Arduino.h>
#include <ESP32Servo.h>
#include "GY273_Module.h"   // currentCourse y courseValid vienen del GY273

extern Servo servoTimon;

// ---------- PINES ----------
#define PIN_ESC    25
#define PIN_TIMON  26
#define PIN_CEBO1  27
#define PIN_CEBO2  12

// Configuracion ESC (microsegundos)
#define ESC_STOP    1000
#define ESC_MAX     1900

// Servo timon
#define TIMON_CENTER  90
#define TIMON_MAX     35   // grados max de desviacion

// Servo cebo (angulos)
#define CEBO_CERRADO  0
#define CEBO_ABIERTO  90


extern bool cebo1Abierto;
extern bool cebo2Abierto;
extern bool cebo1Disparado;
extern bool cebo2Disparado;

extern double targetBearing;

extern int  throttleMax;
extern int  throttleMin;  // velocidad minima durante freno progresivo (0-50), default 6
extern bool motorRunning;
extern int  motorPctActual;   // velocidad real actual del motor 0-100%
extern bool modoManual;    // true cuando el joystick esta activo
extern int  joySteer;      // -100 a 100, objetivo de angulo del timon (progresivo)
extern float trimTimon;    // offset de alineacion en grados con resolucion 0.1 (-15.0 a +15.0)
extern bool  invertirTimon; // invierte el eje del timon (guardado en SPIFFS)
extern int  currentTimonUs; // posicion real actual del servo timon en microsegundos

void setMotorPct(int pct);
double calcBearing(double lat1, double lng1, double lat2, double lng2);
void updateTimon();
void saveTrim();
void loadTrim();
void saveInvert();

void setCebo1(bool abrir);
void setCebo2(bool abrir);

void SetupServos();

#endif
