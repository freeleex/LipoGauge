# Changelog

## 0.5.1 - 2026-12-11

- **Behaviour change:** `minutesLeft()` counts the last 10 % of the charge as the square of the share left. That is the cell's collapse: the curve's straight last segment holds charge the cell gives up faster as it empties, and the real discharges ran out in about that square. On the real 250 mAh cell's second full discharge, replayed from the state the first one left, the last 10 minutes average 1.46 times the true minutes (0.5.0: 2.94) and at most 2.12 (7.00), and 10 to 30 minutes out 1.13 (1.24); on the first discharge from the clip's state 1.76 and 2.22 (3.12 and 6.89); on the 150 mAh logs 0.81, 1.20 and 2.29 (1.62, 1.93 and 3.00). The shown percentage, low warning and empty are unchanged.
- The second real full discharge of the 250 mAh cell (2026-12-10, every 5 s, the clip's own empty on the last row) is a fixture and a test. It chains the first discharge's replay end state into the new log, checks the corrected voltage against the clip's own logged value on all 2386 rows, that empty first fires on the last row, and the last-minutes bounds above. A new gauge on the same log is replayed and printed, not bounded: its curve is unlearned.
- `tools/discharge_header.py` emits a `<NAME>_CORRECTED` array for a fixture with a fifth (corrected mV) column; four-column fixtures produce the same header as before.

## 0.5.0 - 2026-12-10

- **Behaviour change:** `minutesLeft()` is no longer -1 for a low drain. It is -1 only on USB, in the first 20 battery minutes, or when there is no measurable drain (under 0.005 %/min, where the result would not fit a 16-bit int); the old fixed 0.05 %/min floor is gone. It divides the charge by the drain now, but by at least half the run's average drain since the last unplug or restart.
- A load's learned rate (declared or detected) is kept at or above minus half the base rate after each measurement, so the voltage a cell gives back after a load change (saving mode turning on) is not learned as a negative drain. Half: the clip's saving state draws 0.52 of its base drain in the logs. No API change; stored rates restore as before.
- On the replays (three logs, stretched and not, from old rates and from a new gauge, and the real 250 mAh discharge) `minutesLeft()` is never blank once it has started (0.4.1: up to 363 run minutes on the 1-minute log at 10x, 11 minutes on the 250 mAh cell after saving turns on), mid-charge relative error is at most 0.30 on every stretched run (0.4.1: up to 0.56), and on the 250 mAh cell after saving turns on it averages 0.39 (clip's state) and 0.62 (new gauge), at most 1.9 and 2.4 times the true minutes while at least 10 are left (0.4.1: 2.10 and 3.76, up to 4.2 and 6.6 times). The 0.75 bound on that average was set after measuring. Over the whole run, while at least 10 true minutes are left, a value can still read up to 4.8 times the true minutes (5 s log at 10x); in the last minutes the ratio can be far larger while the minutes themselves are few; the test bounds it at 10 as a sanity guard, not an accuracy claim. The 250 mAh cell's first-quarter error (1.50 and 1.30) and mid-charge error (0.66 and 0.55) come from its curve and are not changed.
- Shown percentage, low warning and empty on the same replays: the mean error moves by at most 0.08 point on the old logs (mostly down) and drops on the 250 mAh cell (6.64 -> 6.53 and 6.76 -> 6.61); empty is unchanged; the low warning is unchanged except on the 250 mAh cell from a new gauge (8.7 -> 9.3 % true charge), on the 1-minute 08 log at 5/3 from old rates (6.6 -> 7.1 %) and at 10x from both starts (7.0 -> 7.1 %), all still under 15 %.
- The first real discharge of a new 250 mAh cell (2026-12-10) is a fixture and a test. It confirms that a new cell needs no reset (the clip's state and a new gauge agree within 0.2 points), that the shown percentage never rises, that the low warning fires under 15 % true charge (14.9 % from the clip's state) and that empty fires on the cut-off. It refutes two 0.4.1 claims from the stretched logs: the shown percentage is 6.6 points off on average (7.1 over the first quarter) against the 150 mAh cell's 3.3 (1.0), reading high because the new cell's curve differs; and `minutesLeft()` over the first quarter is 1.50 relative error, against 0.13, with the two starts 0.21 apart. After saving mode turns on, `minutesLeft()` shows nothing for 11 minutes and then about 3 to 7 times the true minutes from the clip's state (5 to 8 from a new gauge), more in the last minutes. Recorded with the 0.4.1 code, before the changes above.

## 0.4.1 - 2026-12-09

- Capacity-change replay tests: the three logs stretched to 5/3, 3/5 and 10 times their length, started from old-cell rates (the 150 mAh clip's base rate with chosen load rates, as the clip's were not recorded) and from a new gauge, against the weighted reference. In these stretched replays a battery of another capacity needs no reset of the learned drain rates for the shown percentage, the low warning and empty. `minutesLeft()` in the middle of the charge is not covered: on the 5 s log at 5/3 its relative error is 0.56 from the old rates and 0.47 from a new gauge, against 0.31 on the same battery, so there the old rates add 0.10. Recorded in the tests and README, not asserted. Load steps and the curve of a new cell stay open until a real discharge of it is added (recipe in the tests).
- No change to the library code.

## 0.4.0 - 2026-12-09

- Loads are detected automatically from the voltage: a step of at least 20 mV between readings at most 15 s apart is added back until it returns, and the detected loads get their own learned drain rate. Declaring a load is now an optional hint for a small or slow one.
- Empty is checked on the cell's own voltage, without the detected offsets, so a detected load can neither hide nor fake it.
- A 5 s discharge fixture joins the two one-minute logs, and its replay tests cover detection, coexistence with declared loads and the weighted reference.

## 0.3.1 - 2026-12-08

- Review fixes: long-session decimation, clock stepping back, fake readings in the averages, step sign, curve validation, empty at the curve's 0 %, internal helpers out of the public header.

## 0.3.0 - 2026-12-08

- The curve adjusts itself after each full discharge and is saved per clip; serial `curve` / `curve reset`.

## 0.2.0 - 2026-12-08

- Kalman filter on charge and drain per state, minutes left on the page; the two recorded discharges as test fixtures.

## 0.1.0 - 2026-12-08

- Battery logic extracted into a library with its own tests; the real percentage shows right after unplugging.
