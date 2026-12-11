// Taster (kurz/lang), Zündungs-Erkennung. libgpiod v2 (Bookworm). Mock: Eingabe über Tastatur.
#pragma once
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>

namespace rx7 {

enum class ButtonEvent { B1_Short, B1_Long, B2_Short, B2_Long };
const char* toString(ButtonEvent e);

// Entprellung: Rohwert muss `stableMs` lang gleich bleiben, bevor er übernommen wird.
class Debouncer {
public:
  explicit Debouncer(int stableMs, bool initial = false) : stableMs_(stableMs), state_(initial), cand_(initial) {}
  bool update(bool raw, long nowMs) {
    if (raw != cand_) { cand_ = raw; since_ = nowMs; }
    else if (cand_ != state_ && nowMs - since_ >= stableMs_) state_ = cand_;
    return state_;
  }
  bool state() const { return state_; }
private:
  int stableMs_; bool state_, cand_; long since_ = 0;
};

// Kurz/Lang-Erkennung auf entprelltem Signal. Lang feuert sofort beim Erreichen der Schwelle (während gehalten).
class PressDetector {
public:
  enum class Result { None, Short, Long };
  explicit PressDetector(int longMs) : longMs_(longMs) {}
  Result update(bool pressed, long nowMs) {
    if (pressed && !down_) { down_ = true; t0_ = nowMs; longFired_ = false; return Result::None; }
    if (pressed && down_ && !longFired_ && nowMs - t0_ >= longMs_) { longFired_ = true; return Result::Long; }
    if (!pressed && down_) { down_ = false; return longFired_ ? Result::None : Result::Short; }
    return Result::None;
  }
private:
  int longMs_; bool down_ = false, longFired_ = false; long t0_ = 0;
};

class Inputs {
public:
  Inputs();
  ~Inputs();
  void start();
  void stop();
  bool popEvent(ButtonEvent& out);
  bool ignitionOn() const { return ignition_.load(); }
  // Sekunden seit Zündung AUS (0 solange Zündung an)
  double secondsSinceIgnitionOff() const;
private:
  void run();
  void push(ButtonEvent e);
  std::atomic<bool> running_{false};
  std::thread th_, kbd_;
  std::atomic<bool> ignition_{true};
  std::atomic<long> offSinceMs_{0};
  mutable std::mutex mu_;
  std::deque<ButtonEvent> q_;
};

long nowMs();

} // namespace rx7
