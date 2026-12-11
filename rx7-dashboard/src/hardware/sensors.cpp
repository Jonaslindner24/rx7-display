#include "sensors.hpp"
#include <chrono>
#include <cmath>
#include <fstream>
#include <sstream>

namespace rx7 {

std::optional<float> parseW1Slave(const std::string& content) {
  const auto nl = content.find('\n');
  if (nl == std::string::npos) return std::nullopt;
  if (content.substr(0, nl).find("YES") == std::string::npos) return std::nullopt;   // CRC schlecht
  const auto t = content.find("t=", nl);
  if (t == std::string::npos) return std::nullopt;
  try {
    const float c = std::stoi(content.substr(t + 2)) / 1000.0f;
    if (c == 85.0f) return std::nullopt;               // Reset-Wert des DS18B20 -> verwerfen
    if (c < -55.0f || c > 125.0f) return std::nullopt;
    return c;
  } catch (...) { return std::nullopt; }
}

TempSensors::TempSensors(std::string c, std::string o) : coolantId_(std::move(c)), oilId_(std::move(o)) {}
TempSensors::~TempSensors() { stop(); }

void TempSensors::start() {
  if (running_.exchange(true)) return;
  th_ = std::thread([this] { run(); });
}
void TempSensors::stop() {
  if (!running_.exchange(false)) return;
  if (th_.joinable()) th_.join();
}
TempReading TempSensors::latest() const {
  std::lock_guard<std::mutex> lk(mu_);
  return cur_;
}

#if MOCK_HARDWARE
// MOCK: Warmlaufkurve (Kühlwasser 20 -> 85 °C in ~3 min, Öl träger)
void TempSensors::run() {
  const auto t0 = std::chrono::steady_clock::now();
  while (running_) {
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    TempReading r;
    r.coolant = static_cast<float>(20.0 + 65.0 * (1.0 - std::exp(-t / 70.0)));
    r.oil     = static_cast<float>(18.0 + 80.0 * (1.0 - std::exp(-t / 150.0)));
    { std::lock_guard<std::mutex> lk(mu_); cur_ = r; }
    for (int i = 0; i < 10 && running_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
}
#else
static std::optional<float> readSensor(const std::string& id) {
  if (id.empty()) return std::nullopt;
  std::ifstream f("/sys/bus/w1/devices/" + id + "/w1_slave");
  if (!f) return std::nullopt;
  std::stringstream ss; ss << f.rdbuf();
  return parseW1Slave(ss.str());
}

void TempSensors::run() {
  while (running_) {
    TempReading r;
    r.coolant = readSensor(coolantId_);                // jeder Lesevorgang blockiert ~750 ms -> eigener Thread
    r.oil     = readSensor(oilId_);
    { std::lock_guard<std::mutex> lk(mu_); cur_ = r; }
    for (int i = 0; i < 10 && running_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
}
#endif

} // namespace rx7
