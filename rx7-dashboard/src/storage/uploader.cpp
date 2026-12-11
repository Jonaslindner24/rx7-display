#include "uploader.hpp"
#include "httplib.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace rx7 {

ParsedUrl parseHttpUrl(const std::string& url) {
  ParsedUrl u;
  const std::string pre = "http://";
  if (url.compare(0, pre.size(), pre) != 0) return u;           // https wird nicht unterstützt (LAN)
  std::string rest = url.substr(pre.size());
  const auto slash = rest.find('/');
  std::string hostport = rest.substr(0, slash);
  u.path = slash == std::string::npos ? "/" : rest.substr(slash);
  const auto colon = hostport.rfind(':');
  if (colon != std::string::npos) {
    try { u.port = std::stoi(hostport.substr(colon + 1)); } catch (...) { return u; }
    hostport = hostport.substr(0, colon);
  }
  u.host = hostport;
  u.ok = !u.host.empty();
  return u;
}

#if !MOCK_HARDWARE
static std::string shell(const char* cmd) {
  std::string out;
  if (FILE* p = popen(cmd, "r")) {
    char b[128];
    while (std::fgets(b, sizeof b, p)) out += b;
    pclose(p);
  }
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
  return out;
}
#endif

Uploader::Uploader(Logbook& lb, const Settings& st) : lb_(lb), st_(st) {}
Uploader::~Uploader() { stop(); }

void Uploader::start() {
  if (running_.exchange(true)) return;
  th_ = std::thread([this] { run(); });
}
void Uploader::stop() {
  if (!running_.exchange(false)) return;
  if (th_.joinable()) th_.join();
}
void Uploader::kick() { kick_ = true; }

UploadStatus Uploader::status() const {
  std::lock_guard<std::mutex> lk(mu_);
  UploadStatus s = status_;
  s.pending = lb_.pendingCount();
  return s;
}

bool Uploader::onHomeWifi() const {
  if (st_.home_wifi.empty()) return true;                       // keine Einschränkung konfiguriert
#if MOCK_HARDWARE
  return false;                                                 // Desktop: nie hochladen, solange nicht explizit gewünscht
#else
  std::string ssid = shell("iwgetid -r 2>/dev/null");
  if (ssid.empty()) ssid = shell("nmcli -t -f active,ssid dev wifi 2>/dev/null | grep '^yes' | head -n1 | cut -d: -f2-");
  for (const auto& h : st_.home_wifi) if (h == ssid) return true;
  return false;
#endif
}

bool Uploader::post(const ParsedUrl& u, const std::string& kind, const std::string& body, std::string& err) const {
  httplib::Client cli(u.host, u.port);
  cli.set_connection_timeout(3, 0);
  cli.set_read_timeout(10, 0);
  cli.set_write_timeout(10, 0);
  httplib::Headers h = {{"X-Token", st_.upload_token}, {"X-Rx7-Kind", kind}};
  auto res = cli.Post(u.path, h, body, "text/csv");
  if (!res) { err = httplib::to_string(res.error()); return false; }
  if (res->status != 200) { err = "HTTP " + std::to_string(res->status); return false; }
  return true;
}

bool Uploader::attempt() {
  const PendingUpload p = lb_.pendingUpload();
  if (p.empty()) return true;
  const ParsedUrl u = parseHttpUrl(st_.upload_url);
  std::string err;
  if (!u.ok) { std::lock_guard<std::mutex> lk(mu_); status_ = {UploadStatus::State::Failed, 0, "upload_url ungueltig (nur http://)"}; return false; }
  bool ok = true;
  if (!p.tripsCsv.empty())   ok = ok && post(u, "trips", p.tripsCsv, err);
  if (ok && !p.refuelsCsv.empty()) ok = post(u, "refuels", p.refuelsCsv, err);
  if (ok) lb_.markUploaded(p);
  std::lock_guard<std::mutex> lk(mu_);
  status_ = {ok ? UploadStatus::State::Ok : UploadStatus::State::Failed, 0, ok ? "ok" : err};
  return ok;
}

void Uploader::run() {
  auto last = std::chrono::steady_clock::now() - std::chrono::hours(1);
  while (running_) {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    const auto now = std::chrono::steady_clock::now();
    const bool forced = kick_.exchange(false);
    if (!forced && now - last < std::chrono::seconds(30)) continue;
    if (lb_.pendingCount() == 0) { last = now; continue; }
    last = now;
    if (!onHomeWifi()) {
      std::lock_guard<std::mutex> lk(mu_);
      status_ = {UploadStatus::State::NoWifi, 0, "kein Heim-WLAN"};
      continue;
    }
    busy_ = true;
    { std::lock_guard<std::mutex> lk(mu_); status_.state = UploadStatus::State::Uploading; }
    attempt();
    busy_ = false;
  }
}

} // namespace rx7
