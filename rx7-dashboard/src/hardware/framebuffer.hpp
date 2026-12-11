// 128x64 1-bit Framebuffer im SSD1306-Seitenformat (8 Pages x 128 Spalten).
#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace rx7 {

inline constexpr int FB_W = 128;
inline constexpr int FB_H = 64;

class Framebuffer {
public:
  void clear(bool on = false) { buf_.fill(on ? 0xFF : 0x00); }
  void pixel(int x, int y, bool on = true);
  bool get(int x, int y) const;
  void line(int x0, int y0, int x1, int y1, bool on = true);
  void rect(int x, int y, int w, int h, bool on = true);
  void fillRect(int x, int y, int w, int h, bool on = true);
  // Text, scale 1 = 5x7 (Zeichenabstand 6 px). Gibt x-Position nach dem Text zurück.
  int  text(int x, int y, const std::string& s, int scale = 1, bool on = true);
  static int textWidth(const std::string& s, int scale = 1);
  // Text horizontal zentriert
  void textCentered(int y, const std::string& s, int scale = 1, bool on = true);

  const std::uint8_t* data() const { return buf_.data(); }
  bool operator==(const Framebuffer& o) const { return buf_ == o.buf_; }
  bool operator!=(const Framebuffer& o) const { return !(*this == o); }

  // Debug/Mock-Ausgabe
  std::string toAscii() const;                       // Terminal (Halbblock-Zeichen)
  bool saveBmp(const std::string& path) const;       // 1-bit BMP 128x64

private:
  std::array<std::uint8_t, FB_W * FB_H / 8> buf_{};
};

} // namespace rx7
