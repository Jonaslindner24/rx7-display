#include "battery.hpp"
#include "config.hpp"
#include <chrono>
#include <cmath>

#if !MOCK_HARDWARE
  #include <fcntl.h>
  #include <linux/i2c-dev.h>
  #include <sys/ioctl.h>
  #include <unistd.h>
#endif

namespace rx7 {

void BatteryMonitor::start() {
  if (running_.exchange(true)) return;
  th_ = std::thread([this] { run(); });
}
void BatteryMonitor::stop() {
  if (!running_.exchange(false)) return;
  if (th_.joinable()) th_.join();
}
std::optional<float> BatteryMonitor::volts() const {
  std::lock_guard<std::mutex> lk(mu_);
  return v_;
}

#if MOCK_HARDWARE
void BatteryMonitor::run() {
  double t = 0;
  while (running_) {
    { std::lock_guard<std::mutex> lk(mu_); v_ = static_cast<float>(13.9 + 0.15 * std::sin(t)); }
    t += 0.3;
    for (int i = 0; i < 10 && running_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
}
#else
void BatteryMonitor::run() {
  int fd = -1;
  while (running_) {
    std::optional<float> out;
    if (fd < 0) {
      fd = ::open(cfg::ADS_I2C_DEV, O_RDWR);
      if (fd >= 0 && ::ioctl(fd, I2C_SLAVE, cfg::ADS_ADDR) < 0) { ::close(fd); fd = -1; }
    }
    if (fd >= 0) {
      // Config: OS=1 (Single-Shot starten), MUX=100 (A0 gegen GND), PGA=001 (±4,096 V), Mode=1 (Single), 128 SPS
      const unsigned char cfgw[3] = {0x01, 0xC3, 0x83};
      if (::write(fd, cfgw, 3) == 3) {
        std::this_thread::sleep_for(std::chrono::milliseconds(12));
        const unsigned char ptr = 0x00;
        unsigned char r[2];
        if (::write(fd, &ptr, 1) == 1 && ::read(fd, r, 2) == 2) {
          const short raw = static_cast<short>((r[0] << 8) | r[1]);
          if (raw > 0) out = static_cast<float>(raw * 4.096 / 32768.0 * cfg::BATT_DIVIDER);
        }
      } else { ::close(fd); fd = -1; }
    }
    { std::lock_guard<std::mutex> lk(mu_); v_ = out; }
    for (int i = 0; i < 10 && running_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  if (fd >= 0) ::close(fd);
}
#endif

} // namespace rx7
