# LipoGauge

A battery percentage you can trust, for boards that only measure the battery's voltage.

Most ESP32 and Arduino boards with a LiPo read the battery through a voltage divider, and most
code turns that voltage into a percentage with a generic table. That table is for a battery at
rest. Under load the voltage sags, so the device shows 15 % while it still has 80 %, jumps when
the wifi turns on and climbs back when it turns off.

LipoGauge fixes that in software, with no extra hardware:

- **Corrects for what the device is doing.** It finds loads from the voltage itself, so a load
  the app never declares is still added back. There is nothing to declare to get started.
- **Takes an optional hint.** Declaring a load is for a small or slow one (a dimmer backlight,
  under the 20 mV detection threshold) or one the app wants learned by name: the gauge learns
  its step and drain per device.
- **Learns your battery.** After each full discharge, the voltage curve moves toward this
  battery's own.
- **Steady numbers.** A small Kalman filter blends voltage and time: the percentage falls
  smoothly, never rises on battery, and gives **minutes left**.
- **Knows when it's empty**, so the device can shut down cleanly instead of browning out.

Pure C++11, no Arduino dependency: your code reads the ADC and saves what the gauge learns.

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
battery on an ADC pin through a 1:2 divider, loads detected automatically, one reading every
5 s. Nothing has to be declared to get started.

```cpp
#include <LipoGauge.h>
#include <Preferences.h>

Preferences prefs;
LipoGauge gauge;

void onRatesLearned(const float *rates, int count) {
  prefs.putBytes("rates", rates, count * sizeof(float));
}
void onCurveLearned(const int16_t *mv, int count) {
  prefs.putBytes("curve", mv, count * sizeof(int16_t));
}

void setup() {
  Serial.begin(115200);
  prefs.begin("lipogauge", false);

  // Restore what the gauge learned: the base rate, then the detected loads' rate last, then
  // the curve, then the callbacks.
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

  gauge.onRatesLearned(onRatesLearned);
  gauge.onCurveLearned(onCurveLearned);
}

void loop() {
  static uint32_t lastRead = 0;
  uint32_t now = millis();
  if (now - lastRead < 5000) return;
  lastRead = now;

  gauge.update(now, readBatteryMv());  // the loads are already in the voltage
  Serial.printf("%d%%, %s, %d min left\n", gauge.percent(),
                gauge.charging() ? "charging" : "on battery", gauge.minutesLeft());
  if (gauge.empty()) esp_deep_sleep_start();
}
```

Declaring a load is optional: a hint for a small or slow one (a dimmer backlight whose dip is
under the 20 mV threshold) or one the app wants learned by name. Give it an id before
`setRates()`, so stored rates land in its slot, and tell the gauge only when it changes:

```cpp
int backlight = gauge.addLoad(20);          // in setup(), before setRates()
gauge.setLoadStep(backlight, storedStep);   // what was learned, in mV
// in loop(), when the state changes:
gauge.setLoad(backlight, backlightOn, now);
```

Detection still covers everything else, and a declared change near a detected step takes that
step back so the two do not double. Call `setLoadState(id, on)` before the first reading for a
declared load that is already on at boot, so power-up is not learned as a change.

`readBatteryMv()` averages `analogReadMilliVolts()` and multiplies by the divider; the example
shows a 1:2 divider and 16 samples. `percent()` is -1 before the first reading, `low()` is
hysteretic (15 % down, 18 % up, never on USB), and `minutesLeft()` is -1 until 20 battery
minutes, on USB, or when there is no measurable drain (under 0.005 %/min). Since 0.5.0 a low drain
is not blank: the drain it divides by is at least half the run's average drain. `setFake(mv)` /
`clearFake()` override the
reading for development: a fake is already corrected and is never learned from or counted as
empty. `correctedMv()` is there for a discharge log; `baseRate()`, `loadRate()` and `autoRate()`
report the learned drains.

## Persistence

The library stores nothing itself; the app keeps what it learns. At boot, in this order:

1. `Preferences::begin()` (or your own storage).
2. `addLoad()` for each declared load (none is fine), always in the same order: an id is its
   position.
3. `setLoadStep()` with each stored step (an `int`, in mV).
4. `setRates()` with the stored floats: the base rate, then one per declared load, then the
   detected loads' rate last, in %/min.
5. `setCurveMv()` with the stored voltages, 100 % first, as `int16_t`.
6. Register `onLearned()`, `onRatesLearned()` and `onCurveLearned()` before the first
   `update()`.

Save the step the callback reports, `count * sizeof(float)` bytes from `onRatesLearned`, and
`count * sizeof(int16_t)` bytes from `onCurveLearned`. Both `setRates()` and `setCurveMv()`
validate what comes back: non-finite or absurd rates are ignored, a wrong curve count or one
that is not strictly decreasing is refused. A rate array stored before 0.4 (base and the
declared loads, without the detected slot) restores the same way; the new slot starts at 0.
The detected slot is last, so adding a declared load in a later firmware shifts it: store the
declared load count with the rates and rebuild the array when it changes, or the old detected
rate lands in the new load's slot. The percentage needs no saving; it is measured again from
the first reading.

## How it works

**Curve.** `LIPO_DEFAULT_CURVE` is 11 points measured on a WibelClip (150 mAh LiPo, screen on),
100 % down to 0 % at 3275 mV. `lipoPercent()` interpolates and rounds to whole percent. A custom
`LipoGaugeCurve` is copied into the gauge and validated: 2 to 16 points, voltages strictly
decreasing, percentages starting at 100 and ending at 0; an invalid curve falls back to the
default.

**Load correction and learning.** The corrected voltage is the raw reading plus the step of
every active declared load and the offset of every detected one. A declared step is positive
when the load lowers the voltage (wifi: +60 mV) and negative when it gives voltage back
(saving: -25 mV). A declared change restarts the raw average and opens a learn window; after
30 s the average before and after the change gives the step, and the stored value moves a
quarter of the way to it, keeping its sign. Two declared loads changing at the same instant
are not learned. The step is one value per load, even though a load's drop grows near empty.

**Automatic load detection.** A load does not have to be declared: the voltage shows it when
it switches. A jump of at least the `setAutoStepMv()` threshold (20 mV by default) between two
readings is a step when the next reading holds at least 60 % of it in the same direction; the
gauge measures its size against the three readings before it and adds the step back to every
later reading until a step the other way closes the closest open load, within 40 % of its size.
The readings around the step must be at most 15 s apart (`LIPO_AUTO_MAX_GAP_MS`): with the
app's 5 s reading they always are, but a pause or a sleep longer than that starts the
detector's history over, with the open loads left as they were. A one-minute discharge log
therefore shows no detected steps at all. Up to 8 loads stay open; a ninth drops the oldest.
`autoOffsetMv()` and `autoOpenCount()` report them.

A detected step adds one drain rate slot, last in `setRates()` and `onRatesLearned()`, active
while a detected load is drawing current: a positive offset, a load that lowers the voltage. An
entry the other way (a dimmed screen, saving mode) gives voltage back and adds nothing to the
drain. A declared load that changes within 10 s of a detected step takes the step back, because
the declared load's own step already corrects it. USB, a fake reading or a gap over an hour
clears the open loads and the readings they were measured from.

**Kalman filter.** The state is the charge in % plus a drain in %/min: a base rate, one rate
per declared load and one for the detected loads, added while the load is on (so saving's rate
is negative; the detected one only while a detected load is drawing current). After each
measurement a load's rate (declared or detected) is kept at or above minus half the base rate: the
voltage a cell gives back after a load change cannot be learned as a negative drain that cancels
the real one. Half because the clip's lowest-drain state, saving, draws 0.52 of its base drain in
the logs. `minutesLeft()` divides the charge by the drain now, but by at least half the run's
average drain since the last unplug or restart, for the same reason. Below 10 % it counts the
last of the charge as the square of the share left, which is how the real discharges ran out.
Every reading
predicts the charge with the active rates, then measures it against the curve's percentage
weighted by the curve's local slope: 15 mV of noise costs little charge on a steep segment, so
the voltage is trusted there and time where the curve is flat. The shown percentage never
rises on battery. After USB or a fake reading the filter restarts from the next battery reading
and keeps the learned rates. A gap over 10 minutes predicts only; a gap over an hour also
resets the charge covariance. The rates are reported to the app at most every 10 battery
minutes and only when one moved by more than 5 %.

**Settle window.** For 60 s after a declared load change only time counts, so a wifi dip does
not reach the screen. A detected step does not open one: its size is measured against the
readings before it and added back from the next reading, 5 s later, so the reading that made the
jump is still the raw voltage and no holding of the percentage follows.

**Empty.** Three real battery readings in a row at or below the curve's 0 % point declare
`empty()`. The voltage checked is the cell's own: the raw reading with the declared loads added
back, without any detected offset, so a detected load drawing current can neither hide empty
nor fake it. USB and fake readings reset the count.

**Self-adjusting curve.** A full discharge (charged, then unplugged at or above `fullMv`,
4000 mV by default) is recorded once a battery minute. The recording also notes whether a
detected load was drawing current, so its rate is integrated like a declared load's. USB, a
fake reading or a run under 30 battery minutes discards it. The 384-sample buffer halves its
detail when full, keeping every recorded minute; at empty each point above 0 % moves a quarter
of the way to the average corrected voltage of the samples within 2 points of it. The 0 % point
stays put, and a curve that would no longer be strictly decreasing is dropped whole.

## Accuracy

Replays of the two one-minute discharges that produced the default curve, with the clip's
steps fixed at +81 mV (wifi) and -27 mV (saving):

- 2026-12-07: mean absolute error 3.9 points, max 7.3, biggest jump 2; empty at row 188,
  before the log runs down to its 2.94 V brown-out.
- 2026-12-08: mean 2.6, max 8.1, biggest jump 2; never declares empty (only the last line,
  3300 mV in saving, corrects to the 0 % point; empty needs three readings in a row, which the
  clip saw at its 5-s rate but a 1-minute log can't show). At minute 60, `minutesLeft()` says 56
  against the 50 weighted minutes the clip still ran.

The 2026-12-08 5 s log (1,483 readings, about 2 h) shows that the voltage alone finds all four
wifi pulses at the reading they switch; the single -110 mV spike near minute 40 is rejected,
and the real 15 s dip at minute 111.1 (not wifi) is the only other pair of events. No load is
left open at the end. Against the shared weighted reference, sampled once a minute:

| run | mean | max | biggest minute jump |
| --- | ---: | ---: | ---: |
| detected loads only | 3.0 | 7.6 | 2 |
| declared wifi/saving only | 3.4 | 9.5 | 2 |
| no correction | 4.0 | 9.5 | 4 |

With the declared loads on too, no detected step is applied at a wifi change and the result is
the declared run (mean 3.4, max 9.5).

The reference is **not** a coulomb count: each minute is weighted by assumed state weights
(normal 1, saving 0.52, wifi 1.5) and normalised to 0 % at the end. The 0.52 is the factor that
makes both one-minute discharges hold the same capacity. Read these numbers as regression
evidence for the filter, not as accuracy against a current meter.

From a curve deliberately 60 mV too high, six full-discharge replays move the curve to a mean
distance of 21.2 mV from the default and the weighted mean error from 8.63 to 3.00 points,
against 2.63 with the default curve.

### Another battery

In replays of the logs stretched to another capacity, swapping the cell needs no reset or setting
for the shown percentage, the low warning and empty. The shown percentage follows the voltage; the
learned drain rates mostly drive `minutesLeft()`, and every power-on and unplug gives them back
their starting uncertainty, so the first discharge re-learns them. The capacity tests replay the
three logs stretched in time (5/3 for 150 to 250 mAh, 3/5 and 10x), from old-cell rates (the
150 mAh clip's base rate of 0.77 %/min, with chosen non-default load rates, as the clip's were
not recorded) and from a new gauge: the mean error stays within half a point of the same
battery's, the two starts agree within 0.3 points, the low warning never fires above 15 % true
charge, and empty fires at most 1.5 points of true charge earlier than on the same battery,
counting the same battery's as at least 2 %. Over the first quarter of the charge `minutesLeft()`
stays within 0.15 relative error of the same battery's at 5/3 and 10x, from both starts.

`minutesLeft()` in the middle of the charge is asserted since 0.5.0: at most 0.30 relative error on
every stretched run and start the tests replay. Measured: on the 5 s log 0.16 and 0.18 at 5/3 (old
rates and new gauge), 0.21 and 0.24 at 3/5, 0.18 and 0.19 at 10x, against 0.17 to 0.20 on the same
battery; on the other two logs at most 0.16. In 0.4.1 the 5 s log at 5/3 read 0.56 and 0.47: the
drain rates learned the voltage that comes back for about ten minutes after saving mode turns on
as a negative drain. 0.5.0 bounds a load's rate at minus half the base rate and makes
`minutesLeft()` divide by at least half the run's average drain, so it is never blank once it has
started and, in these replays, never more than 5 times the true minutes while at least 10 true
minutes are left.

Not covered by the stretched logs: a stretched log is the same cell discharging slower, with the
150 mAh cell's load steps and curve.

The first real discharge of a new 250 mAh cell on the clip (2026-12-10, 138.6 min, every 5 s,
ending on the clip's own empty) refutes part of that. Replayed as recorded, from the state the
clip had and from a new gauge:

- The shown percentage reads high, by 7 to 15 points in the middle of the charge: mean error
  6.5 and 6.6 points (7.1 over the first quarter), against 3.3 (1.0) on the 150 mAh cell, so the
  half-point claim above does not hold for a real new cell. A new gauge with the default curve is
  as far off, so the cause is the curve: the new cell holds its voltage higher. The curve the
  clip learned after this discharge brings the replay's mean to 4.8; whether more discharges
  close the rest is open.
- No reset is needed: the clip's own state and a new gauge agree within 0.2 points (mean and
  first quarter).
- The low warning fired at 14.9 % true charge from the clip's state (9.3 % from a new gauge),
  just under the 15 % bound. Empty fired on the cut-off the reference ends at, which says nothing
  about charge left in the cell beyond it.
- `minutesLeft()` is far off on this cell over the first quarter: 1.50 and 1.30 relative error
  (too long; the base rate learns 0.37 %/min while the voltage barely moves), against 0.13 on the
  150 mAh cell, and the two starts differ by 0.20; in the middle of the charge 0.66 and 0.55. The
  cause is the curve, as for the percentage; 0.5.0 does not change it. After saving mode turns on,
  0.4.1 showed nothing for 11 minutes and then 3 to 7 times the true minutes (5 to 8 from a new
  gauge). 0.5.0 shows a value throughout: on average 0.39 relative error from the clip's state and
  0.62 from a new gauge, at most 1.9 and 2.4 times the true minutes while at least 10 are left.
  The test asserts at most 0.75 on average and 3 times; the 0.75 was set after measuring.
- The load steps are smaller on this cell (wifi about 20 to 30 mV in the middle of the charge,
  against 29 to 54 on the 150 mAh cell); the clip learned them as it went (wifi 38 to 41 mV).
- It gave 1.23 times the 150 mAh cell's weighted run time, not 5/3, at a similar load.

The test `test_real_250_mah_first_discharge` asserts what holds (never rises, low under 15 %,
empty on the cut-off, the two starts within 0.3 and 0.5 points, detected steps closed) with
regression ceilings on the error (7.5 mean, 8.0 first quarter) that are not accuracy claims,
and prints the refuted bounds on every run.

## Limitations

- One LiPo or Li-ion cell with a 4.2 V full charge. Not a pack, and not another chemistry.
- Each load's step is learned as a single value, but it grows near empty (the wifi drop is
  larger at low charge).
- The default curve was measured on one 150 mAh cell on WibelClip. Another cell or board
  should pass its own curve; a full discharge then moves it toward the real battery.
- Voltage-only: in the flat part of the curve (roughly 50-30 %) the estimate leans on time and
  the learned rate, so a wrong rate still moves the percentage there.
- A load used for only a few minutes leaves a rough drain rate until it has been on longer.
- A detected step under 20 mV is not seen and is better declared; two loads that switch in the
  same reading look like one step; a load that ramps over several readings is not a step.
- Detection needs the readings around a step at most 15 s apart, so read the battery at a
  steady rate. A load that switches off during a long pause stays open (its offset keeps
  reading high) until USB, a fake reading or a gap over an hour; or call `setAutoLoads(false)`
  and declare the loads.
- The low warning fires after the true charge is under 15 % in every replay: at 12.8, 9.1 and
  5.7 % left on the same battery, and at 12.8, 6.6 to 9.0 and 5.8 % on the logs stretched to
  250 mAh. On the 08 log at 5/3 the old cell's rates make it fire 2.4 points later than a new
  gauge. On the real 250 mAh discharge it fires at 14.9 % from the clip's state, 0.1 under the
  bound, and at 8.7 % from a new gauge. The reference is normalised to each log's end.

## Data

`data/` holds the two one-minute full discharges that produced the default curve, a third
full discharge of 2026-12-08 at one line per 5 s reading, and the first full discharge of a new
250 mAh cell (2026-12-10, every 5 s), normalised to `t_s,raw_mv,saving,wifi`; `saving` and
`wifi` are 1 while that state is on. The second full discharge of that cell (2026-12-10, every
5 s) adds the clip's logged corrected voltage as a fifth column. The fine 08 log is not the one-minute 08 discharge: it is
the third full discharge of that day, four wifi pulses, ending at 3293 mV before the clip's
empty. `tools/discharge_header.py` regenerates `test/test_lipogauge/discharges.h` from them,
and the native test replays all five through the gauge.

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

The native suite is 80 tests: curve maths, load learning, automatic detection, the filter,
persistence, the self-adjusting curve and the three discharge replays. The CI workflow runs
them, compiles both examples, and runs `arduino-lint --library-manager submit --compliance
strict`.

## Licence

MIT, Copyright (c) 2026 Alex Maza. See [LICENSE](LICENSE).
