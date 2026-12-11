// DS18B20 über Linux 1-Wire (/sys/bus/w1/devices/<id>/w1_slave).
// Fehlt eine ID in der Config oder der Sensor, bleibt der Wert leer ("--" im UI).
#pragma once
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace rx7 {

struct TempReading {
  std::optional<float> coolant;
  std::optional<float> oil;
};

// Reiner Parser (testbar): liefert °C oder nullopt bei CRC-Fehler / Müll / 85.0 (Power-on-Reset-Wert)
std::optional<float> parseW1Slave(const std::string& content);

class TempSensors {
public:
  TempSensors(std::string coolantId, std::string oilId);
  ~TempSensors();
  void start();
  void stop();
  TempReading latest() const;
private:
  void run();
  std::string coolantId_, oilId_;
  std::atomic<bool> running_{false};
  std::thread th_;
  mutable std::mutex mu_;
  TempReading cur_;
};

} // namespace rx7
