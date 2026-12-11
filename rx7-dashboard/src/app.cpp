#include "app.hpp"
#include "config.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace rx7 {

App::App(const Settings& st, Parts parts, std::function<void()> powerOff)
  : st_(st), p_(parts), powerOff_(std::move(powerOff)) {
  m_.daysMax = cfg::HIST_DAYS_PER_YEAR;
  m_.premixLiters = 30;
#if MOCK_HARDWARE
  clockSynced_ = true;                              // Desktop: Systemzeit ist korrekt (und wird nie verstellt)
#endif
  refreshStats();
}

void App::refreshStats() {
  const std::time_t now = std::time(nullptr);
  std::tm t{}; localtime_r(&now, &t);
  m_.daysUsed = p_.lb.daysUsed(t.tm_year + 1900);
  m_.todayAlreadyUsed = p_.lb.dayUsedToday(now);
  if (tripId_ < 0) totalBase_ = p_.lb.totalKm();
  lastStatsMs_ = nowMs();
}

void App::syncClock(const GpsFix& g) {
#if !MOCK_HARDWARE
  if (clockSynced_ || !g.valid || g.utc <= 0) return;
  const std::time_t cur = std::time(nullptr);
  if (std::llabs(static_cast<long long>(cur - g.utc)) > 2) {
    timespec ts{g.utc, 0};
    if (clock_settime(CLOCK_REALTIME, &ts) != 0) std::fprintf(stderr, "[time] clock_settime fehlgeschlagen (kein root?)\n");
  }
  clockSynced_ = true;
#else
  (void)g;
#endif
}

void App::updatePlace(const GpsFix& g, bool force) {
  const long t = nowMs();
  if (!force && t - lastPlaceMs_ < 10000) return;
  lastPlaceMs_ = t;
  if (!g.valid) { if (m_.place.empty()) m_.place = ""; return; }
  if (auto n = p_.places.nearest(g.lat, g.lon)) m_.place = *n;
  else m_.place = fmtNum("%.4f", std::fabs(g.lat)) + (g.lat >= 0 ? "N " : "S ") + fmtNum("%.4f", std::fabs(g.lon)) + (g.lon >= 0 ? "E" : "W");
}

void App::applyContrast() {
  const bool dim = m_.mode == Mode::Driving && m_.view2 == View2::Night;
  if (dim != contrastDim_) { contrastDim_ = dim; p_.disp2.setContrast(dim ? 0x10 : 0xCF); }
}

void App::nextView() {
  if (m_.mode == Mode::Standby) {
    m_.view2 = m_.view2 == View2::Specs ? View2::Premix : View2::Specs;
  } else if (m_.mode == Mode::Driving) {
    m_.view2 = m_.view2 == View2::Thermal ? View2::Premix : m_.view2 == View2::Premix ? View2::Night : View2::Thermal;
  }
  applyContrast();
}

void App::startTrip() {
  if (!clockSynced_) { m_.notice = "WARTE AUF GPS-ZEIT"; noticeUntilMs_ = nowMs() + 3000; return; }
  const GpsFix g = p_.gps.latest();
  updatePlace(g, true);
  refreshStats();
  tripStart_ = std::time(nullptr);
  tripId_ = p_.lb.startTrip(tripStart_, g.lat, g.lon, g.valid, m_.place);
  odo_.reset();
  m_.mode = Mode::Driving;
  m_.view2 = View2::Thermal;
  lastCheckpointMs_ = nowMs();
  m_.daysUsed = p_.lb.daysUsed([&] { std::tm t{}; localtime_r(&tripStart_, &t); return t.tm_year + 1900; }());
  applyContrast();
}

void App::stopTrip(bool byIgnition) {
  if (tripId_ < 0) return;
  const GpsFix g = p_.gps.latest();
  updatePlace(g, true);
  const std::time_t now = std::time(nullptr);
  p_.lb.finishTrip(tripId_, now, g.lat, g.lon, g.valid, m_.place, odo_.km());
  m_.lastTripKm = odo_.km();
  m_.lastTripPlace = m_.place;
  m_.hadTrip = true;
  tripId_ = -1;
  m_.mode = byIgnition ? Mode::PowerDown : Mode::Standby;
  m_.view2 = View2::Specs;
  refreshStats();
  p_.up.kick();
  applyContrast();
}

void App::enterPowerDown() {
  if (m_.mode == Mode::Driving) stopTrip(true);
  m_.mode = Mode::PowerDown;
  powerDownGraceStartMs_ = 0;
  p_.up.kick();
  applyContrast();
}

void App::onPremixEvent(ButtonEvent e) {
  if (m_.premixSaved) return;
  switch (e) {
    case ButtonEvent::B1_Short: m_.premixLiters = std::min(cfg::PREMIX_MAX_L, m_.premixLiters + cfg::PREMIX_STEP_L); break;
    case ButtonEvent::B2_Short: m_.premixLiters = std::max(0.0, m_.premixLiters - cfg::PREMIX_STEP_L); break;
    case ButtonEvent::B2_Long:
      if (m_.premixLiters > 0) {
        p_.lb.addRefuel(std::time(nullptr), m_.premixLiters, premixOilMl(m_.premixLiters, cfg::PREMIX_RATIO));
        m_.premixSaved = true;
        savedUntilMs_ = nowMs() + 2000;
      }
      break;
    case ButtonEvent::B1_Long: nextView(); break;                 // verlassen ohne Speichern
  }
}

void App::onEvent(ButtonEvent e) {
  if (m_.mode == Mode::PowerDown) return;
  if (m_.view2 == View2::Premix) { onPremixEvent(e); return; }
  switch (e) {
    case ButtonEvent::B1_Short: if (m_.mode == Mode::Standby) startTrip(); break;   // Fahrt läuft: kurzer Druck wird ignoriert
    case ButtonEvent::B1_Long:  if (m_.mode == Mode::Standby) startTrip(); else stopTrip(false); break;
    case ButtonEvent::B2_Short: nextView(); break;
    case ButtonEvent::B2_Long:  break;
  }
}

std::string App::uploadLine(const UploadStatus& s) const {
  if (s.pending == 0) return "ALLES UEBERTRAGEN";
  switch (s.state) {
    case UploadStatus::State::NoWifi:    return "KEIN HEIM-WLAN";
    case UploadStatus::State::Uploading: return "SENDE ...";
    case UploadStatus::State::Ok:        return "UPLOAD OK";
    case UploadStatus::State::Failed:    return "FEHLER: " + s.detail;
    default:                             return "WARTE AUF WLAN";
  }
}

void App::step(double t) {
  const long nowM = nowMs();
  m_.t = t;
  m_.now = std::time(nullptr);

  ButtonEvent ev;
  while (p_.in.popEvent(ev)) onEvent(ev);

  const GpsFix g = p_.gps.latest();
  syncClock(g);
  m_.gps = g;
  if (m_.mode == Mode::Driving) odo_.update(g);
  m_.coolant = p_.temps.latest().coolant;
  m_.oil = p_.temps.latest().oil;
  m_.battery = p_.batt.volts();

  // Zündung
  if (!p_.in.ignitionOn()) { if (m_.mode != Mode::PowerDown) enterPowerDown(); }
  else if (m_.mode == Mode::PowerDown) { m_.mode = Mode::Standby; m_.view2 = View2::Specs; applyContrast(); }

  // Pre-Mix: "GESPEICHERT" kurz zeigen, dann Ansicht verlassen
  if (m_.premixSaved && nowM >= savedUntilMs_) { m_.premixSaved = false; nextView(); }
  if (!m_.notice.empty() && nowM >= noticeUntilMs_) m_.notice.clear();

  updatePlace(g, false);

  if (m_.mode == Mode::Driving) {
    m_.tripKm = odo_.km();
    m_.tripSeconds = static_cast<long>(m_.now - tripStart_);
    m_.totalKm = totalBase_ + odo_.km();
    if (nowM - lastCheckpointMs_ >= 30000) { p_.lb.checkpointTrip(tripId_, odo_.km(), m_.now); lastCheckpointMs_ = nowM; }
  } else {
    m_.totalKm = totalBase_;
  }
  if (nowM - lastStatsMs_ > 5000 && m_.mode != Mode::Driving) refreshStats();
  if (nowM - lastUpMs_ > (m_.mode == Mode::PowerDown ? 500 : 3000)) {      // DB-Abfrage nicht bei jedem Frame
    lastUpMs_ = nowM; upStatus_ = p_.up.status();
  }
  m_.pending = upStatus_.pending;
  m_.premixMl = premixOilMl(m_.premixLiters, cfg::PREMIX_RATIO);

  // Nachlauf / Shutdown
  if (m_.mode == Mode::PowerDown) {
    const double left = st_.shutdown_delay_s - p_.in.secondsSinceIgnitionOff();
    m_.shutdownLeftS = std::max(0, static_cast<int>(std::ceil(left)));
    m_.uploadLine = uploadLine(upStatus_);
    if (left <= 0 && !shutdownCalled_) {
      if (p_.up.busy()) {                                         // laufenden Upload noch bis zu 30 s zu Ende bringen lassen
        if (powerDownGraceStartMs_ == 0) powerDownGraceStartMs_ = nowM;
      }
      if (!p_.up.busy() || nowM - powerDownGraceStartMs_ > 30000) { shutdownCalled_ = true; powerOff_(); }
    }
  }

  drawDisplay1(fb1_, m_);
  drawDisplay2(fb2_, m_);
  p_.disp1.submit(fb1_);
  p_.disp2.submit(fb2_);
}

} // namespace rx7
