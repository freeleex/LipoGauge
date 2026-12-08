// SPDX-License-Identifier: MIT

#pragma once

// Internal pieces of LipoGauge, shared with its tests but not part of the app API: the curve
// maths used by the filter and the small helpers the gauge is built from. Include this only
// when you need them; the app includes LipoGauge.h alone.

#include "LipoGauge.h"

// Below 15 % is low; once low it stays low until 18 %, so the warning does not flicker.
bool lipoLow(int percent, bool wasLow);

// Percentage to show. On battery it only goes down: the voltage wobbles with load and noise,
// and a charge that rises while discharging reads as a bug. shown < 0: nothing shown yet.
int lipoShownPercent(int measured, int shown, bool onBattery);

// True while a load changed at changedAt and the voltage has not settled yet.
bool lipoLoadSettling(uint32_t now, uint32_t changedAt, bool changed);

// The voltage the curve expects: raw plus the step of every active load.
int lipoCorrectedMv(int rawMv, const LipoGaugeLoad *loads, uint8_t count);

// One learned step: a quarter of the way to measured, so noise does not set the step. A
// measurement outside minMv..maxMv came from a load change mid-wait and is ignored.
int lipoLearnStep(int learned, int measured, int minMv, int maxMv);

// `count` holds the readings in a row at or below emptyMv; returns true on the third.
bool lipoEmpty(int correctedMv, int &count, int emptyMv = LIPO_EMPTY_MV);
