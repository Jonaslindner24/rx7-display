// Fahrtenbuch: SQLite (WAL) + CSV. Crash-sicher: Fahrt wird beim Start angelegt, alle ~30 s
// fortgeschrieben und beim nächsten Programmstart automatisch abgeschlossen, falls der Strom wegfiel.
#pragma once
#include <ctime>
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;

namespace rx7 {

struct PendingUpload {
  std::string tripsCsv;      // mit Kopfzeile, leer wenn nichts offen
  std::string refuelsCsv;
  std::vector<long long> tripIds, refuelIds;
  bool empty() const { return tripIds.empty() && refuelIds.empty(); }
};

class Logbook {
public:
  Logbook(std::string dataDir, double odoBaseKm);
  ~Logbook();
  Logbook(const Logbook&) = delete;
  Logbook& operator=(const Logbook&) = delete;

  bool open();                                      // legt Verzeichnis/DB an, schließt unterbrochene Fahrten ab

  long long startTrip(std::time_t ts, double lat, double lon, bool hasPos, const std::string& place);
  void checkpointTrip(long long id, double km, std::time_t ts);
  void finishTrip(long long id, std::time_t ts, double lat, double lon, bool hasPos, const std::string& place, double km);

  int  daysUsed(int year) const;                    // Kalendertage mit >= 1 Fahrt
  bool dayUsedToday(std::time_t ts) const;
  double totalKm() const;                           // Basis + Summe aller Fahrten

  void addRefuel(std::time_t ts, double liters, double oilMl);

  PendingUpload pendingUpload() const;
  void markUploaded(const PendingUpload& p);
  int  pendingCount() const;

  const std::string& dataDir() const { return dir_; }
  static std::string localDate(std::time_t ts);     // YYYY-MM-DD (lokale Zeit)
  static std::string localTime(std::time_t ts);     // HH:MM:SS
  static std::string gpsText(double lat, double lon, bool hasPos);

private:
  void exec(const char* sql) const;
  void appendCsv(const std::string& file, const std::string& header, const std::string& row) const;
  int daysUsedLocked(int year) const;
  void closeTripLocked(long long id, std::time_t ts, double lat, double lon, bool hasPos, const std::string& place, double km);

  std::string dir_;
  double odoBase_;
  sqlite3* db_ = nullptr;
  mutable std::mutex mu_;
};

} // namespace rx7
