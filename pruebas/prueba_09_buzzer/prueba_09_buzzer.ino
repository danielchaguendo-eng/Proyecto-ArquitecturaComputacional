/**
 * @file prueba_09_buzzer.ino
 * @brief Prueba 9: buzzer pasivo (pin 11, tone). Reproduce los patrones del sistema:
 *        Gerente (1 tono), Coordinador (2), Operario (3), error y alarma.
 */
void pitar(unsigned int f, int ms) { tone(11, f, ms); delay(ms + 70); }
void setup() { pinMode(11, OUTPUT); }
void loop() {
  pitar(1600, 140); delay(1200);                          // Gerente
  pitar(1400, 80); pitar(1400, 80); delay(1200);          // Coordinador
  pitar(1200, 70); pitar(1200, 70); pitar(1200, 70); delay(1200); // Operario
  pitar(380, 250); delay(1200);                           // error
  for (int i = 0; i < 3; i++) pitar(1050, 120);           // alarma
  delay(2000);
}
