# ⚓ Barco Autónomo de Pesca — ESP32

Sistema completo de barco radiocontrolado autónomo basado en **dos ESP32** comunicados por **ESP-NOW**, con navegación GPS, brújula HMC5883L con compensación de tilt, acelerómetro ADXL345, control de servos y ESC, y una interfaz web embebida accesible desde cualquier móvil.

---

## Índice

1. [Visión general](#visión-general)
2. [Arquitectura del sistema](#arquitectura-del-sistema)
3. [Hardware y pines](#hardware-y-pines)
4. [Módulos del firmware — Barco](#módulos-del-firmware--barco)
5. [Módulos del firmware — Playa](#módulos-del-firmware--playa)
6. [Comunicación ESP-NOW](#comunicación-esp-now)
7. [Flujo de navegación autónoma](#flujo-de-navegación-autónoma)
8. [Interfaz web](#interfaz-web)
9. [Calibración de la brújula](#calibración-de-la-brújula)
10. [Persistencia SPIFFS](#persistencia-spiffs)
11. [Configuración inicial (MACs)](#configuración-inicial-macs)
12. [Dependencias y librerías](#dependencias-y-librerías)
13. [Análisis de fallos lógicos](#análisis-de-fallos-lógicos)

---

## Visión general

El proyecto consta de **dos unidades ESP32**:

| Unidad | Rol | Conectividad |
|--------|-----|--------------|
| **Barco** | Navegación, sensores, actuadores | Recibe comandos por ESP-NOW, envía telemetría |
| **Playa** | Interfaz de usuario, servidor web | SoftAP WiFi para el móvil + ESP-NOW al barco |

El usuario se conecta al AP WiFi del ESP32 de playa (`Barco_Solo_Para_Expertos`) desde su móvil y accede a `http://192.168.4.1`. Desde ahí controla el barco manualmente o lanza un viaje autónomo a los puntos de pesca previamente guardados.

---

## Arquitectura del sistema

```
┌─────────────────────────────────────────────┐
│              MÓVIL / NAVEGADOR              │
│         http://192.168.4.1 (WiFi AP)        │
└───────────────────┬─────────────────────────┘
                    │ HTTP
┌───────────────────▼─────────────────────────┐
│           ESP32 PLAYA                       │
│  ┌─────────────┐  ┌────────────────────┐   │
│  │  WebServer  │  │  DNSServer         │   │
│  │  (port 80)  │  │  (captive portal)  │   │
│  └─────────────┘  └────────────────────┘   │
│  ┌──────────────────────────────────────┐  │
│  │         ESP-NOW (WIFI_AP_STA)        │  │
│  └──────────────────────────────────────┘  │
└───────────────────┬─────────────────────────┘
                    │ ESP-NOW (250 bytes, ~1km alcance)
┌───────────────────▼─────────────────────────┐
│           ESP32 BARCO                       │
│  ┌──────────┐ ┌─────────┐ ┌─────────────┐  │
│  │ GPS NEO  │ │ GY273   │ │ ADXL345     │  │
│  │ 6M (UART)│ │ (I2C)   │ │ (I2C)       │  │
│  └──────────┘ └─────────┘ └─────────────┘  │
│  ┌──────────┐ ┌─────────┐ ┌─────────────┐  │
│  │ ESC Motor│ │ Timón   │ │ Cebos x2    │  │
│  │ (Servo)  │ │ (Servo) │ │ (Servo x2)  │  │
│  └──────────┘ └─────────┘ └─────────────┘  │
└─────────────────────────────────────────────┘
```

---

## Hardware y pines

### ESP32 Barco

#### Bus I2C — `Wire.begin(21, 22)`

| Señal | GPIO |
|-------|------|
| SDA   | 21   |
| SCL   | 22   |

#### Dispositivos I2C

| Módulo | Dirección | Función |
|--------|-----------|---------|
| **GY-273** (HMC5883L) | `0x1E` | Brújula magnética |
| **ADXL345** | `0x53` (SDO=3.3V) o `0x1D` (SDO=GND) | Acelerómetro (tilt) |

#### GPS — UART2 (Hardware Serial)

| Señal | GPIO |
|-------|------|
| GPS TX → ESP32 RX | 16 |
| GPS RX → ESP32 TX | 17 |

El GPS NEO-6M se configura por UBX a **115200 baud**, **10 Hz**, modo **Automotive**.

#### Servos y ESC

| Componente | GPIO | Rango PWM |
|------------|------|-----------|
| ESC Motor  | 25   | 1000–1900 µs |
| Servo Timón | 26  | 500–2500 µs |
| Servo Cebo 1 | 27 | 0–90° (cerrado/abierto) |
| Servo Cebo 2 | 12 | 0–90° (cerrado/abierto) |

**ESC**: `1000 µs` = parado, `1900 µs` = máxima potencia.  
**Timón**: `1500 µs` = centro. ±35° máximo = ±388 µs aprox. (11.1 µs/grado).

### ESP32 Playa

No tiene pines de sensores. Solo necesita alimentación y conexión WiFi interna.

---

## Módulos del firmware — Barco

### `Barco.ino` — Main loop

Orquesta los timers no bloqueantes para cada módulo:

| Tarea | Frecuencia |
|-------|-----------|
| GPS (`LoopGPS`) | Continuo (UART) |
| ADXL345 (`LoopADXL345`) | 50 Hz |
| GY273 (`LoopGY273`) | 20 Hz |
| Timón (`updateTimon`) | 50 Hz |
| Telemetría ESP-NOW | 5 Hz |
| Log GY273 Serial | 1 Hz |

El ADXL345 se procesa **antes** que el GY273 en cada ciclo para que la compensación de tilt esté siempre actualizada.

---

### `ADXL345_Module` — Acelerómetro

**Propósito**: Medir la inclinación del barco (pitch y roll) para compensar el efecto de las olas en la brújula.

**Configuración del sensor**:
- Rango: ±4g, full resolution
- Output rate: 100 Hz
- Conversión: 7.8 mg/LSB (`0.0078 g/LSB`)

**Filtro paso bajo** (alpha = 0.15):
```
ax_f = 0.15 * ax_raw + 0.85 * ax_f_anterior
```
Un alpha bajo reduce el ruido del motor a costa de mayor latencia. Es un buen compromiso para un barco.

**Montaje físico y remapeo de ejes**:

| Eje físico ADXL | Dirección en el barco | Variable exportada |
|-----------------|-----------------------|-------------------|
| Y | Adelante (proa) | `adxl_pitch` = `atan2(-ay, az)` |
| X | Lateral (babor/estribor) | `adxl_roll` = `atan2(ax, az)` |
| Z | Vertical | — |

Los ángulos se exportan en **radianes** y son consumidos por el módulo GY273.

---

### `GY273_Module` — Brújula HMC5883L

**Propósito**: Calcular el heading (rumbo) del barco con alta estabilidad.

**Pipeline de procesado**:

```
Lectura raw (x, y, z)
    ↓
Calibración (offset + escala)
    ↓
Compensación de tilt con datos del ADXL345
    ↓
Declinación magnética (+0.022 rad para Torrevieja, España)
    ↓
Filtro Kalman (suavizado angular)
    ↓
Promedio circular (ventana de 5 muestras)
    ↓
currentCourse (0–360°)
```

**Compensación de tilt** (cuando `adxlOK == true`):

Se aplica la matriz de rotación completa para deshacer el efecto de pitch y roll sobre los ejes magnéticos:
```cpp
float Xh = cx * cp + cy * sr * sp + cz * cr * sp;
float Yh =          cy * cr       + cz * sr;
rawH = atan2(Yh, Xh);
```
Donde `cp`, `sp` = cos/sin del pitch del ADXL, `cr`, `sr` = cos/sin del roll.

**Calibración** (ver sección dedicada más abajo): 500 muestras girando 360°, calcula offsets y factores de escala X/Y, guarda en SPIFFS.

**Modo continuo forzado**: Tras `mag.begin()`, se configuran directamente los registros I2C del HMC5883L para 75 Hz, 8 medias, ganancia 1 y modo continuo, ya que la librería Adafruit no siempre lo hace correctamente.

---

### `GPS_Neo_6M` — GPS u-blox NEO-6M

**Propósito**: Posición del barco con filtro de suavizado.

**Configuración UBX** enviada al arrancar:
1. Cambio de baudrate a 115200 (evita overflow a 10 Hz)
2. Tasa de actualización: 10 Hz
3. Modelo dinámico: Automotive (mejor filtrado en vehículo lento)

**Filtro media móvil**: ventana de **20 muestras** sobre latitud y longitud:
```
smoothLat = promedio(filterLat[0..19])
smoothLng = promedio(filterLng[0..19])
```
Esto reduce el salto GPS típico de ±2–3 m a décimas de metro.

---

### `Servos` — ESC, Timón y Cebos

**Control del timón** (`updateTimon`, 50 Hz):

Tres modos de operación:

| Modo | Descripción |
|------|-------------|
| **Manual** | El joystick envía `joySteer` (-100..+100). Ramp de ±22 µs/ciclo |
| **Idle** | Solo aplica trim. Ramp de ±22 µs/ciclo |
| **Autónomo** | Control proporcional puro Kp=0.40. Zona muerta ±3°. Ramp de ±8 µs/ciclo |

El **rate limiting diferenciado** (22 µs manual vs 8 µs autónomo) es fundamental: en autónomo el servo se mueve muy suavemente para no provocar zig-zag.

**Trim**: Offset de alineación persistente (±15°, resolución 0.1°). Se suma algebraicamente a la corrección calculada. Se invierte con el flag `invertirTimon`.

**Control del motor**:
- Escala lineal de 0–100% a 1000–1900 µs
- `throttleMin` (default 6%): velocidad mínima durante el freno progresivo para evitar apagado del motor
- `throttleMax` (default 50%): velocidad máxima de crucero

**Cebos**: Servo de 0° (cerrado) a 90° (abierto). Estado guardado en variables `cebo1Abierto` y `cebo2Abierto`.

---

### `Viajes_Logica` — Navegación Autónoma

**Máquina de estados**:

```
IDLE ──[CMD_START_TRIP]──► GOING_CEBO1
                                │
                      (dist ≤ distProximidad)
                                │
                           [Pausa]────► GOING_CEBO2
                                            │
                                  (dist ≤ distProximidad)
                                            │
                                       [Pausa]────► RETURNING
                                                        │
                                              (dist ≤ distProximidad)
                                                        │
                                                   [Pausa]────► ARRIVED
```

**Freno progresivo**: En los últimos **50 m** hacia cada destino, el throttle se reduce linealmente:
```
throttle = max(throttleMin, throttleMax * dist / 50.0)
```

**Pausa no bloqueante**: Al llegar a cada punto, el motor se detiene y el loop continúa normalmente. Cuando `millis() - pausaInicioMs >= pausaMotor * 1000`, se dispara la acción del siguiente estado.

**Historial de ruta**: Hasta 300 puntos. Solo se añade un punto si la distancia al anterior es ≥ 3 m **y** la velocidad es > 0.3 km/h, evitando acumulación de ruido GPS en parado.

**Estadísticas de viaje**: distancia total (haversine acumulada), velocidad máxima, velocidad media, tiempo total. Se guardan en SPIFFS al finalizar (`/viaje0.json`, con rotación a `/viaje1.json`).

---

### `ESPNow_Barco` — Recepción de Comandos

Registra un callback `onComandoRecibido` que despacha los 12 tipos de comando:

| CMD | Acción |
|-----|--------|
| `CMD_JOYSTICK` (0) | Control manual: throttle + steer. Solo en IDLE o ARRIVED |
| `CMD_GUARDAR_PUNTO` (1) | Guarda HOME, CEBO1 o CEBO2 en la posición GPS actual |
| `CMD_CEBO` (2) | Abre/cierra cebo 1 o 2 |
| `CMD_START_TRIP` (3) | Inicia viaje autónomo (requiere los 3 puntos válidos) |
| `CMD_STOP_TRIP` (4) | Aborta viaje, guarda historial si > 2 puntos |
| `CMD_THROTTLE` (5) | Cambia throttleMax (0–100%) |
| `CMD_TRIM` (6) | Ajusta trim del timón (resolución 0.1°) |
| `CMD_INVERT_TIMON` (7) | Invierte el eje del timón |
| `CMD_CALIB_GY273` (8) | Inicia calibración de brújula |
| `CMD_PROXIMIDAD` (9) | Radio de llegada en metros (1–30 m) |
| `CMD_PAUSA` (10) | Segundos de pausa en cada punto (0–30 s) |
| `CMD_THROTTLE_MIN` (11) | Velocidad mínima en freno progresivo (0–50%) |

**Telemetría enviada** (5 Hz): struct `TelemetriaBarco` con posición, velocidad, rumbo, estado de navegación, estadísticas, puntos guardados, estado de cebos, parámetros del timón y datos de calibración.

---

### `Utilidades` — Timer no bloqueante

Clase `Timer` con método `listo(intervalo)`:

```cpp
if (timer_lectura_ADXL345.listo(20)) {  // cada 20ms = 50Hz
    LoopADXL345();
}
```

Parámetro opcional `maxReps` para ejecutar solo N veces.

---

## Módulos del firmware — Playa

### `Playa.ino`

Setup: WiFi AP+STA → ESP-NOW → Servidor Web.  
Loop: solo `LoopServidorWeb()` (DNS + HTTP).

### `Wifi_Config`

Configura el ESP32 en modo `WIFI_AP_STA`:
- **SoftAP**: SSID `Barco_Solo_Para_Expertos`, IP `192.168.4.1`
- **STA**: necesario para que ESP-NOW funcione simultáneamente con el SoftAP

### `ESPNow_Playa`

- Recibe telemetría del barco (callback `onTelemetriaRecibida`)
- Detecta pérdida de enlace: si no llega telemetría en **3 segundos**, `linkOk = false`
- Envía comandos `ComandoPlaya` al barco con `EnviarComando()`

### `Servidor_Web`

Servidor HTTP en puerto 80 con captive portal (DNS wildcard). Rutas principales:

| Ruta | Método | Descripción |
|------|--------|-------------|
| `/` | GET | Interfaz principal (HTML embebido en Flash) |
| `/data` | GET | JSON con toda la telemetría (polling 5 Hz) |
| `/save?p=home\|cebo1\|cebo2` | GET | Guardar punto en posición actual del barco |
| `/startTrip` | GET | Iniciar viaje autónomo |
| `/stopTrip` | GET | Detener viaje |
| `/throttle?v=N` | GET | Cambiar velocidad máxima |
| `/throttleMin?v=N` | GET | Cambiar velocidad mínima |
| `/joystick?t=N&s=N` | GET | Control manual (throttle + steer) |
| `/trim?v=N` | GET | Ajustar trim del timón |
| `/invertTimon?v=0\|1` | GET | Invertir eje timón |
| `/cebo?n=1\|2` | GET | Toggle cebo 1 o 2 |
| `/proximidad?v=N` | GET | Radio de llegada (metros) |
| `/pausa?v=N` | GET | Pausa en puntos (segundos) |
| `/calib` | GET | Página de calibración |
| `/startCalib` | GET | Iniciar calibración brújula |

**Captive portal**: redirige `/generate_204`, `/gen_204`, `/hotspot-detect.html`, `/ncsi.txt`, etc. a `192.168.4.1` para que Android, iOS y Windows abran automáticamente el navegador al conectarse al AP.

---

## Comunicación ESP-NOW

ESP-NOW es un protocolo WiFi propietario de Espressif que permite comunicación directa entre ESP32 sin router, con latencia ~1 ms y alcance ~200–1000 m en campo abierto.

### Estructura de mensajes

**Barco → Playa**: `TelemetriaBarco` (~120 bytes)  
**Playa → Barco**: `ComandoPlaya` (~40 bytes)

Ambas estructuras están definidas en `Shared_Types.h`, que es **idéntico** en los dos proyectos.

**Límite ESP-NOW**: 250 bytes por paquete. El historial de ruta (hasta 300 puntos × 16 bytes = 4800 bytes) **no se transmite** por ESP-NOW; permanece en el SPIFFS del barco.

### Configuración de MACs

Antes de compilar, actualizar las MACs en:

```cpp
// En ESPNow_Barco.cpp:
uint8_t macPlaya[6] = { 0x40, 0x22, 0xD8, 0x05, 0x05, 0xAC };  // ← MAC real del ESP32 Playa

// En ESPNow_Playa.cpp:
uint8_t macBarco[6] = { 0x68, 0x25, 0xDD, 0xEF, 0x20, 0x68 };  // ← MAC real del ESP32 Barco
```

Para obtener la MAC de cada ESP32:
```cpp
Serial.println(WiFi.macAddress());
```

---

## Flujo de navegación autónoma

### Preparación

1. Poner el barco en el agua, conectarse al AP desde el móvil
2. Esperar GPS FIX (indicador verde en la web)
3. Navegar manualmente con el joystick hasta HOME → pulsar **■ Home**
4. Navegar hasta el punto de pesca 1 → pulsar **○ Cebo 1**
5. Navegar hasta el punto de pesca 2 → pulsar **○ Cebo 2**
6. Volver a HOME manualmente
7. Ajustar parámetros: velocidad máx/mín, radio de proximidad, pausa

### Viaje autónomo

Al pulsar **▶ INICIAR VIAJE**:

1. El barco navega hacia CEBO 1 a `throttleMax`
2. Al entrar en `distProximidad` metros: freno progresivo → parada
3. Pausa de `pausaMotor` segundos (en pausa, motor apagado, timón centrado)
4. Disparo del cebo 1 (servo se abre 90°)
5. Navega hacia CEBO 2 → misma secuencia → disparo cebo 2
6. Navega hacia HOME → parada → estado ARRIVED
7. Se guarda el historial del viaje en SPIFFS

Durante el viaje la web muestra: estado actual, distancia restante, ETA, estadísticas en tiempo real, y brújula con aguja de destino (naranja) superpuesta al rumbo actual (cyan).

---

## Interfaz web

Desarrollada en HTML/CSS/JS puro, embebida en Flash del ESP32 (PROGMEM). No requiere internet.

### Paneles principales

**GPS**: Latitud/Longitud, número de satélites, HDOP, indicador de fix.

**Telemetría + Brújula**: Rumbo actual con cardinal, velocidad, altitud, porcentaje de motor, ángulo de timón. Brújula SVG animada con dos agujas (rumbo real / destino).

**Control Manual**:
- **Motor**: Slider deslizante 0–100%, color cambia de verde → amarillo → rojo
- **Timón**: Botones ◄ ► progresivos (20 Hz, +8 unidades/tick), con display del ángulo objetivo
- **Trim**: Slider central ±15° con resolución 0.1°, persistente en SPIFFS
- **Invertir**: Checkbox para invertir el eje del timón
- **STOP**: Para motor inmediatamente y centra timón

**Viaje Autónomo**: Sliders para velocidad máx/mín, radio de proximidad, pausa. Botones Iniciar/Detener. Estadísticas de viaje en tiempo real.

**Mapa**: Canvas 2D con:
- Cuadrícula métrica blanca (escala automática)
- Posición del barco siempre centrada, con flecha de rumbo
- Marcadores HOME (naranja H), CEBO1 (púrpura 1), CEBO2 (naranja 2)
- Ruta histórica con gradiente de color por velocidad
- 3 zonas/presets guardados en localStorage del navegador
- Nombres de zona editables con doble clic

**Tema**: Claro/Oscuro con persistencia en localStorage.

---

## Calibración de la brújula

El HMC5883L es muy sensible a las perturbaciones magnéticas del motor y el cableado. La calibración compensa el **hard iron** (offset) y el **soft iron** (diferencia de escala entre ejes).

### Proceso

1. En la web, pulsar el botón **CAL** (esquina del panel Telemetría)
2. Se abre la página `/calib`
3. **Cuenta atrás de 10 segundos** para prepararse
4. Al comenzar: **girar el barco lentamente 360° completos** durante la captura
5. El sistema toma **500 muestras** (barra de progreso en tiempo real)
6. Al finalizar, calcula y guarda en SPIFFS (`/gy273_calib.dat`):

```
offsetX = (xMax + xMin) / 2
offsetY = (yMax + yMin) / 2
scaleX  = rY / rX   (normaliza la elipse a círculo)
scaleY  = rX / rY
```

7. Redirección automática a la pantalla principal a los 5 segundos

El botón CAL aparece en **rojo** si no hay calibración válida, en **verde** si está cargada.

---

## Persistencia SPIFFS

El barco usa SPIFFS para guardar configuración entre reinicios:

| Archivo | Contenido |
|---------|-----------|
| `/gy273_calib.dat` | Offsets y escalas de calibración HMC5883L |
| `/trim.txt` | Valor de trim del timón (float, texto) |
| `/invert.dat` | Flag de inversión del timón (0 o 1) |
| `/points.dat` | Coordenadas de HOME, CEBO1, CEBO2 |
| `/viaje_params.dat` | distProximidad + pausaMotor |
| `/viaje0.json` | Último viaje completado (JSON con historial) |
| `/viaje1.json` | Penúltimo viaje (rotación automática) |

SPIFFS se monta en `Barco.ino` antes de cualquier otro módulo con `SPIFFS.begin(true)` (formatea si hay error).

---

## Configuración inicial (MACs)

Secuencia de primer uso:

```
1. Flashear ESP32_Playa con Proyecto_Playa
2. Abrir monitor serie del Playa → copiar MAC mostrada
3. Pegar MAC del Playa en ESPNow_Barco.cpp → macPlaya[]

4. Flashear ESP32_Barco con Proyecto_Barco
5. Abrir monitor serie del Barco → copiar MAC mostrada
6. Pegar MAC del Barco en ESPNow_Playa.cpp → macBarco[]

7. Reflashear ambos con las MACs correctas
8. Verificar "ESP-NOW BARCO OK" y "ESP-NOW PLAYA OK" en serie
```

**Dirección ADXL345**: Si SDO está conectado a GND, cambiar en `ADXL345_Module.h`:
```cpp
#define ADXL345_ADDR  0x1D   // (en lugar de 0x53)
```

---

## Dependencias y librerías

### Barco

| Librería | Uso |
|----------|-----|
| `TinyGPS++` | Parseo NMEA del GPS |
| `Adafruit_HMC5883_U` | Driver HMC5883L |
| `Adafruit_Sensor` | Abstracción sensores Adafruit |
| `ESP32Servo` | Control de servos en ESP32 |
| `Wire` | Comunicación I2C |
| `SPIFFS` | Sistema de ficheros Flash |
| `esp_now` | Protocolo ESP-NOW |
| `WiFi` | WiFi (modo STA para ESP-NOW) |

### Playa

| Librería | Uso |
|----------|-----|
| `WebServer` | Servidor HTTP |
| `DNSServer` | Captive portal |
| `esp_now` | Protocolo ESP-NOW |
| `WiFi` | WiFi (modo AP+STA) |

---


*Proyecto desarrollado para ESP32 con Arduino framework.*
