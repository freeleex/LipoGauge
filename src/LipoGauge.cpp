// SPDX-License-Identifier: MIT

#include "LipoGauge.h"

#include <math.h>

// Curve measured on the real clip while discharging (150 mAh LiPo, screen on, wifi and saving
// off), not on a resting cell: below 3.3 V the voltage collapses, so the last 5 % is minutes.
const int16_t LIPO_DEFAULT_MV[] = {4050, 3900, 3800, 3690, 3610, 3555, 3520, 3485, 3440, 3360, 3275};
const uint8_t LIPO_DEFAULT_PCT[] = {100, 90, 80, 70, 60, 50, 40, 30, 20, 10, 0};
const LipoGaugeCurve LIPO_DEFAULT_CURVE = {LIPO_DEFAULT_MV, LIPO_DEFAULT_PCT, 11};

int lipoPercent(int millivolts, const LipoGaugeCurve &curve) {
  if (millivolts >= curve.mv[0]) return 100;
  if (millivolts <= curve.mv[curve.count - 1]) return 0;
  for (uint8_t i = 1; i < curve.count; i++) {
    if (millivolts < curve.mv[i]) continue;
    // Between point i-1 (more volts, more charge) and point i.
    int spanMv = curve.mv[i - 1] - curve.mv[i];
    int spanPct = curve.pct[i - 1] - curve.pct[i];
    int above = millivolts - curve.mv[i];
    return curve.pct[i] + (above * spanPct + spanMv / 2) / spanMv;  // half up
  }
  return 0;
}

bool lipoOnUsb(int millivolts) { return millivolts > LIPO_USB_MV; }

bool lipoLow(int percent, bool wasLow) { return percent < (wasLow ? 18 : 15); }

int lipoShownPercent(int measured, int shown, bool onBattery) {
  if (!onBattery || shown < 0) return measured;
  return shown < measured ? shown : measured;
}

bool lipoLoadSettling(uint32_t now, uint32_t changedAt, bool changed) {
  return changed && now - changedAt < LIPO_SETTLE_MS;
}

int lipoCorrectedMv(int rawMv, const LipoGaugeLoad *loads, uint8_t count) {
  int corrected = rawMv;
  for (uint8_t i = 0; i < count; i++) {
    if (loads[i].on) corrected += loads[i].stepMv;
  }
  return corrected;
}

int lipoLearnStep(int learned, int measured, int minMv, int maxMv) {
  if (measured < minMv || measured > maxMv) return learned;
  return learned + (measured - learned) / 4;  // C truncation: a quarter of the way per step
}

bool lipoEmpty(int correctedMv, int &count, int emptyMv) {
  count = correctedMv <= emptyMv ? count + 1 : 0;
  return count >= 3;
}

// Filter tuning from the 2026-12-08 discharge (100 % in 119 min, about 0.84 %/min with the
// screen on): the first reading's charge is good to +-2 % (variance 4) and the base drain
// starts at 0.8 %/min +-0.5. The charge wanders 0.02 %^2/min and a drain 1e-5 (%/min)^2/min,
// so a rate moves over tens of minutes, not from one reading.
constexpr float FILTER_CHARGE_VARIANCE = 4.0f;
constexpr float FILTER_RATE_START = 0.8f;
constexpr float FILTER_RATE_VARIANCE = 0.25f;
constexpr float FILTER_CHARGE_NOISE = 0.02f;
constexpr float FILTER_RATE_NOISE = 1e-5f;
// The voltage reads good to about 15 mV; the curve turns that into charge, so a steep segment
// (20 % per 35 mV) is trusted far more than a flat one (10 % per 85 mV).
constexpr float FILTER_SIGMA_MV = 15.0f;
constexpr float FILTER_SIGMA_PCT = 0.5f;
// A rate is reported at most every 10 battery minutes, and only if one moved by more than 5 %
// of its last reported size (with a floor, as a rate stored at 0 has no scale to take 5 % of).
constexpr float FILTER_REPORT_MIN = 10.0f;
constexpr float FILTER_REPORT_RATE = 0.05f;
constexpr float FILTER_REPORT_FLOOR = 0.2f;
// A stored rate beyond this is not this device's: the app's Preferences could be corrupt.
constexpr float FILTER_RATE_LIMIT = 20.0f;
// A load can take at most half the base drain off, and minutes left uses at least half the
// run's average drain: the clip's lowest-drain state draws 0.52 of its base.
constexpr float FILTER_DRAIN_SHARE = 0.5f;
// Minutes left needs a run of battery long enough for the rate to mean something, and a drain:
// below this there is no measurable drain, and 100 / 0.005 = 20000 min fits a 16-bit int.
constexpr float FILTER_LEFT_MIN = 20.0f;
// The last 10 % is the cell's collapse: the curve's straight last segment holds charge the cell
// gives up faster as it empties, so minutes left counts below this as the square of the share
// left (see minutesLeft()).
constexpr float FILTER_KNEE_PCT = 10.0f;
constexpr float FILTER_NO_DRAIN = 0.005f;
// A session point takes the samples within 2 points of it. The minutes are integers and the
// rate a float, so a sample mathematically at exactly 2.00 points can compute to 2.000004;
// the slack keeps it in, while a 2.01 point is 100 times farther out.
constexpr float FILTER_CURVE_WINDOW = 2.0f;
constexpr float FILTER_CURVE_SLACK = 1e-4f;
// The app reads every 5 s. A longer gap means the device slept or was paused: the charge can
// be predicted with the learned rates, but that reading is no evidence of the rates, so it is
// not measured. After an hour the charge is uncertain enough to start its covariance over.
constexpr uint32_t FILTER_GAP_MS = 10 * 60 * 1000;
constexpr uint32_t FILTER_GAP_RESTART_MS = 60 * 60 * 1000;

// The curve as a real number: lipoPercent rounds to whole percent, too coarse for a measurement
// compared against a fraction in the covariance.
static float curvePercent(int millivolts, const LipoGaugeCurve &curve) {
  if (millivolts >= curve.mv[0]) return 100.0f;
  if (millivolts <= curve.mv[curve.count - 1]) return 0.0f;
  for (uint8_t i = 1; i < curve.count; i++) {
    if (millivolts < curve.mv[i]) continue;
    int spanMv = curve.mv[i - 1] - curve.mv[i];
    int spanPct = curve.pct[i - 1] - curve.pct[i];
    return curve.pct[i] + (millivolts - curve.mv[i]) * (float)spanPct / spanMv;
  }
  return 0.0f;
}

// % per mV on the segment this voltage is on; below the last point the last segment holds.
static float curveSlope(int millivolts, const LipoGaugeCurve &curve) {
  for (uint8_t i = 1; i < curve.count; i++) {
    if (millivolts < curve.mv[i]) continue;
    return (float)(curve.pct[i - 1] - curve.pct[i]) / (curve.mv[i - 1] - curve.mv[i]);
  }
  uint8_t last = curve.count - 1;
  return (float)(curve.pct[last - 1] - curve.pct[last]) / (curve.mv[last - 1] - curve.mv[last]);
}

// A curve the gauge can use: 2..MAX points, voltages strictly decreasing, pct from 100 to 0.
static bool validCurve(const LipoGaugeCurve &curve) {
  if (!curve.mv || !curve.pct) return false;
  if (curve.count < 2 || curve.count > LipoGauge::MAX_CURVE_POINTS) return false;
  if (curve.pct[0] != 100 || curve.pct[curve.count - 1] != 0) return false;
  for (int i = 1; i < curve.count; i++) {
    if (curve.mv[i] >= curve.mv[i - 1] || curve.pct[i] >= curve.pct[i - 1]) return false;
  }
  return true;
}

LipoGauge::LipoGauge(const LipoGaugeCurve &curve) {
  // The voltages are copied so a full discharge can move them; the pct column is the one the
  // gauge was built with. A curve the gauge cannot use is replaced by the measured default.
  const LipoGaugeCurve &use = validCurve(curve) ? curve : LIPO_DEFAULT_CURVE;
  curve_.pct = use.pct;
  curve_.count = use.count;
  curve_.mv = curveMv_;
  for (int i = 0; i < use.count; i++) curveMv_[i] = use.mv[i];
  for (int i = 0; i < MAX_STATE; i++) {
    x_[i] = i == 1 ? FILTER_RATE_START : 0.0f;
    for (int j = 0; j < MAX_STATE; j++) P_[i][j] = 0.0f;
    P_[i][i] = i == 0 ? FILTER_CHARGE_VARIANCE : FILTER_RATE_VARIANCE;
  }
  for (int i = 0; i < MAX_STATE - 1; i++) reported_[i] = x_[1 + i];
}

int LipoGauge::addLoad(int stepMv) {
  if (loadCount_ >= MAX_LOADS) return -1;
  loads_[loadCount_].stepMv = stepMv;
  loads_[loadCount_].on = false;
  // A rate stored before this load was added stays: setRates may run before addLoad.
  P_[2 + loadCount_][2 + loadCount_] = FILTER_RATE_VARIANCE;
  return loadCount_++;
}

void LipoGauge::onRatesLearned(void (*callback)(const float *rates, int count)) {
  rates_ = callback;
}

void LipoGauge::setRates(const float *rates, int count) {
  if (!rates) return;
  if (count > MAX_STATE - 1) count = MAX_STATE - 1;
  for (int i = 0; i < count; i++) {
    float rate = rates[i];
    if (!isfinite(rate) || rate > FILTER_RATE_LIMIT || rate < -FILTER_RATE_LIMIT) continue;
    x_[1 + i] = rate;
    reported_[i] = rate;
  }
}

float LipoGauge::baseRate() const { return x_[1]; }

float LipoGauge::loadRate(int id) const { return id >= 0 && id < loadCount_ ? x_[2 + id] : 0.0f; }

float LipoGauge::autoRate() const { return x_[2 + loadCount_]; }

int LipoGauge::loadStep(int id) const {
  return id >= 0 && id < loadCount_ ? loads_[id].stepMv : 0;
}

void LipoGauge::setLoadStep(int id, int stepMv) {
  if (id < 0 || id >= loadCount_) return;
  loads_[id].stepMv = stepMv;
}

void LipoGauge::setLoadState(int id, bool on) {
  if (id < 0 || id >= loadCount_) return;
  loads_[id].on = on;
}

void LipoGauge::onLearned(void (*callback)(int id, int stepMv)) { learned_ = callback; }

void LipoGauge::setLoad(int id, bool on, uint32_t now) {
  if (id < 0 || id >= loadCount_ || loads_[id].on == on) return;
  // A declared load changing beside a detected step takes that step back: its own step is the
  // correction, so the auto offset must not double it.
  undoAuto(now);
  declaredSeen_ = true;
  declaredAt_ = now;
  loads_[id].on = on;
  // A second change at the same instant (before any reading) mixes two steps into one: drop
  // the window instead of learning either.
  bool sameMoment = changedSinceUpdate_ && now == loadChangedAt_;
  loadChangedAt_ = now;
  changedSinceUpdate_ = true;
  rawReset_ = true;
  loadChanged_ = true;
  learnPending_ = false;
  if (sameMoment || rawAverageMv_ < 0) return;
  learnPending_ = true;
  learnId_ = id;
  learnOn_ = on;
  learnBeforeMv_ = rawAverageMv_;
  learnAt_ = now;
}

void LipoGauge::setAutoLoads(bool on) {
  if (autoOn_ == on) return;
  autoOn_ = on;
  restartAuto();
}

void LipoGauge::setAutoStepMv(int mv) { autoStepMv_ = mv; }

int LipoGauge::autoOffsetMv() const { return autoOffset_; }

int LipoGauge::autoOpenCount() const { return autoCount_; }

void LipoGauge::setFake(int mv) { fakeMv_ = mv; }

void LipoGauge::clearFake() { fakeMv_ = -1; }

// USB, a fake reading, a long gap or detection off: no detected load survives, and readings
// from before the break cannot confirm a step after it.
void LipoGauge::restartAuto() {
  autoCount_ = 0;
  autoOffset_ = 0;
  autoRawCount_ = 0;
  autoPending_ = false;
  autoLogCount_ = 0;
}

// Appends an open load; with MAX_AUTO_LOADS already open, the oldest is dropped.
void LipoGauge::addAuto(int offset) {
  if (autoCount_ >= MAX_AUTO_LOADS) {
    autoOffset_ -= auto_[0].offset;
    for (int i = 1; i < autoCount_; i++) auto_[i - 1] = auto_[i];
    autoCount_--;
  }
  auto_[autoCount_].offset = offset;
  autoCount_++;
  autoOffset_ += offset;
}

void LipoGauge::removeAuto(int index) {
  if (index < 0 || index >= autoCount_) return;
  autoOffset_ -= auto_[index].offset;
  for (int i = index + 1; i < autoCount_; i++) auto_[i - 1] = auto_[i];
  autoCount_--;
}

// A confirmed step closes the closest open load of the same size (a load turning off), or opens
// one (a load turning on). Each step is logged so a declared load changing beside it can undo it.
void LipoGauge::applyAuto(int size, uint32_t at) {
  int magnitude = size < 0 ? -size : size;
  int match = -1;
  int best = 0;
  for (int i = 0; i < autoCount_; i++) {
    int entry = auto_[i].offset;
    if (entry * size <= 0) continue;  // the step must undo this load's own step
    int open = entry < 0 ? -entry : entry;
    int gap = magnitude > open ? magnitude - open : open - magnitude;
    if (gap * 5 > open * 2) continue;  // more than 40 % away: another load
    if (match < 0 || gap < best) {
      match = i;
      best = gap;
    }
  }
  int value;
  int dropped = 0;
  bool opened = match < 0;
  if (match >= 0) {
    value = auto_[match].offset;
    removeAuto(match);
  } else {
    value = -size;
    if (autoCount_ >= MAX_AUTO_LOADS) dropped = auto_[0].offset;
    addAuto(value);
  }
  if (autoLogCount_ >= MAX_AUTO_LOG) {
    for (int i = 1; i < autoLogCount_; i++) autoLog_[i - 1] = autoLog_[i];
    autoLogCount_--;
  }
  AutoLog &log = autoLog_[autoLogCount_++];
  log.at = at;
  log.value = value;
  log.dropped = dropped;
  log.opened = opened;
}

// A declared load that changed within 10 s of an applied step already corrects the voltage:
// unwind that step. Newest first, so an open and the close that followed it come apart in order.
void LipoGauge::undoAuto(uint32_t now) {
  for (int i = autoLogCount_ - 1; i >= 0; i--) {
    if ((int32_t)(now - autoLog_[i].at) > (int32_t)LIPO_AUTO_COEXIST_MS) continue;
    if (autoLog_[i].opened) {
      for (int j = autoCount_ - 1; j >= 0; j--) {
        if (auto_[j].offset == autoLog_[i].value) {
          removeAuto(j);
          break;
        }
      }
      if (autoLog_[i].dropped != 0) addAuto(autoLog_[i].dropped);
    } else {
      addAuto(autoLog_[i].value);
    }
  }
  autoLogCount_ = 0;
}

// The detected-load rate is a load drawing current, which a positive offset adds back; an entry
// the other way gives voltage back (a dimmed screen, saving) and draws nothing extra.
bool LipoGauge::autoDrawing() const {
  for (int i = 0; i < autoCount_; i++) {
    if (auto_[i].offset > 0) return true;
  }
  return false;
}

// One reading in: confirm the step at the previous reading, then look for a jump here. A jump
// alone is not a load: the next reading must hold at least 0.6 of it.
void LipoGauge::stepAuto(uint32_t now, int rawMv, bool real) {
  if (!autoOn_ || !real) return;  // USB and a fake are not the cell; a restart cleared them
  // The app reads every 5 s. Across a longer gap the cell itself has moved, so the readings
  // around it cannot form a step: the history and a pending jump start over. Open loads stay;
  // they are already part of the correction.
  uint32_t lastAt = now;
  if (autoPending_) lastAt = autoPendingAt_;
  else if (autoRawCount_ > 0) lastAt = autoRawAt_[autoRawCount_ - 1];
  if (now - lastAt > LIPO_AUTO_MAX_GAP_MS) {
    autoRawCount_ = 0;
    autoPending_ = false;
  }
  if (autoPending_) {
    int jump = autoPendingStep_;
    int next = rawMv - autoPendingBefore_;
    int magnitude = jump < 0 ? -jump : jump;
    bool holds = next != 0 && (next > 0) == (jump > 0) &&
                 (next < 0 ? -next : next) * 5 >= magnitude * 3;
    if (holds) {
      int size = (autoPendingRaw_ + rawMv) / 2 - autoPendingBefore_;
      int32_t apart = (int32_t)(autoPendingAt_ - declaredAt_);
      if (apart < 0) apart = -apart;
      if (!declaredSeen_ || apart > (int32_t)LIPO_AUTO_COEXIST_MS) {
        applyAuto(size, autoPendingAt_);
      }
    }
    autoPending_ = false;
  }
  if (autoRawCount_ >= 3) {
    int step = rawMv - autoRaw_[2];
    int jump = step < 0 ? -step : step;
    if (jump >= autoStepMv_) {
      autoPending_ = true;
      autoPendingRaw_ = rawMv;
      autoPendingBefore_ = (autoRaw_[0] + autoRaw_[1] + autoRaw_[2]) / 3;
      autoPendingStep_ = step;
      autoPendingAt_ = now;
    }
  }
  if (autoRawCount_ < 3) {
    autoRawAt_[autoRawCount_] = now;
    autoRaw_[autoRawCount_++] = rawMv;
  } else {
    autoRawAt_[0] = autoRawAt_[1];
    autoRawAt_[1] = autoRawAt_[2];
    autoRawAt_[2] = now;
    autoRaw_[0] = autoRaw_[1];
    autoRaw_[1] = autoRaw_[2];
    autoRaw_[2] = rawMv;
  }
}

void LipoGauge::update(uint32_t now, int rawMv) {
  bool wasCharging = charging_;  // before this reading: true on the first one after USB
  // A window that is due is measured before this reading joins the averages.
  if (learnPending_ && now - learnAt_ >= LIPO_LEARN_MS) {
    learnPending_ = false;
    if (fakeMv_ < 0 && !charging_) {  // no clean battery reading to compare
      int afterMv = rawAverageMv_;
      // A load turning on shows its step; a load turning off shows its return.
      int measured = learnOn_ ? learnBeforeMv_ - afterMv : afterMv - learnBeforeMv_;
      int step = loads_[learnId_].stepMv;
      // A step the other way is another load's doing (or a noise spike), not this one's.
      // No change at all is a real measurement for either sign: the load costs nothing.
      if (measured == 0 || (measured < 0) == (step < 0)) {
        int magnitude = measured < 0 ? -measured : measured;
        int learned = lipoLearnStep(step < 0 ? -step : step, magnitude, 0, 200);
        int learnedStep = step < 0 ? -learned : learned;
        if (learnedStep != step) {
          loads_[learnId_].stepMv = learnedStep;
          if (learned_) learned_(learnId_, learnedStep);
        }
      }
    }
  }
  changedSinceUpdate_ = false;

  int sample = fakeMv_ >= 0 ? fakeMv_ : rawMv;
  rawMv_ = sample;
  bool usb = lipoOnUsb(sample);
  bool fake = fakeMv_ >= 0;
  // The first real reading after a fake must not average the fake voltage in.
  bool afterFake = wasFake_ && !fake;
  // A load change also restarts the average: readings from before it, or from the dip right
  // after it, must not linger. So does the first battery reading after USB or a fake.
  bool restart = usb || charging_ || fake || afterFake;
  // The detector keeps its own history: USB, a fake and a long gap start it over, and a step
  // it confirms adds to the corrected voltage before this reading is measured.
  bool autoRestart = restart || restartPending_;
  if (!autoRestart) {
    int32_t sinceFilter = (int32_t)(now - filterAt_);
    autoRestart = sinceFilter > (int32_t)FILTER_GAP_RESTART_MS;
  }
  if (autoRestart) restartAuto();
  stepAuto(now, sample, !usb && !fake);
  // A fake reading is already the normal-state voltage the curve expects.
  correctedMv_ = fake ? sample : lipoCorrectedMv(sample, loads_, loadCount_) + autoOffset_;
  // The raw average keeps the load in, to compare the voltage before and after a step.
  if (restart || rawAverageMv_ < 0 || rawReset_) {
    rawAverageMv_ = sample;
    rawReset_ = false;
  } else {
    rawAverageMv_ = (rawAverageMv_ * 7 + sample) / 8;
  }
  wasFake_ = fake;

  // On USB the pin reads the charger and a fake is not the cell either: neither is a
  // measurement, and the next real battery reading starts the filter over (the rates stay).
  bool settling = lipoLoadSettling(now, loadChangedAt_, loadChanged_);
  if (usb) {
    restartPending_ = true;
    percent_ = lipoPercent(correctedMv_, curve_);  // the charger reads full
  } else if (fake) {
    restartFilter(correctedMv_, now);
    restartPending_ = true;
    percent_ = lipoPercent(correctedMv_, curve_);
  } else if (restartPending_) {
    restartFilter(correctedMv_, now);
    restartPending_ = false;
    percent_ = lipoShownPercent(roundCharge(), -1, true);  // a new run is not held down
  } else {
    // A signed difference: millis() wrapping is a normal small step, a clock that stepped back
    // is not time passing and says nothing about the battery.
    int32_t elapsedMs = (int32_t)(now - filterAt_);
    filterAt_ = now;
    if (elapsedMs <= 0) {
      // No predict and no measurement: the shown value and the rates stay where they were.
    } else if (elapsedMs > (int32_t)FILTER_GAP_MS) {
      // A sleep or a pause: predict the charge with the learned rates only. The voltage is not
      // a measurement here (the cell rested and recovered), so no rate is learned from it.
      float minutes = elapsedMs / 60000.0f;
      x_[0] -= currentRate() * minutes;
      if (x_[0] < 0) x_[0] = 0;
      if (x_[0] > 100) x_[0] = 100;
      batteryMin_ += minutes;
      callMin_ += minutes;
      if (elapsedMs > (int32_t)FILTER_GAP_RESTART_MS) {
        // After an hour the old charge covariance means little: trust the next reading again.
        int n = stateCount();
        for (int j = 0; j < n; j++) P_[0][j] = P_[j][0] = 0.0f;
        P_[0][0] = FILTER_CHARGE_VARIANCE;
      }
      percent_ = lipoShownPercent(roundCharge(), percent_, true);
    } else {
      float minutes = elapsedMs / 60000.0f;
      predict(minutes);
      batteryMin_ += minutes;
      callMin_ += minutes;
      // A load just changed: its voltage has not settled, so only time counts.
      if (!settling) measure(correctedMv_);
      // A load can take at most half the base drain off: the voltage the cell gives back
      // after a change must not be learned as a negative drain that cancels the real one.
      float lo = -(1.0f - FILTER_DRAIN_SHARE) * (x_[1] > 0.0f ? x_[1] : 0.0f);
      for (int i = 2; i < stateCount(); i++) {
        if (x_[i] < lo) x_[i] = lo;
      }
      if (x_[0] < 0) x_[0] = 0;
      if (x_[0] > 100) x_[0] = 100;
      percent_ = lipoShownPercent(roundCharge(), percent_, true);
      reportRates();
    }
  }
  charging_ = usb;
  low_ = !usb && lipoLow(percent_, low_);

  // A real battery reading at 0 % of this curve: three in a row and the charge is gone. A
  // detected offset must neither hide nor fake it: the cell's own voltage is the raw one with
  // only the declared loads added back.
  bool real = fakeMv_ < 0;
  int emptyMv = curveMv_[curve_.count - 1];
  if (!real || usb) emptyCount_ = 0;
  else lipoEmpty(lipoCorrectedMv(sample, loads_, loadCount_), emptyCount_, emptyMv);

  // A full discharge is the one run that measures the curve against this battery: sample it
  // once a battery minute from the unplug and adjust the curve when the cell runs out. USB or
  // a fake breaks the run, and a short one cannot say where 0 % is.
  if (learning_) {
    if (usb || !real) stopSession();
    else if (emptyCount_ >= 3) finishSession();
    else recordSession(now, correctedMv_);
  } else if (!usb && real && wasCharging && sample >= fullMv_) {
    startSession(now, correctedMv_);
  }
}

int LipoGauge::percent() const { return percent_; }

bool LipoGauge::charging() const { return charging_; }

bool LipoGauge::low() const { return low_; }

bool LipoGauge::empty() const { return emptyCount_ >= 3; }

int LipoGauge::rawMv() const { return rawMv_; }

int LipoGauge::correctedMv() const { return correctedMv_; }

// Charge divided by the drain now, in minutes: the run's average drain is a floor for the rate,
// so a load's relaxation cannot blank the estimate or stretch it far, and below the last 10 %
// the charge counts as the square of the share left, where the cell collapses. -1 before 20
// battery minutes, on USB, or when there is no measurable drain.
int LipoGauge::minutesLeft() const {
  if (charging_ || batteryMin_ < FILTER_LEFT_MIN) return -1;
  float avg = (startCharge_ - x_[0]) / batteryMin_;
  float rate = currentRate();
  if (rate < FILTER_DRAIN_SHARE * avg) rate = FILTER_DRAIN_SHARE * avg;
  if (rate < FILTER_NO_DRAIN) return -1;
  // The last 10 % is the cell's collapse: the curve's straight last segment holds charge the
  // cell gives up faster as it empties, and the real discharges ran out in about the square
  // of the share of those 10 % still left. Minutes left counts that charge so.
  float charge = x_[0];
  if (charge < FILTER_KNEE_PCT) charge = charge * charge / FILTER_KNEE_PCT;
  return (int)(charge / rate + 0.5f);
}

int LipoGauge::roundCharge() const {
  int pct = (int)(x_[0] + 0.5f);  // x_[0] is clamped to 0..100
  return pct < 0 ? 0 : pct > 100 ? 100 : pct;
}

float LipoGauge::currentRate() const {
  float rate = x_[1];
  for (int i = 0; i < loadCount_; i++) {
    if (loads_[i].on) rate += x_[2 + i];
  }
  if (autoDrawing()) rate += x_[2 + loadCount_];
  return rate;
}

// A new run of the battery: the charge is what this reading says, so its variance is the
// starting one again; the drain rates were learned and stay. Without this the first percentage
// after USB would be the old guess, and the never-rise guard would keep it.
void LipoGauge::restartFilter(int correctedMv, uint32_t now) {
  int n = stateCount();
  x_[0] = curvePercent(correctedMv, curve_);
  startCharge_ = x_[0];  // the run's average drain is measured from here
  for (int i = 0; i < n; i++) {
    for (int j = 0; j < n; j++) P_[i][j] = 0.0f;
  }
  P_[0][0] = FILTER_CHARGE_VARIANCE;
  for (int i = 1; i < n; i++) P_[i][i] = FILTER_RATE_VARIANCE;
  filterAt_ = now;
  batteryMin_ = 0.0f;  // minutes left needs 20 min of this run
}

// x0 -= rate*dt. F is the identity except row 0, which subtracts dt times the active rate
// slots, so P <- F P F^T only rewrites column 0 of FP, from those columns.
void LipoGauge::predict(float minutes) {
  int n = stateCount();
  bool drawing = autoDrawing();
  x_[0] -= currentRate() * minutes;
  float fp[MAX_STATE][MAX_STATE];
  for (int j = 0; j < n; j++) {
    fp[0][j] = P_[0][j] - minutes * P_[1][j];
    for (int i = 0; i < loadCount_; i++) {
      if (loads_[i].on) fp[0][j] -= minutes * P_[2 + i][j];
    }
    if (drawing) fp[0][j] -= minutes * P_[2 + loadCount_][j];
    for (int i = 1; i < n; i++) fp[i][j] = P_[i][j];
  }
  for (int i = 0; i < n; i++) {
    float column0 = fp[i][0] - minutes * fp[i][1];  // the base drain always applies
    for (int k = 0; k < loadCount_; k++) {
      if (loads_[k].on) column0 -= minutes * fp[i][2 + k];
    }
    if (drawing) column0 -= minutes * fp[i][2 + loadCount_];
    P_[i][0] = column0;
    for (int j = 1; j < n; j++) P_[i][j] = fp[i][j];
  }
  P_[0][0] += FILTER_CHARGE_NOISE * minutes;
  for (int i = 1; i < n; i++) P_[i][i] += FILTER_RATE_NOISE * minutes;
}

// The voltage as a measurement of the charge, trusted as far as the curve is steep there.
void LipoGauge::measure(int correctedMv) {
  int n = stateCount();
  float slope = curveSlope(correctedMv, curve_);
  float r = FILTER_SIGMA_MV * slope;
  r = r * r + FILTER_SIGMA_PCT;
  float s = P_[0][0] + r;
  if (s <= 0.0f) return;
  float y = curvePercent(correctedMv, curve_) - x_[0];
  float k[MAX_STATE];
  float row0[MAX_STATE];
  for (int i = 0; i < n; i++) {
    k[i] = P_[i][0] / s;
    row0[i] = P_[0][i];
  }
  for (int i = 0; i < n; i++) {
    x_[i] += k[i] * y;
    for (int j = 0; j < n; j++) P_[i][j] -= k[i] * row0[j];
  }
}

// Tell the app when a rate has really moved. A rate stored at 0 has no scale to take 5 % of,
// so a small floor stands in.
void LipoGauge::reportRates() {
  if (!rates_ || callMin_ < FILTER_REPORT_MIN) return;
  int count = stateCount() - 1;  // the base, the loads and the auto load
  bool changed = false;
  for (int i = 0; i < count; i++) {
    float last = reported_[i];
    float moved = x_[1 + i] - last;
    if (moved < 0) moved = -moved;
    float scale = last < 0 ? -last : last;
    if (moved > FILTER_REPORT_RATE * (scale > FILTER_REPORT_FLOOR ? scale : FILTER_REPORT_FLOOR)) {
      changed = true;
    }
  }
  if (!changed) return;
  callMin_ = 0.0f;
  for (int i = 0; i < count; i++) reported_[i] = x_[1 + i];
  rates_(x_ + 1, count);
}

void LipoGauge::onCurveLearned(void (*callback)(const int16_t *mv, int count)) {
  curveLearned_ = callback;
}

int LipoGauge::curveMv(int i) const { return i >= 0 && i < curve_.count ? curveMv_[i] : 0; }

int LipoGauge::curveCount() const { return curve_.count; }

// A stored curve comes back only if it still has this gauge's points and can be used as one.
bool LipoGauge::setCurveMv(const int16_t *mv, int count) {
  if (!mv || count != curve_.count) return false;
  for (int i = 1; i < count; i++) {
    if (mv[i] >= mv[i - 1]) return false;
  }
  for (int i = 0; i < count; i++) curveMv_[i] = mv[i];
  return true;
}

void LipoGauge::setFullMv(int mv) { fullMv_ = mv; }

int LipoGauge::fullMv() const { return fullMv_; }

bool LipoGauge::sessionActive() const { return learning_; }

int LipoGauge::sessionMinutes() const {
  int minutes = 0;
  for (int i = 0; i < sessionCount_; i++) minutes += session_[i].minutes;
  return minutes;
}

void LipoGauge::startSession(uint32_t now, int correctedMv) {
  learning_ = true;
  sessionCount_ = 0;
  sessionInterval_ = 1;
  sessionAt_ = now;
  addSessionSample(0, correctedMv);  // 100 % is this reading, the anchor of the run
}

void LipoGauge::stopSession() {
  learning_ = false;
  sessionCount_ = 0;
}

void LipoGauge::recordSession(uint32_t now, int correctedMv) {
  int32_t since = (int32_t)(now - sessionAt_);
  if (since < 0 || (uint32_t)since < (uint32_t)sessionInterval_ * 60000) return;
  uint32_t minutes = (uint32_t)since / 60000;
  if (minutes > 65535) minutes = 65535;
  sessionAt_ += minutes * 60000;
  addSessionSample((uint16_t)minutes, correctedMv);
}

void LipoGauge::addSessionSample(uint16_t minutes, int correctedMv) {
  uint32_t carried = minutes;
  if (sessionCount_ >= LIPO_SESSION_SAMPLES) {
    carried += decimateSession();
    minutes = carried > 65535 ? 65535 : (uint16_t)carried;
  }
  uint16_t mask = 0;
  for (int i = 0; i < loadCount_; i++) {
    if (loads_[i].on) mask |= 1 << i;
  }
  if (autoDrawing()) mask |= 1 << loadCount_;
  session_[sessionCount_].minutes = minutes;
  session_[sessionCount_].mask = mask;
  session_[sessionCount_].mv = (int16_t)correctedMv;
  sessionCount_++;
}

// A long discharge: keep the first (100 % anchor, 0 minutes) sample and then every second one,
// folding a dropped sample's minutes into the next kept one, so the total time is kept and
// only the load state within the dropped minute is approximated. The interval doubles, so the
// next fill covers twice as long. An unpaired last sample's minutes go to the next reading.
uint16_t LipoGauge::decimateSession() {
  uint16_t carry = sessionCount_ % 2 == 0 ? session_[sessionCount_ - 1].minutes : 0;
  int kept = 1;  // session_[0] stays as it is: the anchor, with its 0 minutes
  for (int i = 1; i + 1 < sessionCount_; i += 2) {
    session_[kept] = session_[i + 1];
    uint32_t minutes = (uint32_t)session_[kept].minutes + session_[i].minutes;
    session_[kept].minutes = minutes > 65535 ? 65535 : (uint16_t)minutes;
    kept++;
  }
  sessionCount_ = kept;
  if (sessionInterval_ <= 65535 / 2) sessionInterval_ = (uint16_t)(sessionInterval_ * 2);
  else sessionInterval_ = 65535;
  return carry;
}

void LipoGauge::finishSession() {
  learning_ = false;
  if (sessionMinutes() < LIPO_SESSION_MIN_MINUTES) return;
  adjustCurve();
}

// The charge each sample used is its rate (the final learned ones) times its minutes. The
// point's measurement is the average corrected voltage of the samples within 2 points of it;
// the 100 % point is the anchor, which is the only sample taken at exactly 100 %.
void LipoGauge::adjustCurve() {
  if (sessionCount_ < 2) return;
  float total = 0;
  for (int k = 0; k < sessionCount_; k++) {
    float rate = x_[1];
    for (int i = 0; i < loadCount_; i++) {
      if (session_[k].mask & (1 << i)) rate += x_[2 + i];
    }
    if (session_[k].mask & (1 << loadCount_)) rate += x_[2 + loadCount_];
    total += rate * session_[k].minutes;
  }
  if (total <= 0) return;  // no used charge to scale the run with

  int16_t next[MAX_CURVE_POINTS];
  for (int i = 0; i < curve_.count; i++) {
    int pct = curve_.pct[i];
    next[i] = curveMv_[i];
    if (pct == 0) continue;  // the empty voltage defines empty; it stays put
    int32_t sum = 0;
    int count = 0;
    if (pct == 100) {
      // The run starts at 100 %: its anchor is the top point. Averaging the samples within
      // 2 points would read low, as the window has nothing above 100 to balance it.
      sum = session_[0].mv;
      count = 1;
    } else {
      float used = 0;
      for (int k = 0; k < sessionCount_; k++) {
        float rate = x_[1];
        for (int l = 0; l < loadCount_; l++) {
          if (session_[k].mask & (1 << l)) rate += x_[2 + l];
        }
        if (session_[k].mask & (1 << loadCount_)) rate += x_[2 + loadCount_];
        used += rate * session_[k].minutes;
        float truePct = 100.0f * (1.0f - used / total);
        float diff = truePct - pct;
        if (diff < 0) diff = -diff;
        if (diff <= FILTER_CURVE_WINDOW + FILTER_CURVE_SLACK) {
          sum += session_[k].mv;
          count++;
        }
      }
    }
    if (count == 0) continue;
    int measured = (int)((sum + count / 2) / count);
    next[i] = curveMv_[i] + (measured - curveMv_[i]) / 4;  // a quarter, as a step is learned
  }
  // A crossing means the run contradicts itself: keep the old curve and report nothing.
  for (int i = 1; i < curve_.count; i++) {
    if (next[i] >= next[i - 1]) return;
  }
  for (int i = 0; i < curve_.count; i++) curveMv_[i] = next[i];
  if (curveLearned_) curveLearned_(curveMv_, curve_.count);
}
