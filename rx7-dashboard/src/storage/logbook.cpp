#include "logbook.hpp"
#include <sqlite3.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace rx7 {

static const char* TRIPS_HEADER  = "id;Datum;Start;Ende;Start-GPS;Start-Ort;Ziel-GPS;Ziel-Ort;km;Fahrtage-Jahr";
static const char* REFUEL_HEADER = "id;Datum;Zeit;Liter;Oel_ml;Verhaeltnis";

std::string Logbook::localDate(std::time_t ts) {
  std::tm t{}; localtime_r(&ts, &t);
  char b[16]; std::strftime(b, sizeof b, "%Y-%m-%d", &t); return b;
}
std::string Logbook::localTime(std::time_t ts) {
  std::tm t{}; localtime_r(&ts, &t);
  char b[16]; std::strftime(b, sizeof b, "%H:%M:%S", &t); return b;
}
std::string Logbook::gpsText(double lat, double lon, bool hasPos) {
  if (!hasPos) return "-";
  char b[48]; std::snprintf(b, sizeof b, "%.5f/%.5f", lat, lon); return b;
}

static std::string clean(const std::string& s) {           // Semikolon/Zeilenumbrüche aus Freitext entfernen
  std::string o = s;
  for (char& c : o) if (c == ';' || c == '\n' || c == '\r') c = ' ';
  return o;
}

// Spalten für SELECT in pendingUpload / CSV-Zeile
static std::string rowFromStmt(sqlite3_stmt* st) {
  auto txt = [&](int i) { const unsigned char* t = sqlite3_column_text(st, i); return std::string(t ? reinterpret_cast<const char*>(t) : ""); };
  const long long id = sqlite3_column_int64(st, 0);
  const std::time_t s = sqlite3_column_int64(st, 1), e = sqlite3_column_int64(st, 2);
  const bool hasS = sqlite3_column_int(st, 3), hasE = sqlite3_column_int(st, 8);
  char km[24]; std::snprintf(km, sizeof km, "%.2f", sqlite3_column_double(st, 11));
  std::ostringstream o;
  o << id << ';' << Logbook::localDate(s) << ';' << Logbook::localTime(s) << ';' << Logbook::localTime(e) << ';'
    << Logbook::gpsText(sqlite3_column_double(st, 4), sqlite3_column_double(st, 5), hasS) << ';' << clean(txt(6)) << ';'
    << Logbook::gpsText(sqlite3_column_double(st, 9), sqlite3_column_double(st, 10), hasE) << ';' << clean(txt(7)) << ';'
    << km << ';' << sqlite3_column_int(st, 12);
  return o.str();
}
static const char* TRIP_COLS =
  "id,start_ts,end_ts,has_start,start_lat,start_lon,start_place,end_place,has_end,end_lat,end_lon,km,days_year";

Logbook::Logbook(std::string dataDir, double odoBase) : dir_(std::move(dataDir)), odoBase_(odoBase) {}
Logbook::~Logbook() { if (db_) sqlite3_close(db_); }

void Logbook::exec(const char* sql) const {
  char* err = nullptr;
  if (sqlite3_exec(db_, sql, nullptr, nullptr, &err) != SQLITE_OK) {
    std::fprintf(stderr, "[db] %s: %s\n", sql, err ? err : "?");
    sqlite3_free(err);
  }
}

void Logbook::appendCsv(const std::string& file, const std::string& header, const std::string& row) const {
  const std::string path = dir_ + "/" + file;
  const bool isNew = !std::filesystem::exists(path);
  std::ofstream f(path, std::ios::app);
  if (!f) return;
  if (isNew) f << header << '\n';
  f << row << '\n';
  f.flush();
}

bool Logbook::open() {
  std::error_code ec;
  std::filesystem::create_directories(dir_, ec);
  if (sqlite3_open((dir_ + "/fahrtenbuch.db").c_str(), &db_) != SQLITE_OK) { std::fprintf(stderr, "[db] open fehlgeschlagen\n"); return false; }
  sqlite3_busy_timeout(db_, 2000);
  exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;");
  exec("CREATE TABLE IF NOT EXISTS trips("
       " id INTEGER PRIMARY KEY, start_ts INTEGER NOT NULL, end_ts INTEGER, updated_ts INTEGER,"
       " has_start INTEGER, start_lat REAL, start_lon REAL, start_place TEXT,"
       " has_end INTEGER DEFAULT 0, end_lat REAL, end_lon REAL, end_place TEXT,"
       " km REAL DEFAULT 0, days_year INTEGER DEFAULT 0, uploaded INTEGER DEFAULT 0);"
       "CREATE TABLE IF NOT EXISTS days(date TEXT PRIMARY KEY);"
       "CREATE TABLE IF NOT EXISTS refuels("
       " id INTEGER PRIMARY KEY, ts INTEGER NOT NULL, liters REAL, oil_ml REAL, uploaded INTEGER DEFAULT 0);");

  // Unterbrochene Fahrten (Strom weg ohne sauberes Ende) abschließen
  std::vector<std::pair<long long, std::pair<std::time_t, double>>> open;
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db_, "SELECT id, COALESCE(updated_ts,start_ts), km FROM trips WHERE end_ts IS NULL", -1, &st, nullptr);
  while (sqlite3_step(st) == SQLITE_ROW)
    open.push_back({sqlite3_column_int64(st, 0), {sqlite3_column_int64(st, 1), sqlite3_column_double(st, 2)}});
  sqlite3_finalize(st);
  for (auto& o : open) {
    std::lock_guard<std::mutex> lk(mu_);
    closeTripLocked(o.first, o.second.first, 0, 0, false, "(unterbrochen)", o.second.second);
  }
  return true;
}

long long Logbook::startTrip(std::time_t ts, double lat, double lon, bool hasPos, const std::string& place) {
  std::lock_guard<std::mutex> lk(mu_);
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db_, "INSERT INTO trips(start_ts,updated_ts,has_start,start_lat,start_lon,start_place) VALUES(?,?,?,?,?,?)", -1, &st, nullptr);
  sqlite3_bind_int64(st, 1, ts); sqlite3_bind_int64(st, 2, ts); sqlite3_bind_int(st, 3, hasPos);
  sqlite3_bind_double(st, 4, lat); sqlite3_bind_double(st, 5, lon);
  sqlite3_bind_text(st, 6, place.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_step(st); sqlite3_finalize(st);
  const long long id = sqlite3_last_insert_rowid(db_);

  sqlite3_prepare_v2(db_, "INSERT OR IGNORE INTO days(date) VALUES(?)", -1, &st, nullptr);
  const std::string d = localDate(ts);
  sqlite3_bind_text(st, 1, d.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_step(st); sqlite3_finalize(st);
  return id;
}

void Logbook::checkpointTrip(long long id, double km, std::time_t ts) {
  std::lock_guard<std::mutex> lk(mu_);
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db_, "UPDATE trips SET km=?, updated_ts=? WHERE id=? AND end_ts IS NULL", -1, &st, nullptr);
  sqlite3_bind_double(st, 1, km); sqlite3_bind_int64(st, 2, ts); sqlite3_bind_int64(st, 3, id);
  sqlite3_step(st); sqlite3_finalize(st);
}

int Logbook::daysUsedLocked(int year) const {
  char like[16]; std::snprintf(like, sizeof like, "%04d-%%", year);
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM days WHERE date LIKE ?", -1, &st, nullptr);
  sqlite3_bind_text(st, 1, like, -1, SQLITE_TRANSIENT);
  int n = 0;
  if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
  sqlite3_finalize(st);
  return n;
}
int Logbook::daysUsed(int year) const { std::lock_guard<std::mutex> lk(mu_); return daysUsedLocked(year); }

bool Logbook::dayUsedToday(std::time_t ts) const {
  std::lock_guard<std::mutex> lk(mu_);
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db_, "SELECT 1 FROM days WHERE date=?", -1, &st, nullptr);
  const std::string d = localDate(ts);
  sqlite3_bind_text(st, 1, d.c_str(), -1, SQLITE_TRANSIENT);
  const bool used = sqlite3_step(st) == SQLITE_ROW;
  sqlite3_finalize(st);
  return used;
}

double Logbook::totalKm() const {
  std::lock_guard<std::mutex> lk(mu_);
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db_, "SELECT COALESCE(SUM(km),0) FROM trips", -1, &st, nullptr);
  double s = 0;
  if (sqlite3_step(st) == SQLITE_ROW) s = sqlite3_column_double(st, 0);
  sqlite3_finalize(st);
  return odoBase_ + s;
}

void Logbook::closeTripLocked(long long id, std::time_t ts, double lat, double lon, bool hasPos, const std::string& place, double km) {
  // Jahr der Fahrt (Startzeit) für die Fahrtage-Spalte
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db_, "SELECT start_ts FROM trips WHERE id=?", -1, &st, nullptr);
  sqlite3_bind_int64(st, 1, id);
  std::time_t startTs = ts;
  if (sqlite3_step(st) == SQLITE_ROW) startTs = sqlite3_column_int64(st, 0);
  sqlite3_finalize(st);
  std::tm t{}; localtime_r(&startTs, &t);
  const int daysYear = daysUsedLocked(t.tm_year + 1900);

  sqlite3_prepare_v2(db_,
    "UPDATE trips SET end_ts=?, updated_ts=?, has_end=?, end_lat=?, end_lon=?, end_place=?, km=?, days_year=? WHERE id=?", -1, &st, nullptr);
  sqlite3_bind_int64(st, 1, ts); sqlite3_bind_int64(st, 2, ts); sqlite3_bind_int(st, 3, hasPos);
  sqlite3_bind_double(st, 4, lat); sqlite3_bind_double(st, 5, lon);
  sqlite3_bind_text(st, 6, place.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_double(st, 7, km); sqlite3_bind_int(st, 8, daysYear); sqlite3_bind_int64(st, 9, id);
  sqlite3_step(st); sqlite3_finalize(st);

  std::string sql = std::string("SELECT ") + TRIP_COLS + " FROM trips WHERE id=?";
  sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr);
  sqlite3_bind_int64(st, 1, id);
  if (sqlite3_step(st) == SQLITE_ROW) appendCsv("fahrtenbuch.csv", TRIPS_HEADER, rowFromStmt(st));
  sqlite3_finalize(st);
}

void Logbook::finishTrip(long long id, std::time_t ts, double lat, double lon, bool hasPos, const std::string& place, double km) {
  std::lock_guard<std::mutex> lk(mu_);
  closeTripLocked(id, ts, lat, lon, hasPos, place, km);
}

void Logbook::addRefuel(std::time_t ts, double liters, double oilMl) {
  std::lock_guard<std::mutex> lk(mu_);
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db_, "INSERT INTO refuels(ts,liters,oil_ml) VALUES(?,?,?)", -1, &st, nullptr);
  sqlite3_bind_int64(st, 1, ts); sqlite3_bind_double(st, 2, liters); sqlite3_bind_double(st, 3, oilMl);
  sqlite3_step(st); sqlite3_finalize(st);
  const long long id = sqlite3_last_insert_rowid(db_);
  char row[160];
  std::snprintf(row, sizeof row, "%lld;%s;%s;%.1f;%.0f;1:200", id, localDate(ts).c_str(), localTime(ts).c_str(), liters, oilMl);
  appendCsv("tankungen.csv", REFUEL_HEADER, row);
}

PendingUpload Logbook::pendingUpload() const {
  std::lock_guard<std::mutex> lk(mu_);
  PendingUpload p;
  sqlite3_stmt* st = nullptr;
  std::string sql = std::string("SELECT ") + TRIP_COLS + " FROM trips WHERE end_ts IS NOT NULL AND uploaded=0 ORDER BY start_ts LIMIT 200";
  sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr);
  while (sqlite3_step(st) == SQLITE_ROW) {
    if (p.tripsCsv.empty()) p.tripsCsv = std::string(TRIPS_HEADER) + "\n";
    p.tripsCsv += rowFromStmt(st) + "\n";
    p.tripIds.push_back(sqlite3_column_int64(st, 0));
  }
  sqlite3_finalize(st);
  sqlite3_prepare_v2(db_, "SELECT id,ts,liters,oil_ml FROM refuels WHERE uploaded=0 ORDER BY ts LIMIT 200", -1, &st, nullptr);
  while (sqlite3_step(st) == SQLITE_ROW) {
    if (p.refuelsCsv.empty()) p.refuelsCsv = std::string(REFUEL_HEADER) + "\n";
    const std::time_t ts = sqlite3_column_int64(st, 1);
    char row[160];
    std::snprintf(row, sizeof row, "%lld;%s;%s;%.1f;%.0f;1:200\n", static_cast<long long>(sqlite3_column_int64(st, 0)),
                  localDate(ts).c_str(), localTime(ts).c_str(), sqlite3_column_double(st, 2), sqlite3_column_double(st, 3));
    p.refuelsCsv += row;
    p.refuelIds.push_back(sqlite3_column_int64(st, 0));
  }
  sqlite3_finalize(st);
  return p;
}

void Logbook::markUploaded(const PendingUpload& p) {
  std::lock_guard<std::mutex> lk(mu_);
  auto mark = [&](const char* sql, const std::vector<long long>& ids) {
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db_, sql, -1, &st, nullptr);
    for (long long id : ids) { sqlite3_bind_int64(st, 1, id); sqlite3_step(st); sqlite3_reset(st); }
    sqlite3_finalize(st);
  };
  mark("UPDATE trips SET uploaded=1 WHERE id=?", p.tripIds);
  mark("UPDATE refuels SET uploaded=1 WHERE id=?", p.refuelIds);
}

int Logbook::pendingCount() const {
  std::lock_guard<std::mutex> lk(mu_);
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db_,
    "SELECT (SELECT COUNT(*) FROM trips WHERE end_ts IS NOT NULL AND uploaded=0)+(SELECT COUNT(*) FROM refuels WHERE uploaded=0)", -1, &st, nullptr);
  int n = 0;
  if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
  sqlite3_finalize(st);
  return n;
}

} // namespace rx7
