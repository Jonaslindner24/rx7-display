#include "buttons.hpp"
#include "config.hpp"
#include <cstdio>
#include <iostream>
#include <string>

#if !MOCK_HARDWARE
  #include <gpiod.h>
#endif

namespace rx7 {

long nowMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

const char* toString(ButtonEvent e) {
  switch (e) {
    case ButtonEvent::B1_Short: return "T1 kurz";
    case ButtonEvent::B1_Long:  return "T1 lang";
    case ButtonEvent::B2_Short: return "T2 kurz";
    case ButtonEvent::B2_Long:  return "T2 lang";
  }
  return "?";
}

Inputs::Inputs() = default;
Inputs::~Inputs() { stop(); }

void Inputs::start() {
  if (running_.exchange(true)) return;
  th_ = std::thread([this] { run(); });
}
void Inputs::stop() {
  if (!running_.exchange(false)) return;
  if (th_.joinable()) th_.join();
  if (kbd_.joinable()) kbd_.detach();     // blockiert evtl. in getline (nur Mock)
}
void Inputs::push(ButtonEvent e) {
  std::lock_guard<std::mutex> lk(mu_);
  if (q_.size() < 16) q_.push_back(e);
}
bool Inputs::popEvent(ButtonEvent& out) {
  std::lock_guard<std::mutex> lk(mu_);
  if (q_.empty()) return false;
  out = q_.front(); q_.pop_front();
  return true;
}
double Inputs::secondsSinceIgnitionOff() const {
  if (ignition_.load()) return 0.0;
  return (nowMs() - offSinceMs_.load()) / 1000.0;
}

#if MOCK_HARDWARE
// MOCK: Zeilen auf stdin:  1 = T1 kurz, 1l = T1 lang, 2 = T2 kurz, 2l = T2 lang, i = Zündung umschalten
void Inputs::run() {
  kbd_ = std::thread([this] {
    std::string line;
    while (running_ && std::getline(std::cin, line)) {
      if      (line == "1")  push(ButtonEvent::B1_Short);
      else if (line == "1l") push(ButtonEvent::B1_Long);
      else if (line == "2")  push(ButtonEvent::B2_Short);
      else if (line == "2l") push(ButtonEvent::B2_Long);
      else if (line == "i") {
        const bool now = !ignition_.load();
        if (!now) offSinceMs_ = nowMs();
        ignition_ = now;
      }
    }
  });
  while (running_) std::this_thread::sleep_for(std::chrono::milliseconds(50));
}
#else
void Inputs::run() {
  gpiod_chip* chip = gpiod_chip_open(cfg::GPIO_CHIP);
  if (!chip) { std::fprintf(stderr, "[gpio] %s nicht zu öffnen\n", cfg::GPIO_CHIP); return; }

  gpiod_line_settings* ls = gpiod_line_settings_new();
  gpiod_line_settings_set_direction(ls, GPIOD_LINE_DIRECTION_INPUT);
  gpiod_line_settings_set_bias(ls, GPIOD_LINE_BIAS_PULL_UP);
  gpiod_line_config* lc = gpiod_line_config_new();
  const unsigned offs[3] = {cfg::PIN_BTN1, cfg::PIN_BTN2, cfg::PIN_IGNITION};
  gpiod_line_config_add_line_settings(lc, offs, 3, ls);
  gpiod_request_config* rc = gpiod_request_config_new();
  gpiod_request_config_set_consumer(rc, "rx7-dashboard");
  gpiod_line_request* req = gpiod_chip_request_lines(chip, rc, lc);
  gpiod_request_config_free(rc); gpiod_line_config_free(lc); gpiod_line_settings_free(ls);
  if (!req) { std::fprintf(stderr, "[gpio] Pins belegt/nicht verfügbar\n"); gpiod_chip_close(chip); return; }

  // Alle drei Eingänge sind aktiv LOW.
  Debouncer d1(cfg::BTN_DEBOUNCE_MS), d2(cfg::BTN_DEBOUNCE_MS), di(cfg::IGN_DEBOUNCE_MS, true);
  PressDetector p1(cfg::BTN_LONGPRESS_MS), p2(cfg::BTN_LONGPRESS_MS);
  auto low = [&](unsigned pin) { return gpiod_line_request_get_value(req, pin) == GPIOD_LINE_VALUE_INACTIVE; };

  while (running_) {
    const long t = nowMs();
    const bool b1 = d1.update(low(cfg::PIN_BTN1), t);
    const bool b2 = d2.update(low(cfg::PIN_BTN2), t);
    const bool ig = di.update(low(cfg::PIN_IGNITION), t);

    switch (p1.update(b1, t)) { case PressDetector::Result::Short: push(ButtonEvent::B1_Short); break;
                                case PressDetector::Result::Long:  push(ButtonEvent::B1_Long);  break; default: break; }
    switch (p2.update(b2, t)) { case PressDetector::Result::Short: push(ButtonEvent::B2_Short); break;
                                case PressDetector::Result::Long:  push(ButtonEvent::B2_Long);  break; default: break; }

    if (ig != ignition_.load()) {
      if (!ig) offSinceMs_ = t;
      ignition_ = ig;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(cfg::GPIO_POLL_MS));
  }
  gpiod_line_request_release(req);
  gpiod_chip_close(chip);
}
#endif

} // namespace rx7
