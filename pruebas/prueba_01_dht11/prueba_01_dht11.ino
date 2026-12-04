/**
 * @file prueba_01_dht11.ino
 * @brief Prueba 1: temperatura y humedad con el DHT11 (pin 22) por el puerto serial.
 * Librerías: "DHT sensor library" + "Adafruit Unified Sensor".
 */
#include <DHT.h>
DHT dht(22, DHT11);
void setup() { Serial.begin(9600); dht.begin(); }
void loop() {
  float t = dht.readTemperature(), h = dht.readHumidity();
  if (isnan(t) || isnan(h)) Serial.println(F("Error de lectura"));
  else { Serial.print(F("T=")); Serial.print(t); Serial.print(F(" C  H=")); Serial.print(h); Serial.println(F(" %")); }
  delay(2500);
}
