// GeoNames AT.txt -> places.db   (Aufruf: import_places AT.txt places.db)
// Übernimmt alle Orte der Feature-Klasse P (Städte, Dörfer, Ortsteile). Umlaute -> ae/oe/ue/ss (Display-Font).
#include <sqlite3.h>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

static std::string asciify(const std::string& s) {
  static const std::vector<std::pair<std::string, std::string>> m = {
    {"\xC3\xA4", "ae"}, {"\xC3\xB6", "oe"}, {"\xC3\xBC", "ue"}, {"\xC3\x84", "Ae"}, {"\xC3\x96", "Oe"}, {"\xC3\x9C", "Ue"}, {"\xC3\x9F", "ss"},
    {"\xC3\xA9", "e"}, {"\xC3\xA8", "e"}, {"\xC3\xA1", "a"}, {"\xC3\xA0", "a"}, {"\xC3\xAD", "i"}, {"\xC3\xB3", "o"}, {"\xC3\xBA", "u"},
    {"\xC4\x8D", "c"}, {"\xC5\xA1", "s"}, {"\xC5\xBE", "z"}, {"\xC4\x87", "c"}, {"\xC5\x82", "l"}, {"\xC3\xA7", "c"}};
  std::string o;
  for (size_t i = 0; i < s.size();) {
    bool hit = false;
    for (auto& p : m) if (s.compare(i, p.first.size(), p.first) == 0) { o += p.second; i += p.first.size(); hit = true; break; }
    if (hit) continue;
    if (static_cast<unsigned char>(s[i]) < 0x80) o += s[i];
    ++i;                                                         // sonstige Mehrbyte-Zeichen verwerfen
  }
  return o;
}

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "Aufruf: %s AT.txt places.db\n", argv[0]); return 1; }
  std::ifstream in(argv[1]);
  if (!in) { std::fprintf(stderr, "kann %s nicht lesen\n", argv[1]); return 1; }
  std::remove(argv[2]);
  sqlite3* db;
  if (sqlite3_open(argv[2], &db) != SQLITE_OK) return 1;
  sqlite3_exec(db, "CREATE TABLE places(name TEXT, lat REAL, lon REAL, pop INTEGER); BEGIN;", nullptr, nullptr, nullptr);
  sqlite3_stmt* st;
  sqlite3_prepare_v2(db, "INSERT INTO places VALUES(?,?,?,?)", -1, &st, nullptr);
  const std::map<std::string, std::string> overrides = {{"Vienna", "Wien"}};
  std::string line; long n = 0;
  while (std::getline(in, line)) {
    std::vector<std::string> f; std::stringstream ss(line); std::string c;
    while (std::getline(ss, c, '\t')) f.push_back(c);
    if (f.size() < 15 || f[6] != "P") continue;                 // 0 id, 1 name, 4 lat, 5 lon, 6 class, 14 population
    std::string name = asciify(f[1]);
    auto o = overrides.find(name); if (o != overrides.end()) name = o->second;
    if (name.empty()) continue;
    sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 2, std::stod(f[4])); sqlite3_bind_double(st, 3, std::stod(f[5]));
    sqlite3_bind_int64(st, 4, f[14].empty() ? 0 : std::stoll(f[14]));
    sqlite3_step(st); sqlite3_reset(st); ++n;
  }
  sqlite3_finalize(st);
  sqlite3_exec(db, "COMMIT; CREATE INDEX idx_places_lat ON places(lat); VACUUM;", nullptr, nullptr, nullptr);
  sqlite3_close(db);
  std::printf("%ld Orte importiert -> %s\n", n, argv[2]);
  return 0;
}
