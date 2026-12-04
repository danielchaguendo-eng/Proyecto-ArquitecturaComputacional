#pragma once
#include "Arduino.h"
extern bool simTarjetaPendiente;
extern uint8_t simUid[4];
class MFRC522 {
 public:
  struct Uid { byte size; byte uidByte[10]; } uid;
  MFRC522(byte, byte) {}
  void PCD_Init() {}
  bool PICC_IsNewCardPresent() { return simTarjetaPendiente; }
  bool PICC_ReadCardSerial() { uid.size = 4; memcpy(uid.uidByte, simUid, 4); simTarjetaPendiente = false; return true; }
  void PICC_HaltA() {}
  void PCD_StopCrypto1() {}
};
