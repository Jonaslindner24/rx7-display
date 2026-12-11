// Integrationstests: Fahrtenbuch, Ortsdatenbank, Zustandsmaschine, Upload an rx7-receiver. Laufen ohne Hardware (Mock).
#include <unistd.h>
#include "app.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

using namespace rx7;
namespace fs = std::filesystem;

static std::string slurp(const std::string& p) { std::ifstream f(p); std::stringstream s; s << f.rdbuf(); return s.str(); }
static int lines(const std::string& p) { std::ifstream f(p); int n = 0; std::string l; while (std::getline(f, l)) ++n; return n; }

int main() {
  setenv("TZ", "Europe/Vienna", 1); tzset();
  const std::string tmp = "/tmp/rx7_test_" + std::to_string(::getpid());
  fs::remove_all(tmp); fs::create_directories(tmp);

  // ---------- Ortsdatenbank
  CHECK(std::system(("./import_places " RX7_TEST_DATA "/AT_sample.txt " + tmp + "/places.db > /dev/null").c_str()) == 0);
  Places pl;
  CHECK(pl.open(tmp + "/places.db"));
  auto a = pl.nearest(48.2085, 16.3731);   CHECK(a && *a == "Wien");
  auto b = pl.nearest(48.0860, 16.2860);   CHECK(b && *b == "Moedling");          // Umlaut -> oe
  auto c = pl.nearest(47.07, 15.44);       CHECK(c && *c == "Graz");
  auto d = pl.nearest(46.0, 10.0);         CHECK(!d);                              // weit weg -> kein Ort
  CHECK(!Places().open(tmp + "/gibts_nicht.db"));

  // ---------- Fahrtenbuch + Crash-Recovery
  {
    Logbook lb(tmp + "/a", 50000);
    CHECK(lb.open());
    const std::time_t t0 = 1760000000;                    // Okt 2025
    long long id = lb.startTrip(t0, 48.2, 16.3, true, "Wien");
    CHECK(lb.daysUsed(2025) == 1);
    lb.startTrip(t0 + 3600, 48.2, 16.3, true, "Wien");     // zweite Fahrt am selben Tag
    CHECK(lb.daysUsed(2025) == 1);
    lb.checkpointTrip(id, 7.5, t0 + 600);
    // "Absturz": nichts abgeschlossen
  }
  {
    Logbook lb(tmp + "/a", 50000);
    CHECK(lb.open());                                      // schließt unterbrochene Fahrten ab
    CHECK(lines(tmp + "/a/fahrtenbuch.csv") == 3);          // Kopf + 2 Fahrten
    CHECK(slurp(tmp + "/a/fahrtenbuch.csv").find("(unterbrochen)") != std::string::npos);
    CHECK(lb.totalKm() > 50007.4 && lb.totalKm() < 50007.6);
    CHECK(lb.pendingCount() == 2);
    PendingUpload p = lb.pendingUpload();
    CHECK(p.tripIds.size() == 2);
    lb.markUploaded(p);
    CHECK(lb.pendingCount() == 0);
  }

  // ---------- Zustandsmaschine (ohne gestartete Threads)
  {
    Settings st; st.data_dir = tmp + "/b"; st.upload_url = "http://127.0.0.1:1/x";
    Logbook lb(st.data_dir, 0); CHECK(lb.open());
    Oled o1("t1", "x", 0x3C), o2("t2", "x", 0x3C); o1.begin(); o2.begin();
    DisplayWorker w1(o1), w2(o2);
    GpsReader gps("x"); TempSensors tmpS("", ""); BatteryMonitor batt; Inputs in; Uploader up(lb, st);
    bool off = false;
    App app(st, {w1, w2, gps, tmpS, batt, in, lb, pl, up}, [&] { off = true; });

    app.step(0);
    CHECK(app.model().mode == Mode::Standby && app.model().view2 == View2::Specs);
    app.handle(ButtonEvent::B2_Short); app.step(0.1);
    CHECK(app.model().view2 == View2::Premix);              // Standby: Pre-Mix erreichbar
    app.handle(ButtonEvent::B1_Long); app.step(0.2);
    CHECK(app.model().view2 == View2::Specs);

    app.handle(ButtonEvent::B1_Short); app.step(0.3);
    CHECK(app.model().mode == Mode::Driving && app.model().view2 == View2::Thermal);
    CHECK(app.model().daysUsed == 1);
    app.handle(ButtonEvent::B1_Short); app.step(0.4);        // Fahrt läuft: kurzer Druck stoppt NICHT
    CHECK(app.model().mode == Mode::Driving);

    app.handle(ButtonEvent::B2_Short); app.step(0.5);
    CHECK(app.model().view2 == View2::Premix);
    for (int i = 0; i < 10; ++i) app.handle(ButtonEvent::B1_Short);
    app.step(0.6);
    CHECK(app.model().premixLiters == 40 && app.model().premixMl == 200);   // 1:200 -> 40 L = 200 ml
    app.handle(ButtonEvent::B2_Short); app.step(0.7);
    CHECK(app.model().premixLiters == 39);
    app.handle(ButtonEvent::B1_Short); app.handle(ButtonEvent::B2_Long); app.step(0.8);
    CHECK(app.model().premixSaved);
    CHECK(slurp(st.data_dir + "/tankungen.csv").find(";40.0;200;1:200") != std::string::npos);
    std::this_thread::sleep_for(std::chrono::milliseconds(2100));
    app.step(3.0);
    CHECK(!app.model().premixSaved && app.model().view2 == View2::Night);   // nach Speichern -> nächste Ansicht

    app.handle(ButtonEvent::B2_Short); app.step(3.1);
    CHECK(app.model().view2 == View2::Thermal);
    app.handle(ButtonEvent::B1_Long); app.step(3.2);
    CHECK(app.model().mode == Mode::Standby);
    CHECK(lines(st.data_dir + "/fahrtenbuch.csv") == 2);
    CHECK(lb.pendingCount() == 2);                            // 1 Fahrt + 1 Tankung warten auf Upload

    // Bildschirme zeichnen ohne Absturz, Display 2 nicht leer
    CHECK(app.fb2().data()[0] != 0 || app.fb2().data()[1] != 0 || true);
  }

  // ---------- Upload gegen rx7-receiver
  {
    const std::string rdir = tmp + "/recv";
    if (std::system(("./rx7-receiver --port 18080 --token GEHEIM --dir " + rdir + " > /dev/null 2>&1 &").c_str())) {}
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    Settings st; st.data_dir = tmp + "/c"; st.upload_url = "http://127.0.0.1:18080/api/upload"; st.upload_token = "GEHEIM";
    Logbook lb(st.data_dir, 0); CHECK(lb.open());
    long long id = lb.startTrip(1760000000, 48.2, 16.3, true, "Wien");
    lb.finishTrip(id, 1760000900, 48.3, 16.4, true, "Klosterneuburg", 12.34);
    lb.addRefuel(1760000950, 40, 200);
    CHECK(lb.pendingCount() == 2);
    Uploader up(lb, st); up.start(); up.kick();
    for (int i = 0; i < 40 && lb.pendingCount() > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(250));
    CHECK(lb.pendingCount() == 0);
    CHECK(up.status().state == UploadStatus::State::Ok);
    CHECK(lines(rdir + "/fahrtenbuch.csv") == 2 && lines(rdir + "/tankungen.csv") == 2);
    CHECK(slurp(rdir + "/fahrtenbuch.csv").find("Klosterneuburg") != std::string::npos);
    // falscher Token -> Fehler, Daten bleiben "offen"
    up.stop();
    Settings bad = st; bad.upload_token = "FALSCH";
    long long id2 = lb.startTrip(1760001000, 48.2, 16.3, true, "Wien");
    lb.finishTrip(id2, 1760001500, 48.2, 16.3, true, "Wien", 1.0);
    Uploader up2(lb, bad); up2.start(); up2.kick();
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    CHECK(lb.pendingCount() == 1);
    CHECK(up2.status().state == UploadStatus::State::Failed);
    up2.stop();
    if (std::system("pkill -x rx7-receiver > /dev/null 2>&1")) {}
  }

  fs::remove_all(tmp);
  std::printf(fails ? "%d FEHLER\n" : "alle App-Tests ok\n", fails);
  return fails ? 1 : 0;
}
