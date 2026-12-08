# LipoGauge

Battery percentage of a single-cell LiPo from its voltage alone: no current sensor, no
fuel-gauge chip. A small Kalman filter carries the charge and a drain rate for the base load
and for each load of the device, corrects the voltage for the loads, learns each load's step
and drain per device, skips the voltage while a load settles, gives minutes left, never lets
the shown percentage rise on battery, and detects an empty cell. After each full discharge it
moves its voltage curve toward the battery's own. Pure C++11 with no Arduino dependency: the
app reads the ADC, sets the loads and stores what the gauge learns.

**It is not a fuel gauge.** There is no current measurement: the estimate comes from voltage
and time, so it is only as good as the curve and the learned rates. If your board has a
MAX17048 or another fuel-gauge chip, use it instead: it measures charge directly and needs no
curve, no learning and no settling. LipoGauge is for boards that expose the battery only
through an ADC divider.

## Install

- Arduino IDE: Library Manager, search for **LipoGauge**, Install (once published).
- PlatformIO: `lib_deps = freeleex/LipoGauge` (once published). For a local checkout:
  `lib_deps = symlink://../LipoGauge`.
- Manual: copy this directory to `~/Arduino/libraries/LipoGauge`.

## Quick start

The full sketch is [`examples/ESP32Basic/ESP32Basic.ino`](examples/ESP32Basic/ESP32Basic.ino):
battery on an ADC pin through a 1:2 divider, one optional load, one reading every 5 s.

```cpp
#include <LipoGauge.h>
#include <Preferences.h>

Preferences prefs;
LipoGauge gauge;
int radioLoad;
bool radioOn = false;

void onStepLearned(int id, int stepMv) {
  if (id == radioLoad) prefs.putInt("radioStep", stepMv);
}
void onRatesLearned(const float *rates, int count) {
  prefs.putBytes("rates", rates, count * sizeof(float));
}
void onCurveLearned(const int16_t *mv, int count) {
  prefs.putBytes("curve", mv, count * sizeof(int16_t));
}

void setup() {
  Serial.begin(115200);
  pinMode(0, INPUT_PULLUP);  // BOOT on a DevKitC: hold for the radio load
  prefs.begin("lipogauge", false);

  // Restore in this order: loads, steps, rates, curve, then the callbacks.
  radioLoad = gauge.addLoad(60);  // +60 mV: the radio lowers the voltage
  gauge.setLoadStep(radioLoad, prefs.getInt("radioStep", 60));

  size_t n = prefs.getBytesLength("rates");
  float rates[LipoGauge::MAX_STATE];
  if (n > 0 && n <= sizeof(rates) && prefs.getBytes("rates", rates, n) == n) {
    gauge.setRates(rates, (int)(n / sizeof(float)));
  }
  n = prefs.getBytesLength("curve");
  int16_t curve[LipoGauge::MAX_CURVE_POINTS];
  if (n > 0 && n <= sizeof(curve) && prefs.getBytes("curve", curve, n) == n) {
    gauge.setCurveMv(curve, (int)(n / sizeof(int16_t)));
  }

  gauge.onLearned(onStepLearned);
  gauge.onRatesLearned(onRatesLearned);
  gauge.onCurveLearned(onCurveLearned);
}

void loop() {
  static uint32_t lastRead = 0;
  uint32_t now = millis();
  if (now - lastRead < 5000) return;
  lastRead = now;

  bool on = digitalRead(0) == LOW;
  if (on != radioOn) {
    radioOn = on;
    gauge.setLoad(radioLoad, radioOn, now);
  }
  gauge.update(now, readBatteryMv());  // battery mV, divider already undone

  Serial.printf("%d%%, %s, %d min left\n", gauge.percent(),
                gauge.charging() ? "charging" : "on battery", gauge.minutesLeft());
  if (gauge.empty()) esp_deep_sleep_start();
}
```

`readBatteryMv()` averages `analogReadMilliVolts()` and multiplies by the divider; the example
shows a 1:2 divider and 16 samples. Call `setLoad()` only when a load changes, and
`setLoadState()` before the first reading for a load that is already on at boot, so boot is not
learned as a step.

## Persistence

The library stores nothing itself; the app keeps what it learns. At boot, in this order:

1. `Preferences::begin()` (or your own storage).
2. `addLoad()` for every load, always in the same order: an id is its position.
3. `setLoadStep()` with each stored step (an `int`, in mV).
4. `setRates()` with the stored floats: the base rate, then one per load, in %/min.
5. `setCurveMv()` with the stored voltages, 100 % first, as `int16_t`.
6. Register `onLearned()`, `onRatesLearned()` and `onCurveLearned()` before the first
   `update()`.

Save the step the callback reports, `count * sizeof(float)` bytes from `onRatesLearned`, and
`count * sizeof(int16_t)` bytes from `onCurveLearned`. Both `setRates()` and `setCurveMv()`
validate what comes back: non-finite or absurd rates are ignored, a wrong curve count or one
that is not strictly decreasing is refused. The percentage needs no saving; it is measured
again from the first reading.

## How it works

**Curve.** `LIPO_DEFAULT_CURVE` is 11 points measured on a WibelClip (150 mAh LiPo, screen on),
100 % down to 0 % at 3275 mV. `lipoPercent()` interpolates and rounds to whole percent. A custom
`LipoGaugeCurve` is copied into the gauge and validated: 2 to 16 points, voltages strictly
decreasing, percentages starting at 100 and ending at 0; an invalid curve falls back to the
default.

**Load correction and learning.** The corrected voltage is the raw reading plus the step of
every active load. A step is positive when the load lowers the voltage (wifi: +60 mV) and
negative when it gives voltage back (saving: -25 mV). A change restarts the raw average and
opens a learn window; after 30 s the average before and after the change gives the step, and
the stored value moves a quarter of the way to it, keeping its sign. Two loads changing at the
same instant are not learned. The step is one value per load, even though a load's drop grows
near empty.

**Kalman filter.** The state is the charge in % plus a base drain and one drain per load, in
%/min. Every reading predicts the charge with the active rates, then measures it against the
curve's percentage weighted by the curve's local slope: 15 mV of noise costs little charge on
a steep segment, so the voltage is trusted there and time where the curve is flat. The shown
percentage never rises on battery. After USB or a fake reading the filter restarts from the
next battery reading and keeps the learned rates. A gap over 10 minutes predicts only; a gap
over an hour also resets the charge covariance.

**Settle window.** For 60 s after a load change only time counts, so a wifi dip does not reach
the screen. After the window the voltage is used again.

**Empty.** Three real battery readings in a row at or below the curve's 0 % point declare
`empty()`. USB and fake readings reset the count.

**Self-adjusting curve.** A full discharge (charged, then unplugged at or above `fullMv`,
4000 mV by default) is recorded once a battery minute. USB, a fake reading or a run under 30
battery minutes discards it. The 384-sample buffer halves its detail when full, keeping every
recorded minute; at empty each point above 0 % moves a quarter of the way to the average
corrected voltage of the samples within 2 points of it. The 0 % point stays put, and a curve
that would no longer be strictly decreasing is dropped whole.

## Accuracy

Replays of the two discharges that produced the default curve, with the clip's steps fixed at
+81 mV (wifi) and -27 mV (saving):

- 2026-12-07: mean absolute error 3.9 points, max 7.3, biggest jump 2; empty at row 188,
  before the log runs down to its 2.94 V brown-out.
- 2026-12-08: mean 2.6, max 8.1, biggest jump 2; never declares empty (only the last line,
  3300 mV in saving, corrects to the 0 % point; empty needs three readings in a row, which the
  clip saw at its 5-s rate but a 1-minute log can't show). At minute 60, `minutesLeft()` says 56
  against the 50 weighted minutes the clip still ran.

The reference is **not** a coulomb count: each minute is weighted by assumed state weights
(normal 1, saving 0.52, wifi 1.5) and normalised to 0 % at the end. The 0.52 is the factor that
makes both discharges hold the same capacity. Read these numbers as regression evidence for the
filter, not as accuracy against a current meter.

From a curve deliberately 60 mV too high, six full-discharge replays move the curve to a mean
distance of 21.2 mV from the default and the weighted mean error from 8.63 to 3.00 points,
against 2.63 with the default curve.

## Limitations

- One LiPo or Li-ion cell with a 4.2 V full charge. Not a pack, and not another chemistry.
- Each load's step is learned as a single value, but it grows near empty (the wifi drop is
  larger at low charge).
- The default curve was measured on one 150 mAh cell on WibelClip. Another cell or board
  should pass its own curve; a full discharge then moves it toward the real battery.
- Voltage-only: in the flat part of the curve (roughly 50-30 %) the estimate leans on time and
  the learned rate, so a wrong rate still moves the percentage there.
- A load used for only a few minutes leaves a rough drain rate until it has been on longer.

## Data

`data/` holds the two full discharges that produced the default curve, normalised to
`t_s,raw_mv,saving,wifi`, one line a minute; `saving` and `wifi` are 1 while that state is on.
`tools/discharge_header.py` regenerates `test/test_lipogauge/discharges.h` from them, and the
native test replays both through the gauge.

## Tests and development

`platformio.ini` has a `native` environment for the host tests and an `esp32` environment
(espressif32 6.9.0, ESP32-S3 DevKitC) used to compile the examples.

```sh
pio test -e native
python3 -m unittest discover -s tools -p 'test_*.py'
```

Compile the examples for an ESP32-S3 without touching hardware (compile only):

```sh
pio ci examples/ESP32Basic/ESP32Basic.ino --lib=. --board=esp32-s3-devkitc-1 \
    --project-option="platform=espressif32@6.9.0"
pio ci examples/CustomCurve/CustomCurve.ino --lib=. --board=esp32-s3-devkitc-1 \
    --project-option="platform=espressif32@6.9.0"
```

The native suite is 57 tests: curve maths, load learning, the filter, persistence, the
self-adjusting curve and the two discharge replays. The CI workflow runs them, compiles both
examples, and runs `arduino-lint --library-manager submit --compliance strict`.

## Licence

MIT, Copyright (c) 2026 Alex Maza. See [LICENSE](LICENSE).
