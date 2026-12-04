/**
 * @file prueba_05_hall.ino
 * @brief Prueba 5: sensor Hall KY-024 (DO en pin 2, AO en A1). Acerque y aleje un imán y observe
 *        el cambio de DO y de AO. Con estos valores se calibra HALL_CERRADO_ALTO y HALL_UMBRAL_DELTA.
 */
void setup() { Serial.begin(9600); pinMode(2, INPUT_PULLUP); }
void loop() {
  Serial.print(F("DO=")); Serial.print(digitalRead(2));
  Serial.print(F("  AO=")); Serial.println(analogRead(A1));
  delay(200);
}
