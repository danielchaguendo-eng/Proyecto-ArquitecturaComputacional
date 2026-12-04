/**
 * @file sim_main.cpp
 * @brief Simulación en PC del firmware final (2 FSM + 13 tareas) con hardware virtual.
 * @details Incluye el .ino directamente y ejecuta escenarios equivalentes a las pruebas del
 *          proyecto: registro de tarjetas, acceso, puerta, alarma, cambio de clave, horarios
 *          y confort térmico. Valida la lógica antes de cargar el código al Arduino; no
 *          reemplaza las pruebas en el hardware real.
 */
#include "MFRC522.h"
#include "Keypad.h"
#include "../../firmware/ConfortTermico/ConfortTermico.ino"

static int total = 0, malas = 0;

static void chk(bool ok, const char* texto) {
  total++;
  if (!ok) malas++;
  printf("  [%s] %s\n", ok ? "OK " : "FALLA", texto);
}

/** Avanza el reloj simulado ejecutando loop() cada milisegundo. */
static void esperar(unsigned long ms) {
  unsigned long fin = simAhoraMs() + ms;
  while (simAhoraMs() < fin) { simAvanzarMs(1); loop(); }
}
static void presentar(const uint8_t* uid) { memcpy(simUid, uid, 4); simTarjetaPendiente = true; esperar(350); }
static void pulsar(const char* s) {
  for (; *s; s++) { simTeclas[simTeclasN++] = *s; esperar(120); }
  esperar(100);
}
static void cruzarPuerta() {
  simHallDO = LOW;  esperar(300);   // se abre
  simHallDO = HIGH; esperar(400);   // se cierra
}
static bool es(Estado e) { return estadoActual == e; }
static bool led(int pin) { return simPin[pin] == LED_ON; }

static const uint8_t U0[4] = {0xA1, 0xA2, 0xA3, 0xA4};
static const uint8_t U1[4] = {0xB1, 0xB2, 0xB3, 0xB4};
static const uint8_t U2[4] = {0xC1, 0xC2, 0xC3, 0xC4};
static const uint8_t DESCONOCIDA[4] = {0xDE, 0xAD, 0xBE, 0xEF};

int main() {
  printf("== Arranque\n");
  setup();
  esperar(600);
  chk(es(ESTADO_IDLE), "Arranca en IDLE");
  chk(datos.usuarios[0].clave[0] == '1' && datos.usuarios[2].desde == 360, "Perfiles por defecto (claves y franjas)");
  chk(hallListo && puertaCerrada, "Hall calibrado y puerta cerrada");

  printf("== S0 Registro de las 3 tarjetas desde el teclado\n");
  pulsar("D");  chk(alta == 0, "Tecla D inicia el alta del perfil 1");
  presentar(U0); chk(datos.usuarios[0].longitudUid == 4 && alta == -1, "Tarjeta del GERENTE registrada");
  pulsar("D2"); presentar(U1); chk(datos.usuarios[1].longitudUid == 4, "Tarjeta del COORDINADOR registrada");
  pulsar("D3"); presentar(U2); chk(datos.usuarios[2].longitudUid == 4, "Tarjeta del OPERARIO registrada");
  esperar(1500);
  Datos copia; EEPROM.get(0, copia);
  chk(memcmp(copia.usuarios[1].uid, U1, 4) == 0 && copia.firma == FIRMA, "Tarjetas guardadas en EEPROM");

  printf("== S1 Ingreso del Gerente (tarjeta + clave + puerta)\n");
  presentar(U0);  chk(es(ESTADO_CLAVE), "Tarjeta valida -> CLAVE");
  pulsar("12");   chk(strncmp(simLcd[1], "**", 2) == 0, "LCD muestra la clave enmascarada");
  pulsar("34#");  chk(es(ESTADO_OPEN), "Clave correcta -> OPEN");
  chk(led(LED_G) && !led(LED_R), "LED verde encendido");
  chk(simBuzzerFreq != 0 || simTonos > 0, "Buzzer sono");
  simHallDO = LOW; esperar(300); chk(es(ESTADO_PUERTA), "Puerta abierta dentro de la autorizacion -> PUERTA");
  simHallDO = HIGH; esperar(400);
  chk(es(ESTADO_IDLE) && cantidad == 1 && presentes[0], "Puerta cerrada -> IDLE y Gerente dentro de la sala");

  printf("== S2 Confort termico (perfil GERENTE dentro)\n");
  simTemp = 31; simHum = 55; simLdrRaw = 300;
  esperar(6000);
  printf("     PMV=%.2f PPD=%.0f%%\n", pmv, ppd);
  chk(pmvValido && pmv > PMV_LIMITE && estadoClima == CALOR, "Calor: PMV alto -> estado CALOR");
  chk(ventilador && simPin[RELE] == RELE_ON, "Ventilador encendido (rele activo en LOW)");
  simTemp = 16; esperar(9000);
  printf("     PMV=%.2f\n", pmv);
  chk(estadoClima == FRIO && !ventilador && simPin[RELE] == RELE_OFF, "Frio: estado FRIO y ventilador apagado");
  simTemp = 21; simHum = 50; esperar(9000);
  printf("     PMV=%.2f\n", pmv);
  chk(estadoClima == CONFORT && !ventilador, "Temperatura moderada: estado CONFORT y ventilador apagado");

  printf("== S3 Salida del Gerente\n");
  presentar(U0); pulsar("1234#"); chk(es(ESTADO_OPEN), "Clave correcta -> OPEN (salida)");
  cruzarPuerta();
  chk(es(ESTADO_IDLE) && cantidad == 0 && !presentes[0], "Sala vacia");
  esperar(2000);
  chk(estadoClima == SIN_PERSONAS && !ventilador, "Sin personas: ventilador apagado");

  printf("== S4 Tres claves incorrectas (Coordinador)\n");
  presentar(U1); pulsar("0000#");
  chk(es(ESTADO_ERR) && led(LED_R), "Clave incorrecta -> ERR con LED rojo");
  esperar(1700); chk(es(ESTADO_IDLE), "ERR regresa a IDLE");
  presentar(U1); pulsar("1111#"); esperar(1700);
  presentar(U1); pulsar("2222#");
  chk(es(ESTADO_ALR), "Tercer fallo -> ALR");
  chk(strncmp(simLcd[0], "ALR BLOQUEO", 11) == 0, "LCD muestra ALR con cuenta regresiva");
  esperar(15500);
  chk(es(ESTADO_IDLE) && intentos == 0, "Fin del bloqueo -> IDLE e intentos reiniciados");

  printf("== S5 Intrusion (puerta abierta sin autorizacion)\n");
  simHallDO = LOW; esperar(400);
  chk(es(ESTADO_ALR), "Puerta abierta sin permiso -> ALR");
  esperar(16000);
  chk(es(ESTADO_ALR), "ALR se mantiene mientras la puerta siga abierta");
  simHallDO = HIGH; esperar(600);
  chk(es(ESTADO_IDLE), "Puerta cerrada y bloqueo cumplido -> IDLE");

  printf("== S6 Tarjeta desconocida\n");
  presentar(DESCONOCIDA);
  chk(es(ESTADO_ERR) && strcmp(motivoError, "RFID no regist.") == 0, "Tarjeta no registrada -> ERR");
  esperar(1700);

  printf("== S7 Renovacion obligatoria de clave en el 4.o uso (Gerente)\n");
  presentar(U0); pulsar("1234#"); cruzarPuerta();      // uso 2 (ingreso)
  chk(datos.usuarios[0].usos == 3 && cantidad == 1, "Contador de usos = 3");
  presentar(U0); pulsar("1234#");
  chk(es(ESTADO_CAMBIO), "Cuarto uso -> CAMBIO (renovar clave)");
  pulsar("1234#");
  chk(es(ESTADO_ERR) && strcmp(motivoError, "No repetir PIN!") == 0, "No acepta la clave actual");
  esperar(1700); chk(es(ESTADO_CAMBIO), "ERR regresa a CAMBIO");
  pulsar("4321#"); chk(es(ESTADO_CONFIRMAR), "Clave nueva distinta -> CONFIRMAR");
  pulsar("4321#"); chk(es(ESTADO_OPEN), "Confirmacion correcta -> OPEN");
  chk(strcmp(datos.usuarios[0].clave, "4321") == 0 && strcmp(datos.usuarios[0].claveAnterior, "1234") == 0, "Clave nueva guardada y anterior recordada");
  cruzarPuerta(); esperar(1500);
  presentar(U0); pulsar("1234#");
  chk(es(ESTADO_ERR), "La clave anterior ya no funciona");
  esperar(1700); presentar(U0); pulsar("4321#");
  chk(es(ESTADO_OPEN), "La clave nueva funciona");
  cruzarPuerta();

  printf("== S8 Franja horaria\n");
  minutoDia = 1300;   // 21:40: fuera del turno de todos los perfiles
  presentar(U1);      // el Coordinador esta afuera: no puede ingresar
  chk(es(ESTADO_ERR) && strcmp(motivoError, "Fuera de horario") == 0, "Fuera de horario -> ERR");
  esperar(1700);
  presentar(U0);      // el Gerente esta adentro: si puede salir fuera de su turno
  chk(es(ESTADO_CLAVE), "Quien esta dentro puede salir aunque termine su turno");
  pulsar("D"); esperar(200);
  minutoDia = 400;    // 06:40: el Operario ya puede entrar, el Coordinador aun no
  presentar(U2);
  chk(es(ESTADO_CLAVE), "Operario dentro de su turno (06:00-17:00) -> CLAVE");
  pulsar("D"); esperar(200);

  printf("== S9 Modelo PMV (referencia ISO 7730)\n");
  float ref = calcularPMV(22, 22, 0.1f, 60, 1.2f, 0.5f);
  printf("     PMV(22C, 60%%, 1.2 met, 0.5 clo) = %.2f\n", ref);
  chk(fabsf(ref - (-0.75f)) < 0.15f, "PMV coincide con la referencia (-0.75)");
  chk(calcularPMV(18, 18, 0.1f, 50, 1.2f, 0.5f) < calcularPMV(32, 32, 0.1f, 50, 1.2f, 0.5f), "PMV crece con la temperatura");

  printf("\nRESULTADO: %d verificaciones, %d fallas\n", total, malas);
  return malas ? 1 : 0;
}
