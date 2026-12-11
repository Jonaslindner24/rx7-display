// Laufzeit-Einstellungen aus einer einfachen key=value Datei.
// Pfad: /etc/rx7/rx7.conf  (oder --config <datei>)
// -> Server-IP ändern = Datei bearbeiten + `sudo systemctl restart rx7-dashboard`. Kein Neukompilieren.
#pragma once
#include "config.hpp"
#include <cctype>
#include <fstream>
#include <string>
#include <vector>
#include <sstream>
#include <algorithm>

struct Settings {
  std::string gps_device      = cfg::GPS_DEVICE_DEFAULT;
  std::string data_dir        = "/var/lib/rx7";
  std::string upload_url      = "http://192.168.0.50:8080/api/upload";  // <- HIER die Heim-Server-IP
  std::string upload_token    = "CHANGE_ME";
  std::vector<std::string> home_wifi;                                   // SSIDs, kommagetrennt
  int         shutdown_delay_s = cfg::SHUTDOWN_DELAY_S_DEFAULT;
  double      odo_base_km     = 0;                                      // Kilometerstand beim Einbau (Tacho), Gesamt-km = Basis + Summe der Fahrten
  std::string places_db;                                                // leer = data_dir/places.db
  std::string coolant_id;                                               // 1-Wire-ID, z.B. 28-0123456789ab (leer = nicht verbaut)
  std::string oil_id;

  static std::string trim(std::string s) {
    auto ws = [](unsigned char c){ return std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), [&](char c){ return !ws(c); }));
    s.erase(std::find_if(s.rbegin(), s.rend(), [&](char c){ return !ws(c); }).base(), s.end());
    return s;
  }

  static Settings load(const std::string& path) {
    Settings s;
    std::ifstream in(path);
    if (!in) { s.places_db = s.data_dir + "/places.db"; return s; }   // fehlt die Datei -> Defaults
    std::string line;
    while (std::getline(in, line)) {
      line = trim(line);
      if (line.empty() || line[0] == '#') continue;
      auto eq = line.find('=');
      if (eq == std::string::npos) continue;
      std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
      if      (k == "gps_device")       s.gps_device = v;
      else if (k == "data_dir")         s.data_dir = v;
      else if (k == "upload_url")       s.upload_url = v;
      else if (k == "upload_token")     s.upload_token = v;
      else if (k == "shutdown_delay_s") { try { s.shutdown_delay_s = std::stoi(v); } catch (...) {} }
      else if (k == "odo_base_km")      { try { s.odo_base_km = std::stod(v); } catch (...) {} }
      else if (k == "places_db")        s.places_db = v;
      else if (k == "coolant_id")       s.coolant_id = v;
      else if (k == "oil_id")           s.oil_id = v;
      else if (k == "home_wifi") {
        std::stringstream ss(v); std::string item;
        while (std::getline(ss, item, ',')) { item = trim(item); if (!item.empty()) s.home_wifi.push_back(item); }
      }
    }
    if (s.places_db.empty()) s.places_db = s.data_dir + "/places.db";
    return s;
  }
};
