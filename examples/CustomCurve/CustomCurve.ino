// Build a gauge with your own voltage curve. Only Serial is used: no ADC, no board specifics.

#include <Arduino.h>
#include <LipoGauge.h>

// A rest-cell curve for another 4.2 V cell, one point per row, 100 % down to 0 %.
const int16_t CUSTOM_MV[] = {4150, 4050, 3950, 3850, 3750, 3650, 3550, 3450, 3350, 3200, 3000};
const uint8_t CUSTOM_PCT[] = {100, 90, 80, 70, 60, 50, 40, 30, 20, 10, 0};
const LipoGaugeCurve CUSTOM_CURVE = {CUSTOM_MV, CUSTOM_PCT, 11};

LipoGauge gauge(CUSTOM_CURVE);

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("CustomCurve: %d points, %d mV at 100 %%, %d mV at 0 %%\n", gauge.curveCount(),
                gauge.curveMv(0), gauge.curveMv(gauge.curveCount() - 1));

  const int voltages[] = {4150, 4000, 3800, 3600, 3400, 3000};
  for (unsigned i = 0; i < sizeof(voltages) / sizeof(voltages[0]); i++) {
    Serial.printf("%d mV -> %d%%\n", voltages[i], lipoPercent(voltages[i], CUSTOM_CURVE));
  }
}

void loop() {}
