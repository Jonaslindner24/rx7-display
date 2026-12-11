// Zentrale Compile-Time-Konfiguration (Defaults).
// Alles, was sich zwischen Fahrzeug/Heimnetz ändern kann (Server-IP, Token,
// Sensor-IDs, ...), steht zusätzlich in /etc/rx7/rx7.conf -> siehe settings.hpp
#pragma once
#include <cstdint>

namespace cfg {

// ---------- Displays ----------
// Beide Module haben fest 0x3C -> jedes Display bekommt einen eigenen I2C-Bus.
struct DisplayCfg { const char* i2c_dev; std::uint8_t addr; };
inline constexpr DisplayCfg DISPLAY1{"/dev/i2c-1", 0x3C};  // Hardware-I2C  (GPIO2/3)  Animation/Fahrtenbuch
inline constexpr DisplayCfg DISPLAY2{"/dev/i2c-3", 0x3C};  // Software-I2C  (GPIO23/24) per dtoverlay=i2c-gpio,bus=3
inline constexpr int FPS_TARGET = 30;

// ---------- GPIO (BCM-Nummern, libgpiod v2) ----------
inline constexpr const char* GPIO_CHIP = "/dev/gpiochip0";
inline constexpr unsigned PIN_BTN1       = 17;  // Taster 1 Start/Stopp (gegen GND, Pull-Up)
inline constexpr unsigned PIN_BTN2       = 27;  // Taster 2 Modus       (gegen GND, Pull-Up)
inline constexpr unsigned PIN_IGNITION   = 22;  // Optokoppler Zündung, aktiv LOW = Zündung AN
inline constexpr unsigned PIN_POWER_HOLD = 26;  // nur Doku: wird vom Kernel via dtoverlay=gpio-poweroff gesteuert

// ---------- Entprellung / Tastenlogik ----------
inline constexpr int BTN_DEBOUNCE_MS   = 30;
inline constexpr int BTN_LONGPRESS_MS  = 800;
inline constexpr int IGN_DEBOUNCE_MS   = 300;   // Zündung: Anlasser-Spannungseinbruch ignorieren
inline constexpr int GPIO_POLL_MS      = 5;

// ---------- GPS ----------
inline constexpr const char* GPS_DEVICE_DEFAULT = "/dev/ttyACM0";
inline constexpr int    GPS_BAUD            = 9600;   // NEO-6M Default (bei USB egal)
inline constexpr double GPS_MIN_SPEED_KMH   = 3.0;    // darunter keine km zählen (Stillstands-Jitter)
inline constexpr double GPS_MIN_SEGMENT_M   = 3.0;
inline constexpr double GPS_MAX_SEGMENT_M   = 500.0;  // Sprünge verwerfen
inline constexpr double GPS_MAX_HDOP        = 5.0;

// ---------- Wankel / Pre-Mix ----------
inline constexpr double PREMIX_RATIO        = 200.0;  // 1:200  -> 5 ml Öl pro Liter
inline constexpr double PREMIX_STEP_L       = 1.0;    // Schrittweite pro Tastendruck
inline constexpr double PREMIX_MAX_L        = 80.0;
inline constexpr double COOLANT_WARM_C      = 70.0;   // darunter "WARM UP"
inline constexpr double COOLANT_ALARM_C     = 105.0;
inline constexpr double OIL_ALARM_C         = 130.0;

// ---------- Fahrtenbuch / Recht (AT) ----------
inline constexpr int HIST_DAYS_PER_YEAR     = 100;    // Tag mit >=1 Fahrt = 1 Tag

// ---------- Batteriespannung (ADS1115 an Bus 1, Kanal A0) ----------
inline constexpr const char* ADS_I2C_DEV    = "/dev/i2c-1";
inline constexpr std::uint8_t ADS_ADDR      = 0x48;
inline constexpr double BATT_DIVIDER        = 5.7;    // 47k + 10k -> (47+10)/10

// ---------- Strom ----------
inline constexpr int SHUTDOWN_DELAY_S_DEFAULT = 300;  // 5 min nach "Zündung aus"

} // namespace cfg
