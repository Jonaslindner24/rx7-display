// Offline-Ortsdatenbank (aus GeoNames AT.txt, Import mit tools/import_places).
#pragma once
#include <optional>
#include <string>

struct sqlite3;

namespace rx7 {

class Places {
public:
  ~Places();
  bool open(const std::string& path);                   // false = Datei fehlt (dann nur Koordinaten anzeigen)
  // Nächster Ort (Nearest Neighbour per Haversine), max. maxKm entfernt
  std::optional<std::string> nearest(double lat, double lon, double maxKm = 25.0) const;
  bool isOpen() const { return db_ != nullptr; }
private:
  sqlite3* db_ = nullptr;
};

} // namespace rx7
