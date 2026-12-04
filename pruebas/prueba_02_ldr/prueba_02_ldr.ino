/**
 * @file prueba_02_ldr.ino
 * @brief Prueba 2: LDR HW-486 en A0. Menor valor ADC = más luz. Tape y destape el sensor.
 */
void setup() { Serial.begin(9600); }
void loop() {
  int raw = analogRead(A0);
  Serial.print(F("ADC=")); Serial.print(raw);
  Serial.print(F("  luz=")); Serial.print((1023 - raw) * 100L / 1023L); Serial.println(F(" %"));
  delay(500);
}
