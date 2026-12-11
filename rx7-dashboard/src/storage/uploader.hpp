// Lädt noch nicht übertragene Fahrten/Tankungen per HTTP-POST (CSV) auf den Heim-Server hoch.
// Nur im Heim-WLAN (SSID-Liste in rx7.conf). Bei Erfolg wird "uploaded" in der DB gesetzt,
// sonst wird beim nächsten Mal alles nachgeholt.
#pragma once
#include "logbook.hpp"
#include "settings.hpp"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace rx7 {

struct UploadStatus {
  enum class State { Idle, NoWifi, Uploading, Ok, Failed } state = State::Idle;
  int pending = 0;
  std::string detail;
};

struct ParsedUrl { std::string host, path; int port = 80; bool ok = false; };
ParsedUrl parseHttpUrl(const std::string& url);

class Uploader {
public:
  Uploader(Logbook& lb, const Settings& st);
  ~Uploader();
  void start();
  void stop();
  void kick();                          // sofort (erneut) versuchen
  UploadStatus status() const;
  bool busy() const { return busy_.load(); }
private:
  void run();
  bool attempt();
  bool onHomeWifi() const;
  bool post(const ParsedUrl& u, const std::string& kind, const std::string& body, std::string& err) const;

  Logbook& lb_;
  Settings st_;
  std::atomic<bool> running_{false}, busy_{false}, kick_{false};
  std::thread th_;
  mutable std::mutex mu_;
  UploadStatus status_;
};

} // namespace rx7
