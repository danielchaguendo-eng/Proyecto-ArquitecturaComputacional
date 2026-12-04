// Implementación de las funciones/variables simuladas.
#include "Arduino.h"
#include "EEPROM.h"
#include "SPI.h"
#include "MFRC522.h"
#include "Keypad.h"

static unsigned long long us = 0;
unsigned long millis() { us += 5; return (unsigned long)(us / 1000ULL); }
unsigned long simAhoraMs() { return (unsigned long)(us / 1000ULL); }
void simAvanzarMs(unsigned long ms) { us += ms * 1000ULL; }
void delay(unsigned long ms) { us += ms * 1000ULL; }
int simPin[80];
int simHallDO = HIGH, simHallAO = 512, simLdrRaw = 700, simBuzzerFreq = 0, simTonos = 0;
float simTemp = 24, simHum = 50;
char simLcd[2][17];
bool simTarjetaPendiente = false;
uint8_t simUid[4];
char simTeclas[64];
int simTeclasN = 0;
void pinMode(int, int) {}
void digitalWrite(int p, int v) { simPin[p] = v; }
int digitalRead(int p) { return p == 2 ? simHallDO : simPin[p]; }
int analogRead(int p) { return p == A1 ? simHallAO : simLdrRaw; }
void analogWrite(int p, int v) { simPin[p] = v; }
void tone(int, unsigned int f, unsigned long) { simBuzzerFreq = f; simTonos++; }
void noTone(int) { simBuzzerFreq = 0; }
char* dtostrf(double v, signed char w, unsigned char d, char* s) { snprintf(s, 16, "%*.*f", w, d, v); return s; }
SerialClass Serial;
EEPROMClass EEPROM;
SPIClass SPI;
