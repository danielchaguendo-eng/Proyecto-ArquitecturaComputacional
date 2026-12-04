/**
 * @file prueba_07_ventilador.ino
 * @brief Prueba 7 (PENDIENTE de validar en hardware): ventilador de 5 V con módulo relé (pin 8).
 *        El relé es activo en LOW: LOW enciende el ventilador, HIGH lo apaga.
 */
const byte RELE = 8;
void setup() { digitalWrite(RELE, HIGH); pinMode(RELE, OUTPUT); Serial.begin(9600); }
void loop() {
  digitalWrite(RELE, LOW);  Serial.println(F("Ventilador ENCENDIDO")); delay(5000);
  digitalWrite(RELE, HIGH); Serial.println(F("Ventilador APAGADO"));   delay(5000);
}
