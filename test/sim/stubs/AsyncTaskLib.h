// Réplica mínima de AsyncTaskLib (Luis Llamas) para simulación.
#pragma once
#include "Arduino.h"
class AsyncTask {
  unsigned long interval, last = 0;
  bool repeat, active = false;
  void (*cb)();
 public:
  AsyncTask(unsigned long ms, bool rep, void (*f)()) : interval(ms), repeat(rep), cb(f) {}
  void Start() { active = true; last = millis(); }
  void Stop() { active = false; }
  void SetIntervalMillis(unsigned long ms) { interval = ms; }
  void Update() {
    if (!active || millis() - last < interval) return;
    if (repeat) last = millis(); else active = false;
    cb();
  }
};
