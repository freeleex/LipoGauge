# Changelog

## Unreleased

- The first real discharge of a new 250 mAh cell (2026-12-10) is a fixture and a test. It confirms that a new cell needs no reset (the clip's state and a new gauge agree within 0.2 points), that the shown percentage never rises, that the low warning fires under 15 % true charge (14.9 % from the clip's state) and that empty fires on the cut-off. It refutes two 0.4.1 claims from the stretched logs: the shown percentage is 6.6 points off on average (7.1 over the first quarter) against the 150 mAh cell's 3.3 (1.0), reading high because the new cell's curve differs; and `minutesLeft()` over the first quarter is 1.50 relative error, against 0.13, with the two starts 0.21 apart. After saving mode turns on, `minutesLeft()` shows nothing for 11 minutes and then about 3 to 7 times the true minutes from the clip's state (5 to 8 from a new gauge), more in the last minutes. Not asserted; printed by the test. No change to the library code.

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
