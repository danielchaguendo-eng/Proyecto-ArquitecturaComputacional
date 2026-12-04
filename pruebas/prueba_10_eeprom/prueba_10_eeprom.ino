/**
 * @file prueba_10_eeprom.ino
 * @brief Prueba 10: persistencia. Incrementa un contador en la EEPROM en cada reinicio
 *        (dirección 1000, fuera de la zona que usa el sistema).
 */
#include <EEPROM.h>
void setup() {
  Serial.begin(9600);
  uint8_t n = EEPROM.read(1000);
  if (n == 0xFF) n = 0;
  EEPROM.update(1000, n + 1);
  Serial.print(F("Reinicios registrados: ")); Serial.println(n + 1);
}
void loop() {}
