// RX-7 FC Dual-OLED Fahrtenbuch & Telemetrie
#include "app.hpp"
#include "config.hpp"
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <unistd.h>

using namespace rx7;

static std::atomic<bool> g_run{true};
static void onSignal(int) { g_run = false; }

int main(int argc, char** argv) {
  std::string confPath = "/etc/rx7/rx7.conf";
  bool ascii = false;
  double maxSeconds = 0;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--config") && i + 1 < argc) confPath = argv[++i];
    else if (!std::strcmp(argv[i], "--ascii")) ascii = true;
    else if (!std::strcmp(argv[i], "--seconds") && i + 1 < argc) maxSeconds = std::atof(argv[++i]);
    else if (!std::strcmp(argv[i], "--help")) {
      std::printf("rx7-dashboard [--config datei] [--ascii] [--seconds n]\n  --ascii  Displays im Terminal (Mock)\n"); return 0;
    }
  }
  setenv("TZ", "Europe/Vienna", 1);                // Fahrtenbuch in österreichischer Ortszeit
  tzset();
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);

  Settings st = Settings::load(confPath);
  std::printf("rx7-dashboard %s | Upload: %s | Daten: %s\n", MOCK_HARDWARE ? "(MOCK)" : "", st.upload_url.c_str(), st.data_dir.c_str());

  Logbook lb(st.data_dir, st.odo_base_km);
  if (!lb.open()) { std::fprintf(stderr, "Fahrtenbuch-DB nicht oeffnbar (%s)\n", st.data_dir.c_str()); return 1; }
  Places places;
  if (!places.open(st.places_db)) std::fprintf(stderr, "Hinweis: keine Ortsdatenbank (%s) -> es werden Koordinaten angezeigt\n", st.places_db.c_str());

  Oled o1("display1", cfg::DISPLAY1.i2c_dev, cfg::DISPLAY1.addr);
  Oled o2("display2", cfg::DISPLAY2.i2c_dev, cfg::DISPLAY2.addr);
  o1.begin(); o2.begin();                          // Fehler sind nicht fatal: der Worker versucht es automatisch neu
  DisplayWorker w1(o1), w2(o2);

  GpsReader gps(st.gps_device);
  TempSensors temps(st.coolant_id, st.oil_id);
  BatteryMonitor batt;
  Inputs in;
  Uploader up(lb, st);

  bool powerOffDone = false;
  App app(st, {w1, w2, gps, temps, batt, in, lb, places, up}, [&] {
    std::printf("Nachlauf beendet -> Shutdown\n");
    powerOffDone = true;
#if MOCK_HARDWARE
    std::printf("[MOCK] wuerde jetzt 'systemctl poweroff' ausfuehren\n");
#else
    sync();
    std::system("systemctl poweroff");
#endif
  });

  w1.start(); w2.start();
  gps.start(); temps.start(); batt.start(); in.start(); up.start();

  const long t0 = nowMs();
  long lastAscii = 0;
  while (g_run && !powerOffDone) {
    const long frameStart = nowMs();
    const double t = (frameStart - t0) / 1000.0;
    if (maxSeconds > 0 && t >= maxSeconds) break;
    app.step(t);

    if (ascii && frameStart - lastAscii >= 1000) {
      lastAscii = frameStart;
      std::cout << "\x1b[2J\x1b[H" << "-- Display 1 --\n" << app.fb1().toAscii() << "-- Display 2 --\n" << app.fb2().toAscii()
                << "(stdin: 1 / 1l / 2 / 2l = Taster kurz/lang, i = Zuendung umschalten)\n" << std::flush;
    }
    const long spent = nowMs() - frameStart;
    const long budget = 1000 / cfg::FPS_TARGET;
    if (spent < budget) std::this_thread::sleep_for(std::chrono::milliseconds(budget - spent));
  }

  std::printf("Beende ...\n");
  up.stop(); in.stop(); batt.stop(); temps.stop(); gps.stop(); w1.stop(); w2.stop();
  return 0;
}
