#include "screens.hpp"
#include "config.hpp"
#include "font5x7.hpp"
#include "wireframe_car.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rx7 {

std::string fmtNum(const char* f, double v) { char b[48]; std::snprintf(b, sizeof b, f, v); return b; }
std::string fmtDuration(long s) { if (s < 0) s = 0; char b[24]; std::snprintf(b, sizeof b, "%ld:%02ld", s / 3600, (s % 3600) / 60); return b; }
double premixOilMl(double liters, double ratio) { return liters * 1000.0 / ratio; }

static std::string clip(const std::string& s, std::size_t n) { return s.size() > n ? s.substr(0, n) : s; }
static std::string tempStr(const std::optional<float>& t) { return t ? fmtNum("%.0f", *t) + DEG "C" : "--"; }

static std::string clockStr(std::time_t now) {
  if (now <= 0) return "--:--";
  std::tm t{}; localtime_r(&now, &t);
  char b[8]; std::strftime(b, sizeof b, "%H:%M", &t); return b;
}

// ----------------------------------------------------------------------------- Display 1
static void d1Standby(Framebuffer& fb, const UiModel& m) {
  drawWireframeCar(fb, m.t);
}

static void d1Driving(Framebuffer& fb, const UiModel& m) {
  fb.text(0, 0, clip(m.place.empty() ? "SUCHE ORT ..." : m.place, 21));
  fb.line(0, 9, 127, 9);
  const std::string spd = m.gps.valid ? fmtNum("%.0f", m.gps.speed_kmh) : "--";
  fb.text(0, 12, spd, 3);
  fb.text(Framebuffer::textWidth(spd, 3) + 5, 12, "km/h");
  fb.text(Framebuffer::textWidth(spd, 3) + 5, 24, fmtDuration(m.tripSeconds) + "h");
  fb.line(0, 36, 127, 36);
  fb.text(0, 40, "TRIP " + fmtNum("%.1f", m.tripKm) + " km");
  fb.text(0, 52, "GES  " + fmtNum("%.1f", m.totalKm) + " km");
  if (!m.gps.valid && static_cast<int>(m.t * 2) % 2 == 0) fb.text(92, 24, "NO GPS");
}

static void d1PowerDown(Framebuffer& fb, const UiModel& m) {
  fb.text(0, 0, "ZUENDUNG AUS");
  fb.line(0, 9, 127, 9);
  if (m.hadTrip) {
    fb.text(0, 14, "FAHRT GESPEICHERT");
    fb.text(0, 26, "KM   " + fmtNum("%.2f", m.lastTripKm));
    fb.text(0, 38, "ZIEL " + clip(m.lastTripPlace, 15));
  } else {
    fb.text(0, 14, "KEINE FAHRT");
  }
  fb.text(0, 54, "FAHRTAGE " + std::to_string(m.daysUsed) + "/" + std::to_string(m.daysMax));
}

void drawDisplay1(Framebuffer& fb, const UiModel& m) {
  fb.clear();
  switch (m.mode) {
    case Mode::Standby:   d1Standby(fb, m); break;
    case Mode::Driving:   d1Driving(fb, m); break;
    case Mode::PowerDown: d1PowerDown(fb, m); break;
  }
}

// ----------------------------------------------------------------------------- Display 2
static void d2Specs(Framebuffer& fb, const UiModel& m) {
  fb.textCentered(0, "MAZDA RX-7 FC (1986)");
  fb.textCentered(11, "13B ROTARY - 150 PS");
  fb.line(0, 21, 127, 21);
  fb.text(0, 25, "BATT " + (m.battery ? fmtNum("%.1f", *m.battery) + "V" : std::string("--")) + (m.gps.valid ? "  GPS FIX" : "  GPS --"));
  const int frei = std::max(0, m.daysMax - m.daysUsed);
  fb.text(0, 36, "FAHRTAGE " + std::to_string(m.daysUsed) + "/" + std::to_string(m.daysMax));
  const bool limit = frei == 0 && !m.todayAlreadyUsed;
  if (limit && static_cast<int>(m.t * 2) % 2 == 0) fb.fillRect(0, 46, 128, 9), fb.text(10, 47, "LIMIT ERREICHT!", 1, false);
  else if (!limit) fb.text(0, 47, "FREI " + std::to_string(frei) + (m.pending ? "  UPL " + std::to_string(m.pending) : ""));
  fb.text(0, 57, m.notice.empty() ? std::string("T1 START   T2 MODUS") : m.notice);
}

static void d2Thermal(Framebuffer& fb, const UiModel& m) {
  fb.text(0, 3, "KUEHLW");
  fb.text(48, 0, tempStr(m.coolant), 2);
  fb.text(0, 21, "OEL");
  fb.text(48, 18, tempStr(m.oil), 2);
  fb.line(0, 37, 127, 37);
  const bool hot = (m.coolant && *m.coolant > cfg::COOLANT_ALARM_C) || (m.oil && *m.oil > cfg::OIL_ALARM_C);
  if (hot) {
    if (static_cast<int>(m.t * 3) % 2 == 0) { fb.fillRect(0, 42, 128, 14); fb.textCentered(45, "!! ZU HEISS !!", 1, false); }
  } else if (m.coolant && *m.coolant < cfg::COOLANT_WARM_C) {
    fb.text(0, 41, "WARM UP");
    fb.text(60, 41, fmtNum("%.0f", cfg::COOLANT_WARM_C) + DEG "C");
    const double frac = std::clamp((*m.coolant - 20.0) / (cfg::COOLANT_WARM_C - 20.0), 0.0, 1.0);
    fb.rect(0, 52, 128, 11);
    fb.fillRect(2, 54, static_cast<int>(124 * frac), 7);
  } else if (m.coolant) {
    fb.textCentered(45, "BETRIEBSTEMP. OK");
  } else {
    fb.textCentered(45, "KEIN SENSOR");
  }
}

static void d2Premix(Framebuffer& fb, const UiModel& m) {
  fb.text(0, 0, "PRE-MIX 1:" + fmtNum("%.0f", cfg::PREMIX_RATIO));
  fb.line(0, 9, 127, 9);
  if (m.premixSaved) {
    fb.fillRect(0, 20, 128, 24);
    fb.textCentered(26, "GESPEICHERT", 2, false);
    return;
  }
  fb.text(0, 13, "GETANKT");
  fb.text(48, 13, fmtNum("%.1f", m.premixLiters) + " L", 2);
  fb.text(0, 33, "OEL");
  const std::string ml = fmtNum("%.0f", m.premixMl);
  const int xe = fb.text(48, 30, ml, 3);
  fb.text(xe + 2, 44, "ml");
  fb.text(0, 56, "T1+ T2- T2L=SPEICHERN");
}

static void d2Night(Framebuffer& fb, const UiModel& m) {
  fb.textCentered(4, clockStr(m.now), 4);
  fb.text(0, 44, m.gps.valid ? "GPS FIX " + std::to_string(m.gps.sats) + " SAT" : "GPS KEIN FIX");
  fb.text(0, 55, m.gps.has_alt ? "HOEHE " + fmtNum("%.0f", m.gps.alt_m) + " m" : "HOEHE --");
}

static void d2PowerDown(Framebuffer& fb, const UiModel& m) {
  fb.text(0, 0, "NACHLAUF - AUS IN");
  fb.line(0, 9, 127, 9);
  char b[16]; std::snprintf(b, sizeof b, "%02d:%02d", m.shutdownLeftS / 60, m.shutdownLeftS % 60);
  fb.textCentered(14, b, 3);
  fb.text(0, 40, clip(m.uploadLine, 21));
  fb.text(0, 52, "OFFEN: " + std::to_string(m.pending) + " (UPLOAD)");
}

void drawDisplay2(Framebuffer& fb, const UiModel& m) {
  fb.clear();
  if (m.mode == Mode::PowerDown) { d2PowerDown(fb, m); return; }
  switch (m.view2) {
    case View2::Specs:   d2Specs(fb, m); break;
    case View2::Premix:  d2Premix(fb, m); break;
    case View2::Thermal: d2Thermal(fb, m); break;
    case View2::Night:   d2Night(fb, m); break;
  }
}

} // namespace rx7
