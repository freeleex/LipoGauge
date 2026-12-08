# Changelog

## 0.3.1 - 2026-12-08

- Review fixes: long-session decimation, clock stepping back, fake readings in the averages, step sign, curve validation, empty at the curve's 0 %, internal helpers out of the public header.

## 0.3.0 - 2026-12-08

- The curve adjusts itself after each full discharge and is saved per clip; serial `curve` / `curve reset`.

## 0.2.0 - 2026-12-08

- Kalman filter on charge and drain per state, minutes left on the page; the two recorded discharges as test fixtures.

## 0.1.0 - 2026-12-08

- Battery logic extracted into a library with its own tests; the real percentage shows right after unplugging.
