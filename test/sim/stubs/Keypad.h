#pragma once
#include "Arduino.h"
extern char simTeclas[64];
extern int simTeclasN;
template <size_t R, size_t C> char* makeKeymap(char (&m)[R][C]) { return (char*)m; }
class Keypad {
 public:
  Keypad(char*, byte*, byte*, byte, byte) {}
  char getKey() {
    if (simTeclasN == 0) return 0;
    char k = simTeclas[0];
    memmove(simTeclas, simTeclas + 1, 63);
    simTeclasN--;
    return k;
  }
};
