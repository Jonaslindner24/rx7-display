#include "gps_reader.hpp"
#include "config.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

#if !MOCK_HARDWARE
  #include <fcntl.h>
  #include <sys/select.h>
  #include <termios.h>
  #include <unistd.h>
#endif

namespace rx7 {

// ------------------------------------------------------------------ Haversine
double haversine_m(double lat1, double lon1, double lat2, double lon2) {
  constexpr double R = 6371008.8;                 // mittlerer Erdradius [m]
  constexpr double D2R = M_PI / 180.0;
  const double dlat = (lat2 - lat1) * D2R, dlon = (lon2 - lon1) * D2R;
  const double a = std::sin(dlat / 2) * std::sin(dlat / 2) +
                   std::cos(lat1 * D2R) * std::cos(lat2 * D2R) * std::sin(dlon / 2) * std::sin(dlon / 2);
  return 2 * R * std::asin(std::min(1.0, std::sqrt(a)));
}

// ------------------------------------------------------------------ Parser
bool NmeaParser::checksumOk(const std::string& line) {
  const auto s = line.find('$'), e = line.find('*');
  if (s == std::string::npos || e == std::string::npos || e < s) return false;
  if (e + 3 > line.size()) return false;               // zwei Hex-Ziffern müssen folgen
  unsigned char cs = 0;
  for (auto i = s + 1; i < e; ++i) cs ^= static_cast<unsigned char>(line[i]);
  unsigned given = 0;
  if (std::sscanf(line.c_str() + e + 1, "%2x", &given) != 1) return false;
  return cs == given;
}

std::vector<std::string> NmeaParser::split(const std::string& s) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if (c == ',' || c == '*') { out.push_back(cur); cur.clear(); if (c == '*') break; }
    else cur += c;
  }
  if (out.empty() || s.find('*') == std::string::npos) out.push_back(cur);
  return out;
}

bool NmeaParser::parseCoord(const std::string& v, const std::string& hemi, double& out) {
  const auto dot = v.find('.');
  if (dot == std::string::npos || dot < 3 || hemi.empty()) return false;
  try {
    const double deg = std::stod(v.substr(0, dot - 2));
    const double min = std::stod(v.substr(dot - 2));
    out = deg + min / 60.0;
  } catch (...) { return false; }
  if (hemi[0] == 'S' || hemi[0] == 'W') out = -out;
  return true;
}

void NmeaParser::recompute() {
  fix_.valid = rmcValid_ && ggaQuality_ != 0;
}

bool NmeaParser::feed(const std::string& raw) {
  std::string line = raw;
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
  if (line.size() < 10 || !checksumOk(line)) return false;
  auto f = split(line.substr(line.find('$') + 1));
  if (f.empty() || f[0].size() < 5) return false;
  const std::string type = f[0].substr(f[0].size() - 3);   // GPRMC / GNRMC -> RMC

  if (type == "RMC" && f.size() >= 10) {
    rmcValid_ = (f[2] == "A");
    if (rmcValid_) {
      double la, lo;
      if (parseCoord(f[3], f[4], la) && parseCoord(f[5], f[6], lo)) { fix_.lat = la; fix_.lon = lo; }
      fix_.speed_kmh  = f[7].empty() ? 0 : std::atof(f[7].c_str()) * 1.852;
      fix_.course_deg = f[8].empty() ? fix_.course_deg : std::atof(f[8].c_str());
      if (f[1].size() >= 6 && f[9].size() == 6) {
        std::tm t{};
        t.tm_hour = std::atoi(f[1].substr(0, 2).c_str());
        t.tm_min  = std::atoi(f[1].substr(2, 2).c_str());
        t.tm_sec  = std::atoi(f[1].substr(4, 2).c_str());
        t.tm_mday = std::atoi(f[9].substr(0, 2).c_str());
        t.tm_mon  = std::atoi(f[9].substr(2, 2).c_str()) - 1;
        t.tm_year = std::atoi(f[9].substr(4, 2).c_str()) + 100;
        fix_.utc = timegm(&t);
      }
    } else {
      fix_.speed_kmh = 0;
    }
    ++fix_.seq;
    recompute();
    return true;
  }
  if (type == "GGA" && f.size() >= 11) {
    ggaQuality_ = f[6].empty() ? 0 : std::atoi(f[6].c_str());
    fix_.sats = f[7].empty() ? 0 : std::atoi(f[7].c_str());
    fix_.hdop = f[8].empty() ? 99.0 : std::atof(f[8].c_str());
    fix_.has_alt = !f[9].empty() && ggaQuality_ > 0;
    if (fix_.has_alt) fix_.alt_m = std::atof(f[9].c_str());
    recompute();
    return true;
  }
  return false;
}

// ------------------------------------------------------------------ Odometer
void TripOdometer::update(const GpsFix& f) {
  if (f.seq == lastSeq_) return;
  lastSeq_ = f.seq;
  if (!f.valid || f.hdop > cfg::GPS_MAX_HDOP) return;
  if (!havePrev_) { plat_ = f.lat; plon_ = f.lon; havePrev_ = true; return; }
  if (f.speed_kmh < cfg::GPS_MIN_SPEED_KMH) return;          // Stillstand -> Position nicht nachführen
  const double d = haversine_m(plat_, plon_, f.lat, f.lon);
  if (d >= cfg::GPS_MIN_SEGMENT_M && d <= cfg::GPS_MAX_SEGMENT_M) {
    km_ += d / 1000.0;
    plat_ = f.lat; plon_ = f.lon;
  } else if (d > cfg::GPS_MAX_SEGMENT_M) {                   // Sprung: neu aufsetzen, nicht zählen
    plat_ = f.lat; plon_ = f.lon;
  }
}

// ------------------------------------------------------------------ Reader
GpsReader::GpsReader(std::string device) : device_(std::move(device)) {}
GpsReader::~GpsReader() { stop(); }

void GpsReader::start() {
  if (running_.exchange(true)) return;
  th_ = std::thread([this] { run(); });
}
void GpsReader::stop() {
  if (!running_.exchange(false)) return;
  if (th_.joinable()) th_.join();
}
GpsFix GpsReader::latest() const {
  std::lock_guard<std::mutex> lk(mu_);
  return parser_.fix();
}

#if MOCK_HARDWARE
// ----------------------------------------------------------------- MOCK: simuliert Fahrt durch Wien (erzeugt echte NMEA-Sätze)
static std::string nmeaWrap(const std::string& body) {
  unsigned char cs = 0;
  for (unsigned char c : body) cs ^= c;
  char tail[8];
  std::snprintf(tail, sizeof tail, "*%02X", cs);
  return "$" + body + tail;
}
static std::string nmeaCoord(double deg, bool lat) {
  const double a = std::fabs(deg);
  const int d = static_cast<int>(a);
  char buf[32];
  std::snprintf(buf, sizeof buf, lat ? "%02d%07.4f" : "%03d%07.4f", d, (a - d) * 60.0);
  return buf;
}

void GpsReader::run() {
  double lat = 48.2084, lon = 16.3731;               // Stephansplatz
  int t = 0;
  while (running_) {
    const bool fixed = t >= 3;                       // erste 3 s ohne Fix
    std::time_t now = std::time(nullptr);
    std::tm g{}; gmtime_r(&now, &g);
    char hhmmss[16], ddmmyy[16];
    std::strftime(hhmmss, sizeof hhmmss, "%H%M%S.00", &g);
    std::strftime(ddmmyy, sizeof ddmmyy, "%d%m%y", &g);
    const double v = 14.0;                           // 50 km/h
    if (fixed) { lon += v / (111320.0 * std::cos(lat * M_PI / 180.0)); lat += 0.4 * v / 111320.0 * std::sin(t / 30.0); }
    char rmc[200], gga[200];
    if (fixed) {
      std::snprintf(rmc, sizeof rmc, "GPRMC,%s,A,%s,%c,%s,%c,%.1f,84.0,%s,,,A", hhmmss,
                    nmeaCoord(lat, true).c_str(), lat >= 0 ? 'N' : 'S',
                    nmeaCoord(lon, false).c_str(), lon >= 0 ? 'E' : 'W', v / 0.514444, ddmmyy);
      std::snprintf(gga, sizeof gga, "GPGGA,%s,%s,%c,%s,%c,1,09,1.1,171.0,M,44.0,M,,", hhmmss,
                    nmeaCoord(lat, true).c_str(), lat >= 0 ? 'N' : 'S',
                    nmeaCoord(lon, false).c_str(), lon >= 0 ? 'E' : 'W');
    } else {
      std::snprintf(rmc, sizeof rmc, "GPRMC,%s,V,,,,,,,%s,,,N", hhmmss, ddmmyy);
      std::snprintf(gga, sizeof gga, "GPGGA,%s,,,,,0,00,99.9,,,,,,", hhmmss);
    }
    {
      std::lock_guard<std::mutex> lk(mu_);
      parser_.feed(nmeaWrap(gga));
      parser_.feed(nmeaWrap(rmc));
    }
    ++t;
    for (int i = 0; i < 10 && running_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
}
#else
// ----------------------------------------------------------------- ECHT: serieller Port
static speed_t baudConst(int b) {
  switch (b) { case 4800: return B4800; case 19200: return B19200; case 38400: return B38400;
               case 57600: return B57600; case 115200: return B115200; default: return B9600; }
}

void GpsReader::run() {
  int fd = -1;
  std::string acc;
  while (running_) {
    if (fd < 0) {                                    // (Wieder-)Verbinden, z.B. USB-GPS neu eingesteckt
      fd = ::open(device_.c_str(), O_RDONLY | O_NOCTTY | O_NONBLOCK);
      if (fd >= 0) {
        termios tio{};
        tcgetattr(fd, &tio);
        cfmakeraw(&tio);
        cfsetispeed(&tio, baudConst(cfg::GPS_BAUD));
        cfsetospeed(&tio, baudConst(cfg::GPS_BAUD));
        tio.c_cflag |= CLOCAL | CREAD;
        tcsetattr(fd, TCSANOW, &tio);
      } else {
        for (int i = 0; i < 20 && running_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        continue;
      }
    }
    fd_set rs; FD_ZERO(&rs); FD_SET(fd, &rs);
    timeval tv{0, 200000};
    const int r = select(fd + 1, &rs, nullptr, nullptr, &tv);
    if (r <= 0) continue;
    char buf[256];
    const ssize_t n = ::read(fd, buf, sizeof buf);
    if (n <= 0) { ::close(fd); fd = -1; continue; }
    acc.append(buf, static_cast<std::size_t>(n));
    std::size_t pos;
    while ((pos = acc.find('\n')) != std::string::npos) {
      const std::string line = acc.substr(0, pos);
      acc.erase(0, pos + 1);
      std::lock_guard<std::mutex> lk(mu_);
      parser_.feed(line);
    }
    if (acc.size() > 2048) acc.clear();
  }
  if (fd >= 0) ::close(fd);
}
#endif

} // namespace rx7
