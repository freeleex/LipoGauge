// Minimal LipoGauge example: one LiPo cell on an ADC pin behind a 1:2 divider.
//
// The battery pin reads half the cell voltage; adjust PIN_BATTERY and DIVIDER for your board.
// Serial prints the percentage, the USB state and the minutes left every 5 s. Loads are
// detected from the voltage automatically, so nothing has to be declared to get started; the
// declared load below is an optional hint for a load the app knows by name. The learned drain
// rates and curve are stored in Preferences, so they survive a reboot.

#include <Arduino.h>
#include <LipoGauge.h>
#include <Preferences.h>

constexpr int PIN_BATTERY = 4;       // ADC pin behind the divider
constexpr int DIVIDER = 2;           // 1:2 divider: the pin sees half the cell voltage
constexpr int PIN_RADIO_BUTTON = 0;  // BOOT on a DevKitC: hold to mark the radio load on
// Optional: declare a load the app knows by name, for a small or slow one (under the 20 mV
// detection threshold) or to store its learned step. Detection alone is enough without it.
constexpr bool USE_DECLARED_LOAD = false;
constexpr uint32_t READ_INTERVAL_MS = 5000;

Preferences prefs;
LipoGauge gauge;
int radioLoad = -1;
bool radioOn = false;

int readBatteryMv() {
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(PIN_BATTERY);
  return (int)(sum * DIVIDER / 16);
}

void onStepLearned(int id, int stepMv) {
  if (id == radioLoad) prefs.putInt("radioStep", stepMv);
}

void onRatesLearned(const float *rates, int count) {
  prefs.putBytes("rates", rates, count * sizeof(float));
}

void onCurveLearned(const int16_t *mv, int count) {
  prefs.putBytes("curve", mv, count * sizeof(int16_t));
}

// Restore in this order: loads, steps, rates, curve, then the callbacks.
void restore() {
  if (USE_DECLARED_LOAD) {
    radioLoad = gauge.addLoad(60);  // +60 mV: the radio lowers the voltage
    gauge.setLoadStep(radioLoad, prefs.getInt("radioStep", 60));
  }

  // The rates are the base, one per declared load, and the detected loads' rate last.
  size_t rateBytes = prefs.getBytesLength("rates");
  if (rateBytes > 0 && rateBytes <= sizeof(float) * LipoGauge::MAX_STATE) {
    float rates[LipoGauge::MAX_STATE];
    if (prefs.getBytes("rates", rates, rateBytes) == rateBytes) {
      gauge.setRates(rates, (int)(rateBytes / sizeof(float)));
    }
  }

  size_t curveBytes = prefs.getBytesLength("curve");
  if (curveBytes > 0 && curveBytes <= sizeof(int16_t) * LipoGauge::MAX_CURVE_POINTS) {
    int16_t curve[LipoGauge::MAX_CURVE_POINTS];
    if (prefs.getBytes("curve", curve, curveBytes) == curveBytes) {
      gauge.setCurveMv(curve, (int)(curveBytes / sizeof(int16_t)));
    }
  }

  gauge.onLearned(onStepLearned);
  gauge.onRatesLearned(onRatesLearned);
  gauge.onCurveLearned(onCurveLearned);

  if (USE_DECLARED_LOAD) {
    // A load already on at boot is state, not a change to learn from.
    radioOn = digitalRead(PIN_RADIO_BUTTON) == LOW;
    gauge.setLoadState(radioLoad, radioOn);
  }
}

void setup() {
  Serial.begin(115200);
  if (USE_DECLARED_LOAD) pinMode(PIN_RADIO_BUTTON, INPUT_PULLUP);
  prefs.begin("lipogauge", false);
  restore();
  Serial.println("LipoGauge ESP32Basic");
}

void loop() {
  static uint32_t lastRead = 0;
  uint32_t now = millis();
  if (now - lastRead < READ_INTERVAL_MS) return;
  lastRead = now;

  if (USE_DECLARED_LOAD) {
    // Set a declared load only when it changes; two changes at the same instant are not learned.
    bool on = digitalRead(PIN_RADIO_BUTTON) == LOW;
    if (on != radioOn) {
      radioOn = on;
      gauge.setLoad(radioLoad, radioOn, now);
    }
  }

  gauge.update(now, readBatteryMv());
  Serial.printf("%d%%, %s, %d min left\n", gauge.percent(),
                gauge.charging() ? "charging" : "on battery", gauge.minutesLeft());

  if (gauge.empty()) {
    Serial.println("Battery empty: deep sleep.");
    Serial.flush();
    esp_deep_sleep_start();
  }
}
