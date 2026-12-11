#include "oled_driver.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>

#if !MOCK_HARDWARE
  #include <fcntl.h>
  #include <linux/i2c-dev.h>
  #include <sys/ioctl.h>
  #include <unistd.h>
#endif

namespace rx7 {

Oled::Oled(std::string name, std::string i2cDev, std::uint8_t addr)
  : name_(std::move(name)), dev_(std::move(i2cDev)), addr_(addr) {}

Oled::~Oled() {
#if !MOCK_HARDWARE
  if (fd_ >= 0) {
    const std::uint8_t off[] = {0xAE};
    writeCmds(off, 1);
    ::close(fd_);
  }
#endif
}

#if MOCK_HARDWARE
// ----------------------------------------------------------------- MOCK
bool Oled::begin() {
  const char* dir = std::getenv("RX7_MOCK_DIR");
  std::filesystem::create_directories(dir ? dir : "mock_out");
  ready_ = true;
  return true;
}
bool Oled::writeCmds(const std::uint8_t*, std::size_t) { return true; }
bool Oled::initSequence() { return true; }
void Oled::setContrast(std::uint8_t) {}
void Oled::setPower(bool) {}
bool Oled::flush(const Framebuffer& fb) {
  using namespace std::chrono;
  if (haveLast_ && fb == last_) return true;
  last_ = fb; haveLast_ = true;
  const auto now = steady_clock::now();
  if (now - lastDump_ >= milliseconds(500)) {          // BMP max. 2x pro Sekunde
    lastDump_ = now;
    const char* dir = std::getenv("RX7_MOCK_DIR");
    fb.saveBmp(std::string(dir ? dir : "mock_out") + "/" + name_ + ".bmp");
  }
  return true;
}
#else
// ----------------------------------------------------------------- ECHTE HARDWARE
bool Oled::writeCmds(const std::uint8_t* cmds, std::size_t n) {
  std::vector<std::uint8_t> buf(n + 1);
  buf[0] = 0x00;                                       // Co=0, D/C#=0 -> Kommandos
  std::memcpy(buf.data() + 1, cmds, n);
  return ::write(fd_, buf.data(), buf.size()) == static_cast<ssize_t>(buf.size());
}

bool Oled::initSequence() {
  static const std::uint8_t init[] = {
    0xAE,             // Display aus
    0xD5, 0x80,       // Takt
    0xA8, 0x3F,       // Multiplex 64
    0xD3, 0x00,       // Offset 0
    0x40,             // Startzeile 0
    0x8D, 0x14,       // Ladungspumpe an
    0x20, 0x00,       // Horizontal Addressing Mode
    0xA1, 0xC8,       // Segment/COM remap (Standard-Ausrichtung der 0.96" Module)
    0xDA, 0x12,       // COM-Pins
    0x81, 0xCF,       // Kontrast
    0xD9, 0xF1,       // Pre-charge
    0xDB, 0x40,       // VCOMH
    0xA4, 0xA6,       // RAM anzeigen, nicht invertiert
    0x2E,             // Scrolling aus
    0xAF              // Display an
  };
  return writeCmds(init, sizeof init);
}

bool Oled::begin() {
  if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
  ready_ = false;
  fd_ = ::open(dev_.c_str(), O_RDWR);
  if (fd_ < 0) { std::fprintf(stderr, "[%s] %s nicht lesbar\n", name_.c_str(), dev_.c_str()); return false; }
  if (::ioctl(fd_, I2C_SLAVE, addr_) < 0) { ::close(fd_); fd_ = -1; return false; }
  if (!initSequence()) {
    std::fprintf(stderr, "[%s] kein ACK bei 0x%02X auf %s\n", name_.c_str(), addr_, dev_.c_str());
    ::close(fd_); fd_ = -1; return false;
  }
  ready_ = true; haveLast_ = false;
  return true;
}

void Oled::setContrast(std::uint8_t c) { if (ready_) { const std::uint8_t cmd[] = {0x81, c}; writeCmds(cmd, 2); } }
void Oled::setPower(bool on)           { if (ready_) { const std::uint8_t cmd[] = {static_cast<std::uint8_t>(on ? 0xAF : 0xAE)}; writeCmds(cmd, 1); } }

bool Oled::flush(const Framebuffer& fb) {
  using namespace std::chrono;
  if (!ready_) {                                       // I2C im Auto kann kurz ausfallen -> alle 2 s neu versuchen
    const auto now = steady_clock::now();
    if (now - lastRetry_ < seconds(2)) return false;
    lastRetry_ = now;
    if (!begin()) return false;
  }
  if (haveLast_ && fb == last_) return true;
  static const std::uint8_t win[] = {0x21, 0, FB_W - 1, 0x22, 0, FB_H / 8 - 1};
  if (!writeCmds(win, sizeof win)) { ready_ = false; return false; }
  std::vector<std::uint8_t> buf(1 + FB_W * FB_H / 8);
  buf[0] = 0x40;                                       // Daten
  std::memcpy(buf.data() + 1, fb.data(), FB_W * FB_H / 8);
  if (::write(fd_, buf.data(), buf.size()) != static_cast<ssize_t>(buf.size())) { ready_ = false; return false; }
  last_ = fb; haveLast_ = true;
  return true;
}
#endif

} // namespace rx7
