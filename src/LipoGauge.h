// SPDX-License-Identifier: MIT

#pragma once

// Battery percentage of a 1-cell LiPo from its voltage alone: no current sensor, no fuel
// gauge. A small Kalman filter carries the charge and a drain rate for the base load and for
// each load of the device, so the voltage is trusted where the curve is steep and time where
// it is flat; it also gives minutes left and learns each load's step and drain per device. A
// full discharge from full to empty also moves its voltage curve toward this battery's own. It
// never lets the shown percentage rise on battery and detects an empty cell. Pure C++11, no
// Arduino: the app reads the ADC and stores what was learned.

#include <stdint.h>

// Percentage points for a voltage curve: mv descending, one pct per point, interpolated and
// rounded to the nearest integer. A curve is valid with 2 to LipoGauge::MAX_CURVE_POINTS
// points, voltages strictly decreasing, and pct starting at 100 and ending at 0; an invalid
// one falls back to LIPO_DEFAULT_CURVE.
struct LipoGaugeCurve {
  const int16_t *mv;
  const uint8_t *pct;
  uint8_t count;
};

// Measured on WibelClip (150 mAh LiPo, screen on) while discharging, 2026-12-07/08.
extern const LipoGaugeCurve LIPO_DEFAULT_CURVE;

// Above this the battery pin reads the charger, not the cell.
constexpr int LIPO_USB_MV = 4350;
// The corrected voltage of 0 % on the default curve, where the discharge collapses.
constexpr int LIPO_EMPTY_MV = 3275;
// The raw reading a charged cell shows right after unplugging: a session that anchors 100 %
// must start at least this high, or it is a half-charged unplug and teaches nothing.
constexpr int LIPO_FULL_MV = 4000;
// A load change takes this long to settle: the shown percentage holds meanwhile.
constexpr uint32_t LIPO_SETTLE_MS = 60 * 1000;
// After a single load change, the raw average shows the new step this long later.
constexpr uint32_t LIPO_LEARN_MS = 30 * 1000;
// One sample a battery minute; a long discharge (2000 mAh at this draw is about a day) halves
// the detail each time the buffer fills, keeping the total minutes.
constexpr int LIPO_SESSION_SAMPLES = 384;
// A session shorter than this cannot say where 0 % is.
constexpr int LIPO_SESSION_MIN_MINUTES = 30;

// Percentage from the curve, clamped to 0..100.
int lipoPercent(int millivolts, const LipoGaugeCurve &curve = LIPO_DEFAULT_CURVE);

bool lipoOnUsb(int millivolts);

// One load: its step in mV, positive when it lowers the voltage (negative: it gives voltage
// back, such as saving mode).
struct LipoGaugeLoad {
  int stepMv;
  bool on;
};

class LipoGauge {
 public:
  static const int MAX_LOADS = 8;
  // The filter's state: the charge, the base drain and one drain per load.
  static const int MAX_STATE = MAX_LOADS + 2;
  // Room for a curve with more points than the default's 11.
  static const int MAX_CURVE_POINTS = 16;

  // The curve is copied into the gauge. An invalid curve (count outside 2..MAX_CURVE_POINTS,
  // mv not strictly decreasing, pct not starting at 100 or not ending at 0) falls back to
  // LIPO_DEFAULT_CURVE; curveCount() and curveMv() then report the default.
  explicit LipoGauge(const LipoGaugeCurve &curve = LIPO_DEFAULT_CURVE);

  // Adds a load and returns its id, or -1 when MAX_LOADS are already in use.
  int addLoad(int stepMv);
  // A single change restarts the averages and opens a learn window; two changes at the same
  // now (before the next reading) mix two steps into one and learn neither.
  void setLoad(int id, bool on, uint32_t now);
  int loadStep(int id) const;
  void setLoadStep(int id, int stepMv);  // the app restores what it stored
  // A load's state at boot, which is not a change to restart the averages or learn from.
  void setLoadState(int id, bool on);
  void onLearned(void (*callback)(int id, int stepMv));

  // The learned drain rates (the base, then one per load) move slowly: the app stores them
  // and hands them back at boot. Called every 10 battery minutes at most, and only when a
  // rate moved by more than 5 %. May be called before or after addLoad: a slot that a later
  // addLoad takes keeps the restored rate. A value that is not finite, or beyond +-20 %/min,
  // is not this device's and is ignored, leaving the current rate.
  void onRatesLearned(void (*callback)(const float *rates, int count));
  void setRates(const float *rates, int count);
  float baseRate() const;        // %/min with every load off
  float loadRate(int id) const;  // %/min the load adds while it is on

  void update(uint32_t now, int rawMv);  // one reading; the app reads every ~5 s
  void setFake(int mv);                  // serial dev override: already corrected voltage
  void clearFake();

  // The curve is copied into the gauge: a full discharge moves it toward this battery. The pct
  // column stays the one the gauge was built with; only the voltages move.
  void onCurveLearned(void (*callback)(const int16_t *mv, int count));
  bool setCurveMv(const int16_t *mv, int count);  // false: wrong count, not strictly decreasing
  int curveMv(int i) const;
  int curveCount() const;
  void setFullMv(int mv);  // the raw reading a full battery shows: a session must start there
  int fullMv() const;
  // True while a full discharge is being recorded, and the battery minutes recorded so far.
  bool sessionActive() const;
  int sessionMinutes() const;

  int percent() const;      // -1 before the first reading
  bool charging() const;    // on USB
  bool low() const;         // hysteretic, false on USB
  bool empty() const;       // 3 readings in a row at 0 %, on battery, real readings only
  int rawMv() const;        // the last reading
  int correctedMv() const;  // the last reading with the active loads added back
  // Charge divided by the drain now, in minutes: -1 until 20 battery minutes are seen, while
  // the drain is not positive, or on USB.
  int minutesLeft() const;

 private:
  LipoGaugeCurve curve_;  // points at curveMv_ and the pct, both outliving the readings
  int16_t curveMv_[MAX_CURVE_POINTS];
  LipoGaugeLoad loads_[MAX_LOADS];
  uint8_t loadCount_ = 0;
  void (*learned_)(int id, int stepMv) = nullptr;

  int fakeMv_ = -1;
  int rawMv_ = 0;
  int correctedMv_ = 0;
  int rawAverageMv_ = -1;  // raw running average: what the steps are learned from
  bool rawReset_ = false;  // the next reading restarts rawAverageMv_
  bool loadChanged_ = false;   // a load changed at loadChangedAt_: the voltage is not trusted
  uint32_t loadChangedAt_ = 0;
  bool wasFake_ = false;   // the previous reading was fake: the next real one starts over
  int percent_ = -1;
  bool charging_ = false;
  bool low_ = false;
  int emptyCount_ = 0;

  bool learnPending_ = false;
  int learnId_ = -1;
  bool learnOn_ = false;
  int learnBeforeMv_ = 0;
  uint32_t learnAt_ = 0;
  bool changedSinceUpdate_ = false;  // a load changed since the last reading

  // x_[0] is the charge in %; x_[1] the base drain and x_[2 + i] load i's drain, in %/min.
  float x_[MAX_STATE];
  float P_[MAX_STATE][MAX_STATE];  // its covariance
  uint32_t filterAt_ = 0;          // the last reading the filter saw
  bool restartPending_ = true;     // the first battery reading starts the filter
  float batteryMin_ = 0;           // battery minutes since the last restart
  float callMin_ = 0;              // battery minutes since the last rates callback
  float reported_[MAX_LOADS + 1];  // the rates as they were last handed to the app
  void (*rates_)(const float *rates, int count) = nullptr;

  // A full discharge, one sample a battery minute: the loads that were on and the corrected
  // voltage. The minutes let the end weight each sample with the rates learned by then. The
  // first sample is the 100 % anchor and keeps 0 minutes; decimation doubles the interval in
  // minutes each time the buffer fills.
  struct SessionSample {
    uint16_t minutes;  // battery minutes since the previous sample
    uint8_t mask;      // bit i: load i was on
    int16_t mv;        // corrected voltage
  };
  SessionSample session_[LIPO_SESSION_SAMPLES];
  int sessionCount_ = 0;
  uint16_t sessionInterval_ = 1;  // battery minutes one recorded sample stands for
  uint32_t sessionAt_ = 0;        // the last sample's time
  bool learning_ = false;
  int fullMv_ = LIPO_FULL_MV;
  void (*curveLearned_)(const int16_t *mv, int count) = nullptr;

  int stateCount() const { return 2 + loadCount_; }
  int roundCharge() const;  // x0 rounded, clamped 0..100
  float currentRate() const;
  void restartFilter(int correctedMv, uint32_t now);
  void predict(float minutes);
  void measure(int correctedMv);
  void reportRates();

  void startSession(uint32_t now, int correctedMv);
  void stopSession();
  void recordSession(uint32_t now, int correctedMv);
  void addSessionSample(uint16_t minutes, int correctedMv);
  uint16_t decimateSession();  // returns the minutes of an unpaired last sample
  void finishSession();
  void adjustCurve();
};
