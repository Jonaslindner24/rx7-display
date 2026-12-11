#include "places.hpp"
#include "gps_reader.hpp"
#include <sqlite3.h>
#include <cmath>
#include <filesystem>

namespace rx7 {

Places::~Places() { if (db_) sqlite3_close(db_); }

bool Places::open(const std::string& path) {
  if (!std::filesystem::exists(path)) return false;
  return sqlite3_open_v2(path.c_str(), &db_, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK;
}

std::optional<std::string> Places::nearest(double lat, double lon, double maxKm) const {
  if (!db_) return std::nullopt;
  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, "SELECT name,lat,lon FROM places WHERE lat BETWEEN ? AND ? AND lon BETWEEN ? AND ?", -1, &st, nullptr) != SQLITE_OK)
    return std::nullopt;
  // Suchfenster schrittweise vergrößern (0.05° ~ 5,5 km)
  for (double dlat : {0.05, 0.15, 0.4}) {
    if (dlat * 111.2 > maxKm * 1.6) break;
    const double dlon = dlat / std::max(0.2, std::cos(lat * M_PI / 180.0));
    sqlite3_reset(st);
    sqlite3_bind_double(st, 1, lat - dlat); sqlite3_bind_double(st, 2, lat + dlat);
    sqlite3_bind_double(st, 3, lon - dlon); sqlite3_bind_double(st, 4, lon + dlon);
    double best = 1e18; std::string name;
    while (sqlite3_step(st) == SQLITE_ROW) {
      const double d = haversine_m(lat, lon, sqlite3_column_double(st, 1), sqlite3_column_double(st, 2));
      if (d < best) { best = d; const unsigned char* t = sqlite3_column_text(st, 0); name = t ? reinterpret_cast<const char*>(t) : ""; }
    }
    if (!name.empty() && best <= maxKm * 1000.0) { sqlite3_finalize(st); return name; }
  }
  sqlite3_finalize(st);
  return std::nullopt;
}

} // namespace rx7
