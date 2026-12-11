#include "wireframe_car.hpp"
#include <cmath>
#include <vector>

#if __has_include("frames.hpp")
  #include "frames.hpp"     // inline constexpr unsigned FRAME_COUNT; inline constexpr uint8_t FRAMES[FRAME_COUNT][1024];
  #define HAVE_FRAMES 1
#else
  #define HAVE_FRAMES 0
#endif

namespace rx7 {
namespace {

struct V3 { double x, y, z; };
struct Edge { int a, b; };

// Seitenprofil (x = Länge, + = Front; y = Höhe) im Uhrzeigersinn, Maße in Metern (FC3S ~4,3 x 1,7 x 1,27)
struct P2 { double x, y, half; };           // half = halbe Breite an dieser Stelle
const P2 PROFILE[] = {
  { 2.15, 0.28, 0.82},   // 0  Frontschürze unten
  { 2.15, 0.55, 0.82},   // 1  Nase
  { 1.95, 0.68, 0.84},   // 2  Hauben-Vorderkante
  { 0.85, 0.82, 0.86},   // 3  Haubenende / Scheibenfuß
  { 0.20, 1.22, 0.66},   // 4  Dachvorderkante
  {-0.70, 1.24, 0.66},   // 5  Dachhinterkante
  {-1.75, 0.94, 0.80},   // 6  Heckscheibenfuß
  {-2.12, 0.90, 0.84},   // 7  Heckkante (Spoilerlippe)
  {-2.15, 0.45, 0.84},   // 8  Heck unten
  {-1.90, 0.20, 0.82},   // 9  Heck-Schweller
  { 1.90, 0.20, 0.82},   // 10 Front-Schweller
};
constexpr int NP = sizeof(PROFILE) / sizeof(PROFILE[0]);

void addCircle(std::vector<V3>& v, std::vector<Edge>& e, double cx, double cy, double cz, double r, int n) {
  const int base = static_cast<int>(v.size());
  for (int i = 0; i < n; ++i) {
    const double a = 2 * M_PI * i / n;
    v.push_back({cx + r * std::cos(a), cy + r * std::sin(a), cz});
    e.push_back({base + i, base + (i + 1) % n});
  }
}

struct Model {
  std::vector<V3> v; std::vector<Edge> e;
  Model() {
    // Karosserie: linke und rechte Seite + Querverbindungen
    for (int side = 0; side < 2; ++side)
      for (int i = 0; i < NP; ++i) v.push_back({PROFILE[i].x, PROFILE[i].y, (side ? -1 : 1) * PROFILE[i].half});
    for (int side = 0; side < 2; ++side)
      for (int i = 0; i < NP; ++i) e.push_back({side * NP + i, side * NP + (i + 1) % NP});
    for (int i : {0, 1, 2, 3, 4, 5, 6, 7, 8}) e.push_back({i, NP + i});      // Quer-Kanten (ohne Schweller)
    // Räder (je Seite zwei), 10-Ecke
    for (int side = 0; side < 2; ++side)
      for (double wx : {1.30, -1.30})
        addCircle(v, e, wx, 0.31, (side ? -1 : 1) * 0.86, 0.31, 10);
    // Klappscheinwerfer (hochgestellt) auf der Haube: kleine Kästen
    for (int side = 0; side < 2; ++side) {
      const double z0 = (side ? -1 : 1) * 0.36, z1 = (side ? -1 : 1) * 0.74;
      const int b = static_cast<int>(v.size());
      v.push_back({1.80, 0.70, z0}); v.push_back({1.80, 0.70, z1});
      v.push_back({1.80, 0.86, z1}); v.push_back({1.80, 0.86, z0});
      e.push_back({b, b + 1}); e.push_back({b + 1, b + 2}); e.push_back({b + 2, b + 3}); e.push_back({b + 3, b});
    }
    // Seitenfenster-Linie (Gürtellinie)
    const int b = static_cast<int>(v.size());
    for (int side = 0; side < 2; ++side) {
      const double z = (side ? -1 : 1) * 0.78;
      v.push_back({0.80, 0.84, z}); v.push_back({-1.80, 0.90, z});
    }
    e.push_back({b, b + 1}); e.push_back({b + 2, b + 3});
  }
};

} // namespace

void drawWireframeCar(Framebuffer& fb, double t) {
#if HAVE_FRAMES
  if (FRAME_COUNT > 0) {
    const unsigned idx = static_cast<unsigned>(t * 15.0) % FRAME_COUNT;
    for (int y = 0; y < FB_H; ++y)
      for (int x = 0; x < FB_W; ++x)
        fb.pixel(x, y, (FRAMES[idx][(y >> 3) * FB_W + x] >> (y & 7)) & 1);
    return;
  }
#endif
  static const Model m;
  const double yaw = t * 2.0 * M_PI / 12.0;               // eine Umdrehung in 12 s
  const double pitch = 0.30;                               // leichte Draufsicht
  const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
  const double dist = 12.0, focal = 300.0;

  std::vector<std::pair<int, int>> pts(m.v.size());
  for (std::size_t i = 0; i < m.v.size(); ++i) {
    double x = m.v[i].x, y = m.v[i].y - 0.65, z = m.v[i].z;   // Modell um Schwerpunkt zentrieren
    const double x1 = x * cy - z * sy, z1 = x * sy + z * cy;  // Drehung um Hochachse
    const double y2 = y * cp - z1 * sp, z2 = y * sp + z1 * cp; // Kippung
    const double k = focal / (dist + z2);
    pts[i] = { FB_W / 2 + static_cast<int>(std::lround(x1 * k)), FB_H / 2 + 1 - static_cast<int>(std::lround(y2 * k)) };
  }
  for (const Edge& ed : m.e) fb.line(pts[ed.a].first, pts[ed.a].second, pts[ed.b].first, pts[ed.b].second);
}

} // namespace rx7
