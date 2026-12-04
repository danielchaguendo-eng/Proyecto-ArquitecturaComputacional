/**
 * @file prueba_04_lcd.ino
 * @brief Prueba 4: LCD 16x2 en 4 bits (RS=28, E=29, D4..D7=30,31,32,33).
 */
#include <LiquidCrystal.h>
LiquidCrystal lcd(28, 29, 30, 31, 32, 33);
void setup() { lcd.begin(16, 2); lcd.print(F("Prueba LCD OK")); }
void loop() { lcd.setCursor(0, 1); lcd.print(F("t=")); lcd.print(millis() / 1000); lcd.print(F(" s   ")); delay(250); }
