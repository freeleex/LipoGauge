#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include "LipoGauge.h"
#include "LipoGaugeDetail.h"
#include "discharges.h"

void setUp() {}
void tearDown() {}

// --- moved from test_core: same assertions, now against the library ---

void test_lipo_percent_follows_curve_with_rounding() {
  TEST_ASSERT_EQUAL(100, lipoPercent(4050));
  TEST_ASSERT_EQUAL(100, lipoPercent(4200));
  TEST_ASSERT_EQUAL(100, lipoPercent(4500));
  TEST_ASSERT_EQUAL(0, lipoPercent(3275));
  TEST_ASSERT_EQUAL(0, lipoPercent(3000));
  TEST_ASSERT_EQUAL(0, lipoPercent(0));
  TEST_ASSERT_EQUAL(50, lipoPercent(3555));
  TEST_ASSERT_EQUAL(95, lipoPercent(3975));  // midpoint of 4050/3900
  TEST_ASSERT_EQUAL(85, lipoPercent(3850));
  TEST_ASSERT_EQUAL(5, lipoPercent(3318));   // 5.06, just above the 3360/3275 midpoint
  TEST_ASSERT_EQUAL(33, lipoPercent(3497));  // 12/35 of the way from 30 to 40
}

void test_lipo_percent_never_falls_as_voltage_rises() {
  int percent = lipoPercent(3000);
  for (int mv = 3001; mv <= 4400; mv++) {
    int next = lipoPercent(mv);
    TEST_ASSERT_TRUE_MESSAGE(next >= percent, "battery percent fell while the voltage rose");
    percent = next;
  }
}

// A curve passed in is the one used, so another battery can bring its own.
void test_lipo_percent_uses_the_given_curve() {
  const int16_t mv[] = {4000, 3600};
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve curve = {mv, pct, 2};
  TEST_ASSERT_EQUAL(100, lipoPercent(4100, curve));
  TEST_ASSERT_EQUAL(50, lipoPercent(3800, curve));
  TEST_ASSERT_EQUAL(0, lipoPercent(3500, curve));
}

void test_lipo_empty_after_three_low_readings() {
  TEST_ASSERT_EQUAL(3275, LIPO_EMPTY_MV);
  int count = 0;
  TEST_ASSERT_FALSE(lipoEmpty(3270, count));
  TEST_ASSERT_FALSE(lipoEmpty(3270, count));
  TEST_ASSERT_TRUE(lipoEmpty(3270, count));
  TEST_ASSERT_EQUAL(3, count);
  // The 0 % point itself counts as empty.
  int again = 0;
  lipoEmpty(3275, again);
  lipoEmpty(3275, again);
  TEST_ASSERT_TRUE(lipoEmpty(3275, again));
}

void test_lipo_empty_resets_on_a_reading_above() {
  int count = 0;
  TEST_ASSERT_FALSE(lipoEmpty(3270, count));
  TEST_ASSERT_FALSE(lipoEmpty(3270, count));
  TEST_ASSERT_FALSE(lipoEmpty(3300, count));
  TEST_ASSERT_EQUAL(0, count);
  TEST_ASSERT_FALSE(lipoEmpty(3270, count));
  TEST_ASSERT_EQUAL(1, count);
}

// The curve is the normal state; the steps of the other loads are added back to reach it.
void test_lipo_corrected_voltage_brings_every_load_to_normal() {
  const LipoGaugeLoad off[] = {{60, false}, {-25, false}};
  const LipoGaugeLoad wifi[] = {{60, true}, {-25, false}};
  const LipoGaugeLoad saving[] = {{60, false}, {-25, true}};
  const LipoGaugeLoad both[] = {{60, true}, {-25, true}};
  TEST_ASSERT_EQUAL(3700, lipoCorrectedMv(3700, off, 2));
  TEST_ASSERT_EQUAL(3700, lipoCorrectedMv(3640, wifi, 2));
  TEST_ASSERT_EQUAL(3700, lipoCorrectedMv(3725, saving, 2));
  TEST_ASSERT_EQUAL(3700, lipoCorrectedMv(3665, both, 2));
}

// A quarter of the way per measurement, so noise does not set the offset; a step far outside
// the plausible range means the load changed mid-measurement and is dropped.
void test_lipo_learn_step_moves_a_quarter_and_ignores_outliers() {
  TEST_ASSERT_EQUAL(65, lipoLearnStep(60, 80, 0, 200));
  TEST_ASSERT_EQUAL(55, lipoLearnStep(60, 40, 0, 200));
  TEST_ASSERT_EQUAL(60, lipoLearnStep(60, 500, 0, 200));
  TEST_ASSERT_EQUAL(60, lipoLearnStep(60, -10, 0, 200));
  TEST_ASSERT_EQUAL(25, lipoLearnStep(25, 25, 0, 200));
  TEST_ASSERT_EQUAL(56, lipoLearnStep(60, 41, 0, 200));  // -19/4 truncates toward zero
}

void test_lipo_usb_detection() {
  TEST_ASSERT_EQUAL(4350, LIPO_USB_MV);
  TEST_ASSERT_FALSE(lipoOnUsb(4350));
  TEST_ASSERT_TRUE(lipoOnUsb(4351));
  TEST_ASSERT_TRUE(lipoOnUsb(5000));
  TEST_ASSERT_FALSE(lipoOnUsb(3800));
}

void test_lipo_low_with_hysteresis() {
  TEST_ASSERT_TRUE(lipoLow(14, false));
  TEST_ASSERT_FALSE(lipoLow(15, false));
  TEST_ASSERT_TRUE(lipoLow(16, true));
  TEST_ASSERT_TRUE(lipoLow(17, true));
  TEST_ASSERT_FALSE(lipoLow(18, true));
  TEST_ASSERT_FALSE(lipoLow(100, true));
}

// On battery the shown percentage only goes down (load and noise make the voltage wobble);
// on USB, or with nothing shown yet, it is the measured one.
void test_lipo_shown_percent_never_rises_on_battery() {
  TEST_ASSERT_EQUAL(80, lipoShownPercent(80, 85, true));
  TEST_ASSERT_EQUAL(85, lipoShownPercent(90, 85, true));
  TEST_ASSERT_EQUAL(90, lipoShownPercent(90, 85, false));
  TEST_ASSERT_EQUAL(90, lipoShownPercent(90, -1, true));
}

// A load change opens a settle window; the gauge skips the voltage in it (the filtering
// tests below cover the hold), so the shown percentage itself only follows the never-rise rule.
void test_lipo_load_settling_window() {
  TEST_ASSERT_EQUAL(13, lipoShownPercent(13, 14, true));
  TEST_ASSERT_EQUAL(90, lipoShownPercent(90, -1, true));  // nothing shown yet
  TEST_ASSERT_EQUAL(100, lipoShownPercent(100, 40, false));  // on USB
  TEST_ASSERT_FALSE(lipoLoadSettling(1000, 1000, false));  // no change seen yet
  TEST_ASSERT_TRUE(lipoLoadSettling(1000, 1000, true));
  TEST_ASSERT_TRUE(lipoLoadSettling(1000 + LIPO_SETTLE_MS - 1, 1000, true));
  TEST_ASSERT_FALSE(lipoLoadSettling(1000 + LIPO_SETTLE_MS, 1000, true));
}

// --- the gauge: a reading every ~5 s, with a fake clock ---

void test_gauge_percent_is_unknown_before_the_first_reading() {
  LipoGauge gauge;
  TEST_ASSERT_EQUAL(-1, gauge.percent());
  gauge.update(0, 3555);
  TEST_ASSERT_EQUAL(50, gauge.percent());
}

// On USB the pin reads the charger, not the battery: once unplugged, the first battery
// reading starts the filter over, so the real percentage shows at once.
void test_gauge_shown_percent_never_rises_on_battery() {
  LipoGauge gauge;
  gauge.update(0, 3555);
  TEST_ASSERT_EQUAL(50, gauge.percent());
  gauge.update(5000, 3600);
  TEST_ASSERT_EQUAL(50, gauge.percent());
  gauge.update(10000, 4800);
  TEST_ASSERT_EQUAL(100, gauge.percent());
  TEST_ASSERT_TRUE(gauge.charging());
  gauge.update(15000, 3555);
  TEST_ASSERT_EQUAL(50, gauge.percent());
  TEST_ASSERT_FALSE(gauge.charging());
  for (uint32_t t = 20000; t <= 55000; t += 5000) gauge.update(t, 3555);
  TEST_ASSERT_EQUAL(50, gauge.percent());
}

// A load change no longer freezes the shown percentage: v0.2 keeps predicting the drain and
// only skips the voltage while the load settles, so the 120 mV dip does not reach the screen.
void test_gauge_holds_the_percent_while_a_load_change_settles() {
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  gauge.update(0, 3555);
  TEST_ASSERT_EQUAL(50, gauge.percent());
  gauge.setLoad(wifi, true, 1000);
  for (uint32_t t = 5000; t <= 60000; t += 5000) {
    gauge.update(t, 3435);
    // Time drains 0.8 %/min: one point at most; the dip alone would read about 42 %.
    TEST_ASSERT_TRUE_MESSAGE(gauge.percent() >= 49, "the dip moved the shown percentage");
  }
  gauge.update(61000, 3435);
  TEST_ASSERT_LESS_THAN(49, gauge.percent());
}

// With a wifi step of 60 the raw 3495 goes back to the 3555 the curve expects for 50 %. The
// filter predicts the drain through the settle window: one minute at the start rate of
// 0.8 %/min is at most a point, so the shown value is 49 or 50, never back above 50.
void test_gauge_corrects_the_voltage_of_an_active_load() {
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  gauge.update(0, 3555);
  TEST_ASSERT_EQUAL(50, gauge.percent());
  gauge.setLoad(wifi, true, 1000);
  for (uint32_t t = 5000; t <= 60000; t += 5000) gauge.update(t, 3495);
  gauge.update(61000, 3495);
  TEST_ASSERT_EQUAL(3555, gauge.correctedMv());
  TEST_ASSERT_TRUE_MESSAGE(gauge.percent() <= 50 && gauge.percent() >= 49,
                           "one minute of drain moved the shown value past a point");
}

static int learnedCount;
static int learnedId;
static int learnedStep;

static void recordLearned(int id, int stepMv) {
  learnedCount++;
  learnedId = id;
  learnedStep = stepMv;
}

// The raw 3600 falls to 3480 with the wifi on: 120 mV, a quarter of the way to the 75 the
// gauge learns (from the 60 it started with), and the app hears it once.
void test_gauge_learns_a_positive_step() {
  learnedCount = 0;
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  gauge.onLearned(recordLearned);
  for (uint32_t t = 0; t <= 20000; t += 5000) gauge.update(t, 3600);
  gauge.setLoad(wifi, true, 25000);
  for (uint32_t t = 30000; t <= 55000; t += 5000) gauge.update(t, 3480);
  TEST_ASSERT_EQUAL(75, gauge.loadStep(wifi));
  TEST_ASSERT_EQUAL(1, learnedCount);
  TEST_ASSERT_EQUAL(wifi, learnedId);
  TEST_ASSERT_EQUAL(75, learnedStep);
}

// Two loads changing at the same instant mix two steps into one measurement: no window.
void test_gauge_drops_the_window_when_two_loads_change_at_once() {
  learnedCount = 0;
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  int other = gauge.addLoad(40);
  gauge.onLearned(recordLearned);
  for (uint32_t t = 0; t <= 20000; t += 5000) gauge.update(t, 3600);
  gauge.setLoad(wifi, true, 25000);
  gauge.setLoad(other, true, 25000);
  for (uint32_t t = 30000; t <= 55000; t += 5000) gauge.update(t, 3480);
  TEST_ASSERT_EQUAL(60, gauge.loadStep(wifi));
  TEST_ASSERT_EQUAL(40, gauge.loadStep(other));
  TEST_ASSERT_EQUAL(0, learnedCount);
}

// Saving is a negative step: turning it on raises the raw voltage, and the learned step keeps
// the sign of the configured one.
void test_gauge_learns_a_negative_step() {
  learnedCount = 0;
  LipoGauge gauge;
  int saving = gauge.addLoad(-25);
  gauge.onLearned(recordLearned);
  for (uint32_t t = 0; t <= 20000; t += 5000) gauge.update(t, 3500);
  gauge.setLoad(saving, true, 25000);
  for (uint32_t t = 30000; t <= 55000; t += 5000) gauge.update(t, 3530);
  TEST_ASSERT_EQUAL(-26, gauge.loadStep(saving));
  TEST_ASSERT_EQUAL(1, learnedCount);
  TEST_ASSERT_EQUAL(saving, learnedId);
  TEST_ASSERT_EQUAL(-26, learnedStep);
}

void test_gauge_empty_after_three_low_readings() {
  LipoGauge gauge;
  gauge.update(0, LIPO_EMPTY_MV);
  TEST_ASSERT_FALSE(gauge.empty());
  gauge.update(5000, 3270);
  TEST_ASSERT_FALSE(gauge.empty());
  gauge.update(10000, 3270);
  TEST_ASSERT_TRUE(gauge.empty());
  gauge.update(15000, 3300);
  TEST_ASSERT_FALSE(gauge.empty());  // a real reading above 0 % resets the count
}

// Fake readings are the serial dev override: 0 % must not power the clip off.
void test_gauge_fake_low_reading_never_empties() {
  LipoGauge gauge;
  gauge.setFake(3000);
  for (uint32_t t = 0; t <= 10000; t += 5000) gauge.update(t, 0);
  TEST_ASSERT_EQUAL(0, gauge.percent());
  TEST_ASSERT_FALSE(gauge.empty());
}

void test_gauge_usb_resets_the_empty_count() {
  LipoGauge gauge;
  gauge.update(0, 3270);
  gauge.update(5000, 3270);
  gauge.update(10000, 4800);  // USB: the pin reads the charger, not the cell
  gauge.update(15000, 3270);
  TEST_ASSERT_FALSE(gauge.empty());
  gauge.update(20000, 3270);
  TEST_ASSERT_FALSE(gauge.empty());
  gauge.update(25000, 3270);
  TEST_ASSERT_TRUE(gauge.empty());
  gauge.update(30000, 4800);  // USB resets it again
  TEST_ASSERT_FALSE(gauge.empty());
}

// A fake reading is already the voltage the curve expects: taken as is, averages restarted.
void test_gauge_fake_reading_is_used_directly() {
  learnedCount = 0;
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  gauge.onLearned(recordLearned);
  for (uint32_t t = 0; t <= 15000; t += 5000) gauge.update(t, 3600);
  gauge.setLoad(wifi, true, 20000);  // a learn window is open
  gauge.setFake(3700);
  gauge.update(25000, 0);  // the raw reading is ignored while faking
  TEST_ASSERT_EQUAL(71, gauge.percent());
  TEST_ASSERT_EQUAL(3700, gauge.correctedMv());
  for (uint32_t t = 30000; t <= 55000; t += 5000) gauge.update(t, 0);
  TEST_ASSERT_EQUAL(60, gauge.loadStep(wifi));  // nothing learned while faking
  TEST_ASSERT_EQUAL(0, learnedCount);
}

// The app turns a stored step back on at boot without it counting as a load change.
void test_gauge_restores_a_step_without_learning() {
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  gauge.setLoadStep(wifi, 75);
  TEST_ASSERT_EQUAL(75, gauge.loadStep(wifi));
}

// A load's boot state is set silently: the first reading is measured at once (no settle hold).
// From the curve, raw 3500 with saving's -25 corrects to 3475, which the curve puts at
// 27.8 %; the filter's start variance is 4 %^2 and this segment's R (10 % over 45 mV, 15 mV
// noise) about 11.6, so its gain is 4/(4+11.6) = 0.26 and the estimate is near
// 50 + 0.26 * (27.8 - 50) = 44, not the held 50 nor the raw 28.
void test_gauge_load_state_is_not_a_change() {
  LipoGauge gauge;
  int saving = gauge.addLoad(-25);
  gauge.update(0, 3555);
  TEST_ASSERT_EQUAL(50, gauge.percent());
  gauge.setLoadState(saving, true);
  gauge.update(5000, 3500);
  TEST_ASSERT_EQUAL(3475, gauge.correctedMv());
  TEST_ASSERT_INT_WITHIN(1, 44, gauge.percent());
}

static int ratesCalls;
static int ratesCount;
static uint32_t ratesAt[32];
static uint32_t ratesClock;  // the fixture time of the row being replayed

static void recordRates(const float *rates, int count) {
  if (ratesCalls < 32) ratesAt[ratesCalls] = ratesClock;
  ratesCount = count;
  ratesCalls++;
}

void test_gauge_adds_at_most_max_loads() {
  LipoGauge gauge;
  for (int i = 0; i < LipoGauge::MAX_LOADS; i++) TEST_ASSERT_EQUAL(i, gauge.addLoad(60));
  TEST_ASSERT_EQUAL(-1, gauge.addLoad(60));
}

// The rates are stored before the loads are added at boot: addLoad must not clear the slots
// setRates already filled. Fewer stored rates leave the rest at 0; more are ignored.
void test_gauge_set_rates_restores_before_and_after_add_load() {
  const float early[] = {0.9f, 0.35f, -0.4f};
  LipoGauge gauge;
  gauge.setRates(early, 3);
  int wifi = gauge.addLoad(60);
  int saving = gauge.addLoad(-25);
  TEST_ASSERT_EQUAL_FLOAT(0.9f, gauge.baseRate());
  TEST_ASSERT_EQUAL_FLOAT(0.35f, gauge.loadRate(wifi));
  TEST_ASSERT_EQUAL_FLOAT(-0.4f, gauge.loadRate(saving));

  LipoGauge late;
  int lwifi = late.addLoad(60);
  int lsaving = late.addLoad(-25);
  const float onlyBase[] = {0.7f};
  late.setRates(onlyBase, 1);
  TEST_ASSERT_EQUAL_FLOAT(0.7f, late.baseRate());
  TEST_ASSERT_EQUAL_FLOAT(0.0f, late.loadRate(lwifi));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, late.loadRate(lsaving));
  const float extra[] = {0.7f, 0.4f, -0.3f, 9.0f, 8.0f};
  late.setRates(extra, 5);  // the 4th is the detected loads' rate; the 5th has no slot
  TEST_ASSERT_EQUAL_FLOAT(0.4f, late.loadRate(lwifi));
  TEST_ASSERT_EQUAL_FLOAT(-0.3f, late.loadRate(lsaving));
  TEST_ASSERT_EQUAL_FLOAT(9.0f, late.autoRate());
}

// Preferences can come back corrupt: a rate that is not finite or beyond +-20 %/min is not
// this device's, so the current rate stays.
void test_gauge_set_rates_ignores_impossible_values() {
  LipoGauge gauge;
  for (int i = 0; i < 4; i++) gauge.addLoad(60);
  const float bad[] = {NAN, INFINITY, -INFINITY, 20.01f, -20.01f};
  gauge.setRates(bad, 5);
  TEST_ASSERT_EQUAL_FLOAT(0.8f, gauge.baseRate());
  for (int i = 0; i < 4; i++) TEST_ASSERT_EQUAL_FLOAT(0.0f, gauge.loadRate(i));

  const float edge[] = {0.7f, 0.1f, -0.2f, 20.0f, -20.0f};
  gauge.setRates(edge, 5);
  TEST_ASSERT_EQUAL_FLOAT(0.7f, gauge.baseRate());
  TEST_ASSERT_EQUAL_FLOAT(20.0f, gauge.loadRate(2));
  TEST_ASSERT_EQUAL_FLOAT(-20.0f, gauge.loadRate(3));
}

// The step is learned in the direction the configured step says: a positive load (wifi) that
// raises the voltage is not wifi's step, so the measurement is ignored.
void test_gauge_ignores_a_step_in_the_opposite_direction() {
  learnedCount = 0;
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  gauge.onLearned(recordLearned);
  for (uint32_t t = 0; t <= 20000; t += 5000) gauge.update(t, 3600);
  gauge.setLoad(wifi, true, 25000);
  for (uint32_t t = 30000; t <= 55000; t += 5000) gauge.update(t, 3700);  // rose 100 mV
  TEST_ASSERT_EQUAL(60, gauge.loadStep(wifi));
  TEST_ASSERT_EQUAL(0, learnedCount);
}

// A load that changes nothing measures a 0 mV step: both a positive and a negative load learn
// toward it, a quarter of the way (60 -> 45, -25 -> -19, truncating toward zero).
void test_gauge_a_zero_step_shrinks_either_sign() {
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  int saving = gauge.addLoad(-25);
  for (uint32_t t = 0; t <= 20000; t += 5000) gauge.update(t, 3600);
  gauge.setLoad(wifi, true, 25000);
  for (uint32_t t = 30000; t <= 60000; t += 5000) gauge.update(t, 3600);
  TEST_ASSERT_EQUAL(45, gauge.loadStep(wifi));
  gauge.setLoad(saving, true, 65000);
  for (uint32_t t = 70000; t <= 100000; t += 5000) gauge.update(t, 3600);
  TEST_ASSERT_EQUAL(-19, gauge.loadStep(saving));
}

// A clock that steps back is not time passing: no predict, no measurement, no rates report.
void test_gauge_step_back_keeps_the_rates_and_the_shown_value() {
  ratesCalls = 0;
  LipoGauge gauge;
  gauge.onRatesLearned(recordRates);
  for (uint32_t t = 0; t <= 600000; t += 5000) gauge.update(t, 3800);
  float base = gauge.baseRate();
  int calls = ratesCalls;
  int shown = gauge.percent();
  gauge.update(595000, 3800);  // 5 s before the last reading
  TEST_ASSERT_EQUAL_FLOAT(base, gauge.baseRate());
  TEST_ASSERT_EQUAL(calls, ratesCalls);
  TEST_ASSERT_EQUAL(shown, gauge.percent());
}

// millis() wraps after 49 days: the difference is still a normal 5 s step.
void test_gauge_reads_across_the_millis_wrap() {
  LipoGauge gauge;
  uint32_t t = 0xFFFFFFFFu - 20000;
  gauge.update(t, 3800);
  TEST_ASSERT_EQUAL(80, gauge.percent());
  for (int i = 1; i <= 9; i++) {
    t += 5000;
    gauge.update(t, 3800);
  }
  TEST_ASSERT_INT_WITHIN(1, 80, gauge.percent());
  TEST_ASSERT_TRUE(isfinite(gauge.baseRate()));
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.8f, gauge.baseRate());
}

// A gap of 5 hours is a sleep or a pause: the charge keeps draining with the current rates,
// but the rested voltage is not a measurement of the rates, so they must not move.
void test_gauge_long_gap_predicts_without_learning() {
  const int16_t mv[] = {4000, 2000};  // 20 mV per percent, so the feed is exact
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve linear = {mv, pct, 2};
  ratesCalls = 0;
  LipoGauge gauge(linear);
  gauge.onRatesLearned(recordRates);
  const float low[] = {0.1f};
  gauge.setRates(low, 1);
  uint32_t t = 0;
  gauge.update(t, 4000);  // 100 %
  for (int k = 1; k <= 3; k++) {  // 0.1 %/min matches the feed exactly
    t += 10 * 60000;
    gauge.update(t, 4000 - 20 * k);
  }
  float base = gauge.baseRate();
  int calls = ratesCalls;
  t += 5 * 3600 * 1000;
  gauge.update(t, 3700);  // the rested cell reads high; 300 minutes at 0.1 % is 30 points
  TEST_ASSERT_EQUAL_FLOAT(base, gauge.baseRate());
  TEST_ASSERT_EQUAL(calls, ratesCalls);
  TEST_ASSERT_INT_WITHIN(1, 67, gauge.percent());  // 97 - 30, predicted not measured
}

// A fake reading is not the cell: the first real reading after it restarts the average, so a
// load change right then learns from the real value. With the fake still averaged in, the
// measured step would be several times the real one and would be discarded as an outlier.
void test_gauge_fake_then_real_restarts_the_averages() {
  learnedCount = 0;
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  gauge.onLearned(recordLearned);
  for (uint32_t t = 0; t <= 20000; t += 5000) gauge.update(t, 3600);
  gauge.setFake(4200);
  gauge.update(25000, 0);
  gauge.clearFake();
  gauge.update(30000, 3600);  // first real reading
  TEST_ASSERT_EQUAL(3600, gauge.rawMv());
  TEST_ASSERT_EQUAL(3600, gauge.correctedMv());
  gauge.setLoad(wifi, true, 31000);
  for (uint32_t t = 35000; t <= 70000; t += 5000) gauge.update(t, 3480);  // a 120 mV step
  TEST_ASSERT_EQUAL(75, gauge.loadStep(wifi));  // 60 + (120-60)/4
  TEST_ASSERT_EQUAL(1, learnedCount);
}

// Empty is the curve's own 0 % point, not the default constant: another cell can die higher.
void test_gauge_empty_follows_a_custom_curves_zero_point() {
  const int16_t mv[] = {4100, 3400};
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve curve = {mv, pct, 2};
  LipoGauge gauge(curve);
  for (int i = 0; i < 2; i++) gauge.update(i * 5000, 3350);
  TEST_ASSERT_FALSE(gauge.empty());
  gauge.update(10000, 3350);
  TEST_ASSERT_TRUE(gauge.empty());  // below the curve's 3400, above LIPO_EMPTY_MV
  TEST_ASSERT_EQUAL(0, gauge.percent());
}

// A rate is reported only after 10 battery minutes and only when it moved by more than 5 %.
void test_rates_are_reported_only_when_one_moves() {
  const int16_t mv[] = {4000, 3000};  // 10 mV per percent
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve linear = {mv, pct, 2};

  // 1 %/min matches the readings exactly: 10 points every 10 minutes, so no rate moves.
  ratesCalls = 0;
  LipoGauge steady(linear);
  steady.onRatesLearned(recordRates);
  const float one[] = {1.0f};
  steady.setRates(one, 1);
  uint32_t t = 0;
  steady.update(t, 4000);
  for (int step = 1; step <= 3; step++) {
    t += 10 * 60000;
    steady.update(t, 4000 - 100 * step);
  }
  TEST_ASSERT_EQUAL(0, ratesCalls);  // 30 battery minutes, nothing moved

  // The same feed 5 points lower at the first check: the rate must leap and is reported.
  ratesCalls = 0;
  LipoGauge moved(linear);
  moved.onRatesLearned(recordRates);
  moved.setRates(one, 1);
  t = 0;
  moved.update(t, 4000);
  t += 10 * 60000;
  moved.update(t, 3850);  // 85 %, not the predicted 90
  TEST_ASSERT_GREATER_THAN(0, ratesCalls);
  TEST_ASSERT_TRUE(moved.baseRate() > 1.05f);
}

// Minutes left is reported at a low drain too: at 0.05 %/min it is the charge over that drain,
// not a blank. The charge is 98.5 % 30 minutes later (1 mV a minute on the 20 mV/% curve), so
// the estimate is 98.5 / 0.05 = 1970 min.
void test_minutes_left_at_a_low_drain() {
  const int16_t mv[] = {4000, 2000};  // 20 mV per percent
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve linear = {mv, pct, 2};

  LipoGauge low(linear);
  const float floorRate[] = {0.05f};
  low.setRates(floorRate, 1);
  uint32_t t = 0;
  low.update(t, 4000);
  for (int k = 1; k <= 30; k++) {  // 30 battery minutes at exactly 0.05 %/min
    t += 60000;
    low.update(t, 4000 - k);  // 1 mV a minute
  }
  TEST_ASSERT_EQUAL_FLOAT(0.05f, low.baseRate());  // the feed held the rate exactly
  char msg[200];
  snprintf(msg, sizeof msg, "low drain: minutesLeft %d, expected 1970 (1930 to 2010)",
           low.minutesLeft());
  TEST_ASSERT_INT_WITHIN_MESSAGE(40, 1970, low.minutesLeft(), msg);

  LipoGauge above(linear);
  const float justAbove[] = {0.1f};
  above.setRates(justAbove, 1);
  t = 0;
  above.update(t, 4000);
  for (int k = 1; k <= 30; k++) {
    t += 60000;
    above.update(t, 4000 - 2 * k);  // 2 mV a minute
  }
  TEST_ASSERT_TRUE(above.minutesLeft() > 0);
}

// A load turning on gives voltage back while the cell relaxes. That rise is not charge: the
// drain stays 0.5 %/min, so the true charge is the first reading's percent less 0.5 a minute.
// Once minutes left has started it must keep reporting and stay under 3x the truth, the same
// multi-fold bar as the 250 drain (3 * charge / 0.5 minutes left).
void test_minutes_left_after_a_declared_load_relaxes() {
  const int16_t mv[] = {4000, 2000};  // 20 mV per percent
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve linear = {mv, pct, 2};
  LipoGauge gauge(linear);
  int load = gauge.addLoad(0);  // declared; its step adds nothing back
  const float rates[] = {0.5f};
  gauge.setRates(rates, 1);
  char msg[200];
  uint32_t t = 0;
  gauge.update(t, 4000);
  for (int m = 1; m <= 75; m++) {
    t += 60000;
    int mvAt;
    if (m <= 30) {
      mvAt = 4000 - 10 * m;  // 30 min at the 0.5 %/min drain
    } else if (m <= 45) {
      mvAt = 3700 + 5 * (m - 30);  // the load's relaxation: 15 min rising 5 mV a minute
    } else {
      mvAt = 3775 - 10 * (m - 45);  // and the drain again, 0.5 %/min
    }
    gauge.update(t, mvAt);
    if (m == 30) gauge.setLoad(load, true, t);
    if (m > 20) {
      float trueCharge = 100.0f - 0.5f * (float)m;  // what the drain really left
      int ml = gauge.minutesLeft();
      snprintf(msg, sizeof msg, "minute %d: minutesLeft %d on a %.1f %% charge", m, ml,
               trueCharge);
      TEST_ASSERT_TRUE_MESSAGE(ml != -1, msg);
      snprintf(msg, sizeof msg, "minute %d: minutesLeft %d, more than 3x the true %.1f min", m,
               ml, 3.0f * trueCharge / 0.5f);
      TEST_ASSERT_TRUE_MESSAGE((float)ml < 3.0f * trueCharge / 0.5f, msg);
    }
  }
}

// A cell that is not draining has no time left to report: the estimate stays -1, however long
// the readings go on.
void test_minutes_left_without_a_drain() {
  const int16_t mv[] = {4000, 2000};  // 20 mV per percent
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve linear = {mv, pct, 2};
  LipoGauge gauge(linear);  // fresh: the base rate starts at 0.8 %/min
  char msg[200];
  uint32_t t = 0;
  gauge.update(t, 3700);
  snprintf(msg, sizeof msg, "minute 0.0: minutesLeft %d on a flat cell", gauge.minutesLeft());
  TEST_ASSERT_EQUAL_MESSAGE(-1, gauge.minutesLeft(), msg);
  for (int i = 1; i <= 120 * 12; i++) {  // 120 min, a reading every 5 s
    t += 5000;
    gauge.update(t, 3700);
    snprintf(msg, sizeof msg, "minute %.1f: minutesLeft %d on a flat cell", t / 60000.0f,
             gauge.minutesLeft());
    TEST_ASSERT_EQUAL_MESSAGE(-1, gauge.minutesLeft(), msg);
  }
}

// A tiny real drain still gives a sane estimate: -1 or a value that fits the int16 the API
// returns on AVR, never an overflow. The drain is 1 mV every 20 min, 0.0025 %/min on the 20 mV/%
// curve: without the 0.005 %/min no-drain threshold the result would be 100 / 0.0025 = 40000,
// beyond int16.
void test_minutes_left_stays_in_range_at_a_tiny_drain() {
  const int16_t mv[] = {4000, 2000};  // 20 mV per percent
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve linear = {mv, pct, 2};
  LipoGauge gauge(linear);
  char msg[200];
  uint32_t t = 0;
  gauge.update(t, 4000);
  for (int i = 1; i <= 360 * 12; i++) {  // 360 min, a reading every 5 s
    t += 5000;
    gauge.update(t, 4000 - (int)(t / 1200000));  // 1 mV every 20 min, 0.0025 %/min: 100 / 0.0025 = 40000 > 32767
    int ml = gauge.minutesLeft();
    snprintf(msg, sizeof msg, "minute %.1f: minutesLeft %d", t / 60000.0f, ml);
    TEST_ASSERT_TRUE_MESSAGE(ml == -1 || (ml >= 0 && ml <= 32767), msg);
  }
}

// --- replay of the two recorded discharges (lib/LipoGauge/data, via discharges.h) ---

// One minute of the fixture as the clip lived it: the loads switch at the logged times and
// the gauge reads the raw voltage. The +81 mV wifi and -27 mV saving steps were learned on
// this clip; they are put back after every reading so the replay measures the filter, and one
// noisy minute cannot retrain a step (learning has its own tests). offset shifts the clock so
// one gauge can replay several discharges in a row.
static void replayRowAt(LipoGauge &gauge, int wifi, int saving, const Sample &row, bool &wifiOn,
                        bool &savingOn, uint32_t offset) {
  uint32_t now = offset + row.t * 1000;
  if ((bool)row.wifi != wifiOn) {
    wifiOn = row.wifi;
    gauge.setLoad(wifi, wifiOn, now);
  }
  if ((bool)row.saving != savingOn) {
    savingOn = row.saving;
    gauge.setLoad(saving, savingOn, now);
  }
  gauge.update(now, row.raw);
  gauge.setLoadStep(wifi, 81);
  gauge.setLoadStep(saving, -27);
}

static void replayRow(LipoGauge &gauge, int wifi, int saving, const Sample &row, bool &wifiOn,
                      bool &savingOn) {
  replayRowAt(gauge, wifi, saving, row, wifiOn, savingOn, 0);
}

// Runs the fixture with the clip's own steps and stops where the gauge declares empty: returns
// the rows run, fills shown, and puts the empty row (or -1) in emptyAt.
static int replay(const Sample *rows, int count, LipoGauge &gauge, int *shown, int *emptyAt) {
  int wifi = gauge.addLoad(81);
  int saving = gauge.addLoad(-27);
  bool wifiOn = false, savingOn = false;
  *emptyAt = -1;
  for (int i = 0; i < count; i++) {
    replayRow(gauge, wifi, saving, rows[i], wifiOn, savingOn);
    shown[i] = gauge.percent();
    if (gauge.empty()) {
      *emptyAt = i;
      return i + 1;
    }
  }
  return count;
}

// How much one minute draws: normal 1, saving 0.52 and wifi 1.5 times. 0.52 is the factor that
// makes both recorded discharges hold the same capacity (the replay.py oracle), so the
// reference charge is the weighted minutes used, independent of the voltage curve.
static float drawWeight(const Sample &row) {
  return (row.saving ? 0.52f : 1.0f) * (row.wifi ? 1.5f : 1.0f);
}

// The charge % the physics says after each row, normalised so the last row is 0 %.
static void referenceCharge(const Sample *rows, int count, float *out) {
  float used[1600];  // the fixtures have under 1500 rows
  used[0] = 0;
  for (int i = 1; i < count; i++) {
    used[i] = used[i - 1] + (rows[i].t - rows[i - 1].t) / 60.0f * drawWeight(rows[i - 1]);
  }
  for (int i = 0; i < count; i++) out[i] = 100.0f * (1.0f - used[i] / used[count - 1]);
}

struct ReplayStats {
  float mean, worst;
  int biggest, rises;
};

static ReplayStats replayStats(const int *shown, int count, const float *ref) {
  ReplayStats stats = {0, 0, 0, 0};
  float sum = 0;
  for (int i = 0; i < count; i++) {
    float error = fabsf(shown[i] - ref[i]);
    sum += error;
    if (error > stats.worst) stats.worst = error;
    if (i == 0) continue;
    int step = shown[i] - shown[i - 1];
    if (step > 0) stats.rises++;
    if (abs(step) > stats.biggest) stats.biggest = abs(step);
  }
  stats.mean = sum / count;
  return stats;
}

// The 2026-12-07 clip: one long saving mode, a two-minute wifi pulse at minute 31 and a
// brown-out at 2.94 V after the gauge must already have declared empty (three readings at 0 %).
void test_replay_2026_12_07_follows_the_weighted_charge() {
  LipoGauge gauge;
  int shown[256];
  int emptyAt;
  int replayed = replay(DISCHARGE_2026_12_07, DISCHARGE_2026_12_07_COUNT, gauge, shown, &emptyAt);
  // With detection on and its default settings: a one-minute reading is too far from the next
  // to be a load switch, so the detector stays inert and the row is the one it always was.
  TEST_ASSERT_EQUAL(188, emptyAt);
  TEST_ASSERT_EQUAL(replayed - 1, emptyAt);
  TEST_ASSERT_LESS_THAN(DISCHARGE_2026_12_07_COUNT, replayed);
  float ref[256];
  referenceCharge(DISCHARGE_2026_12_07, replayed, ref);
  ReplayStats stats = replayStats(shown, replayed, ref);
  TEST_ASSERT_EQUAL(0, stats.rises);  // never rises on battery
  TEST_ASSERT_TRUE_MESSAGE(stats.mean <= 4.0f, "mean error above 4 points");
  // The two-minute wifi pulse is the worst moment (7.3 points when the bound was set).
  TEST_ASSERT_TRUE_MESSAGE(stats.worst <= 7.5f, "max error above 7.5 points");
  TEST_ASSERT_TRUE_MESSAGE(stats.biggest <= 2, "the shown percentage jumped");
}

// The 2026-12-08 clip: normal discharge, then saving from minute 100, with wifi pulses near
// empty. Only its last line (3300 mV in saving, 3273 mV corrected) is at the 0 % point: empty
// needs three readings in a row, which the clip saw at its 5-s rate but a 1-minute log can't
// show, so this recording never declares empty, and must not declare it early either.
void test_replay_2026_12_08_follows_the_weighted_charge() {
  LipoGauge gauge;
  int shown[256];
  int emptyAt;
  int replayed = replay(DISCHARGE_2026_12_08, DISCHARGE_2026_12_08_COUNT, gauge, shown, &emptyAt);
  TEST_ASSERT_EQUAL(DISCHARGE_2026_12_08_COUNT, replayed);
  TEST_ASSERT_EQUAL(-1, emptyAt);
  float ref[256];
  referenceCharge(DISCHARGE_2026_12_08, DISCHARGE_2026_12_08_COUNT, ref);
  ReplayStats stats = replayStats(shown, DISCHARGE_2026_12_08_COUNT, ref);
  TEST_ASSERT_EQUAL(0, stats.rises);
  TEST_ASSERT_TRUE_MESSAGE(stats.mean <= 2.8f, "mean error above 2.8 points");
  TEST_ASSERT_TRUE_MESSAGE(stats.worst <= 8.5f, "max error above 8.5 points");
  TEST_ASSERT_TRUE_MESSAGE(stats.biggest <= 3, "the shown percentage jumped");
}

// Minutes left is checked against the weighted minutes the 08 clip still ran after minute 60.
void test_minutes_left_at_60_minutes_matches_the_clip() {
  LipoGauge gauge;
  int wifi = gauge.addLoad(81);
  int saving = gauge.addLoad(-27);
  bool wifiOn = false, savingOn = false;
  int at60 = -1;
  for (int i = 0; i < DISCHARGE_2026_12_08_COUNT; i++) {
    replayRow(gauge, wifi, saving, DISCHARGE_2026_12_08[i], wifiOn, savingOn);
    if (at60 < 0 && DISCHARGE_2026_12_08[i].t >= 60 * 60) {
      at60 = i;
      break;
    }
  }
  TEST_ASSERT_TRUE(at60 > 0);
  float left = 0;
  for (int i = at60; i + 1 < DISCHARGE_2026_12_08_COUNT; i++) {
    left += (DISCHARGE_2026_12_08[i + 1].t - DISCHARGE_2026_12_08[i].t) / 60.0f *
            drawWeight(DISCHARGE_2026_12_08[i]);
  }
  TEST_ASSERT_INT_WITHIN(15, (int)(left + 0.5f), gauge.minutesLeft());

  // -1 until 20 battery minutes have been seen: the 08 clip starts with normal discharge.
  LipoGauge fresh;
  fresh.update(0, DISCHARGE_2026_12_08[0].raw);
  for (int i = 1; i <= 19; i++) {
    fresh.update(DISCHARGE_2026_12_08[i].t * 1000, DISCHARGE_2026_12_08[i].raw);
  }
  TEST_ASSERT_EQUAL(-1, fresh.minutesLeft());
  fresh.update(DISCHARGE_2026_12_08[20].t * 1000, DISCHARGE_2026_12_08[20].raw);
  TEST_ASSERT_TRUE(fresh.minutesLeft() > 0);

  // A drain that is not positive has no minutes left.
  LipoGauge flat;
  const float rates[] = {0.0f};
  flat.setRates(rates, 1);
  flat.update(0, 3900);
  for (uint32_t t = 60000; t <= 20 * 60000; t += 60000) flat.update(t, 3900);
  TEST_ASSERT_EQUAL(-1, flat.minutesLeft());
}

// The app stores the rates the filter learns: they arrive at least once over the 08 clip, at
// most once per 10 battery minutes, and setRates hands them back at boot.
void test_rates_are_reported_as_they_learn() {
  ratesCalls = 0;
  ratesCount = 0;
  LipoGauge gauge;
  gauge.onRatesLearned(recordRates);
  int wifi = gauge.addLoad(81);
  int saving = gauge.addLoad(-27);
  bool wifiOn = false, savingOn = false;
  for (int i = 0; i < DISCHARGE_2026_12_08_COUNT; i++) {
    ratesClock = DISCHARGE_2026_12_08[i].t * 1000;
    replayRow(gauge, wifi, saving, DISCHARGE_2026_12_08[i], wifiOn, savingOn);
  }
  TEST_ASSERT_GREATER_THAN(0, ratesCalls);
  TEST_ASSERT_EQUAL(4, ratesCount);  // base, wifi, saving, auto
  for (int i = 1; i < ratesCalls; i++) {
    TEST_ASSERT_GREATER_OR_EQUAL(10 * 60 * 1000, (int)(ratesAt[i] - ratesAt[i - 1]));
  }

  LipoGauge restored;
  int rwifi = restored.addLoad(81);
  int rsaving = restored.addLoad(-27);
  const float rates[] = {0.9f, 0.35f, -0.4f};
  restored.setRates(rates, 3);
  TEST_ASSERT_EQUAL_FLOAT(0.9f, restored.baseRate());
  TEST_ASSERT_EQUAL_FLOAT(0.35f, restored.loadRate(rwifi));
  TEST_ASSERT_EQUAL_FLOAT(-0.4f, restored.loadRate(rsaving));
}

// --- automatic load detection: a load the declared list does not cover ---

// A curve of 20 mV per percent, so a 50 mV step is exactly 2.5 points and a 3 mV slide 0.15.
static LipoGaugeCurve linearCurve() {
  static const int16_t mv[] = {4000, 2000};
  static const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve curve = {mv, pct, 2};
  return curve;
}

// `count` readings at one voltage, five seconds apart; returns the next free time.
static uint32_t feedMv(LipoGauge &gauge, uint32_t now, int mv, int count) {
  for (int i = 0; i < count; i++) {
    gauge.update(now, mv);
    now += 5000;
  }
  return now;
}

// The size of a step is the mean of the jump reading and the one that confirms it against the
// mean of the three before: 3800, 3800, 3800, 3800, then 3750, then 3740 is
// (3750 + 3740) / 2 - 3800 = -55 mV, neither the jump alone (-50) nor the confirmation (-60).
void test_auto_step_size_is_the_mean_of_the_jump_and_its_confirmation() {
  LipoGauge gauge(linearCurve());
  uint32_t t = feedMv(gauge, 0, 3800, 4);
  gauge.update(t, 3750);
  t += 5000;
  gauge.update(t, 3740);
  TEST_ASSERT_EQUAL(1, gauge.autoOpenCount());
  TEST_ASSERT_EQUAL(55, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(3795, gauge.correctedMv());  // 3740 + 55
}

// A return closes the open entry closest to its size, not the oldest: with 50 and 62 mV open,
// a 60 mV rise is the 62 mV load coming off and the 50 mV one stays.
void test_auto_closes_the_closest_open_load() {
  LipoGauge gauge(linearCurve());
  uint32_t t = feedMv(gauge, 0, 3800, 4);
  gauge.update(t, 3750);  // a 50 mV load
  t += 5000;
  gauge.update(t, 3750);
  TEST_ASSERT_EQUAL(50, gauge.autoOffsetMv());
  t = feedMv(gauge, t, 3750, 3);
  gauge.update(t, 3688);  // a second load, 62 mV more
  t += 5000;
  gauge.update(t, 3688);
  TEST_ASSERT_EQUAL(112, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(2, gauge.autoOpenCount());
  t = feedMv(gauge, t, 3688, 3);
  gauge.update(t, 3748);  // the 62 mV load returns
  t += 5000;
  gauge.update(t, 3748);
  TEST_ASSERT_EQUAL(1, gauge.autoOpenCount());
  TEST_ASSERT_EQUAL(50, gauge.autoOffsetMv());  // the 62 closed, the 50 stayed
  TEST_ASSERT_EQUAL(3798, gauge.correctedMv());  // 3748 + 50
}

// A 50 mV drop is one open entry of 50 mV, held until the voltage comes back five minutes
// later. The step is only confirmed by the next reading: one reading of latency, not a step.
void test_auto_detects_a_load_step_and_its_return() {
  LipoGauge gauge(linearCurve());
  uint32_t t = feedMv(gauge, 0, 3800, 5);
  TEST_ASSERT_EQUAL(0, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(0, gauge.autoOpenCount());
  gauge.update(t, 3750);
  t += 5000;
  TEST_ASSERT_EQUAL(0, gauge.autoOffsetMv());  // not confirmed yet
  gauge.update(t, 3750);
  t += 5000;
  TEST_ASSERT_EQUAL(50, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(1, gauge.autoOpenCount());
  TEST_ASSERT_EQUAL(3800, gauge.correctedMv());  // 3750 + 50
  t = feedMv(gauge, t, 3750, 60);  // five minutes of the load on
  TEST_ASSERT_EQUAL(50, gauge.autoOffsetMv());
  gauge.update(t, 3800);
  t += 5000;
  TEST_ASSERT_EQUAL(50, gauge.autoOffsetMv());
  gauge.update(t, 3800);
  TEST_ASSERT_EQUAL(0, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(0, gauge.autoOpenCount());
  TEST_ASSERT_EQUAL(3800, gauge.correctedMv());
}

// A one-reading 110 mV spike, a steady 3 mV a reading slide and a 15 mV step are not loads.
void test_auto_ignores_a_spike_a_slide_and_a_small_step() {
  LipoGauge spike(linearCurve());
  uint32_t t = feedMv(spike, 0, 3800, 5);
  spike.update(t, 3690);
  t += 5000;
  spike.update(t, 3800);  // the spike is alone: the next reading does not hold it
  t += 5000;
  for (int i = 0; i < 5; i++) {
    spike.update(t, 3800);
    t += 5000;
  }
  TEST_ASSERT_EQUAL(0, spike.autoOffsetMv());
  TEST_ASSERT_EQUAL(0, spike.autoOpenCount());

  LipoGauge slide(linearCurve());
  t = 0;
  for (int i = 0; i < 120; i++) {  // ten minutes of the end collapse, 3 mV a reading
    slide.update(t, 3800 - 3 * i);
    t += 5000;
  }
  TEST_ASSERT_EQUAL(0, slide.autoOffsetMv());
  TEST_ASSERT_EQUAL(0, slide.autoOpenCount());

  LipoGauge small(linearCurve());
  t = feedMv(small, 0, 3800, 5);
  feedMv(small, t, 3785, 5);
  TEST_ASSERT_EQUAL(0, small.autoOffsetMv());
  TEST_ASSERT_EQUAL(0, small.autoOpenCount());
}

// The mean of the three readings before a step is what its size is measured against: with fewer
// readings behind it, a change is not a step yet.
void test_auto_needs_three_previous_readings() {
  LipoGauge gauge(linearCurve());
  gauge.update(0, 3800);
  gauge.update(5000, 3750);  // a 50 mV drop with only one reading behind it
  gauge.update(10000, 3750);
  gauge.update(15000, 3750);
  gauge.update(20000, 3750);
  TEST_ASSERT_EQUAL(0, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(0, gauge.autoOpenCount());
}

// The app reads every 5 s; a gap over 15 s (a sleep, a pause) puts readings so far apart that
// the cell's own fall between them looks like a step. A 20-minute gap followed by a 40 mV
// recovery opens nothing, and a jump still pending when the gap starts is not confirmed after it.
void test_auto_a_gap_over_15_seconds_opens_nothing() {
  LipoGauge recovery(linearCurve());
  uint32_t t = feedMv(recovery, 0, 3800, 5);
  t += 20 * 60 * 1000;
  recovery.update(t, 3820);  // the rested cell recovered 40 mV across the gap
  t += 5000;
  recovery.update(t, 3820);
  TEST_ASSERT_EQUAL(0, recovery.autoOpenCount());
  TEST_ASSERT_EQUAL(0, recovery.autoOffsetMv());

  LipoGauge pending(linearCurve());
  t = feedMv(pending, 0, 3800, 5);
  pending.update(t, 3800 + 40);  // a 40 mV step begins...
  t += 20 * 60 * 1000;
  pending.update(t, 3800 + 40);  // ...but its confirmation is 20 minutes later
  TEST_ASSERT_EQUAL(0, pending.autoOpenCount());
  TEST_ASSERT_EQUAL(0, pending.autoOffsetMv());
}

// The threshold is the app's to set (20 mV by default); detection itself can be switched off.
void test_auto_threshold_and_switch() {
  LipoGauge high(linearCurve());
  high.setAutoStepMv(60);
  uint32_t t = feedMv(high, 0, 3800, 5);
  high.update(t, 3750);
  t += 5000;
  high.update(t, 3750);
  TEST_ASSERT_EQUAL(0, high.autoOpenCount());

  LipoGauge atThreshold(linearCurve());
  atThreshold.setAutoStepMv(50);  // a step of exactly the threshold is a step
  t = feedMv(atThreshold, 0, 3800, 5);
  atThreshold.update(t, 3750);
  t += 5000;
  atThreshold.update(t, 3750);
  TEST_ASSERT_EQUAL(1, atThreshold.autoOpenCount());
  TEST_ASSERT_EQUAL(50, atThreshold.autoOffsetMv());

  LipoGauge off(linearCurve());
  off.setAutoLoads(false);
  t = feedMv(off, 0, 3800, 5);
  off.update(t, 3750);
  t += 5000;
  off.update(t, 3750);
  TEST_ASSERT_EQUAL(0, off.autoOpenCount());
  TEST_ASSERT_EQUAL(0, off.autoOffsetMv());
  TEST_ASSERT_EQUAL(3750, off.correctedMv());
}

// Empty is the cell's own voltage, with the declared loads added back but not a detected one:
// a detected load drawing current while the cell reaches the 0 % point must not hide it.
void test_auto_a_detected_load_cannot_hide_empty() {
  LipoGauge gauge(linearCurve());  // 0 % is 2000 mV
  uint32_t t = feedMv(gauge, 0, 2100, 5);
  gauge.update(t, 2050);  // a 50 mV load
  t += 5000;
  gauge.update(t, 2050);  // confirmed: +50 open, the corrected voltage is 2100
  TEST_ASSERT_EQUAL(50, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(2100, gauge.correctedMv());
  // The cell slides to 1993 mV at 3 mV a reading; the offset holds, so the corrected voltage
  // reads 50 mV above it the whole way. Three readings at or below 2000 are empty.
  for (int k = 1; k <= 19; k++) {
    gauge.update(t, 2050 - 3 * k);
    t += 5000;
  }
  TEST_ASSERT_EQUAL(50, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(2043, gauge.correctedMv());  // 1993 + 50, above the 0 % point
  TEST_ASSERT_TRUE_MESSAGE(gauge.empty(), "the detected offset hid empty");
}

// The other way: an entry that gives voltage back (a screen dimming) must not fake empty while
// the cell itself is still above the 0 % point.
void test_auto_a_detected_load_cannot_fake_empty() {
  LipoGauge gauge(linearCurve());  // 0 % is 2000 mV
  uint32_t t = feedMv(gauge, 0, 2150, 5);
  gauge.update(t, 2150 + 50);  // the screen dims: 50 mV back
  t += 5000;
  gauge.update(t, 2150 + 50);  // confirmed: -50 open, the corrected voltage is 2150
  TEST_ASSERT_EQUAL(-50, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(2150, gauge.correctedMv());
  t = feedMv(gauge, t, 2150 + 50, 3);  // hold, so the slide below is no step either
  // The cell slides to 2041 mV; the corrected voltage reaches 1991, below the 0 % point, but
  // the cell has 41 mV left and empty is the cell's own voltage.
  for (int k = 1; k <= 53; k++) {
    gauge.update(t, 2150 + 50 - 3 * k);
    t += 5000;
  }
  TEST_ASSERT_EQUAL(-50, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(1991, gauge.correctedMv());  // below the 0 % point
  TEST_ASSERT_FALSE_MESSAGE(gauge.empty(), "the detected offset faked empty");
}

// A detected load that stays on draws current: the raw voltage falls faster than the base rate
// alone while the 50 mV entry is open. The detected-load rate learns positive, and minutesLeft()
// counts it; the same readings with detection off leave the extra drain as a slower learned
// base rate, so that estimate is longer.
void test_auto_learns_the_detected_loads_drain() {
  const int16_t mv[] = {4000, 2000};  // 20 mV per percent
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve linear = {mv, pct, 2};
  LipoGauge detected(linear);
  LipoGauge plain(linear);
  plain.setAutoLoads(false);

  // Both see 30 minutes at 1 mV a reading (0.6 %/min), then a 50 mV drop (the load), then
  // 10 minutes at 3 mV a reading (0.6 %/min base + 1.2 from the load).
  uint32_t t = 0;
  int raw = 4000;
  for (int k = 0; k < 360; k++) {
    detected.update(t, raw);
    plain.update(t, raw);
    t += 5000;
    raw -= 1;
  }
  raw -= 50;
  for (int k = 0; k < 120; k++) {
    detected.update(t, raw);
    plain.update(t, raw);
    t += 5000;
    raw -= 3;
  }
  TEST_ASSERT_EQUAL(1, detected.autoOpenCount());
  // The raw falls 1 mV a reading before the load and 3 after it, so the mean of the jump
  // reading (3590) and its confirmation (3587) against the 3642 before it is 54 mV.
  TEST_ASSERT_EQUAL(54, detected.autoOffsetMv());
  TEST_ASSERT_TRUE_MESSAGE(detected.autoRate() > 0.0f, "the detected load's drain was not learned");
  TEST_ASSERT_TRUE(detected.minutesLeft() > 0);
  TEST_ASSERT_TRUE(plain.minutesLeft() > 0);
  TEST_ASSERT_LESS_THAN(plain.minutesLeft(), detected.minutesLeft());
}

// The detected-load rate is for a load drawing current. An entry the other way (a screen
// dimming gives voltage back) is not one: its slot stays out of the drain, so minutesLeft()
// follows the base rate alone.
void test_auto_rate_ignores_a_load_that_gives_voltage_back() {
  const int16_t mv[] = {4000, 2000};  // 20 mV per percent
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve linear = {mv, pct, 2};
  LipoGauge gauge(linear);
  const float rates[] = {0.6f, 0.6f};  // base, detected: only the base applies to a rise
  gauge.setRates(rates, 2);
  uint32_t t = feedMv(gauge, 0, 3800, 5);
  gauge.update(t, 3850);  // the screen dims: 50 mV back
  t += 5000;
  gauge.update(t, 3850);  // confirmed: -50 open, the corrected voltage is 3800
  TEST_ASSERT_EQUAL(-50, gauge.autoOffsetMv());
  TEST_ASSERT_EQUAL(1, gauge.autoOpenCount());
  t += 5000;
  // 25 minutes of the base drain: 1 mV a reading is 0.6 %/min on this curve, from 3800 mV.
  for (int k = 1; k <= 300; k++) {
    gauge.update(t, 3850 - k);
    t += 5000;
  }
  TEST_ASSERT_EQUAL_FLOAT(0.6f, gauge.autoRate());
  // The corrected voltage is 3500 mV, 75 %, and at 0.6 %/min that is 125 minutes.
  TEST_ASSERT_INT_WITHIN(5, 125, gauge.minutesLeft());
}

// The detector keeps 8 open loads and drops the oldest when a ninth arrives; USB, a fake
// reading and a gap over an hour start it over with no open loads.
void test_auto_restarts_and_drops_the_oldest() {
  LipoGauge gauge(linearCurve());
  uint32_t t = 0;
  for (int k = 0; k < 9; k++) {
    t = feedMv(gauge, t, 3800 - 50 * k, 5);
    if (k > 0) TEST_ASSERT_EQUAL(k < 8 ? k : 8, gauge.autoOpenCount());
  }
  TEST_ASSERT_EQUAL(8, gauge.autoOpenCount());
  TEST_ASSERT_EQUAL(400, gauge.autoOffsetMv());  // nine 50 mV steps, the oldest dropped
  gauge.update(t, 4800);  // USB
  TEST_ASSERT_EQUAL(0, gauge.autoOpenCount());
  TEST_ASSERT_EQUAL(0, gauge.autoOffsetMv());

  t += 5000;
  t = feedMv(gauge, t, 3700, 5);  // the first battery reading after USB starts the history
  gauge.update(t, 3650);
  t += 5000;
  gauge.update(t, 3650);
  TEST_ASSERT_EQUAL(1, gauge.autoOpenCount());
  gauge.setFake(3700);
  gauge.update(t += 5000, 0);
  TEST_ASSERT_EQUAL(0, gauge.autoOpenCount());
  gauge.clearFake();
  t += 5000;
  gauge.update(t, 3650);  // the first real reading after the fake
  gauge.update(t += 5000, 3650);
  gauge.update(t += 5000, 3650);
  gauge.update(t += 5000, 3650);
  gauge.update(t += 5000, 3600);  // a 50 mV drop
  gauge.update(t += 5000, 3600);
  TEST_ASSERT_EQUAL(1, gauge.autoOpenCount());
  t += 61 * 60 * 1000;
  gauge.update(t, 3600);  // a gap over an hour
  TEST_ASSERT_EQUAL(0, gauge.autoOpenCount());
  TEST_ASSERT_EQUAL(0, gauge.autoOffsetMv());
}

// Replays the fine log with no declared loads and records, after every reading, the auto
// correction and open entries.
static void replayAutoOnly(const Sample *rows, int count, int *offset, int *open, int *shown) {
  LipoGauge gauge;
  for (int i = 0; i < count; i++) {
    gauge.update(rows[i].t * 1000, rows[i].raw);
    offset[i] = gauge.autoOffsetMv();
    open[i] = gauge.autoOpenCount();
    shown[i] = gauge.percent();
  }
}

// The fine log has four wifi pulses: the voltage alone finds each on and off at its reading.
// A single -110 mV spike is ignored, and the real 15 s dip at minute 111.1 opens and closes.
void test_auto_finds_every_wifi_change_in_the_5s_fixture() {
  const int count = DISCHARGE_2026_12_08_5S_COUNT;
  int offset[DISCHARGE_2026_12_08_5S_COUNT];
  int open[DISCHARGE_2026_12_08_5S_COUNT];
  int shown[DISCHARGE_2026_12_08_5S_COUNT];
  replayAutoOnly(DISCHARGE_2026_12_08_5S, count, offset, open, shown);

  int ons = 0, offs = 0, matched = 0;
  for (int c = 1; c < count; c++) {
    if (DISCHARGE_2026_12_08_5S[c].wifi == DISCHARGE_2026_12_08_5S[c - 1].wifi) continue;
    bool on = DISCHARGE_2026_12_08_5S[c].wifi;
    if (on) ons++;
    else offs++;
    // The step is at reading c and confirmed at c + 1, so its offset shows from c + 1 on;
    // the check allows it anywhere within two readings of the change.
    bool found = false;
    for (int i = c; i <= c + 3 && i < count && !found; i++) {
      int delta = offset[i] - offset[i - 1];
      found = delta != 0 && (delta > 0) == on;
    }
    TEST_ASSERT_TRUE_MESSAGE(found, "a wifi change was not detected");
    matched++;
  }
  TEST_ASSERT_EQUAL(4, ons);  // counted from the log
  TEST_ASSERT_EQUAL(4, offs);
  TEST_ASSERT_EQUAL(ons + offs, matched);

  // The only detected steps away from a wifi change are the real dip's open and close.
  int extras = 0;
  for (int i = 1; i < count; i++) {
    if (offset[i] == offset[i - 1]) continue;
    int step = i - 1;
    bool near = false;
    for (int c = 1; c < count && !near; c++) {
      if (DISCHARGE_2026_12_08_5S[c].wifi == DISCHARGE_2026_12_08_5S[c - 1].wifi) continue;
      near = step >= c - 2 && step <= c + 2;
    }
    if (!near) extras++;
  }
  TEST_ASSERT_LESS_OR_EQUAL(2, extras);
  TEST_ASSERT_EQUAL(0, open[count - 1]);
  TEST_ASSERT_EQUAL(0, offset[count - 1]);
}

// Replays the fine log with the clip's declared wifi and saving loads (+50 / -22 mV, held fixed
// so the replay measures the filter), detection on or off, and records the shown percentage.
static void replayDeclaredLoads(const Sample *rows, int count, bool autoLoads, int *shown,
                                int *offset, int *open) {
  LipoGauge gauge;
  int wifi = gauge.addLoad(50);
  int saving = gauge.addLoad(-22);
  gauge.setAutoLoads(autoLoads);
  bool wifiOn = false, savingOn = false;
  for (int i = 0; i < count; i++) {
    uint32_t now = rows[i].t * 1000;
    if ((bool)rows[i].wifi != wifiOn) {
      wifiOn = rows[i].wifi;
      gauge.setLoad(wifi, wifiOn, now);
    }
    if ((bool)rows[i].saving != savingOn) {
      savingOn = rows[i].saving;
      gauge.setLoad(saving, savingOn, now);
    }
    gauge.update(now, rows[i].raw);
    gauge.setLoadStep(wifi, 50);
    gauge.setLoadStep(saving, -22);
    shown[i] = gauge.percent();
    if (offset) offset[i] = gauge.autoOffsetMv();
    if (open) open[i] = gauge.autoOpenCount();
  }
}

// The fine log with neither declared nor detected loads: the ground the correction must beat.
static void replayNoLoads(const Sample *rows, int count, int *shown) {
  LipoGauge gauge;
  gauge.setAutoLoads(false);
  for (int i = 0; i < count; i++) {
    gauge.update(rows[i].t * 1000, rows[i].raw);
    shown[i] = gauge.percent();
  }
}

// One sample a minute: the index of the first reading at or after each whole minute.
static int minuteIndices(const Sample *rows, int count, int *out) {
  int n = 0;
  uint32_t next = 0;
  for (int i = 0; i < count; i++) {
    if (rows[i].t < next) continue;
    out[n++] = i;
    next = (rows[i].t / 60 + 1) * 60;
  }
  return n;
}

// Against the weighted reference the once-a-minute error of the auto correction must stand up
// to the declared loads: half a point on the mean and one point on the worst minute.
void test_auto_follows_the_weighted_charge_in_the_5s_fixture() {
  const int count = DISCHARGE_2026_12_08_5S_COUNT;
  float ref[DISCHARGE_2026_12_08_5S_COUNT];
  referenceCharge(DISCHARGE_2026_12_08_5S, count, ref);

  int autoShown[DISCHARGE_2026_12_08_5S_COUNT];
  int autoOffset[DISCHARGE_2026_12_08_5S_COUNT];
  int autoOpen[DISCHARGE_2026_12_08_5S_COUNT];
  replayAutoOnly(DISCHARGE_2026_12_08_5S, count, autoOffset, autoOpen, autoShown);
  int declaredShown[DISCHARGE_2026_12_08_5S_COUNT];
  replayDeclaredLoads(DISCHARGE_2026_12_08_5S, count, false, declaredShown, nullptr, nullptr);
  int noneShown[DISCHARGE_2026_12_08_5S_COUNT];
  replayNoLoads(DISCHARGE_2026_12_08_5S, count, noneShown);

  int idx[200];
  int minutes = minuteIndices(DISCHARGE_2026_12_08_5S, count, idx);
  TEST_ASSERT_GREATER_THAN(100, minutes);
  int minuteAuto[200], minuteDeclared[200], minuteNone[200];
  float minuteRef[200];
  for (int k = 0; k < minutes; k++) {
    minuteAuto[k] = autoShown[idx[k]];
    minuteDeclared[k] = declaredShown[idx[k]];
    minuteNone[k] = noneShown[idx[k]];
    minuteRef[k] = ref[idx[k]];
  }
  ReplayStats autoStats = replayStats(minuteAuto, minutes, minuteRef);
  ReplayStats declaredStats = replayStats(minuteDeclared, minutes, minuteRef);
  ReplayStats noneStats = replayStats(minuteNone, minutes, minuteRef);
  printf("5s accuracy: auto %.1f/%.1f declared %.1f/%.1f none %.1f/%.1f; jumps %d/%d/%d\n",
         autoStats.mean, autoStats.worst, declaredStats.mean, declaredStats.worst, noneStats.mean,
         noneStats.worst, autoStats.biggest, declaredStats.biggest, noneStats.biggest);

  TEST_ASSERT_EQUAL(0, autoStats.rises);
  TEST_ASSERT_EQUAL(0, declaredStats.rises);
  // A detected step is measured against the readings before it and added back from the next
  // one, so it does not start a settle window: the detected run holds the same one-point bound
  // as the declared one, where the prototype that skipped a reading measured 3.
  TEST_ASSERT_LESS_OR_EQUAL(2, autoStats.biggest);
  TEST_ASSERT_LESS_OR_EQUAL(2, declaredStats.biggest);
  TEST_ASSERT_TRUE_MESSAGE(autoStats.mean <= declaredStats.mean + 0.5f,
                           "auto mean is over half a point worse than declared");
  TEST_ASSERT_TRUE_MESSAGE(autoStats.worst <= declaredStats.worst + 1.0f,
                           "auto max is over a point worse than declared");
}

// With the clip's declared loads on too, a step at a declared change is the declared load's and
// must not also become an auto entry: the correction stays within 0.3 points of declared-only.
void test_auto_and_declared_loads_coexist_in_the_5s_fixture() {
  const int count = DISCHARGE_2026_12_08_5S_COUNT;
  float ref[DISCHARGE_2026_12_08_5S_COUNT];
  referenceCharge(DISCHARGE_2026_12_08_5S, count, ref);

  int declaredShown[DISCHARGE_2026_12_08_5S_COUNT];
  replayDeclaredLoads(DISCHARGE_2026_12_08_5S, count, false, declaredShown, nullptr, nullptr);
  int bothShown[DISCHARGE_2026_12_08_5S_COUNT];
  int bothOffset[DISCHARGE_2026_12_08_5S_COUNT];
  int bothOpen[DISCHARGE_2026_12_08_5S_COUNT];
  replayDeclaredLoads(DISCHARGE_2026_12_08_5S, count, true, bothShown, bothOffset, bothOpen);

  for (int c = 1; c < count; c++) {
    if (DISCHARGE_2026_12_08_5S[c].wifi == DISCHARGE_2026_12_08_5S[c - 1].wifi) continue;
    for (int i = c - 2; i <= c + 2; i++) {
      if (i < 0 || i >= count) continue;
      TEST_ASSERT_EQUAL_MESSAGE(0, bothOpen[i], "an auto load was applied at a wifi change");
      TEST_ASSERT_EQUAL_MESSAGE(0, bothOffset[i], "an auto offset was applied at a wifi change");
    }
  }
  TEST_ASSERT_EQUAL(0, bothOpen[count - 1]);  // the saving change next to the dip covers it too
  TEST_ASSERT_EQUAL(0, bothOffset[count - 1]);

  int idx[200];
  int minutes = minuteIndices(DISCHARGE_2026_12_08_5S, count, idx);
  int minuteDeclared[200], minuteBoth[200];
  float minuteRef[200];
  for (int k = 0; k < minutes; k++) {
    minuteDeclared[k] = declaredShown[idx[k]];
    minuteBoth[k] = bothShown[idx[k]];
    minuteRef[k] = ref[idx[k]];
  }
  ReplayStats declaredStats = replayStats(minuteDeclared, minutes, minuteRef);
  ReplayStats bothStats = replayStats(minuteBoth, minutes, minuteRef);
  printf("5s coexistence: declared %.1f/%.1f both %.1f/%.1f\n", declaredStats.mean,
         declaredStats.worst, bothStats.mean, bothStats.worst);
  TEST_ASSERT_TRUE_MESSAGE(fabsf(bothStats.mean - declaredStats.mean) <= 0.3f,
                           "the auto correction moved the mean off the declared one");
  TEST_ASSERT_TRUE_MESSAGE(fabsf(bothStats.worst - declaredStats.worst) <= 0.3f,
                           "the auto correction moved the worst minute off the declared one");
}

// A clip that stored its rates before this version restores the old count: base and one per
// load, with no auto slot. The report still carries the auto slot last.
void test_auto_rates_restore_with_the_old_count() {
  const int16_t mv[] = {4000, 3000};  // 10 mV per percent
  const uint8_t pct[] = {100, 0};
  const LipoGaugeCurve linear = {mv, pct, 2};
  ratesCalls = 0;
  ratesCount = 0;
  LipoGauge gauge(linear);
  int wifi = gauge.addLoad(50);
  int saving = gauge.addLoad(-22);
  const float old[] = {0.9f, 0.35f, -0.4f};  // base, wifi, saving: no auto slot
  gauge.setRates(old, 3);
  TEST_ASSERT_EQUAL_FLOAT(0.9f, gauge.baseRate());
  TEST_ASSERT_EQUAL_FLOAT(0.35f, gauge.loadRate(wifi));
  TEST_ASSERT_EQUAL_FLOAT(-0.4f, gauge.loadRate(saving));

  gauge.onRatesLearned(recordRates);
  uint32_t t = 0;
  gauge.update(t, 4000);
  t += 10 * 60000;
  gauge.update(t, 3850);  // 85 %, not the predicted 91: a rate moves and is reported
  TEST_ASSERT_GREATER_THAN(0, ratesCalls);
  TEST_ASSERT_EQUAL(4, ratesCount);  // base, wifi, saving, auto
}

// A 150 mV dip right after wifi comes on would read about 9 points lower; during the settle
// window the voltage is skipped, so only the drain prediction moves the shown percentage.
void test_settle_window_skips_a_150_mv_dip() {
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  gauge.update(0, 3904);  // 90.3 -> 90
  TEST_ASSERT_EQUAL(90, gauge.percent());
  gauge.setLoad(wifi, true, 1000);
  for (uint32_t t = 5000; t <= 60000; t += 5000) {
    gauge.update(t, 3754);  // 150 mV lower, corrected 3814: about 81 %
    TEST_ASSERT_TRUE_MESSAGE(gauge.percent() >= 89, "the dip moved the shown percentage");
  }
  gauge.update(61000, 3754);
  TEST_ASSERT_LESS_THAN(89, gauge.percent());
}

// As v0.1: while on USB the pin reads the charger; the first battery reading after it starts
// the filter over, so the real percentage shows instead of being held by the never-rise guard.
void test_gauge_usb_restarts_the_filter() {
  LipoGauge gauge;
  gauge.update(0, 3800);  // 80 %
  TEST_ASSERT_EQUAL(80, gauge.percent());
  gauge.update(5000, 4800);
  TEST_ASSERT_TRUE(gauge.charging());
  TEST_ASSERT_EQUAL(100, gauge.percent());
  gauge.update(10000, 3555);  // unplugged: 50 %, not the 80 % held from before
  TEST_ASSERT_FALSE(gauge.charging());
  TEST_ASSERT_EQUAL(50, gauge.percent());
}

// --- curve learning: each full discharge moves the curve toward this battery ---

static int curveCalls;
static int curvePoints;

static void recordCurve(const int16_t *mv, int count) {
  curveCalls++;
  curvePoints = count;
}

// The default curve's voltage at a fractional percentage.
static int defaultMvAt(float pct) {
  if (pct >= 100.0f) return LIPO_DEFAULT_CURVE.mv[0];
  if (pct <= 0.0f) return LIPO_DEFAULT_CURVE.mv[LIPO_DEFAULT_CURVE.count - 1];
  for (int i = 1; i < LIPO_DEFAULT_CURVE.count; i++) {
    if (pct > LIPO_DEFAULT_CURVE.pct[i - 1]) continue;  // above this segment
    if (pct < LIPO_DEFAULT_CURVE.pct[i]) continue;      // below it
    float span = LIPO_DEFAULT_CURVE.pct[i - 1] - LIPO_DEFAULT_CURVE.pct[i];
    float above = pct - LIPO_DEFAULT_CURVE.pct[i];
    return (int)(LIPO_DEFAULT_CURVE.mv[i] +
                 above * (LIPO_DEFAULT_CURVE.mv[i - 1] - LIPO_DEFAULT_CURVE.mv[i]) / span + 0.5f);
  }
  return LIPO_DEFAULT_CURVE.mv[LIPO_DEFAULT_CURVE.count - 1];
}

// Sample k of a count-sample session as a battery that follows the default curve: its used
// charge is k/(count-1) of the whole, so a session on it measures the default curve again.
static int sessionMv(int k, int count) {
  return defaultMvAt(100.0f * (1.0f - (float)k / (float)(count - 1)));
}

static void assertDefaultCurve(const LipoGauge &gauge) {
  TEST_ASSERT_EQUAL(11, gauge.curveCount());
  for (int i = 0; i < 11; i++) TEST_ASSERT_EQUAL(LIPO_DEFAULT_CURVE.mv[i], gauge.curveMv(i));
}

// Below fullMv a half-charged unplug cannot anchor 100 %, so no session starts.
void test_session_does_not_start_below_full_mv() {
  curveCalls = 0;
  LipoGauge gauge;
  gauge.onCurveLearned(recordCurve);
  TEST_ASSERT_EQUAL(4000, gauge.fullMv());
  uint32_t t = 0;
  gauge.update(t, 4800);  // USB
  t += 60000;
  gauge.update(t, 3950);  // below 4000: no session
  TEST_ASSERT_FALSE(gauge.sessionActive());
  for (int k = 1; k < 40; k++) {
    t += 60000;
    gauge.update(t, sessionMv(k, 40));
  }
  for (int i = 0; i < 3; i++) {
    t += 5000;
    gauge.update(t, 3270);
  }
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_FALSE(gauge.sessionActive());
  TEST_ASSERT_EQUAL(0, curveCalls);
  assertDefaultCurve(gauge);
  gauge.setFullMv(3900);  // another cell can need a different anchor
  TEST_ASSERT_EQUAL(3900, gauge.fullMv());
}

// A discharge longer than the 384-sample buffer halves the detail instead of overflowing, and
// still adjusts the curve at empty.
void test_a_long_session_decimates_and_still_learns() {
  curveCalls = 0;
  LipoGauge gauge;
  gauge.onCurveLearned(recordCurve);
  uint32_t t = 0;
  gauge.update(t, 4800);
  t += 60000;
  gauge.update(t, sessionMv(0, 401));
  for (int k = 1; k < 401; k++) {
    t += 60000;
    gauge.update(t, sessionMv(k, 401));
  }
  TEST_ASSERT_TRUE(gauge.sessionActive());
  TEST_ASSERT_EQUAL(400, gauge.sessionMinutes());
  for (int i = 0; i < 2; i++) {
    t += 5000;
    gauge.update(t, 3270);
  }
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_EQUAL(1, curveCalls);
  // The run measured the default curve; decimation only coarsens it, so the points hold.
  for (int i = 1; i <= 9; i++) {
    int delta = gauge.curveMv(i) - LIPO_DEFAULT_CURVE.mv[i];
    TEST_ASSERT_TRUE_MESSAGE(delta <= 10 && delta >= -10, "the long session moved the curve");
  }
}

// A battery 40 mV above the gauge's curve, discharged over 1600 battery minutes. The sample
// buffer halves three times; the 100 % anchor must keep 0 minutes and the early samples must
// not collect the dropped minutes, or the top points get no usable sample. A full discharge
// moves every point above 0 % a quarter of 40 mV, +10 mV, from 100 % down to 10 %.
void test_session_decimation_keeps_the_curve_learning_exact() {
  const int minutes = 1600;
  curveCalls = 0;
  LipoGauge gauge;
  gauge.onCurveLearned(recordCurve);
  uint32_t t = 0;
  gauge.update(t, 4800);  // USB
  t += 60000;
  gauge.update(t, defaultMvAt(100.0f) + 40);  // the anchor, 100 %
  for (int k = 1; k <= minutes; k++) {
    t += 60000;
    float pct = 100.0f * (1.0f - (float)k / (float)minutes);
    int mv = pct <= 0.0f ? LIPO_DEFAULT_CURVE.mv[LIPO_DEFAULT_CURVE.count - 1]
                         : defaultMvAt(pct) + 40;
    gauge.update(t, mv);
    // The first fill, then each doubled interval: no minute may be lost to a decimation.
    if (k == 384 || k == 768 || k == 1536 || k == 1600) {
      TEST_ASSERT_EQUAL(k, gauge.sessionMinutes());
    }
  }
  TEST_ASSERT_TRUE(gauge.sessionActive());
  TEST_ASSERT_EQUAL(minutes, gauge.sessionMinutes());
  for (int i = 0; i < 3; i++) {
    t += 5000;
    gauge.update(t, 3270);
  }
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_EQUAL(1, curveCalls);
  for (int i = 0; i <= 9; i++) {  // 100 % down to 10 %
    int moved = gauge.curveMv(i) - LIPO_DEFAULT_CURVE.mv[i];
    TEST_ASSERT_INT_WITHIN(2, 10, moved);
  }
  TEST_ASSERT_EQUAL(LIPO_DEFAULT_CURVE.mv[10], gauge.curveMv(10));  // 0 % stays put
}

// The buffer is 384 samples: the first decimation happens on the 384th recorded minute, the
// second after 384 more (the interval is 2), the third after 768 more (the interval is 4),
// and then every 8. sessionMinutes() must show every recorded minute, none dropped.
void test_session_decimation_keeps_every_minute() {
  LipoGauge gauge;
  uint32_t t = 0;
  gauge.update(t, 4800);  // USB
  t += 60000;
  gauge.update(t, 4000);  // the anchor
  TEST_ASSERT_TRUE(gauge.sessionActive());
  int checked = 0;
  for (int k = 1; k <= 1600; k++) {
    t += 60000;
    gauge.update(t, 4000);
    if (k == 384 || k == 768 || k == 1536 || k == 1600) {
      TEST_ASSERT_EQUAL(k, gauge.sessionMinutes());
      checked++;
    }
  }
  TEST_ASSERT_EQUAL(4, checked);
}

// The mask is a uint8_t: all 8 loads can be on at once, and a shifted run still moves every
// point a quarter of the 40 mV.
void test_curve_learning_has_all_eight_loads_on() {
  const int minutes = 400;
  curveCalls = 0;
  LipoGauge gauge;
  for (int i = 0; i < LipoGauge::MAX_LOADS; i++) {
    int id = gauge.addLoad(0);
    gauge.setLoadState(id, true);
  }
  gauge.onCurveLearned(recordCurve);
  uint32_t t = 0;
  gauge.update(t, 4800);
  t += 60000;
  gauge.update(t, defaultMvAt(100.0f) + 40);
  for (int k = 1; k <= minutes; k++) {
    t += 60000;
    float pct = 100.0f * (1.0f - (float)k / (float)minutes);
    int mv = pct <= 0.0f ? LIPO_DEFAULT_CURVE.mv[LIPO_DEFAULT_CURVE.count - 1]
                         : defaultMvAt(pct) + 40;
    gauge.update(t, mv);
  }
  for (int i = 0; i < 3; i++) {
    t += 5000;
    gauge.update(t, 3270);
  }
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_EQUAL(1, curveCalls);
  for (int i = 0; i <= 9; i++) {
    int moved = gauge.curveMv(i) - LIPO_DEFAULT_CURVE.mv[i];
    TEST_ASSERT_INT_WITHIN(2, 10, moved);
  }
}

// Replays a full discharge on a 10 mV/% curve at 0.6 %/min, and 1.2 while the load draws (the
// second rate slot on top). A load id makes the load declared and switches it at 30.5 and 90.5
// battery minutes, off the minute marks so no session sample sits on a switch; -1 leaves it to
// detection. The raw reading is 50 mV lower while it draws, and the last readings sit at the
// 0 % point so empty ends the session.
static void replayLoadSession(LipoGauge &gauge, int loadId) {
  const float rates[] = {0.6f, 0.6f};  // base, then the load's or the detected loads' rate
  gauge.setRates(rates, 2);
  uint32_t t = 0;
  gauge.update(t, 4800);  // USB
  t += 60000;
  gauge.update(t, 4000);  // the 100 % anchor
  float used = 0;
  bool on = false;
  while (used < 100.0f) {
    t += 5000;
    uint32_t since = t - 60000;
    bool drawing = since >= 1830000 && since < 5430000;
    if (loadId >= 0 && drawing != on) {
      on = drawing;
      gauge.setLoad(loadId, on, t);
    }
    used += drawing ? 0.1f : 0.05f;
    if (used > 100.0f) used = 100.0f;
    int mv = 4000 - (int)(10.0f * used + 0.5f);  // 10 mV per percent
    gauge.update(t, mv - (drawing ? 50 : 0));
    if (loadId >= 0) gauge.setLoadStep(loadId, 50);
  }
  for (int i = 0; i < 3; i++) {
    t += 5000;
    gauge.update(t, 3000);
  }
}

// A full discharge with a detected load drawing for an hour: the session records that the
// detected rate applies to its samples, so it integrates the extra drain like a declared load
// and measures the curve the battery actually followed. The same discharge with the load
// declared is the control: only a detected rate left out of the session would tell them apart.
void test_curve_learning_integrates_the_detected_loads_rate() {
  const int16_t mv[] = {4000, 3500, 3000};
  const uint8_t pct[] = {100, 50, 0};
  const LipoGaugeCurve curve = {mv, pct, 3};

  curveCalls = 0;
  LipoGauge detected(curve);
  detected.onCurveLearned(recordCurve);
  replayLoadSession(detected, -1);
  TEST_ASSERT_TRUE(detected.empty());
  TEST_ASSERT_EQUAL(1, curveCalls);

  curveCalls = 0;
  LipoGauge declared(curve);
  int load = declared.addLoad(50);
  declared.onCurveLearned(recordCurve);
  replayLoadSession(declared, load);
  TEST_ASSERT_TRUE(declared.empty());
  TEST_ASSERT_EQUAL(1, curveCalls);

  // Both followed the battery's own curve and measured it back, alike to the millivolt.
  for (int i = 0; i < 3; i++) {
    TEST_ASSERT_INT_WITHIN(4, curve.mv[i], detected.curveMv(i));
    TEST_ASSERT_INT_WITHIN(4, curve.mv[i], declared.curveMv(i));
    TEST_ASSERT_INT_WITHIN(1, declared.curveMv(i), detected.curveMv(i));
  }
}

// A session can be placed exactly: an update every chosen number of battery minutes records a
// sample with those minutes, and its true charge is 100 * (1 - used / total). The gauge curve
// here has 3 points, so only the 50 % point sees the window; all three samples at 52, 50 and
// 48 % read 3540 mV, a quarter of 40 mV above the point.
static uint32_t startSparseSession(LipoGauge &gauge) {
  uint32_t t = 0;
  gauge.update(t, 4800);  // USB
  t += 60000;
  gauge.update(t, 4000);  // the 100 % anchor, at fullMv
  return t;
}

static void sparseSample(LipoGauge &gauge, uint32_t &t, int minutes, int mv) {
  t += (uint32_t)minutes * 60000;
  gauge.update(t, mv);
}

void test_curve_learning_moves_a_point_exactly_a_quarter() {
  const int16_t mv[] = {4000, 3500, 3400};
  const uint8_t pct[] = {100, 50, 0};
  const LipoGaugeCurve curve = {mv, pct, 3};
  curveCalls = 0;
  LipoGauge gauge(curve);
  gauge.onCurveLearned(recordCurve);
  uint32_t t = startSparseSession(gauge);
  sparseSample(gauge, t, 4800, 3540);   // 52 %
  sparseSample(gauge, t, 200, 3540);    // 50 %
  sparseSample(gauge, t, 200, 3540);    // 48 %
  sparseSample(gauge, t, 4800, 3400);   // 0 %
  for (int i = 0; i < 3; i++) {
    t += 5000;
    gauge.update(t, 3270);
  }
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_EQUAL(1, curveCalls);
  TEST_ASSERT_EQUAL(3510, gauge.curveMv(1));  // 3500 + (3540-3500)/4
  TEST_ASSERT_EQUAL(3400, gauge.curveMv(2));  // the 0 % point stays put
  TEST_ASSERT_EQUAL(4000, gauge.curveMv(0));  // the anchor measures 100 %
}

// The window is 2 points: a sample at exactly 52.01 % (used 4799 of 10000 minutes) is out, and
// one at exactly 52.00 % (4800) is in. The outlier at 52.01 % (3000 mV) would drag 3500 to
// 3463; with it excluded the three samples average (3400+3500+3500)/3 -> 3467 and the point
// moves a quarter of -33, to 3492.
void test_curve_learning_window_stops_at_two_points() {
  const int16_t mv[] = {4000, 3500, 3400};
  const uint8_t pct[] = {100, 50, 0};
  const LipoGaugeCurve curve = {mv, pct, 3};
  curveCalls = 0;
  LipoGauge gauge(curve);
  gauge.onCurveLearned(recordCurve);
  uint32_t t = startSparseSession(gauge);
  sparseSample(gauge, t, 4799, 3000);  // 52.01 %, excluded
  sparseSample(gauge, t, 1, 3400);     // 52.00 %, exactly on the edge, included
  sparseSample(gauge, t, 200, 3500);   // 50 %
  sparseSample(gauge, t, 200, 3500);   // 48 %
  sparseSample(gauge, t, 4800, 3400);  // 0 %
  for (int i = 0; i < 3; i++) {
    t += 5000;
    gauge.update(t, 3270);
  }
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_EQUAL(1, curveCalls);
  TEST_ASSERT_EQUAL(3492, gauge.curveMv(1));
  TEST_ASSERT_EQUAL(3400, gauge.curveMv(2));
}

// Plugging in in the middle leaves half a discharge, which cannot say where 0 % is.
void test_session_is_discarded_on_usb() {
  curveCalls = 0;
  LipoGauge gauge;
  gauge.onCurveLearned(recordCurve);
  uint32_t t = 0;
  gauge.update(t, 4800);
  t += 60000;
  gauge.update(t, sessionMv(0, 40));
  TEST_ASSERT_TRUE(gauge.sessionActive());
  for (int k = 1; k <= 35; k++) {
    t += 60000;
    gauge.update(t, sessionMv(k, 40));
  }
  TEST_ASSERT_GREATER_OR_EQUAL(30, gauge.sessionMinutes());
  t += 5000;
  gauge.update(t, 4800);  // USB mid-session
  TEST_ASSERT_FALSE(gauge.sessionActive());
  t += 5000;
  gauge.update(t, 3800);  // back on battery below full: no new session
  TEST_ASSERT_FALSE(gauge.sessionActive());
  for (int i = 0; i < 3; i++) {
    t += 5000;
    gauge.update(t, 3270);
  }
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_EQUAL(0, curveCalls);
  assertDefaultCurve(gauge);
}

// A fake reading is the serial dev override, not a discharge: drop the session.
void test_session_is_discarded_on_a_fake_reading() {
  curveCalls = 0;
  LipoGauge gauge;
  gauge.onCurveLearned(recordCurve);
  uint32_t t = 0;
  gauge.update(t, 4800);
  t += 60000;
  gauge.update(t, sessionMv(0, 40));
  for (int k = 1; k <= 35; k++) {
    t += 60000;
    gauge.update(t, sessionMv(k, 40));
  }
  TEST_ASSERT_TRUE(gauge.sessionActive());
  gauge.setFake(3700);
  t += 5000;
  gauge.update(t, 0);
  TEST_ASSERT_FALSE(gauge.sessionActive());
  gauge.clearFake();
  t += 5000;
  gauge.update(t, 3800);  // real again, but below fullMv: no new session
  TEST_ASSERT_FALSE(gauge.sessionActive());
  for (int i = 0; i < 3; i++) {
    t += 5000;
    gauge.update(t, 3270);
  }
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_EQUAL(0, curveCalls);
  assertDefaultCurve(gauge);
}

// Under 30 battery minutes the empty end is not a full discharge and teaches nothing.
void test_session_under_30_minutes_teaches_nothing() {
  curveCalls = 0;
  LipoGauge gauge;
  gauge.onCurveLearned(recordCurve);
  uint32_t t = 0;
  gauge.update(t, 4800);
  t += 60000;
  gauge.update(t, sessionMv(0, 20));
  for (int k = 1; k < 20; k++) {
    t += 60000;
    gauge.update(t, sessionMv(k, 20));
  }
  TEST_ASSERT_TRUE(gauge.sessionActive());
  TEST_ASSERT_EQUAL(19, gauge.sessionMinutes());
  for (int i = 0; i < 2; i++) {
    t += 5000;
    gauge.update(t, 3270);
  }
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_FALSE(gauge.sessionActive());
  TEST_ASSERT_EQUAL(0, curveCalls);
  assertDefaultCurve(gauge);
}

// The 08 discharge with three readings at the empty voltage after it: the clip declared empty
// there with its 5 s readings, which the one-minute log stops short of. Saving is off in them
// so the corrected voltage is the raw 3270, below the empty voltage.
static int buildLearningRows(Sample *out) {
  int count = DISCHARGE_2026_12_08_COUNT;
  for (int i = 0; i < count; i++) out[i] = DISCHARGE_2026_12_08[i];
  uint32_t t = DISCHARGE_2026_12_08[count - 1].t;
  for (int i = 0; i < 3; i++) {
    t += 60;
    out[count] = {t, 3270, 0, 0};
    count++;
  }
  return count;
}

// One replay of the learning fixture after a USB reading, so the battery reading that follows
// starts a session. shown[] keeps the percentage during the replay.
static int replayLearning(LipoGauge &gauge, int wifi, int saving, const Sample *rows, int count,
                          uint32_t base, int *shown) {
  gauge.setLoad(wifi, false, base);
  gauge.setLoad(saving, false, base);
  gauge.update(base, 4800);
  bool wifiOn = false, savingOn = false;
  for (int i = 0; i < count; i++) {
    replayRowAt(gauge, wifi, saving, rows[i], wifiOn, savingOn, base + 60000);
    shown[i] = gauge.percent();
    if (gauge.empty()) return i + 1;
  }
  return count;
}

// Mean |learned - default| over the 9 points between 0 and 100 %.
static float middleDistance(const LipoGauge &gauge) {
  float sum = 0;
  for (int i = 1; i <= 9; i++) {
    int moved = gauge.curveMv(i) - LIPO_DEFAULT_CURVE.mv[i];
    sum += moved < 0 ? -moved : moved;
  }
  return sum / 9.0f;
}

static float meanError08(const int *shown) {
  float ref[256];
  referenceCharge(DISCHARGE_2026_12_08, DISCHARGE_2026_12_08_COUNT, ref);
  return replayStats(shown, DISCHARGE_2026_12_08_COUNT, ref).mean;
}

// Six full discharges from a curve 60 mV too high on every point above 0 %: each replay moves
// every point a quarter of the way to what this battery measured, so the curve converges on
// the battery's own and the shown percentage beats the wrong curve.
void test_curve_learning_converges_from_a_wrong_curve() {
  Sample rows[160];
  int rowCount = buildLearningRows(rows);
  int16_t wrong[11];
  for (int i = 0; i < 11; i++) wrong[i] = LIPO_DEFAULT_CURVE.mv[i] + (i < 10 ? 60 : 0);
  const LipoGaugeCurve wrongCurve = {wrong, LIPO_DEFAULT_CURVE.pct, 11};

  int shown[160];
  LipoGauge wrongGauge(wrongCurve);
  int wrongWifi = wrongGauge.addLoad(81);
  int wrongSaving = wrongGauge.addLoad(-27);
  replayLearning(wrongGauge, wrongWifi, wrongSaving, rows, rowCount, 0, shown);
  float wrongMean = meanError08(shown);

  LipoGauge defaultGauge;
  int defaultWifi = defaultGauge.addLoad(81);
  int defaultSaving = defaultGauge.addLoad(-27);
  replayLearning(defaultGauge, defaultWifi, defaultSaving, rows, rowCount, 0, shown);
  float defaultMean = meanError08(shown);

  curveCalls = 0;
  LipoGauge gauge(wrongCurve);
  int wifi = gauge.addLoad(81);
  int saving = gauge.addLoad(-27);
  gauge.onCurveLearned(recordCurve);
  float distance[6];
  float error[6];
  for (int replay = 0; replay < 6; replay++) {
    replayLearning(gauge, wifi, saving, rows, rowCount, (uint32_t)replay * 10000000UL, shown);
    distance[replay] = middleDistance(gauge);
    error[replay] = meanError08(shown);
    TEST_ASSERT_EQUAL(replay + 1, curveCalls);
  }
  TEST_ASSERT_EQUAL(11, curvePoints);
  TEST_ASSERT_TRUE_MESSAGE(distance[0] < 60.0f, "the first discharge moved nothing");
  for (int replay = 1; replay < 6; replay++) {
    TEST_ASSERT_TRUE_MESSAGE(distance[replay] < distance[replay - 1],
                             "the curve stopped converging");
  }
  TEST_ASSERT_TRUE_MESSAGE(distance[5] <= 25.0f, "the learned curve is still far from the default");
  TEST_ASSERT_TRUE_MESSAGE(error[5] < wrongMean, "the learned curve shows worse than the wrong one");
  TEST_ASSERT_TRUE_MESSAGE(error[5] <= defaultMean + 1.0f,
                           "the learned curve is more than a point worse than the default");
}

// The default curve came from these batteries: six full discharges must not walk it away.
void test_curve_learning_leaves_the_default_curve_alone() {
  Sample rows[160];
  int rowCount = buildLearningRows(rows);
  curveCalls = 0;
  LipoGauge gauge;
  int wifi = gauge.addLoad(81);
  int saving = gauge.addLoad(-27);
  gauge.onCurveLearned(recordCurve);
  for (int replay = 0; replay < 6; replay++) {
    int shown[160];
    replayLearning(gauge, wifi, saving, rows, rowCount, (uint32_t)replay * 10000000UL, shown);
  }
  TEST_ASSERT_EQUAL(6, curveCalls);
  int moved = 0;
  for (int i = 1; i <= 9; i++) {
    int delta = gauge.curveMv(i) - LIPO_DEFAULT_CURVE.mv[i];
    if (delta < 0) delta = -delta;
    if (delta > moved) moved = delta;
  }
  TEST_ASSERT_TRUE_MESSAGE(moved <= 40, "the default curve drifted from its own batteries");
}

// A crafted session pulls the 10 % point above the 20 % one: a curve that is no longer
// strictly decreasing says the session was wrong, so it is dropped whole.
static void feedCrossingSession(LipoGauge &gauge, uint32_t &t, int tenPctMv) {
  gauge.update(t, 4800);
  t += 60000;
  gauge.update(t, LIPO_DEFAULT_CURVE.mv[0]);
  for (int k = 1; k < 100; k++) {
    t += 60000;
    int mv;
    if (k >= 79 && k <= 81) mv = 3300;  // the 20 % point, pulled down
    else if (k >= 88 && k <= 91) mv = tenPctMv;  // the 10 % point
    else mv = sessionMv(k, 100);
    gauge.update(t, mv);
  }
  t += 5000;
  gauge.update(t, 3270);
  t += 5000;
  gauge.update(t, 3270);
}

void test_a_crossing_curve_adjustment_is_discarded() {
  const float rates[] = {1.0f};
  curveCalls = 0;
  LipoGauge gauge;
  gauge.onCurveLearned(recordCurve);
  gauge.setRates(rates, 1);
  uint32_t t = 0;
  feedCrossingSession(gauge, t, 4000);
  TEST_ASSERT_TRUE(gauge.empty());
  TEST_ASSERT_FALSE(gauge.sessionActive());
  TEST_ASSERT_EQUAL(0, curveCalls);
  assertDefaultCurve(gauge);

  // The same session with the 10 % point kept where it belongs is accepted, so it is the
  // crossing, not the session, that dropped the adjustment.
  curveCalls = 0;
  LipoGauge control;
  control.onCurveLearned(recordCurve);
  control.setRates(rates, 1);
  t = 0;
  feedCrossingSession(control, t, LIPO_DEFAULT_CURVE.mv[9]);
  TEST_ASSERT_TRUE(control.empty());
  TEST_ASSERT_EQUAL(1, curveCalls);
  TEST_ASSERT_EQUAL(11, curvePoints);
}

// A curve stored by the app comes back point for point; a wrong count or a curve that is not
// strictly decreasing is refused and leaves the current one alone.
void test_set_curve_mv_round_trips_and_rejects_bad_curves() {
  LipoGauge gauge;
  int16_t custom[11];
  for (int i = 0; i < 11; i++) custom[i] = LIPO_DEFAULT_CURVE.mv[i] - 5 * i;
  TEST_ASSERT_TRUE(gauge.setCurveMv(custom, 11));
  TEST_ASSERT_EQUAL(11, gauge.curveCount());
  for (int i = 0; i < 11; i++) TEST_ASSERT_EQUAL(custom[i], gauge.curveMv(i));

  int16_t longer[12];
  for (int i = 0; i < 12; i++) longer[i] = 4050 - 10 * i;
  TEST_ASSERT_FALSE(gauge.setCurveMv(longer, 10));  // wrong count
  TEST_ASSERT_FALSE(gauge.setCurveMv(longer, 12));
  int16_t flat[11];
  int16_t rising[11];
  for (int i = 0; i < 11; i++) {
    flat[i] = custom[i];
    rising[i] = custom[i];
  }
  flat[5] = flat[4];          // equal, not strictly decreasing
  rising[5] = rising[4] + 1;  // rises
  TEST_ASSERT_FALSE(gauge.setCurveMv(flat, 11));
  TEST_ASSERT_FALSE(gauge.setCurveMv(rising, 11));
  for (int i = 0; i < 11; i++) TEST_ASSERT_EQUAL(custom[i], gauge.curveMv(i));
}

// A curve the gauge cannot use falls back to the measured default: 2..16 points, voltages
// strictly decreasing, pct from 100 to 0. A valid 2-point curve is kept.
void test_invalid_curves_fall_back_to_the_default() {
  const int16_t oneMv[] = {4000};
  const uint8_t onePct[] = {100};
  const LipoGaugeCurve one = {oneMv, onePct, 1};
  LipoGauge shortGauge(one);
  assertDefaultCurve(shortGauge);

  int16_t manyMv[LipoGauge::MAX_CURVE_POINTS + 1];
  uint8_t manyPct[LipoGauge::MAX_CURVE_POINTS + 1];
  for (int i = 0; i <= LipoGauge::MAX_CURVE_POINTS; i++) {
    manyMv[i] = 5000 - 100 * i;
    manyPct[i] = (uint8_t)(100 - 100 * i / LipoGauge::MAX_CURVE_POINTS);
  }
  manyPct[LipoGauge::MAX_CURVE_POINTS] = 0;
  const LipoGaugeCurve many = {manyMv, manyPct, (uint8_t)(LipoGauge::MAX_CURVE_POINTS + 1)};
  LipoGauge longGauge(many);
  assertDefaultCurve(longGauge);

  const int16_t okMv[] = {4000, 3600};
  const uint8_t endPct[] = {100, 0};
  const int16_t flatMv[] = {4000, 4000};
  const LipoGaugeCurve flat = {flatMv, endPct, 2};
  LipoGauge flatGauge(flat);
  assertDefaultCurve(flatGauge);  // not strictly decreasing

  const uint8_t badStartPct[] = {90, 0};
  const LipoGaugeCurve badStart = {okMv, badStartPct, 2};
  LipoGauge startGauge(badStart);
  assertDefaultCurve(startGauge);  // does not start at 100

  const int16_t threeMv[] = {4000, 3800, 3600};
  const uint8_t upPct[] = {100, 0, 0};
  const LipoGaugeCurve notDecreasing = {threeMv, upPct, 3};
  LipoGauge upGauge(notDecreasing);
  assertDefaultCurve(upGauge);  // percentages must fall strictly too
  const int16_t fourMv[] = {4000, 3900, 3800, 3600};
  const uint8_t bump4Pct[] = {100, 50, 60, 0};
  const LipoGaugeCurve bump = {fourMv, bump4Pct, 4};
  LipoGauge bumpGauge(bump);
  assertDefaultCurve(bumpGauge);

  const uint8_t badEndPct[] = {100, 10};
  const LipoGaugeCurve badEnd = {okMv, badEndPct, 2};
  LipoGauge endGauge(badEnd);
  assertDefaultCurve(endGauge);  // does not end at 0

  const LipoGaugeCurve two = {okMv, endPct, 2};
  LipoGauge kept(two);
  TEST_ASSERT_EQUAL(2, kept.curveCount());
  TEST_ASSERT_EQUAL(4000, kept.curveMv(0));
  TEST_ASSERT_EQUAL(3600, kept.curveMv(1));
  TEST_ASSERT_FALSE(kept.setCurveMv(manyMv, LipoGauge::MAX_CURVE_POINTS + 1));
  TEST_ASSERT_FALSE(kept.setCurveMv(okMv, 1));
}

// --- capacity change: the same discharge on a cell of another capacity ---
//
// The stretch model: a cell of num/den times the capacity at the same current discharges
// num/den times slower, so the same voltage at the same fraction of its charge arrives
// num/den times later: the log is stretched in time.
//
// Ground truth is the weighted time used (normal 1, saving 0.52, wifi 1.5, the drawWeight()
// numbers from the replay.py fit), normalised to the log's end; it comes from the reading times
// and the load states only and never reads the voltage, the curve or the gauge.
//
// The tests prove the old cell's learned drain RATES need no reset for the shown percentage, the
// low warning, empty and minutes left over the first quarter: a run from the old cell's rates
// (STALE_RATES below) and one from a new gauge stay within the bounds below at 5/3 (150 to
// 250 mAh), 3/5 and 10x; minutes left over the first quarter at 5/3 and 10x only. The load steps
// each log's replay declares (81 / -27 mV, and 50 / -22 mV on the 5 s log) and the curve stay the
// 150 mAh values, and remain open until a real discharge of the new cell exists (recipe below).
//
// KNOWN, not asserted: minutes left over the middle of the charge on another capacity. On the
// 5 s log at 5/3, minutesLeft() there is off by a relative 0.563 from the old cell's rates and
// 0.467 from a new gauge, against 0.305 on the same battery. A one-off diagnosis outside this
// suite (not printed here) points at the library: after a declared load change only the first
// 60 s are skipped (LIPO_SETTLE_MS), but after saving turns on the voltage stays flat for about
// 10 minutes, and measure() learns that into the saving rate (-0.20 to -0.45). The drain then
// sums to about 0.06 %/min against a true 0.27, and minutes left runs up to 6.6 times too long
// after saving turns on. The same battery's 0.305 falls to 0.096 with the rate learning frozen.
// In the same diagnosis, keeping that dip at its real-time length instead of stretching it does
// not remove it, and counting the readings where minutesLeft() returns -1 as error 1.0 (leftMid
// leaves them out) puts each stretch of the 5 s log at 0.31 to 0.34. Whether a real 250 mAh cell
// shows it is open: the same log stretched 3/5 and 10x is at 0.228 and 0.195, under the same
// battery's 0.305. Here the old rates add 0.096 over a new gauge, so for this number a swap is
// not as good as a new gauge. Those are 0.4.1 numbers; since 0.5.0 checkOldLogMinutesLeft asserts
// leftMid <= 0.30 on every stretch and both starts (5 s log at 5/3: 0.16 and 0.18).
//
// KNOWN, not asserted: on 08 at 5/3 the low warning fires 1.9 points of true charge later from
// the old cell's rates than from a new gauge (7.1 vs 9.0 % left; 6.6 in 0.4.1). Both are under
// the 15 % that is asserted.

// How much one minute draws: normal 1, saving 0.52 and wifi 1.5 times, the numbers drawWeight()
// uses (the replay.py capacity fit).
static float weight(uint8_t saving, uint8_t wifi) {
  return (saving ? 0.52f : 1.0f) * (wifi ? 1.5f : 1.0f);
}

// The old 150 mAh cell's learned state: base 0.77 %/min is the clip's value read over serial on
// the 150 mAh cell; wifi, saving and auto are non-default values chosen so every slot starts
// away from a new gauge (the clip's own values were not recorded).
static const float STALE_RATES[] = {0.77f, 0.53f, -0.20f, 0.23f};

// The state a gauge starts a run with. rates nullptr is a fresh gauge; curveMv nullptr keeps the
// library's default curve. holdSteps puts the clip's steps back after every reading (as the
// replay tests do); false lets the gauge learn them from the log as the clip did. autoLoads is
// the automatic load detection. asLogged feeds the rows exactly as logged (t = row t, no
// resampling), which has no stretch and so needs num == den.
struct CapacityStart {
  const float *rates;
  int rateCount;
  const int16_t *curveMv;
  int curveCount;
  int wifiStepMv;
  int savingRiseMv;
  bool holdSteps;
  bool autoLoads;
  bool asLogged;
};

// Walks a log stretched in time by scale, reading it every 5 s like the clip without storing
// the readings: only the current row and time are kept.
struct StretchReader {
  const Sample *rows;
  int count;
  double scale;
  int k;      // the last row at or before t
  double t;   // the reading time, seconds
  bool done;  // the end has been read
};

// One generated reading: its time and the load state and voltage there.
struct StretchedReading {
  double t;
  Sample row;
};

static void stretchStart(StretchReader &reader, const Sample *rows, int count, double scale) {
  // The grid starts at 0, so a later first row would be extrapolated back.
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, rows[0].t, "stretched log must start at t = 0");
  reader.rows = rows;
  reader.count = count;
  reader.scale = scale;
  reader.k = 0;
  reader.t = 0.0;
  reader.done = false;
}

// The library's auto-detection threshold: a jump this large is a load switching, not the cell
// draining. A real step in the log stays a step when stretched; only a smaller change ramps.
static const int STRETCH_STEP_MV = 20;

// The row at or before t sets the load; between two rows of the same load state whose voltage
// did not jump, the voltage is interpolated, so a load edge stays a step and the cell's drift
// still ramps. The 5 s grid rarely lands on the log's end, so the reading after the last grid
// point is the end itself, at exactly the stretched time: the whole discharge is replayed.
static bool stretchNext(StretchReader &reader, StretchedReading &reading) {
  if (reader.done) return false;
  double end = reader.rows[reader.count - 1].t * reader.scale;
  if (reader.t > end + 1e-6) reader.t = end;
  // A row time is not exact in double (60 * 5/3 is 100.00000000000001): treat a row within a
  // microsecond of the reading as reached.
  while (reader.k + 1 < reader.count &&
         reader.rows[reader.k + 1].t * reader.scale <= reader.t + 1e-6) {
    reader.k++;
  }
  const Sample &row = reader.rows[reader.k];
  reading.t = reader.t;
  reading.row.saving = row.saving;
  reading.row.wifi = row.wifi;
  reading.row.raw = row.raw;
  if (reader.k + 1 < reader.count) {
    const Sample &nextRow = reader.rows[reader.k + 1];
    if (nextRow.saving == row.saving && nextRow.wifi == row.wifi &&
        abs(nextRow.raw - row.raw) < STRETCH_STEP_MV) {
      double t0 = row.t * reader.scale;
      double t1 = nextRow.t * reader.scale;
      double f = (reader.t - t0) / (t1 - t0);
      reading.row.raw = (int16_t)lround(row.raw + f * (nextRow.raw - row.raw));
    }
  }
  reader.done = reader.t >= end - 1e-6;
  reader.t += 5.0;
  return true;
}

// What a replay reads: the stretched 5 s grid, or the rows exactly as a real log recorded them
// (whose spacing can vary by a second), which is the 1/1 case.
struct ReadingCursor {
  StretchReader reader;
  const Sample *rows;
  int count;
  int i;
  bool asLogged;
};

static void cursorStart(ReadingCursor &cursor, const Sample *rows, int count, double scale,
                        bool asLogged) {
  stretchStart(cursor.reader, rows, count, scale);
  cursor.rows = rows;
  cursor.count = count;
  cursor.i = 0;
  cursor.asLogged = asLogged;
}

static bool cursorNext(ReadingCursor &cursor, StretchedReading &reading) {
  if (!cursor.asLogged) return stretchNext(cursor.reader, reading);
  if (cursor.i >= cursor.count) return false;
  reading.t = cursor.rows[cursor.i].t;
  reading.row = cursor.rows[cursor.i];
  cursor.i++;
  return true;
}

// The 5 s grid stops up to 4 s short of the log's end (08_5s at 1/1 ends at 7429 s and the grid
// at 7425): the reader owes a final reading on the last row at exactly the stretched end.
static void checkStretchReaderEndsOnTheLastRow(const char *log, const Sample *rows, int count) {
  const struct {
    const char *name;
    int num, den;
  } factors[] = {{"1/1", 1, 1}, {"5/3", 5, 3}, {"3/5", 3, 5}, {"10/1", 10, 1}};
  char msg[200];
  for (int f = 0; f < 4; f++) {
    double scale = (double)factors[f].num / (double)factors[f].den;
    StretchReader reader;
    StretchedReading reading, last = {};
    int emitted = 0;
    stretchStart(reader, rows, count, scale);
    while (stretchNext(reader, reading)) {
      last = reading;
      emitted++;
    }
    snprintf(msg, sizeof msg, "%s %s: no reading", log, factors[f].name);
    TEST_ASSERT_GREATER_THAN_MESSAGE(0, emitted, msg);
    const Sample &endRow = rows[count - 1];
    double end = endRow.t * scale;
    snprintf(msg, sizeof msg, "%s %s: last t %.6f, log end %.6f", log, factors[f].name, last.t, end);
    TEST_ASSERT_TRUE_MESSAGE(fabs(last.t - end) <= 1e-6, msg);
    snprintf(msg, sizeof msg, "%s %s: last reading is not the last row", log, factors[f].name);
    TEST_ASSERT_EQUAL_MESSAGE(endRow.raw, last.row.raw, msg);
    TEST_ASSERT_EQUAL_MESSAGE(endRow.saving, last.row.saving, msg);
    TEST_ASSERT_EQUAL_MESSAGE(endRow.wifi, last.row.wifi, msg);
  }
}

void test_stretch_reader_ends_on_the_last_row() {
  checkStretchReaderEndsOnTheLastRow("07", DISCHARGE_2026_12_07, DISCHARGE_2026_12_07_COUNT);
  checkStretchReaderEndsOnTheLastRow("08", DISCHARGE_2026_12_08, DISCHARGE_2026_12_08_COUNT);
  checkStretchReaderEndsOnTheLastRow("08_5s", DISCHARGE_2026_12_08_5S,
                                     DISCHARGE_2026_12_08_5S_COUNT);
}

// A load switching in the log is a 20 mV jump or more, the library's detection threshold: the
// stretch keeps it a step, not a ramp no real cell has. A 5 mV change is the cell drifting and
// ramps.
void test_stretch_reader_keeps_a_big_jump_a_step() {
  const Sample rows[] = {{0, 3800, 0, 0}, {60, 3750, 0, 0}, {120, 3745, 0, 0}};
  StretchReader reader;
  StretchedReading reading;
  stretchStart(reader, rows, 3, 1.0);
  int emitted = 0;
  while (stretchNext(reader, reading)) {
    emitted++;
    if (reading.t > 0 && reading.t < 60) {
      TEST_ASSERT_EQUAL_MESSAGE(3800, reading.row.raw, "a 50 mV step was ramped");
    }
    if (reading.t == 60) {
      TEST_ASSERT_EQUAL_MESSAGE(3750, reading.row.raw, "the step's own row changed");
    }
    if (reading.t > 60 && reading.t < 120) {
      TEST_ASSERT_TRUE_MESSAGE(reading.row.raw <= 3750 && reading.row.raw >= 3745,
                               "the 5 mV change left the two rows' range");
    }
    if (reading.t == 90) {
      // Halfway in time is halfway in voltage: 3747.5 rounds to 3748.
      TEST_ASSERT_EQUAL_MESSAGE(3748, reading.row.raw, "the small change was not interpolated");
    }
    if (reading.t == 120) {
      TEST_ASSERT_EQUAL_MESSAGE(3745, reading.row.raw, "the end row changed");
    }
  }
  TEST_ASSERT_EQUAL(25, emitted);  // 0..120 s every 5 s, the end on the row

  // 19 mV is under the threshold and ramps. Halfway in time is halfway in voltage, 3800 +
  // 0.5 * -19 = 3790.5, and stretchNext converts with lround (nearest), so 3791.
  const Sample ramp19[] = {{0, 3800, 0, 0}, {60, 3781, 0, 0}};
  stretchStart(reader, ramp19, 2, 1.0);
  emitted = 0;
  while (stretchNext(reader, reading)) {
    emitted++;
    if (reading.t > 0 && reading.t < 60) {
      TEST_ASSERT_TRUE_MESSAGE(reading.row.raw >= 3781 && reading.row.raw <= 3800,
                               "the 19 mV change left the two rows' range");
    }
    if (reading.t == 30) {
      TEST_ASSERT_EQUAL_MESSAGE(3791, reading.row.raw, "the 19 mV change was not interpolated");
    }
    if (reading.t == 60) {
      TEST_ASSERT_EQUAL_MESSAGE(3781, reading.row.raw, "the ramp's end row changed");
    }
  }
  TEST_ASSERT_EQUAL(13, emitted);  // 0..60 s every 5 s

  // Exactly 20 mV is the threshold: held as a step, not ramped.
  const Sample step20[] = {{0, 3800, 0, 0}, {60, 3780, 0, 0}};
  stretchStart(reader, step20, 2, 1.0);
  while (stretchNext(reader, reading)) {
    if (reading.t > 0 && reading.t < 60) {
      TEST_ASSERT_EQUAL_MESSAGE(3800, reading.row.raw, "a 20 mV step was ramped");
    }
    if (reading.t == 60) {
      TEST_ASSERT_EQUAL_MESSAGE(3780, reading.row.raw, "the step's own row changed");
    }
  }

  // A load edge is a step however small: 15 mV of saving turn-on held until its row, then the
  // edge row and its flag.
  const Sample savingEdge[] = {{0, 3800, 0, 0}, {60, 3785, 1, 0}};
  stretchStart(reader, savingEdge, 2, 1.0);
  while (stretchNext(reader, reading)) {
    if (reading.t > 0 && reading.t < 60) {
      TEST_ASSERT_EQUAL_MESSAGE(3800, reading.row.raw, "a saving edge was ramped");
      TEST_ASSERT_EQUAL_MESSAGE(0, reading.row.saving, "saving turned on before its row");
    }
    if (reading.t == 60) {
      TEST_ASSERT_EQUAL_MESSAGE(3785, reading.row.raw, "the saving edge's own row changed");
      TEST_ASSERT_EQUAL_MESSAGE(1, reading.row.saving, "the saving flag is not the edge's");
    }
  }
}

// What one replay shows against the truth. lowTruth and emptyTruth are -1 when that never
// happened; leftEarly and leftMid are the mean relative minutes-left error over the readings in
// the top and middle quarters, with the counts that gave them. leftSave is that mean while
// saving is on and trueLeft >= 10, saveMax the largest minutesLeft / trueLeft there (blank
// readings left out), blankMax the longest stretch of -1 in run minutes after minutes left has
// reported (not counting the readings at empty), and worst the largest minutesLeft / trueLeft
// over the whole run after that first report with trueLeft >= 10 and minutesLeft >= 0.
// tail10, tail10Max and tail30 are the last-minutes metrics (see addTail()): tail10's mean and
// largest minutesLeft / actual and how many readings it had, tail30's mean. leftSave is -1 with
// no such reading; leftMid is 0 with none. autoOpen and autoOffsetMv are the detected loads
// still open after the last reading and the mV they added back then.
struct CapacityRun {
  float mean, early;
  int rises;
  float lowTruth, emptyTruth;
  float leftEarly;
  int leftEarlyCount;
  float leftMid;
  int leftMidCount;
  float leftSave;
  int leftSaveCount;
  float saveMax;
  float blankMax;
  float worst;
  float tail10, tail10Max, tail30;
  int tail10Count;
  int autoOpen;
  int autoOffsetMv;
};

// The minutes-left ratios near the end of a discharge: tail10 counts the readings one to ten
// true minutes before the end, tail30 those ten to thirty. Each ratio is minutesLeft / actual,
// so 1 is exact, 2 is twice too long. This is where the cell collapses and 0.5.0 ran long.
struct TailAccumulator {
  float sum10, max10, sum30;
  int count10, count30;
};

static void addTail(TailAccumulator &tail, double actual, int ml) {
  if (ml < 0) return;
  if (actual >= 1.0 && actual < 10.0) {
    float ratio = (float)(ml / actual);
    tail.sum10 += ratio;
    if (ratio > tail.max10) tail.max10 = ratio;
    tail.count10++;
  } else if (actual >= 10.0 && actual < 30.0) {
    tail.sum30 += (float)(ml / actual);
    tail.count30++;
  }
}

// Replays the log as a cell of num/den times the capacity through a new gauge, starting from
// start. A 1/1 run reads a 5 s log on its own grid, or as it was recorded when asLogged.
// tEnd is the log's end in seconds, the reference the tail metrics count back from (07's is the
// first row at or under LIPO_EMPTY_MV, see test_capacity_change_07; the others' last row).
static CapacityRun runCapacity(const Sample *rows, int count, int num, int den, int tEnd,
                               const CapacityStart &start) {
  // A 1-row log has no discharge to replay: the truth would divide by zero and give a NaN mean.
  TEST_ASSERT_MESSAGE(count >= 2, "a capacity run needs at least two rows");
  // A log replayed as recorded has no grid to resample: only its own rate is meaningful.
  if (start.asLogged) TEST_ASSERT_EQUAL_MESSAGE(num, den, "asLogged needs a 1/1 stretch");
  double scale = (double)num / (double)den;
  // First pass: the whole stretched discharge, to normalise the truth to its end.
  double usedEnd = 0;
  ReadingCursor cursor;
  StretchedReading reading, prev;
  bool havePrev = false;
  cursorStart(cursor, rows, count, scale, start.asLogged);
  while (cursorNext(cursor, reading)) {
    if (havePrev)
      usedEnd += (reading.t - prev.t) / 60.0 * weight(prev.row.saving, prev.row.wifi);
    prev = reading;
    havePrev = true;
  }

  // Second pass: the same readings through the gauge, against the truth at each one.
  LipoGauge gauge;
  gauge.setAutoLoads(start.autoLoads);
  int wifi = gauge.addLoad(start.wifiStepMv);
  int saving = gauge.addLoad(-start.savingRiseMv);
  if (start.rates) {
    gauge.setRates(start.rates, start.rateCount);
    // The start must be in the gauge's filter, not merely accepted: setRates writes x_[1 + i],
    // the base, the run's two loads (wifi then saving) and then the auto load.
    const char *slots[] = {"base", "wifi", "saving", "auto"};
    char msg[200];
    for (int i = 0; i < start.rateCount && i < 4; i++) {
      float got = i == 0 ? gauge.baseRate() : (i == 3 ? gauge.autoRate() : gauge.loadRate(i - 1));
      snprintf(msg, sizeof msg, "start rate slot %s: %.3f, start has %.3f", slots[i], got,
               start.rates[i]);
      TEST_ASSERT_EQUAL_FLOAT_MESSAGE(start.rates[i], got, msg);
    }
  }
  if (start.curveMv) {
    // The state a real clip prints: a curve this gauge cannot take makes the run meaningless.
    TEST_ASSERT_TRUE_MESSAGE(gauge.setCurveMv(start.curveMv, start.curveCount),
                             "the start curve was refused");
  }
  bool wifiOn = false, savingOn = false;
  double used = 0;
  float errorSum = 0, earlySum = 0;
  int readings = 0, earlyCount = 0, rises = 0, prevPercent = -1;
  float leftEarlySum = 0, leftMidSum = 0;
  int leftEarlyCount = 0, leftMidCount = 0;
  float leftSaveSum = 0, saveMax = 0, blankMax = 0, worst = 0;
  int leftSaveCount = 0;
  bool leftReported = false;
  double blankStart = -1;
  TailAccumulator tail = {};
  CapacityRun run = {};
  run.lowTruth = -1;
  run.emptyTruth = -1;
  havePrev = false;
  cursorStart(cursor, rows, count, scale, start.asLogged);
  while (cursorNext(cursor, reading)) {
    if (havePrev) used += (reading.t - prev.t) / 60.0 * weight(prev.row.saving, prev.row.wifi);
    float truth = (float)(100.0 * (1.0 - used / usedEnd));
    uint32_t now = (uint32_t)(reading.t * 1000.0 + 0.5);
    if ((bool)reading.row.wifi != wifiOn) {
      wifiOn = reading.row.wifi;
      gauge.setLoad(wifi, wifiOn, now);
    }
    if ((bool)reading.row.saving != savingOn) {
      savingOn = reading.row.saving;
      gauge.setLoad(saving, savingOn, now);
    }
    gauge.update(now, reading.row.raw);
    if (start.holdSteps) {
      gauge.setLoadStep(wifi, start.wifiStepMv);
      gauge.setLoadStep(saving, -start.savingRiseMv);
    }

    int percent = gauge.percent();
    float error = fabsf(percent - truth);
    errorSum += error;
    if (truth >= 75.0f) {
      earlySum += error;
      earlyCount++;
    }
    if (prevPercent >= 0 && percent > prevPercent) rises++;
    prevPercent = percent;
    if (run.lowTruth < 0 && gauge.low()) run.lowTruth = truth;
    // Minutes left against the minutes the charge left really lasts at the load drawing now.
    int ml = gauge.minutesLeft();
    // The last-minutes metrics count back from the log's end on its own timeline, which only a
    // run at the log's own rate has; a stretched reading is not a minute on the log.
    if (num == 1 && den == 1) addTail(tail, (tEnd - reading.t) / 60.0, ml);
    float trueLeft = (float)((usedEnd - used) / weight(reading.row.saving, reading.row.wifi));
    if (ml != -1 && trueLeft > 0) {
      float leftError = fabsf(ml - trueLeft) / trueLeft;
      if (truth >= 75.0f) {
        leftEarlySum += leftError;
        leftEarlyCount++;
      } else if (truth >= 25.0f) {
        leftMidSum += leftError;
        leftMidCount++;
      }
    }
    // The minutes-left metrics after a load change (see KNOWN above): once the estimate has
    // spoken, a blank stretch reads as broken; while saving, how far it runs long; over the
    // whole run, the worst overestimate. As in the diagnosis harness, a reading at empty is
    // not part of the blank stretch.
    if (ml != -1) leftReported = true;
    if (leftReported && !gauge.empty()) {
      if (ml == -1) {
        if (blankStart < 0) blankStart = reading.t;
      } else {
        blankStart = -1;
      }
      if (blankStart >= 0) {
        float blank = (float)((reading.t - blankStart) / 60.0);
        if (blank > blankMax) blankMax = blank;
      }
    }
    if (trueLeft >= 10.0f && ml >= 0) {
      if (reading.row.saving) {
        leftSaveSum += fabsf(ml - trueLeft) / trueLeft;
        leftSaveCount++;
        if (ml / trueLeft > saveMax) saveMax = ml / trueLeft;
      }
      if (leftReported && ml / trueLeft > worst) worst = ml / trueLeft;
    }
    readings++;
    prev = reading;
    havePrev = true;
    if (gauge.empty()) {
      run.emptyTruth = truth;
      break;
    }
  }
  run.mean = readings ? errorSum / readings : 0;
  run.early = earlyCount ? earlySum / earlyCount : 0;
  run.rises = rises;
  run.leftEarly = leftEarlyCount ? leftEarlySum / leftEarlyCount : 0;
  run.leftEarlyCount = leftEarlyCount;
  run.leftMid = leftMidCount ? leftMidSum / leftMidCount : 0;
  run.leftMidCount = leftMidCount;
  run.leftSave = leftSaveCount ? leftSaveSum / leftSaveCount : -1;
  run.leftSaveCount = leftSaveCount;
  run.saveMax = saveMax;
  run.blankMax = blankMax;
  run.worst = worst;
  run.tail10 = tail.count10 ? tail.sum10 / tail.count10 : 0;
  run.tail10Max = tail.max10;
  run.tail10Count = tail.count10;
  run.tail30 = tail.count30 ? tail.sum30 / tail.count30 : 0;
  run.autoOpen = gauge.autoOpenCount();
  run.autoOffsetMv = gauge.autoOffsetMv();
  return run;
}

// A failed bound names the log, the stretch, the start and the metric with both numbers, so a
// report reads on its own.
static void capacityMessage(char *out, size_t size, const char *log, const char *factor,
                            const char *start, const char *metric, float value, float bound) {
  snprintf(out, size, "%s %s %s: %s %.3f, bound %.3f", log, factor, start, metric, value, bound);
}

// The new minutes-left metrics of one run on a line of their own, so a whole test report shows
// every run even after the first assertion fails.
static void printLeftMetrics(const char *log, const char *factor, const char *start,
                             const CapacityRun &run) {
  printf("LEFT %s %s %s: leftMid %.3f (n %d), leftSave %.3f (n %d), saveMax %.2f, blankMax %.1f, "
         "worst %.2f, tail10 %.2f max %.2f (n %d), tail30 %.2f\n",
         log, factor, start, run.leftMid, run.leftMidCount, run.leftSave, run.leftSaveCount,
         run.saveMax, run.blankMax, run.worst, run.tail10, run.tail10Max, run.tail10Count,
         run.tail30);
}

// A1, A3 and A4 on an old log: once minutes left has reported, no blank stretch (blank reads
// as broken); over the middle of the charge, within the 0.30 the suite already lives with
// (08_5s at 1/1); and never absurd over the whole run (the guard against a filled blank).
// A run with no minutes-left reading in the window fails rather than passing on empty sums.
static void checkOldLogMinutesLeft(const char *log, const char *factor, const char *start,
                                   const CapacityRun &run) {
  char msg[200];
  capacityMessage(msg, sizeof msg, log, factor, start, "leftMidCount", (float)run.leftMidCount,
                  1.0f);
  TEST_ASSERT_GREATER_THAN_MESSAGE(0, run.leftMidCount, msg);
  capacityMessage(msg, sizeof msg, log, factor, start, "blankMax", run.blankMax, 0.0f);
  TEST_ASSERT_TRUE_MESSAGE(run.blankMax == 0.0f, msg);
  capacityMessage(msg, sizeof msg, log, factor, start, "leftMid", run.leftMid, 0.30f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(0.30f, run.leftMid, msg);
  capacityMessage(msg, sizeof msg, log, factor, start, "worst", run.worst, 10.0f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(10.0f, run.worst, msg);
}

// A1, A2 and A4 on the real 250 mAh log: no blank once it has reported, the estimate right to
// within its own size on average after saving turns on, never more than 3x there, and never
// absurd over the whole run.
// A run with no minutes-left reading in the window fails rather than passing on empty sums.
static void check250MinutesLeft(const char *start, const CapacityRun &run) {
  char msg[200];
  capacityMessage(msg, sizeof msg, "250", "1/1", start, "leftMidCount", (float)run.leftMidCount,
                  1.0f);
  TEST_ASSERT_GREATER_THAN_MESSAGE(0, run.leftMidCount, msg);
  capacityMessage(msg, sizeof msg, "250", "1/1", start, "leftSaveCount", (float)run.leftSaveCount,
                  1.0f);
  TEST_ASSERT_GREATER_THAN_MESSAGE(0, run.leftSaveCount, msg);
  capacityMessage(msg, sizeof msg, "250", "1/1", start, "blankMax", run.blankMax, 0.0f);
  TEST_ASSERT_TRUE_MESSAGE(run.blankMax == 0.0f, msg);
  capacityMessage(msg, sizeof msg, "250", "1/1", start, "leftSave", run.leftSave, 0.75f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(0.75f, run.leftSave, msg);
  capacityMessage(msg, sizeof msg, "250", "1/1", start, "saveMax", run.saveMax, 3.0f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(3.0f, run.saveMax, msg);
  capacityMessage(msg, sizeof msg, "250", "1/1", start, "worst", run.worst, 10.0f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(10.0f, run.worst, msg);
}

// One log: B is the same battery at 1/1 from the old cell's rates; at each stretch, S starts
// from those same rates and N from a new gauge. ceiling is B's regression ceiling,
// emptyMustFire says whether this log reaches empty at all, and wifiStepMv / savingRiseMv are
// the steps this log's own replay declares. tEnd is the log's end for the 1/1 tail metrics.
static void checkCapacityChange(const char *log, const Sample *rows, int count, int wifiStepMv,
                                int savingRiseMv, int tEnd, float ceiling, bool emptyMustFire) {
  // Detection is off: stretching also stretches the device's own short dips and their distance
  // to the declared edges, which makes phantom detected loads that a real bigger battery would
  // not see. These tests isolate the learned rates.
  const CapacityStart stale = {STALE_RATES, 4, nullptr, 0, wifiStepMv, savingRiseMv,
                               true, false, false};
  const CapacityStart fresh = {nullptr, 0, nullptr, 0, wifiStepMv, savingRiseMv,
                               true, false, false};
  // 3/5 has no minutes left over the first quarter: that quarter is under 20 battery minutes on
  // every log, and minutesLeft() returns -1 before 20 min (FILTER_LEFT_MIN), so it is not required.
  const struct {
    const char *name;
    int num, den;
    bool leftEarlyRequired;
  } factors[] = {{"5/3", 5, 3, true}, {"3/5", 3, 5, false}, {"10/1", 10, 1, true}};
  char msg[200];

  CapacityRun b = runCapacity(rows, count, 1, 1, tEnd, stale);
  // Regression ceiling on the same-battery error, above today's value.
  capacityMessage(msg, sizeof msg, log, "1/1", "stale", "mean", b.mean, ceiling);
  TEST_ASSERT_TRUE_MESSAGE(b.mean <= ceiling, msg);
  // The library promises the shown percent never rises on battery.
  capacityMessage(msg, sizeof msg, log, "1/1", "stale", "rises", (float)b.rises, 0.0f);
  TEST_ASSERT_EQUAL_MESSAGE(0, b.rises, msg);
  // Low must fire, and never before the true charge is under 15 %.
  capacityMessage(msg, sizeof msg, log, "1/1", "stale", "lowTruth", b.lowTruth, 15.0f);
  TEST_ASSERT_TRUE_MESSAGE(b.lowTruth != -1 && b.lowTruth <= 15.0f, msg);
  snprintf(msg, sizeof msg, "%s 1/1 stale: lowTruth %.2f, emptyTruth %.2f", log, b.lowTruth,
           b.emptyTruth);
  TEST_MESSAGE(msg);
  // 07 and 08_5s run to empty: the same battery must reach it from the old cell's rates too.
  if (emptyMustFire) {
    snprintf(msg, sizeof msg, "%s 1/1 stale: emptyTruth %.3f, must not be -1", log, b.emptyTruth);
    TEST_ASSERT_TRUE_MESSAGE(b.emptyTruth != -1, msg);
  }
  printLeftMetrics(log, "1/1", "stale", b);
  checkOldLogMinutesLeft(log, "1/1", "stale", b);
  // The last minutes, where the cell collapses and 0.5.0 ran long: the estimate must track the
  // end at the log's own rate. 08_5s takes a looser mean and no max: saving switches on with
  // 12 minutes left there, and the load's relaxation blurs the reading.
  capacityMessage(msg, sizeof msg, log, "1/1", "stale", "tail10Count", (float)b.tail10Count, 0.0f);
  TEST_ASSERT_GREATER_THAN_MESSAGE(0, b.tail10Count, msg);
  float tail10Bound = strcmp(log, "08_5s") == 0 ? 3.0f : 2.0f;
  capacityMessage(msg, sizeof msg, log, "1/1", "stale", "tail10", b.tail10, tail10Bound);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(tail10Bound, b.tail10, msg);
  if (strcmp(log, "08_5s") != 0) {
    capacityMessage(msg, sizeof msg, log, "1/1", "stale", "tail10Max", b.tail10Max, 3.0f);
    TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(3.0f, b.tail10Max, msg);
  }

  // Empty must not cut the device off early; 1.5 points is the resolution of the reference at
  // the log end.
  float emptyBound = (b.emptyTruth > 2.0f ? b.emptyTruth : 2.0f) + 1.5f;

  for (int f = 0; f < 3; f++) {
    const char *factor = factors[f].name;
    CapacityRun s = runCapacity(rows, count, factors[f].num, factors[f].den, tEnd, stale);
    CapacityRun n = runCapacity(rows, count, factors[f].num, factors[f].den, tEnd, fresh);

    // The library promises the shown percent never rises on battery.
    capacityMessage(msg, sizeof msg, log, factor, "stale", "rises", (float)s.rises, 0.0f);
    TEST_ASSERT_EQUAL_MESSAGE(0, s.rises, msg);
    capacityMessage(msg, sizeof msg, log, factor, "fresh", "rises", (float)n.rises, 0.0f);
    TEST_ASSERT_EQUAL_MESSAGE(0, n.rises, msg);

    // Half a display step: the page shows whole percent, so below that the owner cannot tell a
    // new battery from the old one.
    float meanBound = b.mean + 0.5f;
    capacityMessage(msg, sizeof msg, log, factor, "stale", "mean", s.mean, meanBound);
    TEST_ASSERT_TRUE_MESSAGE(s.mean <= meanBound, msg);
    capacityMessage(msg, sizeof msg, log, factor, "fresh", "mean", n.mean, meanBound);
    TEST_ASSERT_TRUE_MESSAGE(n.mean <= meanBound, msg);

    // One display step over the first quarter of the charge, where a stale start would show;
    // fewer readings there, so one step rather than half.
    float earlyBound = b.early + 1.0f;
    capacityMessage(msg, sizeof msg, log, factor, "stale", "early", s.early, earlyBound);
    TEST_ASSERT_TRUE_MESSAGE(s.early <= earlyBound, msg);
    capacityMessage(msg, sizeof msg, log, factor, "fresh", "early", n.early, earlyBound);
    TEST_ASSERT_TRUE_MESSAGE(n.early <= earlyBound, msg);

    if (factors[f].leftEarlyRequired) {
      capacityMessage(msg, sizeof msg, log, "1/1", "stale", "leftEarlyCount",
                      (float)b.leftEarlyCount, 0.0f);
      TEST_ASSERT_GREATER_THAN_MESSAGE(0, b.leftEarlyCount, msg);
      capacityMessage(msg, sizeof msg, log, factor, "stale", "leftEarlyCount",
                      (float)s.leftEarlyCount, 0.0f);
      TEST_ASSERT_GREATER_THAN_MESSAGE(0, s.leftEarlyCount, msg);
      capacityMessage(msg, sizeof msg, log, factor, "fresh", "leftEarlyCount",
                      (float)n.leftEarlyCount, 0.0f);
      TEST_ASSERT_GREATER_THAN_MESSAGE(0, n.leftEarlyCount, msg);
    }
    // Minutes left is what the learned rates drive; 0.15 relative extra error (about 25 min on
    // a 3 h estimate) is the most an owner can tolerate before a charge-now-or-later decision.
    if (s.leftEarlyCount > 0 && b.leftEarlyCount > 0) {
      float leftBound = b.leftEarly + 0.15f;
      capacityMessage(msg, sizeof msg, log, factor, "stale", "leftEarly", s.leftEarly, leftBound);
      TEST_ASSERT_TRUE_MESSAGE(s.leftEarly <= leftBound, msg);
    }
    if (n.leftEarlyCount > 0 && b.leftEarlyCount > 0) {
      float leftBound = b.leftEarly + 0.15f;
      capacityMessage(msg, sizeof msg, log, factor, "fresh", "leftEarly", n.leftEarly, leftBound);
      TEST_ASSERT_TRUE_MESSAGE(n.leftEarly <= leftBound, msg);
    }

    // Known, not asserted: minutes left over the middle of the charge (see KNOWN above).
    snprintf(msg, sizeof msg, "%s %s stale: leftMid %.3f (n %d), same battery %.3f", log, factor,
             s.leftMid, s.leftMidCount, b.leftMid);
    TEST_MESSAGE(msg);
    snprintf(msg, sizeof msg, "%s %s fresh: leftMid %.3f (n %d), same battery %.3f", log, factor,
             n.leftMid, n.leftMidCount, b.leftMid);
    TEST_MESSAGE(msg);

    // Low must fire, and never before the true charge is under 15 %.
    capacityMessage(msg, sizeof msg, log, factor, "stale", "lowTruth", s.lowTruth, 15.0f);
    TEST_ASSERT_TRUE_MESSAGE(s.lowTruth != -1 && s.lowTruth <= 15.0f, msg);
    capacityMessage(msg, sizeof msg, log, factor, "fresh", "lowTruth", n.lowTruth, 15.0f);
    TEST_ASSERT_TRUE_MESSAGE(n.lowTruth != -1 && n.lowTruth <= 15.0f, msg);
    snprintf(msg, sizeof msg, "%s %s stale: lowTruth %.2f, emptyTruth %.2f", log, factor,
             s.lowTruth, s.emptyTruth);
    TEST_MESSAGE(msg);
    snprintf(msg, sizeof msg, "%s %s fresh: lowTruth %.2f, emptyTruth %.2f", log, factor,
             n.lowTruth, n.emptyTruth);
    TEST_MESSAGE(msg);

    // Empty must not cut the device off early; 1.5 points is the resolution of the reference at
    // the log end. 07 and 08_5s run to empty, so there it must fire.
    capacityMessage(msg, sizeof msg, log, factor, "stale", "emptyTruth", s.emptyTruth, emptyBound);
    TEST_ASSERT_TRUE_MESSAGE(emptyMustFire
                                 ? (s.emptyTruth != -1 && s.emptyTruth <= emptyBound)
                                 : (s.emptyTruth == -1 || s.emptyTruth <= emptyBound),
                             msg);
    capacityMessage(msg, sizeof msg, log, factor, "fresh", "emptyTruth", n.emptyTruth, emptyBound);
    TEST_ASSERT_TRUE_MESSAGE(emptyMustFire
                                 ? (n.emptyTruth != -1 && n.emptyTruth <= emptyBound)
                                 : (n.emptyTruth == -1 || n.emptyTruth <= emptyBound),
                             msg);

    // Where the old battery's rates start makes no difference the owner can see: well under one
    // display step for the mean and the early mean, 5 % of minutes left.
    float meanGap = fabsf(s.mean - n.mean);
    capacityMessage(msg, sizeof msg, log, factor, "stale-fresh", "mean gap", meanGap, 0.3f);
    TEST_ASSERT_TRUE_MESSAGE(meanGap <= 0.3f, msg);
    float earlyGap = fabsf(s.early - n.early);
    capacityMessage(msg, sizeof msg, log, factor, "stale-fresh", "early gap", earlyGap, 0.5f);
    TEST_ASSERT_TRUE_MESSAGE(earlyGap <= 0.5f, msg);
    if (s.leftEarlyCount > 0 && n.leftEarlyCount > 0) {
      float leftGap = fabsf(s.leftEarly - n.leftEarly);
      capacityMessage(msg, sizeof msg, log, factor, "stale-fresh", "leftEarly gap", leftGap,
                      0.05f);
      TEST_ASSERT_TRUE_MESSAGE(leftGap <= 0.05f, msg);
    }

    printLeftMetrics(log, factor, "stale", s);
    printLeftMetrics(log, factor, "fresh", n);
    checkOldLogMinutesLeft(log, factor, "stale", s);
    checkOldLogMinutesLeft(log, factor, "fresh", n);
  }
}

void test_capacity_change_07() {
  // 11291 s is the first row at or under LIPO_EMPTY_MV: this log ran on into brownout, under
  // firmware without an empty cut-off, so the real discharge ends there, not at the last row.
  checkCapacityChange("07", DISCHARGE_2026_12_07, DISCHARGE_2026_12_07_COUNT, 81, 27, 11291, 4.0f,
                      true);
}

void test_capacity_change_08() {
  checkCapacityChange("08", DISCHARGE_2026_12_08, DISCHARGE_2026_12_08_COUNT, 81, 27,
                      DISCHARGE_2026_12_08[DISCHARGE_2026_12_08_COUNT - 1].t, 3.0f, false);
}

void test_capacity_change_08_5s() {
  checkCapacityChange("08_5s", DISCHARGE_2026_12_08_5S, DISCHARGE_2026_12_08_5S_COUNT, 50, 22,
                      DISCHARGE_2026_12_08_5S[DISCHARGE_2026_12_08_5S_COUNT - 1].t, 4.0f, true);
}

// The first real 250 mAh discharge (data/discharge-2026-12-10-250.csv), replayed as the clip
// recorded it: asLogged, detection on, the steps learned as the clip learned them. Two starts:
// - clip: the whole state the clip had. Curve and savingRise 22 as read on 2026-12-08 (no full
//   discharge since); wifiDrop 38 from the log's first wifi reading (corrected 3963 - raw 3925),
//   as boots and a 20 min run on the new cell moved it from 50; base rate 0.77, the last printed
//   (that run moved it to a value never printed), and the load rates 0.53, -0.20, 0.23, as the
//   clip never printed them. From this start the replay showed the clip's own logged percent on
//   1644 of 1661 readings and within 1 on all (checked outside the tests: the fixture keeps no
//   percent column).
// - fresh: a new clip, the firmware's defaults: wifi 60, saving 25, default curve, no rates.
// The reference ends where the clip's own empty fired, so here empty shows it fires on that
// cut-off, not that the cell was really empty there.
//
// KNOWN, refuted by this log and not asserted (0.4.1 claimed them from stretched logs; the run
// prints them): against the 150 mAh 08_5s log at 1/1, the mean error is 6.6 / 6.8 (clip / fresh)
// against 3.8 (its 3.3 + 0.5), the first quarter 7.1 / 7.1 against 2.0 (its 1.0 + 1), and minutes
// left over the first quarter 1.50 / 1.29 relative error against 0.28 (its 0.13 + 0.15), with
// the two starts 0.21 apart against 0.05. The percent reads high, by 7 to 15 points in the middle:
// the new cell holds its voltage above the 150 mAh curve, and a new gauge on the default curve is
// as far off, so the curve causes it, not the old cell's state. Minutes left: in the first 20 min
// the cell's voltage barely moves and the base rate falls to about 0.37 %/min (true about 0.79);
// after saving turns on (6205 s, wifi off 15 s later) the saving rate learns about -1.5 %/min,
// so minutes left is -1 for 11 min and then about 3 to 7 times too long from the clip's state
// (5 to 8 from a new gauge), more in the last minutes.
void test_real_250_mah_first_discharge() {
  static const int16_t clipCurve[11] = {4048, 3898, 3797, 3685, 3601, 3549,
                                        3516, 3485, 3446, 3381, 3275};
  static const float clipRates[] = {0.77f, 0.53f, -0.20f, 0.23f};
  const CapacityStart clip = {clipRates, 4, clipCurve, 11, 38, 22, false, true, true};
  const CapacityStart fresh = {nullptr, 0, nullptr, 0, 60, 25, false, true, true};
  // The 150 mAh cell's own run, as checkCapacityChange replays it: the baseline of the bounds.
  const CapacityStart old = {STALE_RATES, 4, nullptr, 0, 50, 22, true, false, false};
  CapacityRun b = runCapacity(DISCHARGE_2026_12_08_5S, DISCHARGE_2026_12_08_5S_COUNT, 1, 1,
                              DISCHARGE_2026_12_08_5S[DISCHARGE_2026_12_08_5S_COUNT - 1].t, old);
  CapacityRun c = runCapacity(DISCHARGE_2026_12_10_250, DISCHARGE_2026_12_10_250_COUNT, 1, 1,
                              DISCHARGE_2026_12_10_250[DISCHARGE_2026_12_10_250_COUNT - 1].t, clip);
  CapacityRun n = runCapacity(DISCHARGE_2026_12_10_250, DISCHARGE_2026_12_10_250_COUNT, 1, 1,
                              DISCHARGE_2026_12_10_250[DISCHARGE_2026_12_10_250_COUNT - 1].t, fresh);
  char msg[240];
  // Empty must not cut the device off early; 1.5 points is the resolution of the reference at
  // the log end, as in checkCapacityChange.
  float emptyBound = (b.emptyTruth > 2.0f ? b.emptyTruth : 2.0f) + 1.5f;
  const struct {
    const char *name;
    const CapacityRun *run;
  } starts[] = {{"clip", &c}, {"fresh", &n}};
  for (int i = 0; i < 2; i++) {
    const char *name = starts[i].name;
    const CapacityRun &r = *starts[i].run;
    // The library promises the shown percent never rises on battery.
    capacityMessage(msg, sizeof msg, "250", "1/1", name, "rises", (float)r.rises, 0.0f);
    TEST_ASSERT_EQUAL_MESSAGE(0, r.rises, msg);
    // Low must fire, and never before the true charge is under 15 %.
    capacityMessage(msg, sizeof msg, "250", "1/1", name, "lowTruth", r.lowTruth, 15.0f);
    TEST_ASSERT_TRUE_MESSAGE(r.lowTruth != -1 && r.lowTruth <= 15.0f, msg);
    // The clip's own empty fired on this log: the replay must reach it, at the cut-off.
    capacityMessage(msg, sizeof msg, "250", "1/1", name, "emptyTruth", r.emptyTruth, emptyBound);
    TEST_ASSERT_TRUE_MESSAGE(r.emptyTruth != -1 && r.emptyTruth <= emptyBound, msg);
    // Every detected step was closed by its own return: none is open or offset at the end.
    capacityMessage(msg, sizeof msg, "250", "1/1", name, "autoOpen", (float)r.autoOpen, 0.0f);
    TEST_ASSERT_EQUAL_MESSAGE(0, r.autoOpen, msg);
    capacityMessage(msg, sizeof msg, "250", "1/1", name, "autoOffsetMv", (float)r.autoOffsetMv,
                    0.0f);
    TEST_ASSERT_EQUAL_MESSAGE(0, r.autoOffsetMv, msg);
    // Regression ceilings, not accuracy claims: above today's 6.6 / 6.8 mean and 7.1 first
    // quarter, as the 08_5s ceiling of 4.0 sits above its 3.3.
    capacityMessage(msg, sizeof msg, "250", "1/1", name, "mean ceiling", r.mean, 7.5f);
    TEST_ASSERT_TRUE_MESSAGE(r.mean <= 7.5f, msg);
    capacityMessage(msg, sizeof msg, "250", "1/1", name, "early ceiling", r.early, 8.0f);
    TEST_ASSERT_TRUE_MESSAGE(r.early <= 8.0f, msg);
    // KNOWN, refuted 0.4.1 bounds (see above): printed, not asserted.
    snprintf(msg, sizeof msg,
             "250 1/1 %s: KNOWN mean %.3f (0.4.1 bound %.3f), early %.3f (bound %.3f), "
             "leftEarly %.3f (n %d, bound %.3f), leftMid %.3f (n %d), low %.2f, empty %.2f",
             name, r.mean, b.mean + 0.5f, r.early, b.early + 1.0f, r.leftEarly, r.leftEarlyCount,
             b.leftEarly + 0.15f, r.leftMid, r.leftMidCount, r.lowTruth, r.emptyTruth);
    TEST_MESSAGE(msg);
  }
  // No reset needed for the shown percent: the clip's whole state and a new gauge differ by well
  // under one display step, the bounds checkCapacityChange uses.
  float meanGap = fabsf(c.mean - n.mean);
  capacityMessage(msg, sizeof msg, "250", "1/1", "clip-fresh", "mean gap", meanGap, 0.3f);
  TEST_ASSERT_TRUE_MESSAGE(meanGap <= 0.3f, msg);
  float earlyGap = fabsf(c.early - n.early);
  capacityMessage(msg, sizeof msg, "250", "1/1", "clip-fresh", "early gap", earlyGap, 0.5f);
  TEST_ASSERT_TRUE_MESSAGE(earlyGap <= 0.5f, msg);
  snprintf(msg, sizeof msg, "250 1/1 clip-fresh: KNOWN leftEarly gap %.3f (0.4.1 bound 0.050)",
           fabsf(c.leftEarly - n.leftEarly));
  TEST_MESSAGE(msg);
  // The minutes-left fix on the real cell: no blank once it has reported, and after saving
  // turns on no multi-fold overestimate (A1, A2 and A4).
  printLeftMetrics("250", "1/1", "clip", c);
  printLeftMetrics("250", "1/1", "fresh", n);
  check250MinutesLeft("clip", c);
  check250MinutesLeft("fresh", n);
  // The last 10 minutes, where the cell collapses: the clip's state must track the end, mean
  // and worst. A new gauge's curve is unlearned here, so its tail is printed, not bounded.
  capacityMessage(msg, sizeof msg, "250", "1/1", "clip", "tail10", c.tail10, 2.0f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(2.0f, c.tail10, msg);
  capacityMessage(msg, sizeof msg, "250", "1/1", "clip", "tail10Max", c.tail10Max, 3.0f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(3.0f, c.tail10Max, msg);
}

// Where a recorded replay starts: rates nullptr is a fresh gauge and curveMv nullptr the
// library's default curve. wifiStepMv / savingRiseMv declare the two loads' steps.
struct RecordedStart {
  const float *rates;
  int rateCount;
  const int16_t *curveMv;
  int curveCount;
  int wifiStepMv;
  int savingRiseMv;
};

// What a recorded replay leaves the gauge at: the next discharge's start.
struct RecordedEnd {
  float rates[4];  // base, the wifi load, the saving load, the auto load
  int16_t curveMv[LipoGauge::MAX_CURVE_POINTS];
  int curveCount;
  int wifiStepMv;
  int savingRiseMv;
};

// Replays rows as a clip recorded them through a gauge wired the way the firmware wires it: the
// wifi and saving loads declared with the firmware's 60 / -25 and the start's steps, boot on
// USB, then a load's setLoad on the row where it changes, before that row's reading; detection
// is left on. This is the reference harness's run(). Fills minutes, percent and corrected from
// every row (nullptr skips one), puts the first row at empty() in emptyAt (or -1) and the first
// low() row in lowAt (or -1), counts the rows replayed in replayed, and returns the end state.
static RecordedEnd replayRecorded(const Sample *rows, int count, const RecordedStart &start,
                                  int *minutes, int *percent, int *corrected, int *emptyAt,
                                  int *lowAt, int *replayed) {
  LipoGauge gauge;
  int wifi = gauge.addLoad(60);
  int saving = gauge.addLoad(-25);
  gauge.setLoadStep(wifi, start.wifiStepMv);
  gauge.setLoadStep(saving, -start.savingRiseMv);
  if (start.rateCount) gauge.setRates(start.rates, start.rateCount);
  if (start.curveCount) {
    char msg[200];
    snprintf(msg, sizeof msg, "the start curve was refused");
    TEST_ASSERT_TRUE_MESSAGE(gauge.setCurveMv(start.curveMv, start.curveCount), msg);
  }
  // Boot on USB (charged), then unplug: one USB reading like the clip's charger.
  gauge.update(0, 4800);
  bool wifiOn = false, savingOn = false;
  *emptyAt = -1;
  *lowAt = -1;
  *replayed = 0;
  for (int i = 0; i < count; i++) {
    uint32_t now = 5000 + rows[i].t * 1000;
    if ((bool)rows[i].wifi != wifiOn) {
      wifiOn = rows[i].wifi;
      gauge.setLoad(wifi, wifiOn, now);
    }
    if ((bool)rows[i].saving != savingOn) {
      savingOn = rows[i].saving;
      gauge.setLoad(saving, savingOn, now);
    }
    gauge.update(now, rows[i].raw);
    if (minutes) minutes[i] = gauge.minutesLeft();
    if (percent) percent[i] = gauge.percent();
    if (corrected) corrected[i] = gauge.correctedMv();
    if (gauge.empty() && *emptyAt < 0) *emptyAt = i;
    if (gauge.low() && *lowAt < 0) *lowAt = i;
    (*replayed)++;
  }
  RecordedEnd end;
  end.rates[0] = gauge.baseRate();
  end.rates[1] = gauge.loadRate(wifi);
  end.rates[2] = gauge.loadRate(saving);
  end.rates[3] = gauge.autoRate();
  end.curveCount = gauge.curveCount();
  for (int i = 0; i < end.curveCount; i++) end.curveMv[i] = gauge.curveMv(i);
  end.wifiStepMv = gauge.loadStep(wifi);
  end.savingRiseMv = -gauge.loadStep(saving);
  return end;
}

// The first row where minutes left blanked after it first reported and before empty (or -1).
// firstRow gets the row of the first estimate, or -1 if it never reported.
static int firstBlankRow(const int *minutes, int count, int emptyAt, int *firstRow) {
  *firstRow = -1;
  for (int i = 0; i < count; i++) {
    if (*firstRow < 0 && minutes[i] != -1) *firstRow = i;
    if (*firstRow >= 0 && (emptyAt < 0 || i < emptyAt) && minutes[i] == -1) return i;
  }
  return -1;
}

// The first row where the shown percent rose above the reading before it, or -1.
static int firstPercentRise(const int *percent, int count) {
  for (int i = 1; i < count; i++)
    if (percent[i] > percent[i - 1]) return i;
  return -1;
}

// One line of a run's last-minutes metrics, so a report shows every run.
static void printTail(const char *name, const TailAccumulator &tail) {
  printf("TAIL %s: tail10 %.2f max %.2f (n %d), tail30 %.2f (n %d)\n", name,
         tail.count10 ? tail.sum10 / tail.count10 : 0.0f, tail.max10, tail.count10,
         tail.count30 ? tail.sum30 / tail.count30 : 0.0f, tail.count30);
}

// The second real 250 mAh discharge (data/discharge-2026-12-10-250-b.csv), replayed as the clip
// recorded it. The clip started it from what the first discharge had taught it, so the run is
// chained: replay the first log from the documented state (test_real_250_mah_first_discharge)
// and start this one from its end state. The clip's own empty fired on this log's last row, so
// empty must first be true there. The reference of the last-minutes metrics is the log's own
// end: (tEnd - t) / 60, tEnd the last row.
void test_real_250_mah_second_discharge() {
  static const int16_t clipCurve[11] = {4048, 3898, 3797, 3685, 3601, 3549,
                                        3516, 3485, 3446, 3381, 3275};
  static const float clipRates[] = {0.77f, 0.53f, -0.20f, 0.23f};
  const RecordedStart first = {clipRates, 4, clipCurve, 11, 38, 22};
  const RecordedStart fresh = {nullptr, 0, nullptr, 0, 60, 25};
  const int count = DISCHARGE_2026_12_10_250_B_COUNT;
  char msg[240];
  snprintf(msg, sizeof msg, "the second discharge has %d rows, not 2386", count);
  TEST_ASSERT_EQUAL_MESSAGE(2386, count, msg);
  const int tEnd = DISCHARGE_2026_12_10_250_B[count - 1].t;
  static int minutes[DISCHARGE_2026_12_10_250_B_COUNT];
  static int percent[DISCHARGE_2026_12_10_250_B_COUNT];
  static int corrected[DISCHARGE_2026_12_10_250_B_COUNT];
  int emptyAt, lowAt, firstEmpty, firstLow, firstReplayed;
  // The chained start: the state the first log's replay leaves, as the clip had it.
  RecordedEnd learned =
      replayRecorded(DISCHARGE_2026_12_10_250, DISCHARGE_2026_12_10_250_COUNT, first, nullptr,
                     nullptr, nullptr, &firstEmpty, &firstLow, &firstReplayed);
  const RecordedStart chained = {learned.rates, 4, learned.curveMv, learned.curveCount,
                                 learned.wifiStepMv, learned.savingRiseMv};
  int replayed;
  replayRecorded(DISCHARGE_2026_12_10_250_B, count, chained, minutes, percent, corrected, &emptyAt,
                 &lowAt, &replayed);
  snprintf(msg, sizeof msg, "the replay replayed %d rows, not 2386", replayed);
  TEST_ASSERT_EQUAL_MESSAGE(2386, replayed, msg);
  // The replay's corrected voltage is the clip's logged corrected voltage on every row.
  int mismatch = -1;
  for (int i = 0; i < count; i++)
    if (corrected[i] != DISCHARGE_2026_12_10_250_B_CORRECTED[i]) {
      mismatch = i;
      break;
    }
  if (mismatch >= 0)
    snprintf(msg, sizeof msg, "corrected mV at row %d (t %u): gauge %d, log %d", mismatch,
             DISCHARGE_2026_12_10_250_B[mismatch].t, corrected[mismatch],
             DISCHARGE_2026_12_10_250_B_CORRECTED[mismatch]);
  else
    snprintf(msg, sizeof msg, "corrected mV matches the log on every row");
  TEST_ASSERT_EQUAL_MESSAGE(-1, mismatch, msg);
  // The clip's own empty fired on the last row: empty first true there, all rows replayed.
  snprintf(msg, sizeof msg, "the first empty row is %d, not the last row %d", emptyAt, count - 1);
  TEST_ASSERT_EQUAL_MESSAGE(count - 1, emptyAt, msg);
  // No blank once minutes left has reported, before empty (blankMax 0).
  int firstRow;
  int blank = firstBlankRow(minutes, count, emptyAt, &firstRow);
  snprintf(msg, sizeof msg, "minutes left blank at row %d after the first estimate at row %d",
           blank, firstRow);
  TEST_ASSERT_TRUE_MESSAGE(blank < 0, msg);
  TEST_ASSERT_TRUE_MESSAGE(firstRow >= 0, "minutes left never reported");
  int rise = firstPercentRise(percent, count);
  if (rise >= 0)
    snprintf(msg, sizeof msg, "the shown percent rose at row %d (t %u): %d after %d", rise,
             DISCHARGE_2026_12_10_250_B[rise].t, percent[rise], percent[rise - 1]);
  else
    snprintf(msg, sizeof msg, "the shown percent never rose");
  TEST_ASSERT_EQUAL_MESSAGE(-1, rise, msg);
  snprintf(msg, sizeof msg, "the low warning never fired (row %d)", lowAt);
  TEST_ASSERT_TRUE_MESSAGE(lowAt >= 0, msg);
  // The last minutes: the cell collapses there, and minutes left must track it.
  TailAccumulator tail = {};
  for (int i = 0; i < count; i++)
    addTail(tail, (tEnd - DISCHARGE_2026_12_10_250_B[i].t) / 60.0, minutes[i]);
  printTail("250-b chained", tail);
  float tail10 = tail.count10 ? tail.sum10 / tail.count10 : 0;
  float tail30 = tail.count30 ? tail.sum30 / tail.count30 : 0;
  capacityMessage(msg, sizeof msg, "250-b", "1/1", "chained", "tail10Count", (float)tail.count10,
                  0.0f);
  TEST_ASSERT_GREATER_THAN_MESSAGE(0, tail.count10, msg);
  capacityMessage(msg, sizeof msg, "250-b", "1/1", "chained", "tail10", tail10, 1.6f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(1.6f, tail10, msg);
  capacityMessage(msg, sizeof msg, "250-b", "1/1", "chained", "tail10Max", tail.max10, 2.5f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(2.5f, tail.max10, msg);
  capacityMessage(msg, sizeof msg, "250-b", "1/1", "chained", "tail30", tail30, 1.3f);
  TEST_ASSERT_LESS_OR_EQUAL_FLOAT_MESSAGE(1.3f, tail30, msg);
  // A new clip: no blank and no rise either, but its curve is unlearned here, so its tail is
  // printed, not bounded.
  static int freshMinutes[DISCHARGE_2026_12_10_250_B_COUNT];
  static int freshPercent[DISCHARGE_2026_12_10_250_B_COUNT];
  int freshEmpty, freshLow, freshReplayed;
  replayRecorded(DISCHARGE_2026_12_10_250_B, count, fresh, freshMinutes, freshPercent, nullptr,
                 &freshEmpty, &freshLow, &freshReplayed);
  blank = firstBlankRow(freshMinutes, count, freshEmpty, &firstRow);
  snprintf(msg, sizeof msg, "fresh: minutes left blank at row %d after the estimate at row %d",
           blank, firstRow);
  TEST_ASSERT_TRUE_MESSAGE(blank < 0, msg);
  TEST_ASSERT_TRUE_MESSAGE(firstRow >= 0, "fresh: minutes left never reported");
  rise = firstPercentRise(freshPercent, count);
  if (rise >= 0)
    snprintf(msg, sizeof msg, "fresh: the shown percent rose at row %d (t %u): %d after %d", rise,
             DISCHARGE_2026_12_10_250_B[rise].t, freshPercent[rise], freshPercent[rise - 1]);
  else
    snprintf(msg, sizeof msg, "fresh: the shown percent never rose");
  TEST_ASSERT_EQUAL_MESSAGE(-1, rise, msg);
  TailAccumulator freshTail = {};
  for (int i = 0; i < count; i++)
    addTail(freshTail, (tEnd - DISCHARGE_2026_12_10_250_B[i].t) / 60.0, freshMinutes[i]);
  printTail("250-b fresh", freshTail);
}

// The call a real 250 mAh log makes: the rows as the clip recorded them, a stored curve, the
// clip's own steps learned as it switches its loads, and detection on. Only the plumbing is
// claimed here; its accuracy is not.
void test_capacity_runner_accepts_a_clip_state() {
  int16_t curve[11];
  for (int i = 0; i < 11; i++) curve[i] = LIPO_DEFAULT_CURVE.mv[i];
  const CapacityStart start = {STALE_RATES, 4, curve, 11, 50, 22, false, true, true};
  CapacityRun run =
      runCapacity(DISCHARGE_2026_12_08_5S, DISCHARGE_2026_12_08_5S_COUNT, 1, 1,
                  DISCHARGE_2026_12_08_5S[DISCHARGE_2026_12_08_5S_COUNT - 1].t, start);
  char msg[200];
  // The library promises the shown percent never rises on battery.
  capacityMessage(msg, sizeof msg, "08_5s", "1/1", "clip", "rises", (float)run.rises, 0.0f);
  TEST_ASSERT_EQUAL_MESSAGE(0, run.rises, msg);
  // Low must fire, and never before the true charge is under 15 %.
  capacityMessage(msg, sizeof msg, "08_5s", "1/1", "clip", "lowTruth", run.lowTruth, 15.0f);
  TEST_ASSERT_TRUE_MESSAGE(run.lowTruth != -1 && run.lowTruth <= 15.0f, msg);
  // Every detected step was closed by its own return: none is open or offset at the end.
  capacityMessage(msg, sizeof msg, "08_5s", "1/1", "clip", "autoOpen", (float)run.autoOpen, 0.0f);
  TEST_ASSERT_EQUAL_MESSAGE(0, run.autoOpen, msg);
  capacityMessage(msg, sizeof msg, "08_5s", "1/1", "clip", "autoOffsetMv",
                  (float)run.autoOffsetMv, 0.0f);
  TEST_ASSERT_EQUAL_MESSAGE(0, run.autoOffsetMv, msg);
  printLeftMetrics("08_5s", "1/1", "clip", run);
  checkOldLogMinutesLeft("08_5s", "1/1", "clip", run);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_lipo_percent_follows_curve_with_rounding);
  RUN_TEST(test_lipo_percent_never_falls_as_voltage_rises);
  RUN_TEST(test_lipo_percent_uses_the_given_curve);
  RUN_TEST(test_lipo_empty_after_three_low_readings);
  RUN_TEST(test_lipo_empty_resets_on_a_reading_above);
  RUN_TEST(test_lipo_corrected_voltage_brings_every_load_to_normal);
  RUN_TEST(test_lipo_learn_step_moves_a_quarter_and_ignores_outliers);
  RUN_TEST(test_lipo_usb_detection);
  RUN_TEST(test_lipo_low_with_hysteresis);
  RUN_TEST(test_lipo_shown_percent_never_rises_on_battery);
  RUN_TEST(test_lipo_load_settling_window);
  RUN_TEST(test_gauge_percent_is_unknown_before_the_first_reading);
  RUN_TEST(test_gauge_shown_percent_never_rises_on_battery);
  RUN_TEST(test_gauge_holds_the_percent_while_a_load_change_settles);
  RUN_TEST(test_gauge_corrects_the_voltage_of_an_active_load);
  RUN_TEST(test_gauge_learns_a_positive_step);
  RUN_TEST(test_gauge_drops_the_window_when_two_loads_change_at_once);
  RUN_TEST(test_gauge_learns_a_negative_step);
  RUN_TEST(test_gauge_empty_after_three_low_readings);
  RUN_TEST(test_gauge_fake_low_reading_never_empties);
  RUN_TEST(test_gauge_usb_resets_the_empty_count);
  RUN_TEST(test_gauge_fake_reading_is_used_directly);
  RUN_TEST(test_gauge_restores_a_step_without_learning);
  RUN_TEST(test_gauge_load_state_is_not_a_change);
  RUN_TEST(test_gauge_adds_at_most_max_loads);
  RUN_TEST(test_gauge_set_rates_restores_before_and_after_add_load);
  RUN_TEST(test_gauge_set_rates_ignores_impossible_values);
  RUN_TEST(test_gauge_ignores_a_step_in_the_opposite_direction);
  RUN_TEST(test_gauge_a_zero_step_shrinks_either_sign);
  RUN_TEST(test_gauge_step_back_keeps_the_rates_and_the_shown_value);
  RUN_TEST(test_gauge_reads_across_the_millis_wrap);
  RUN_TEST(test_gauge_long_gap_predicts_without_learning);
  RUN_TEST(test_gauge_fake_then_real_restarts_the_averages);
  RUN_TEST(test_gauge_empty_follows_a_custom_curves_zero_point);
  RUN_TEST(test_rates_are_reported_only_when_one_moves);
  RUN_TEST(test_minutes_left_at_a_low_drain);
  RUN_TEST(test_minutes_left_after_a_declared_load_relaxes);
  RUN_TEST(test_minutes_left_without_a_drain);
  RUN_TEST(test_minutes_left_stays_in_range_at_a_tiny_drain);
  RUN_TEST(test_replay_2026_12_07_follows_the_weighted_charge);
  RUN_TEST(test_replay_2026_12_08_follows_the_weighted_charge);
  RUN_TEST(test_minutes_left_at_60_minutes_matches_the_clip);
  RUN_TEST(test_rates_are_reported_as_they_learn);
  RUN_TEST(test_auto_detects_a_load_step_and_its_return);
  RUN_TEST(test_auto_step_size_is_the_mean_of_the_jump_and_its_confirmation);
  RUN_TEST(test_auto_closes_the_closest_open_load);
  RUN_TEST(test_auto_ignores_a_spike_a_slide_and_a_small_step);
  RUN_TEST(test_auto_needs_three_previous_readings);
  RUN_TEST(test_auto_a_gap_over_15_seconds_opens_nothing);
  RUN_TEST(test_auto_threshold_and_switch);
  RUN_TEST(test_auto_a_detected_load_cannot_hide_empty);
  RUN_TEST(test_auto_a_detected_load_cannot_fake_empty);
  RUN_TEST(test_auto_learns_the_detected_loads_drain);
  RUN_TEST(test_auto_rate_ignores_a_load_that_gives_voltage_back);
  RUN_TEST(test_auto_restarts_and_drops_the_oldest);
  RUN_TEST(test_auto_finds_every_wifi_change_in_the_5s_fixture);
  RUN_TEST(test_auto_follows_the_weighted_charge_in_the_5s_fixture);
  RUN_TEST(test_auto_and_declared_loads_coexist_in_the_5s_fixture);
  RUN_TEST(test_auto_rates_restore_with_the_old_count);
  RUN_TEST(test_settle_window_skips_a_150_mv_dip);
  RUN_TEST(test_gauge_usb_restarts_the_filter);
  RUN_TEST(test_session_does_not_start_below_full_mv);
  RUN_TEST(test_session_is_discarded_on_usb);
  RUN_TEST(test_session_is_discarded_on_a_fake_reading);
  RUN_TEST(test_session_under_30_minutes_teaches_nothing);
  RUN_TEST(test_a_long_session_decimates_and_still_learns);
  RUN_TEST(test_session_decimation_keeps_the_curve_learning_exact);
  RUN_TEST(test_session_decimation_keeps_every_minute);
  RUN_TEST(test_curve_learning_has_all_eight_loads_on);
  RUN_TEST(test_curve_learning_integrates_the_detected_loads_rate);
  RUN_TEST(test_curve_learning_moves_a_point_exactly_a_quarter);
  RUN_TEST(test_curve_learning_window_stops_at_two_points);
  RUN_TEST(test_curve_learning_converges_from_a_wrong_curve);
  RUN_TEST(test_curve_learning_leaves_the_default_curve_alone);
  RUN_TEST(test_a_crossing_curve_adjustment_is_discarded);
  RUN_TEST(test_set_curve_mv_round_trips_and_rejects_bad_curves);
  RUN_TEST(test_invalid_curves_fall_back_to_the_default);
  RUN_TEST(test_stretch_reader_ends_on_the_last_row);
  RUN_TEST(test_stretch_reader_keeps_a_big_jump_a_step);
  RUN_TEST(test_capacity_change_07);
  RUN_TEST(test_capacity_change_08);
  RUN_TEST(test_capacity_change_08_5s);
  RUN_TEST(test_capacity_runner_accepts_a_clip_state);
  RUN_TEST(test_real_250_mah_first_discharge);
  RUN_TEST(test_real_250_mah_second_discharge);
  return UNITY_END();
}
