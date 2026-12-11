// Batteriespannung über ADS1115 (I2C 0x48, A0, Spannungsteiler 47k/10k). Fehlt der ADC -> nullopt ("--").
#pragma once
#include <atomic>
#include <optional>
#include <thread>
#include <mutex>

namespace rx7 {

class BatteryMonitor {
public:
  ~BatteryMonitor() { stop(); }
  void start();
  void stop();
  std::optional<float> volts() const;
private:
  void run();
  std::atomic<bool> running_{false};
  std::thread th_;
  mutable std::mutex mu_;
  std::optional<float> v_;
};

} // namespace rx7
