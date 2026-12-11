// Zustandsmaschine: STANDBY -> FAHRT AKTIV -> NACHLAUF (Zündung aus) -> Shutdown.
#pragma once
#include "battery.hpp"
#include "buttons.hpp"
#include "display_worker.hpp"
#include "gps_reader.hpp"
#include "logbook.hpp"
#include "places.hpp"
#include "screens.hpp"
#include "sensors.hpp"
#include "settings.hpp"
#include "uploader.hpp"
#include <functional>

namespace rx7 {

class App {
public:
  struct Parts {
    DisplayWorker& disp1; DisplayWorker& disp2;
    GpsReader& gps; TempSensors& temps; BatteryMonitor& batt; Inputs& in;
    Logbook& lb; Places& places; Uploader& up;
  };
  App(const Settings& st, Parts parts, std::function<void()> powerOff);

  void step(double t);                         // pro Frame (~30 Hz) aufrufen
  bool shutdownRequested() const { return shutdownCalled_; }
  const Framebuffer& fb1() const { return fb1_; }
  const Framebuffer& fb2() const { return fb2_; }
  const UiModel& model() const { return m_; }

  // Für Tests
  void handle(ButtonEvent e) { onEvent(e); }

private:
  void onEvent(ButtonEvent e);
  void onPremixEvent(ButtonEvent e);
  void nextView();
  void applyContrast();
  void startTrip();
  void stopTrip(bool byIgnition);
  void enterPowerDown();
  void refreshStats();
  void updatePlace(const GpsFix& g, bool force);
  void syncClock(const GpsFix& g);
  std::string uploadLine(const UploadStatus& s) const;

  Settings st_;
  Parts p_;
  std::function<void()> powerOff_;
  UiModel m_;
  Framebuffer fb1_, fb2_;
  TripOdometer odo_;

  long long tripId_ = -1;
  std::time_t tripStart_ = 0;
  double totalBase_ = 0;
  long lastCheckpointMs_ = 0, lastPlaceMs_ = -100000, lastStatsMs_ = 0, noticeUntilMs_ = 0, savedUntilMs_ = 0;
  bool clockSynced_ = false;
  bool shutdownCalled_ = false;
  long powerDownGraceStartMs_ = 0;
  bool contrastDim_ = false;
  long lastUpMs_ = -100000;
  UploadStatus upStatus_;
};

} // namespace rx7
