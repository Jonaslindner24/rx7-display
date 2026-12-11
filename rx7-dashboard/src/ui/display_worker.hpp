// Ein Thread pro OLED: I2C-Schreiben (bis ~90 ms beim Software-Bus) blockiert nie die Hauptschleife/Animation.
#pragma once
#include "oled_driver.hpp"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace rx7 {

class DisplayWorker {
public:
  explicit DisplayWorker(Oled& o) : oled_(o) {}
  ~DisplayWorker() { stop(); }
  void start() { if (!running_.exchange(true)) th_ = std::thread([this] { run(); }); }
  void stop() {
    if (!running_.exchange(false)) return;
    cv_.notify_all();
    if (th_.joinable()) th_.join();
  }
  void submit(const Framebuffer& fb) {
    { std::lock_guard<std::mutex> lk(mu_); pending_ = fb; dirty_ = true; }
    cv_.notify_one();
  }
  void setContrast(std::uint8_t c) {
    { std::lock_guard<std::mutex> lk(mu_); contrast_ = c; contrastDirty_ = true; }
    cv_.notify_one();
  }
private:
  void run() {
    while (running_) {
      Framebuffer fb; bool doFlush = false, doContrast = false; std::uint8_t c = 0;
      {
        std::unique_lock<std::mutex> lk(mu_);
        cv_.wait_for(lk, std::chrono::milliseconds(100), [&] { return dirty_ || contrastDirty_ || !running_; });
        if (dirty_) { fb = pending_; doFlush = true; }
        if (contrastDirty_) { c = contrast_; doContrast = true; contrastDirty_ = false; }
      }
      if (doContrast) oled_.setContrast(c);
      if (doFlush) {
        const bool ok = oled_.flush(fb);
        std::lock_guard<std::mutex> lk(mu_);
        if (ok && !(pendingChangedSince(fb))) dirty_ = false;       // sonst erneut (bei Fehler oder neuem Frame)
      }
    }
  }
  bool pendingChangedSince(const Framebuffer& fb) const { return pending_ != fb; }

  Oled& oled_;
  std::atomic<bool> running_{false};
  std::thread th_;
  std::mutex mu_;
  std::condition_variable cv_;
  Framebuffer pending_;
  bool dirty_ = false, contrastDirty_ = false;
  std::uint8_t contrast_ = 0xCF;
};

} // namespace rx7
