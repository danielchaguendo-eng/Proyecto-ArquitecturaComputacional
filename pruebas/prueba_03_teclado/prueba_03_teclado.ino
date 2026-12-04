/**
 * @file prueba_03_teclado.ino
 * @brief Prueba 3: teclado matricial 4x4. Cada tecla se imprime por el serial.
 * Filas 36,38,40,42 - Columnas 44,46,48,34. Librería: Keypad.
 */
#include <Keypad.h>
char teclas[4][4] = {{'1','2','3','A'},{'4','5','6','B'},{'7','8','9','C'},{'*','0','#','D'}};
byte filas[4] = {36, 38, 40, 42}, columnas[4] = {44, 46, 48, 34};
Keypad teclado(makeKeymap(teclas), filas, columnas, 4, 4);
void setup() { Serial.begin(9600); Serial.println(F("Presione una tecla")); }
void loop() { char k = teclado.getKey(); if (k) { Serial.print(F("Tecla: ")); Serial.println(k); } }
