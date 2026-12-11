// SSD1306 128x64 über Linux i2c-dev. Im Mock-Modus: schreibt BMP-Dateien statt I2C.
#pragma once
#include "framebuffer.hpp"
#include <chrono>
#include <string>

namespace rx7 {

class Oled {
public:
  Oled(std::string name, std::string i2cDev, std::uint8_t addr);
  ~Oled();
  Oled(const Oled&) = delete;
  Oled& operator=(const Oled&) = delete;

  bool begin();                       // Display initialisieren; false = nicht erreichbar
  bool flush(const Framebuffer& fb);  // Nur bei geändertem Inhalt; false = I2C-Fehler (Re-Init wird automatisch versucht)
  void setContrast(std::uint8_t c);
  void setPower(bool on);
  bool ok() const { return ready_; }
  const std::string& name() const { return name_; }

private:
  bool writeCmds(const std::uint8_t* cmds, std::size_t n);
  bool initSequence();

  std::string name_, dev_;
  std::uint8_t addr_;
  int fd_ = -1;
  bool ready_ = false;
  bool haveLast_ = false;
  Framebuffer last_;
  std::chrono::steady_clock::time_point lastRetry_{};
  std::chrono::steady_clock::time_point lastDump_{};
};

} // namespace rx7
