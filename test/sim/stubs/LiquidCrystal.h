#pragma once
#include "Arduino.h"
class LiquidCrystal {
  int fila = 0;
 public:
  LiquidCrystal(int, int, int, int, int, int) {}
  void begin(int, int) {}
  void clear() { memset(simLcd, ' ', sizeof simLcd); simLcd[0][16] = simLcd[1][16] = 0; }
  void setCursor(int, int r) { fila = r; }
  void print(const char* s) { strncpy(simLcd[fila], s, 16); simLcd[fila][16] = 0; }
};
