// NMEA-Parser (RMC/GGA), serieller Reader-Thread, Haversine, Trip-Odometer.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace rx7 {

struct GpsFix {
  bool valid = false;        // Fix vorhanden (RMC=A und GGA-Qualität>0)
  double lat = 0, lon = 0;   // Grad, Süd/West negativ
  double speed_kmh = 0;
  double course_deg = 0;
  double alt_m = 0;
  bool has_alt = false;
  int sats = 0;
  double hdop = 99.0;
  std::time_t utc = 0;       // GPS-Zeit (0 = unbekannt) -> Pi hat keine RTC!
  std::uint64_t seq = 0;     // zählt hoch bei jedem RMC-Satz (neuer Messwert)
};

double haversine_m(double lat1, double lon1, double lat2, double lon2);

class NmeaParser {
public:
  // Verarbeitet eine Zeile (mit oder ohne CRLF). true = Satz war gültig und verwertet.
  bool feed(const std::string& line);
  const GpsFix& fix() const { return fix_; }
  static bool checksumOk(const std::string& line);
  static std::vector<std::string> split(const std::string& s);
  static bool parseCoord(const std::string& v, const std::string& hemi, double& out);
private:
  GpsFix fix_;
  bool rmcValid_ = false;
  int ggaQuality_ = -1;      // -1 = noch kein GGA gesehen
  void recompute();
};

// Summiert Strecke nur bei gültigem Fix, Mindestgeschwindigkeit und plausiblen Segmenten.
class TripOdometer {
public:
  void reset() { km_ = 0; havePrev_ = false; lastSeq_ = 0; }
  void update(const GpsFix& f);
  double km() const { return km_; }
private:
  double km_ = 0, plat_ = 0, plon_ = 0;
  bool havePrev_ = false;
  std::uint64_t lastSeq_ = 0;
};

class GpsReader {
public:
  explicit GpsReader(std::string device);
  ~GpsReader();
  void start();
  void stop();
  GpsFix latest() const;
private:
  void run();
  std::string device_;
  std::atomic<bool> running_{false};
  std::thread th_;
  mutable std::mutex mu_;
  NmeaParser parser_;
};

} // namespace rx7
