/**
 * @file config_pins.h
 * @brief Mapeo de pines de hardware, flags de acondicionamiento y conectividad para InBeersa.
 */

#ifndef CONFIG_PINS_H
#define CONFIG_PINS_H

#include <Arduino.h>

// Versión unificada del firmware
#define FIRMWARE_VERSION "2.5.0-rc1"

#if __has_include("secrets.h")
    #include "secrets.h"
#else
    #warning "include/secrets.h no encontrado. Usando valores plantilla; copie include/secrets.h.example a include/secrets.h"
    #define SECRET_WIFI_SSID       "TU_RED_WIFI"
    #define SECRET_WIFI_PASS       "TU_CLAVE_WIFI"
    #define SECRET_AP_SSID         "InBeersa-Abejas-192.168.4.1"
    #define SECRET_AP_PASS         "CAMBIAR_CLAVE_AP"
    #define SECRET_UBIDOTS_TOKEN   "BBUS-TU_TOKEN_DE_UBIDOTS"
    #define SECRET_UBIDOTS_DEVICE  "inbeersa-nodo01"
    #define SECRET_NOMBRE_COLMENA  "Colmena InBeersa 01"
#endif

// Credenciales de administración/OTA (HTTP Basic + ArduinoOTA). Definir en include/secrets.h.
// Si falta SECRET_OTA_PASS se reutiliza la clave del AP (funciona, pero se recomienda una clave distinta).
#ifndef SECRET_OTA_USER
    #define SECRET_OTA_USER        "inbeersa"
#endif
#ifndef SECRET_OTA_PASS
    #warning "SECRET_OTA_PASS no definido en secrets.h: OTA/admin usara la clave del AP (SECRET_AP_PASS)."
    #define SECRET_OTA_PASS        SECRET_AP_PASS
#endif
#define OTA_HOSTNAME               "inbeersa"

// Watchdog de la tarea loop() (s). Holgado: cubre NTP/Wi-Fi/SD lentos; la subida OTA lo alimenta durante la carga.
#define WDT_LOOP_TIMEOUT_S         60

// Semilla del contador de horas (regla común, hueco <= 2 h). FUENTE: docs/libro_horas.json (bloque "semilla_firmware"),
// generado por tools/analisis/libro_horas.py. NO editar a mano: regenerar y copiar las tres constantes juntas.
//  - HORAS_FUNC_BASE_S:   horas totales de la estación (s) hasta la referencia.
//  - HORAS_RACHA_BASE_S:  racha continua vigente (s) hasta la referencia.
//  - HORAS_SEMILLA_EPOCH: marca (epoch de la hora local del RTC) del último dato de la referencia; 0 = sin referencia.
// Referencia actual: 2026-12-21 16:05:12 = último dato medido de la SD (2026-12-19 08:13:42) + 55.86 h de CONTINUIDAD DECLARADA
// por Daniel (sin registros medidos). Es la mejor cifra disponible, no una medición: reemplazarla por datos (SD o exportación de
// Ubidots, ver docs/fuentes_horas.json) y regenerar ANTES de flashear. El primer ciclo tras flashear mide el hueco contra
// HORAS_SEMILLA_EPOCH: <= 2 h continúa la racha; > 2 h la reinicia y suma la interrupción (si se flashea tarde, regenerar con
// `--declarar-hasta ahora` o con datos recientes para no perder horas).
// Solo se aplican si no hay ningún registro válido en NVS/SD. En una estación nueva poner las tres en 0.
#define HORAS_FUNC_BASE_S          1077115ULL
#define HORAS_RACHA_BASE_S         781229ULL
#define HORAS_SEMILLA_EPOCH        1797869112UL

// =============================================================================
// FLAGS DE ACONDICIONAMIENTO DE SENSORES CONECTADOS (HARDWARE REAL)
// =============================================================================
#define HABILITAR_DHT_INTERNO  1   // 1 = Conectado y Operativo
#define HABILITAR_DHT_EXTERNO  0   // 0 = Desactivado (no conectado físicamente)
#define HABILITAR_MQ135        0   // 0 = Desactivado (no conectado físicamente)
#define HABILITAR_PIR          1   // 1 = Sensor PIR Movimiento en Piquera
#define HABILITAR_LLUVIA       0   // 0 = Desactivado si J8 está desconectado (GPIO 35 sin pullup interno)
#define PIR_DISPARA_AUDIO      0   // 0 = Modo Análisis Biológico: PIR cuenta abejas; audio graba cada 5 min (Recomendado)

// =============================================================================
// SENSORES METEOROLÓGICOS Y AMBIENTALES
// =============================================================================
#define PIN_DHT_INTERNO       2    // J5 - Sensor DHT22 interior de colmena (Nido)
#define PIN_DHT_EXTERNO      23    // J6 - Sensor DHT22 exterior (Ambiente)
// PENDIENTE DE VERIFICACIÓN FÍSICA (2026-12-10): tools/calibracion usa GPIO 34 como
// lluvia analógica (A0). Uso real en la PCB sin confirmar; no cambiar sin inspeccionarla.
#define PIN_MQ135_GAS        34    // J3 - Sensor Gases / Calidad de Aire (ADC1_CH6)
#define PIN_SENSOR_LLUVIA    35    // J8 - Sensor de lluvia por interrupción (Falling)

// =============================================================================
// BIOACÚSTICA - MICRÓFONO DIGITAL I2S (INMP441)
// =============================================================================
#define PIN_I2S_SCK          18    // BCLK
#define PIN_I2S_WS           32    // LRCLK / Word Select (Corregido v2.3)
#define PIN_I2S_SD           26    // DOUT / Data In (Corregido v2.3)

#define AUDIO_SAMPLE_RATE     16000  // 16 kHz
#define AUDIO_DURATION_SEC    5      // 5 segundos de ráfaga
#define AUDIO_DMA_BUF_COUNT   8
#define AUDIO_DMA_BUF_LEN     1024
#define AUDIO_COOLDOWN_MS     300000 // 5 minutos de compuerta temporal (dead-time)

// =============================================================================
// DETECCIÓN BIOLÓGICA - PIR (MOVIMIENTO EN PIQUERA)
// =============================================================================
#define PIN_PIR_MOVIMIENTO   27    // J1 (Corregido v2.3: antes 14 colisionaba con SCK SPI)

// =============================================================================
// RELOJ DE TIEMPO REAL (RTC DS1307) POR I2C
// =============================================================================
#define PIN_I2C_SDA           5    // SDA I2C
#define PIN_I2C_SCL           4    // SCL I2C
#define RTC_I2C_ADDR       0x68

// =============================================================================
// ALMACENAMIENTO - TARJETA MICROSD (BUS SPI)
// Mapeo Primario (Probado en código legacy MicroPython funcional en campo):
//   SCK=14, MOSI=13, MISO=16, CS=17
// Mapeo Secundario de Contingencia:
//   SCK=12, MOSI=17, MISO=16, CS=13
// =============================================================================
#define PIN_SD_SCK           14    // SCK SPI (Legacy funcional)
#define PIN_SD_MOSI          13    // MOSI SPI
#define PIN_SD_MISO          16    // MISO SPI
#define PIN_SD_CS            17    // CS SPI

#define PIN_SD_SCK_ALT       12    // SCK alternativo
#define PIN_SD_MOSI_ALT      17    // MOSI alternativo
#define PIN_SD_CS_ALT        13    // CS alternativo

// =============================================================================
// INTERFAZ DE DIAGNÓSTICO (HMI) - LEDS DE ESTADO (Lógica Inversa: LOW = ON)
// =============================================================================
#define PIN_LED_KEEP_ALIVE   21    // LED Heartbeat
#define PIN_LED_RTC_MAL      19    // LED fallo RTC
#define PIN_LED_DHTI_MAL     22    // LED fallo DHT Interno
#define PIN_LED_DHTE_MAL     25    // LED fallo DHT Externo
#define PIN_LED_SD_MAL       33    // LED fallo MicroSD (Reubicado de 32 a 33 para evitar cruce con WS I2S)

// =============================================================================
// PARÁMETROS DE RED WIFI & MODO AUXILIAR (Cargados desde include/secrets.h)
// =============================================================================
#define DEFAULT_WIFI_SSID     SECRET_WIFI_SSID
#define DEFAULT_WIFI_PASS     SECRET_WIFI_PASS
#define DEFAULT_WIFI_POWER    WIFI_POWER_17dBm  // 17 dBm (~50 mW): Atenúa picos de corriente para evitar brownout en MicroSD

// Access Point Local de Campo y Mantenimiento (SoftAP con IP en el SSID)
#define FALLBACK_AP_SSID      SECRET_AP_SSID
#define FALLBACK_AP_PASS      SECRET_AP_PASS

// Ubidots Cloud
#define UBIDOTS_BROKER        "industrial.api.ubidots.com"
#define UBIDOTS_PORT          1883
#define UBIDOTS_TOKEN         SECRET_UBIDOTS_TOKEN
#define UBIDOTS_DEVICE_LABEL  SECRET_UBIDOTS_DEVICE

// HiveMQ Broker Legacy
#define HIVEMQ_BROKER         "broker.hivemq.com"
#define HIVEMQ_PORT           1883
#define HIVEMQ_TOPIC          "ProyectoMeliponas/topic"

#define NOMBRE_COLMENA        SECRET_NOMBRE_COLMENA

#endif // CONFIG_PINS_H
