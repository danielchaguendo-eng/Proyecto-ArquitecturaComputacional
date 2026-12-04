/**
 * @file prueba_06_led_rgb.ino
 * @brief Prueba 6: LED RGB de ánodo común (R=26, G=25, B=27). LOW enciende, HIGH apaga.
 *        Recorre los colores que usa el sistema.
 */
const byte R = 26, G = 25, B = 27;
void color(bool r, bool g, bool b, const __FlashStringHelper* n) {
  digitalWrite(R, r ? LOW : HIGH); digitalWrite(G, g ? LOW : HIGH); digitalWrite(B, b ? LOW : HIGH);
  Serial.println(n); delay(1200);
}
void setup() { Serial.begin(9600); pinMode(R, OUTPUT); pinMode(G, OUTPUT); pinMode(B, OUTPUT); }
void loop() {
  color(0, 0, 1, F("Azul: reposo IDLE"));
  color(1, 1, 0, F("Cian: clave (verde+azul)"));
  color(1, 0, 1, F("Magenta: cambio de clave"));
  color(0, 1, 0, F("Verde: acceso OPEN"));
  color(1, 0, 0, F("Rojo: error / alarma"));
  color(1, 1, 1, F("Blanco: alta de tarjetas"));
}
