#pragma once
// ============================================================================
//  Banc de test GPS — configuration
// ============================================================================

// ---- Wi-Fi ----
#define WIFI_SSID      "TON_SSID"
#define WIFI_PASSWORD  "TON_MOT_DE_PASSE"

// ---- GPS (UART, NMEA) ----
//  Broches réglées pour un D1 Mini ESP32 (WROOM-32, pins de l'UART2 classique).
//  (C3 Zero : 4/5 ; S3 : 18/17 — voir platformio.ini pour la carte visée.)
#define GPS_UART_NUM   1
#define GPS_BAUD       115200      // HGLRC M80 (u-blox M8030) : 115200 par défaut (M80 non-Pro : parfois 57600)
#define GPS_RX_PIN     16          // ESP RX  <- TX du module GPS
#define GPS_TX_PIN     17          // ESP TX  -> RX du module GPS (-1 si non câblé)
#define GPS_ECHO       0           // 1 = recopie les trames NMEA brutes sur la console (debug)
#define GPS_AUTOBAUD   1           // 1 = détecte le débit (M9N=38400, M80=115200) ; 0 = GPS_BAUD direct

// ---- Init u-blox (M8N/M9N) : taux 5 Hz + SBAS/EGNOS + NMEA réduit à GGA+RMC ----
//  Met 0 pour un module NON u-blox (ex. ATGM336H) : il garde ses réglages d'usine.
#define UBX_CONFIG     1
#define GPS_RATE_HZ    5

// ---- Déclinaison magnétique locale (degrés, pour corriger le cap boussole) ----
//  France métropolitaine ~ +1 à +3°. Mets ta valeur (magnetic-declination.com).
#define MAG_DECLINATION  2.0f

// ---- Boussole QMC5883L (I2C), seulement si USE_COMPASS=1 ----
#define I2C_SDA_PIN    21          // I2C par défaut de l'ESP32 classique (C3 : 6 / S3 : 8)
#define I2C_SCL_PIN    22          // I2C par défaut de l'ESP32 classique (C3 : 7 / S3 : 9)
#define QMC5883_ADDR   0x0D
