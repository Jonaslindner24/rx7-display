#include "framebuffer.hpp"
#include "font5x7.hpp"
#include <cstdio>
#include <cstdlib>

namespace rx7 {

void Framebuffer::pixel(int x, int y, bool on) {
  if (static_cast<unsigned>(x) >= FB_W || static_cast<unsigned>(y) >= FB_H) return;
  std::uint8_t& b = buf_[(y >> 3) * FB_W + x];
  const std::uint8_t m = static_cast<std::uint8_t>(1u << (y & 7));
  if (on) b |= m; else b &= static_cast<std::uint8_t>(~m);
}

bool Framebuffer::get(int x, int y) const {
  if (static_cast<unsigned>(x) >= FB_W || static_cast<unsigned>(y) >= FB_H) return false;
  return (buf_[(y >> 3) * FB_W + x] >> (y & 7)) & 1;
}

void Framebuffer::line(int x0, int y0, int x1, int y1, bool on) {
  const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  const int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    pixel(x0, y0, on);
    if (x0 == x1 && y0 == y1) break;
    const int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

void Framebuffer::rect(int x, int y, int w, int h, bool on) {
  if (w <= 0 || h <= 0) return;
  line(x, y, x + w - 1, y, on);
  line(x, y + h - 1, x + w - 1, y + h - 1, on);
  line(x, y, x, y + h - 1, on);
  line(x + w - 1, y, x + w - 1, y + h - 1, on);
}

void Framebuffer::fillRect(int x, int y, int w, int h, bool on) {
  for (int j = 0; j < h; ++j)
    for (int i = 0; i < w; ++i) pixel(x + i, y + j, on);
}

int Framebuffer::textWidth(const std::string& s, int scale) {
  return s.empty() ? 0 : static_cast<int>(s.size()) * 6 * scale - scale;
}

int Framebuffer::text(int x, int y, const std::string& s, int scale, bool on) {
  for (unsigned char c : s) {
    if (c < 32 || c > 127) c = '?';
    const std::uint8_t* g = FONT5X7[c - 32];
    for (int col = 0; col < 5; ++col)
      for (int row = 0; row < 7; ++row)
        if ((g[col] >> row) & 1)
          fillRect(x + col * scale, y + row * scale, scale, scale, on);
    x += 6 * scale;
  }
  return x;
}

void Framebuffer::textCentered(int y, const std::string& s, int scale, bool on) {
  text((FB_W - textWidth(s, scale)) / 2, y, s, scale, on);
}

std::string Framebuffer::toAscii() const {
  std::string out;
  for (int y = 0; y < FB_H; y += 2) {
    for (int x = 0; x < FB_W; ++x) {
      const bool t = get(x, y), b = get(x, y + 1);
      out += (t && b) ? "\xE2\x96\x88" : t ? "\xE2\x96\x80" : b ? "\xE2\x96\x84" : " ";
    }
    out += '\n';
  }
  return out;
}

bool Framebuffer::saveBmp(const std::string& path) const {
  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const std::uint32_t rowBytes = FB_W / 8;                 // 16, durch 4 teilbar
  const std::uint32_t dataSize = rowBytes * FB_H;
  const std::uint32_t offset = 14 + 40 + 8;
  auto w16 = [&](std::uint16_t v) { std::fputc(v & 0xFF, f); std::fputc(v >> 8, f); };
  auto w32 = [&](std::uint32_t v) { w16(v & 0xFFFF); w16(v >> 16); };
  std::fputs("BM", f); w32(offset + dataSize); w32(0); w32(offset);
  w32(40); w32(FB_W); w32(FB_H); w16(1); w16(1); w32(0); w32(dataSize);
  w32(2835); w32(2835); w32(2); w32(2);
  w32(0x00000000);   // Index 0 = schwarz
  w32(0x00FFFFFF);   // Index 1 = weiß (leuchtendes Pixel)
  for (int y = FB_H - 1; y >= 0; --y)                       // BMP ist bottom-up
    for (int bx = 0; bx < FB_W / 8; ++bx) {
      std::uint8_t v = 0;
      for (int k = 0; k < 8; ++k) v = static_cast<std::uint8_t>((v << 1) | (get(bx * 8 + k, y) ? 1 : 0));
      std::fputc(v, f);
    }
  std::fclose(f);
  return true;
}

} // namespace rx7
