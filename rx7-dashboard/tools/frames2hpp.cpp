// Eigene Animation einbinden:  frames2hpp assets/frames.hpp frame00.pgm frame01.pgm ...
// PGM (P5, 128x64) erzeugen z.B. mit ImageMagick:
//   convert auto01.png -resize 128x64 -background black -gravity center -extent 128x64 -colorspace Gray -threshold 50% frame01.pgm
// Danach neu bauen: die Datei assets/frames.hpp wird automatisch erkannt und ersetzt das Drahtgittermodell.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static bool readPgm(const char* path, std::vector<unsigned char>& px) {
  std::ifstream f(path, std::ios::binary);
  std::string magic; int w, h, mx;
  if (!(f >> magic >> w >> h >> mx) || magic != "P5" || w != 128 || h != 64) return false;
  f.get();
  px.resize(128 * 64);
  f.read(reinterpret_cast<char*>(px.data()), px.size());
  return static_cast<bool>(f);
}

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "Aufruf: %s out.hpp frame*.pgm\n", argv[0]); return 1; }
  std::ofstream out(argv[1]);
  const int n = argc - 2;
  out << "// automatisch erzeugt von frames2hpp\n#pragma once\n#include <cstdint>\n"
      << "inline constexpr unsigned FRAME_COUNT = " << n << ";\n"
      << "inline constexpr std::uint8_t FRAMES[" << n << "][1024] = {\n";
  for (int i = 0; i < n; ++i) {
    std::vector<unsigned char> px;
    if (!readPgm(argv[i + 2], px)) { std::fprintf(stderr, "%s: kein 128x64 P5-PGM\n", argv[i + 2]); return 1; }
    out << "{";
    for (int page = 0; page < 8; ++page)
      for (int x = 0; x < 128; ++x) {
        unsigned v = 0;
        for (int b = 0; b < 8; ++b) if (px[(page * 8 + b) * 128 + x] > 127) v |= 1u << b;
        out << "0x" << std::hex << v << std::dec << ",";
      }
    out << "},\n";
  }
  out << "};\n";
  std::printf("%d Frames -> %s\n", n, argv[1]);
  return 0;
}
