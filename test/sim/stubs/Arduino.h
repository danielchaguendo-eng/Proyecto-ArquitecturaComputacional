// Simulación mínima de la API de Arduino para ejecutar el firmware en el PC.
#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cmath>
using std::isnan;
using std::isfinite;
typedef uint8_t byte;
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define A0 54
#define A1 55
#define F(x) x
unsigned long millis();
void delay(unsigned long ms);
void pinMode(int, int);
void digitalWrite(int, int);
int digitalRead(int);
int analogRead(int);
void analogWrite(int, int);
void tone(int pin, unsigned int freq, unsigned long dur = 0);
void noTone(int pin);
char* dtostrf(double v, signed char ancho, unsigned char dec, char* s);
struct SerialClass {
  bool echo = false;
  int disponible = 0;
  void begin(int) {}
  int available() { return 0; }
  int read() { return -1; }
  void print(const char* s) { if (echo) printf("%s", s); }
  void println(const char* s) { if (echo) printf("%s\n", s); }
  void print(char c) { if (echo) printf("%c", c); }
  void println(char c) { if (echo) printf("%c\n", c); }
  void print(int v) { if (echo) printf("%d", v); }
  void println(int v) { if (echo) printf("%d\n", v); }
  void print(unsigned v) { if (echo) printf("%u", v); }
  void println(unsigned v) { if (echo) printf("%u\n", v); }
};
extern SerialClass Serial;
// ---- estado del hardware simulado (lo manipulan las pruebas)
extern int simPin[80];
extern int simHallDO, simHallAO, simLdrRaw, simBuzzerFreq, simTonos;
extern float simTemp, simHum;
extern char simLcd[2][17];
unsigned long simAhoraMs();
void simAvanzarMs(unsigned long ms);
