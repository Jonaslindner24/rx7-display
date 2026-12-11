// Empfänger für den Heim-PC/Server:  rx7-receiver --port 8080 --token GEHEIM --dir ./daten
// POST /api/upload   Header X-Token, X-Rx7-Kind: trips|refuels, Body: CSV (mit Kopfzeile)
// Neue Zeilen (Spalte 1 = eindeutige id) werden an daten/fahrtenbuch.csv bzw. tankungen.csv angehängt, Duplikate ignoriert.
// Wer schon einen Webserver hat: Das Protokoll ist trivial -> kann auch dort nachgebaut werden (PHP o.ä.).
#include "httplib.h"
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

static std::set<std::string> knownIds(const std::string& path) {
  std::set<std::string> ids; std::ifstream f(path); std::string line;
  std::getline(f, line);                                         // Kopf
  while (std::getline(f, line)) ids.insert(line.substr(0, line.find(';')));
  return ids;
}

int main(int argc, char** argv) {
  int port = 8080; std::string token = "CHANGE_ME", dir = "./daten";
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!std::strcmp(argv[i], "--port")) port = std::atoi(argv[i + 1]);
    else if (!std::strcmp(argv[i], "--token")) token = argv[i + 1];
    else if (!std::strcmp(argv[i], "--dir")) dir = argv[i + 1];
  }
  std::filesystem::create_directories(dir);
  httplib::Server svr;
  svr.Get("/api/health", [](const httplib::Request&, httplib::Response& r) { r.set_content("ok", "text/plain"); });
  svr.Post("/api/upload", [&](const httplib::Request& req, httplib::Response& res) {
    if (req.get_header_value("X-Token") != token) { res.status = 401; res.set_content("token", "text/plain"); return; }
    const std::string kind = req.get_header_value("X-Rx7-Kind");
    if (kind != "trips" && kind != "refuels") { res.status = 400; return; }
    const std::string file = dir + (kind == "trips" ? "/fahrtenbuch.csv" : "/tankungen.csv");
    auto have = knownIds(file);
    const bool isNew = !std::filesystem::exists(file);
    std::ofstream out(file, std::ios::app);
    std::istringstream in(req.body); std::string line; bool header = true; int added = 0;
    while (std::getline(in, line)) {
      if (line.empty()) continue;
      if (header) { header = false; if (isNew) out << line << '\n'; continue; }
      const std::string id = line.substr(0, line.find(';'));
      if (have.insert(id).second) { out << line << '\n'; ++added; }
    }
    std::printf("[%s] %d neue Zeilen\n", kind.c_str(), added);
    res.set_content("ok " + std::to_string(added), "text/plain");
  });
  std::printf("rx7-receiver lauscht auf Port %d, Daten in %s\n", port, dir.c_str());
  svr.listen("0.0.0.0", port);
  return 0;
}
