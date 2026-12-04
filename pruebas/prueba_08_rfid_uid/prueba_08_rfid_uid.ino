/**
 * @file prueba_08_rfid_uid.ino
 * @brief Prueba 8: lector RC522 (SS=53, RST=49). Imprime el UID y suena el buzzer (pin 11).
 * Librería: MFRC522.
 */
#include <SPI.h>
#include <MFRC522.h>
MFRC522 rfid(53, 49);
void setup() { Serial.begin(9600); SPI.begin(); rfid.PCD_Init(); pinMode(11, OUTPUT); Serial.println(F("Acerque una tarjeta")); }
void loop() {
  if (!rfid.PICC_IsNewCardPresent() || !rfid.PICC_ReadCardSerial()) return;
  Serial.print(F("UID:"));
  for (byte i = 0; i < rfid.uid.size; i++) { Serial.print(rfid.uid.uidByte[i] < 0x10 ? " 0" : " "); Serial.print(rfid.uid.uidByte[i], HEX); }
  Serial.println();
  tone(11, 1400, 120);
  rfid.PICC_HaltA(); rfid.PCD_StopCrypto1();
}
