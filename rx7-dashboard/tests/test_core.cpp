#include "buttons.hpp"
#include "framebuffer.hpp"
#include "gps_reader.hpp"
#include "sensors.hpp"
#include "settings.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
#define NEAR(a, b, tol) CHECK(std::fabs((a) - (b)) <= (tol))

using namespace rx7;

int main() {
  // NMEA
  const std::string gga = "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47";
  const std::string rmc = "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A";
  CHECK(NmeaParser::checksumOk(gga));
  CHECK(NmeaParser::checksumOk(rmc));
  CHECK(!NmeaParser::checksumOk("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*48"));
  NmeaParser p;
  CHECK(p.feed(gga + "\r\n"));
  CHECK(p.feed(rmc + "\r\n"));
  NEAR(p.fix().lat, 48.1173, 1e-4);
  NEAR(p.fix().lon, 11.516667, 1e-4);
  NEAR(p.fix().speed_kmh, 22.4 * 1.852, 1e-3);
  NEAR(p.fix().alt_m, 545.4, 1e-6);
  CHECK(p.fix().sats == 8);
  CHECK(p.fix().valid);
  CHECK(p.fix().utc > 0);

  // Haversine
  NEAR(haversine_m(0, 0, 1, 0), 111195.0, 100.0);
  const double d = haversine_m(48.2084, 16.3731, 48.1845, 16.3122);   // Stephansplatz -> Schönbrunn
  CHECK(d > 4800 && d < 5600);

  // Odometer: Stillstand zählt nicht, Fahrt schon
  TripOdometer odo;
  GpsFix f; f.valid = true; f.hdop = 1; f.lat = 48.0; f.lon = 16.0; f.speed_kmh = 50; f.seq = 1;
  odo.update(f);
  f.seq = 2; f.lat = 48.001; odo.update(f);                            // ~111 m
  NEAR(odo.km(), 0.111, 0.002);
  f.seq = 3; f.speed_kmh = 0; f.lat = 48.002; odo.update(f);           // Stillstand -> ignoriert
  NEAR(odo.km(), 0.111, 0.002);
  f.seq = 4; f.speed_kmh = 50; f.lat = 49.5; odo.update(f);            // GPS-Sprung -> ignoriert
  NEAR(odo.km(), 0.111, 0.002);

  // DS18B20
  auto t = parseW1Slave("50 05 4b 46 7f ff 0c 10 1c : crc=1c YES\n50 05 4b 46 7f ff 0c 10 1c t=21000\n");
  CHECK(t && std::fabs(*t - 21.0f) < 1e-3);
  CHECK(!parseW1Slave("00 00 : crc=00 NO\n00 00 t=21000\n"));
  CHECK(!parseW1Slave("xx YES\nxx t=85000\n"));
  CHECK(!parseW1Slave("müll"));

  // Tasten
  PressDetector pd(800);
  CHECK(pd.update(true, 0) == PressDetector::Result::None);
  CHECK(pd.update(false, 100) == PressDetector::Result::Short);
  CHECK(pd.update(true, 1000) == PressDetector::Result::None);
  CHECK(pd.update(true, 1900) == PressDetector::Result::Long);
  CHECK(pd.update(true, 2500) == PressDetector::Result::None);
  CHECK(pd.update(false, 2600) == PressDetector::Result::None);        // nach Long kein Short
  Debouncer db(30);
  CHECK(!db.update(true, 0));
  CHECK(!db.update(false, 10));                                        // Prellen
  CHECK(!db.update(true, 15));
  CHECK(db.update(true, 50));

  // Framebuffer
  Framebuffer fb;
  fb.pixel(0, 0); fb.pixel(127, 63);
  CHECK(fb.get(0, 0) && fb.get(127, 63) && !fb.get(1, 1));
  CHECK(fb.data()[0] == 0x01);
  CHECK(fb.data()[7 * 128 + 127] == 0x80);
  fb.clear(); fb.text(0, 0, "A");
  CHECK(fb.get(0, 6) && !fb.get(0, 7));                                // 'A': linke Spalte 0x7E -> Bits 1..6
  CHECK(Framebuffer::textWidth("AB") == 11);

  // Settings
  Settings s = Settings::load("/nonexistent");
  CHECK(!s.upload_url.empty());

  std::printf(fails ? "%d FEHLER\n" : "alle Tests ok\n", fails);
  return fails ? 1 : 0;
}
