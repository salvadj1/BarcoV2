#include "Utilidades.h"
#include "GPS_Neo_6M.h"
#include "ADXL345_Module.h"
#include "GY273_Module.h"
#include "ESCMotor.h"
#include "TimonSistema.h"
#include "Servos.h"
#include "ESPNow_Barco.h"
#include "Viajes_Logica.h"
#include <Wire.h>
#include <SPIFFS.h>
#include <WiFi.h>
#include <esp_now.h>

#define TELEMETRIA_INTERVAL  200   // 5 Hz
#define GY273_INTERVAL        50   // 20 Hz
#define ADXL_INTERVAL         20   // 50 Hz
#define TIMON_INTERVAL        20   // 50 Hz

void setup() {
    SetupUtilidades();

    // SPIFFS primero — todos los modulos que leen/escriben archivos lo necesitan
    if (!SPIFFS.begin(true)) {
        Serial.println("SPIFFS: error al montar - formateando...");
        SPIFFS.format();
        SPIFFS.begin(true);
    }
    Serial.println("SPIFFS OK");

    Wire.begin(21, 22);

    SetupESC();            // ESC / motor
    SetupTimon();          // Servo timon + carga trim/invert desde SPIFFS
    SetupCebos();          // Servos de cebo 1 y 2

    SetupGPS();
    loadParamsViaje();     // carga distProximidad y pausaMotor
    SetupADXL345();
    SetupGY273();
    SetupESPNowBarco();

    Serial.println("BARCO listo");
}

void loop() {
    LoopGPS();

    // ADXL345 a 50 Hz — antes del GY273 para que el tilt este actualizado
    if (timer_lectura_ADXL345.listo(ADXL_INTERVAL)) {
        LoopADXL345();
    }

    // GY273 a 20 Hz
    if (timer_lectura_GY273.listo(GY273_INTERVAL)) {
        LoopGY273();
    }

    // Timon a 50 Hz fijo
    if (timer_log_Procesarservos.listo(TIMON_INTERVAL)) {
        updateTimon();
    }

    // Log GY273 cada 1 segundo
    if (timer_log_GY273.listo(1000)) {
        Serial.printf("[GY273] heading=%.1f  valid=%s  calibOK=%s  tilt=%s\n",
            (float)currentCourse,
            courseValid  ? "SI" : "NO",
            gy273CalibOK ? "SI" : "NO",
            adxlOK       ? "SI" : "NO"
        );
    }

    // Telemetria a 5 Hz
    if (timer_log_Servos.listo(TELEMETRIA_INTERVAL)) {
        EnviarTelemetria();
    }
}
