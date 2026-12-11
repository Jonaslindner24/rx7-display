// Alle Bildschirme (reine Zeichenfunktionen, testbar ohne Hardware).
#pragma once
#include "framebuffer.hpp"
#include "gps_reader.hpp"
#include <ctime>
#include <optional>
#include <string>

namespace rx7 {

enum class Mode  { Standby, Driving, PowerDown };
enum class View2 { Specs, Premix, Thermal, Night };

struct UiModel {
  Mode mode = Mode::Standby;
  View2 view2 = View2::Specs;
  double t = 0;                       // Sekunden seit Start (Animation, Blinken)
  GpsFix gps;
  std::string place;                  // aktueller Ort / Koordinaten
  double tripKm = 0, totalKm = 0;
  long tripSeconds = 0;
  std::optional<float> coolant, oil, battery;
  int daysUsed = 0, daysMax = 100;
  bool todayAlreadyUsed = false;
  std::time_t now = 0;
  // Pre-Mix
  double premixLiters = 30;
  double premixMl = 150;
  bool premixSaved = false;           // kurz "GESPEICHERT" zeigen
  // Nachlauf
  int shutdownLeftS = 0;
  std::string uploadLine;
  int pending = 0;
  std::string notice;                 // kurze Meldung (z.B. "WARTE AUF GPS-ZEIT")
  // Letzte Fahrt (für Nachlauf-Anzeige)
  double lastTripKm = 0;
  std::string lastTripPlace;
  bool hadTrip = false;
};

void drawDisplay1(Framebuffer& fb, const UiModel& m);
void drawDisplay2(Framebuffer& fb, const UiModel& m);

std::string fmtNum(const char* f, double v);
std::string fmtDuration(long seconds);               // H:MM
double premixOilMl(double liters, double ratio);      // 1:200 -> 5 ml/L

} // namespace rx7
