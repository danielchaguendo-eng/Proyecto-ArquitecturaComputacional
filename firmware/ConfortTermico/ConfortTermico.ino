/**
 * @file ConfortTermico.ino
 * @brief Sistema Integral de Control de Acceso y Confort Termico (PMV/PPD) - Arduino Mega 2560.
 * @details Implementa una arquitectura cooperativa no bloqueante utilizando StateMachineLib
 *          (dos FSM: control de acceso con 8 estados y gestion termica con 5 estados) y
 *          AsyncTaskLib (13 tareas periodicas sin uso de delay()).
 *
 *          Caracteristicas principales:
 *          - Autenticacion multifactor: tarjeta RFID MFRC522 + clave numerica de 4 digitos.
 *          - 3 perfiles persistentes en EEPROM (GERENTE, COORDINADOR, OPERARIO) con control
 *            de franjas horarias gestionadas mediante temporizador de 32 bits (millis()).
 *          - Politica de seguridad: maximo 3 intentos fallidos, bloqueo temporal con alarma
 *            sonora/visual, deteccion de intrusion por sensor Hall KY-024 y renovacion
 *            obligatoria de clave cada 4 usos impidiendo reutilizar claves previas o activas.
 *          - Confort termico ISO 7730 (Fanger PMV/PPD) calculado con temperatura y humedad
 *            (DHT11), carga radiante por iluminacion (LDR HW-486), ocupacion en sala y
 *            parametros metabolicos/vestimenta (met, clo) de cada perfil presente.
 *
 * @see https://www.ergonautas.upv.es/metodos/fanger/fanger-ayuda.php
 * @date 2026-12-01
 */

#include <Arduino.h>
#include <LiquidCrystal.h>
#include <Keypad.h>
#include <SPI.h>
#include <MFRC522.h>
#include <EEPROM.h>
#include <DHT.h>
#include "StateMachineLib.h"
#include "AsyncTaskLib.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

/* =========================================================================
 * CONFIGURACION GENERAL Y PINES DEL HARDWARE (ARDUINO MEGA 2560)
 * ========================================================================= */
#define MODO_WOKWI          0   /**< 0: Hardware fisico real; 1: Simulacion Wokwi */
#define RESTABLECER_CLAVES  0   /**< 1: Restaura claves de fabrica al arrancar; 0: Normal */
#define MODO_ALTA           1   /**< 1: Permite registrar o copiar tarjetas RFID */
#define BUZZER_ACTIVO       0   /**< 0: Buzzer pasivo (usa tone); 1: Buzzer activo */

#define LED_R               26  /**< Canal Rojo LED RGB (Anodo comun) */
#define LED_G               25  /**< Canal Verde LED RGB (Anodo comun) */
#define LED_B               27  /**< Canal Azul LED RGB (Anodo comun) */
#define BUZZER              11  /**< Buzzer pasivo */
#define RELE                8   /**< Senal S del modulo rele (ventilador 5V) */
#define DHT_PIN             22  /**< Sensor digital DHT11 */
#define RFID_SS             53  /**< Pin SDA (SS) del lector RFID-RC522 */
#define RFID_RST            49  /**< Pin RST del lector RFID-RC522 */
#define PIN_LDR             A0  /**< Sensor analogico de luz LDR HW-486 */
#define PIN_HALL_AO         A1  /**< Salida analogica AO del sensor Hall KY-024 */
#define PIN_HALL_DO         2   /**< Salida digital DO del sensor Hall KY-024 */

/* Polaridades calibradas para el hardware fisico */
const byte LED_ON   = LOW;      /**< LED RGB anodo comun (5V): LOW enciende */
const byte LED_OFF  = HIGH;     /**< LED RGB anodo comun (5V): HIGH apaga */
const byte RELE_ON  = LOW;      /**< Modulo rele Active-LOW: LOW activa ventilador */
const byte RELE_OFF = HIGH;     /**< Modulo rele Active-LOW: HIGH apaga ventilador */

/* Calibracion del sensor de efecto Hall KY-024 */
const int  HALL_UMBRAL_DELTA  = 65;   /**< Desviacion minima analogica respecto al reposo */
const bool HALL_CERRADO_ALTO  = true; /**< true: iman cerca (HIGH/delta) = puerta cerrada */

/* Constantes de temporizacion (32 bits) y control termico */
const unsigned long PERIODO_DHT   = 2500UL;
const unsigned long VIGENCIA_DHT  = 6000UL;
const float PMV_LIMITE            = 0.50f;
const float PMV_APAGAR            = 0.30f;
const float V_APAGADO             = 0.10f;
const float V_ENCENDIDO           = 0.35f;
const unsigned long BLOQUEO       = 15000UL;
const unsigned long AUTORIZACION  = 5000UL;
const unsigned long LIMITE_PUERTA = 10000UL;
const unsigned long LIMITE_CLAVE  = 25000UL;
const unsigned long MIN_RELE      = 5000UL;

const byte N_USUARIOS   = 3;
const byte MAX_USOS     = 4;
const byte MAX_INTENTOS = 3;

/* =========================================================================
 * INSTANCIAS DE PERIFERICOS
 * ========================================================================= */
LiquidCrystal lcd(28, 29, 30, 31, 32, 33);

char teclas[4][4] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};
byte filas[4]    = {36, 38, 40, 42};
byte columnas[4] = {44, 46, 48, 34};
Keypad teclado(makeKeymap(teclas), filas, columnas, 4, 4);

MFRC522 rfid(RFID_SS, RFID_RST);

#if MODO_WOKWI
DHT dht(DHT_PIN, DHT22);
#else
DHT dht(DHT_PIN, DHT11);
#endif

/* =========================================================================
 * ESTRUCTURAS PERSISTENTES EN EEPROM Y ESTADOS DEL SISTEMA
 * ========================================================================= */

/**
 * @struct Usuario
 * @brief Perfil persistente en EEPROM con credenciales, horario y parametros termicos.
 */
struct Usuario {
  byte     longitudUid;      /**< Longitud en bytes del UID RFID (0 si no tiene tarjeta) */
  byte     uid[10];          /**< Identificador unico de la tarjeta RFID */
  char     nombre[12];       /**< Nombre del rol (GERENTE, COORDINADOR, OPERARIO) */
  char     clave[5];         /**< Contrasena activa de 4 digitos */
  char     claveAnterior[5]; /**< Contrasena previa para evitar reutilizacion */
  byte     usos;             /**< Contador de usos de la clave actual (0..4) */
  uint16_t desde;            /**< Minuto del dia de inicio de turno (0..1439) */
  uint16_t hasta;            /**< Minuto del dia de fin de turno (0..1439) */
  float    met;              /**< Tasa metabolica del perfil (met) */
  float    clo;              /**< Aislamiento termico de la vestimenta (clo) */
};

/**
 * @struct Datos
 * @brief Contenedor maestro almacenado en memoria EEPROM con firma de integridad.
 */
struct Datos {
  uint32_t firma;
  Usuario  usuarios[N_USUARIOS];
};

Datos datos;
const uint32_t FIRMA = 0x43544615UL + MODO_WOKWI;
bool guardarPendiente = false;

int8_t alta          = -1;
int8_t candidato     = -1;
bool   presentes[N_USUARIOS] = {false, false, false};
byte   cantidad      = 0;
unsigned long horaTarjeta = 0;
unsigned long horaIngreso[N_USUARIOS] = {86400UL, 86400UL, 86400UL};
int8_t ultimoIngreso = -1;

char clave[5]         = "";
char nueva[5]         = "";
char motivoError[17]  = "Acceso denegado";
byte digitos          = 0;
byte intentos         = 0;
bool volverACambio    = false;

/**
 * @enum Estado
 * @brief Estados de la maquina de estados finitos de control de acceso.
 */
enum Estado {
  ESTADO_IDLE,      /**< Reposo: espera tarjeta RFID y muestra resumen ambiental */
  ESTADO_CLAVE,     /**< Solicitud de contrasena de 4 digitos */
  ESTADO_CAMBIO,    /**< Solicitud de nueva contrasena al cumplir 4 usos */
  ESTADO_CONFIRMAR, /**< Confirmacion de la nueva contrasena */
  ESTADO_OPEN,      /**< Puerta desbloqueada por tiempo autorizado */
  ESTADO_PUERTA,    /**< Espera de cierre de puerta tras paso autorizado */
  ESTADO_ERR,       /**< Error temporal de autenticacion o fuera de horario */
  ESTADO_ALR        /**< Alarma sonora/visual y bloqueo temporal por intrusion o 3 fallos */
};

/**
 * @enum Evento
 * @brief Eventos que disparan transiciones en la FSM de control de acceso.
 */
enum Evento {
  NINGUNO, TARJETA, FALLA, CORRECTA, RENOVAR, NUEVA,
  CAMBIADA, CANCELAR, INTRUSION
};

/**
 * @enum Clima
 * @brief Estados de la maquina de estados de confort termico.
 */
enum Clima { SIN_PERSONAS, SIN_DATOS, FRIO, CONFORT, CALOR };

/**
 * @enum Sonido
 * @brief Patrones acusticos diferenciados por perfil y alertas.
 */
enum Sonido { SILENCIO, GERENTE, COORDINADOR, OPERARIO, ERROR_SON, ALARMA };

StateMachine stateMachine(8, 25);
StateMachine climaMachine(5, 20);

Estado estadoActual = ESTADO_IDLE;
Evento input        = NINGUNO;
Clima  estadoClima  = SIN_PERSONAS;
Clima  climaDeseado = SIN_PERSONAS;

unsigned long tiempoEstado = 0;
unsigned long tiempoRele   = 0;

/* Variables del sensor Hall */
bool usarHallPuerta = true;   /**< Habilita/deshabilita supervision de puerta abierta */
bool puertaCerrada  = true;
bool hallListo      = false;
bool hallCandidato  = true;
byte hallEstables   = 0;
int  hall           = 512;
int  hallBase       = 512;

/* Variables ambientales y de confort PMV/PPD */
int   luz               = 0;
float luzPorcentaje     = 0.0f;
float temperatura       = NAN;
float humedad           = NAN;
float pmv               = NAN;
float ppd               = NAN;
bool  ambienteValido    = false;
bool  dhtIntentado      = false;
bool  errorCalculoPMV   = false;
bool  pmvValido         = false;
bool  ventilador        = false;
bool  solicitudVentilador = false;
unsigned long ultimaMedida = 0;

byte paginaLCD              = 0;
unsigned long tiempoPagina  = 0;
bool pedirTarjeta           = false;

/* Control de patrones sonoros no bloqueantes */
Sonido pedido       = SILENCIO;
Sonido sonidoActual = SILENCIO;
byte   faseSonido   = 0;
unsigned long tiempoSonido = 0;

const unsigned int patrones[5][6] = {
  {140, 0,   0,   0,   0,   0},   /* GERENTE: 1 tono largo */
  {80,  70,  80,  0,   0,   0},   /* COORDINADOR: 2 tonos */
  {70,  60,  70,  60,  70,  0},   /* OPERARIO: 3 tonos */
  {250, 0,   0,   0,   0,   0},   /* ERROR: 1 tono grave */
  {120, 180, 120, 180, 120, 0}    /* ALARMA: sirena intermitente */
};
const unsigned int frecuencias[5] = {1600, 1400, 1200, 380, 1050};
const byte pasos[5] = {1, 3, 5, 1, 5};

/* Reloj interno de 32 bits basado en millis() */
unsigned long relojAnterior = 0;
unsigned long restoMs       = 0;
uint16_t minutoDia          = 480;  /**< Inicia a las 08:00 (480 min) para operacion inmediata */
bool horaValida             = true;
char comando[16]            = "";
byte largoComando           = 0;
bool comandoLargo           = false;

/* =========================================================================
 * PROTOTIPOS DE TAREAS Y FUNCIONES
 * ========================================================================= */
void prepararEstado(Estado estado);
void tareaHall();
void tareaRFID();
void tareaTeclado();
void tareaMaquina();
void tareaDHT();
void tareaAnalogicos();
void tareaConfort();
void tareaVentilador();
void tareaIndicadores();
void tareaSonido();
void tareaLCD();
void tareaReloj();
void tareaEEPROM();

AsyncTask tHall(25, true, tareaHall);
AsyncTask tRFID(100, true, tareaRFID);
AsyncTask tTeclado(50, true, tareaTeclado);
AsyncTask tMaquina(10, true, tareaMaquina);
AsyncTask tDHT(PERIODO_DHT, true, tareaDHT);
AsyncTask tAnalogicos(400, true, tareaAnalogicos);
AsyncTask tConfort(1500, true, tareaConfort);
AsyncTask tVentilador(100, true, tareaVentilador);
AsyncTask tIndicadores(25, true, tareaIndicadores);
AsyncTask tSonido(20, true, tareaSonido);
AsyncTask tLCD(200, true, tareaLCD);
AsyncTask tReloj(50, true, tareaReloj);
AsyncTask tEEPROM(5, true, tareaEEPROM);

/* =========================================================================
 * PERSISTENCIA EN EEPROM Y GESTION DE HORARIOS
 * ========================================================================= */

/**
 * @brief Recupera los 3 perfiles desde EEPROM o inicializa los valores predeterminados.
 */
void cargarUsuarios() {
  EEPROM.get(0, datos);
  bool valido = (datos.firma == FIRMA);

  for (byte i = 0; i < N_USUARIOS && valido; i++) {
    Usuario &u = datos.usuarios[i];
    if (u.longitudUid > 10 || u.clave[4] != 0 || u.claveAnterior[4] != 0 ||
        u.nombre[11] != 0 || u.desde >= 1440 || u.hasta >= 1440 ||
        !isfinite(u.met) || !isfinite(u.clo) ||
        u.met < 0.8f || u.met > 4.0f || u.clo < 0.0f || u.clo > 2.0f) {
      valido = false;
    }
    for (byte j = 0; j < 4 && valido; j++) {
      if (u.clave[j] < '0' || u.clave[j] > '9') {
        valido = false;
      }
    }
  }
  if (valido) {
    return;
  }

  memset(&datos, 0, sizeof(datos));
  datos.firma = FIRMA;

  const char* nombres[]    = {"GERENTE", "COORDINADOR", "OPERARIO"};
  const char* claves[]     = {"1234",    "5678",        "9012"};
  const float mets[]       = {1.2f,      1.6f,          2.0f};
  const float clos[]       = {1.0f,      0.7f,          0.6f};
  const uint16_t desde[]   = {420,       480,           360};   /* 07:00, 08:00, 06:00 */
  const uint16_t hasta[]   = {1200,      1080,          1020};  /* 20:00, 18:00, 17:00 */

  for (byte i = 0; i < N_USUARIOS; i++) {
    Usuario &u = datos.usuarios[i];
    strcpy(u.nombre, nombres[i]);
    strcpy(u.clave, claves[i]);
    strcpy(u.claveAnterior, "0000");
    u.usos  = 0;
    u.met   = mets[i];
    u.clo   = clos[i];
    u.desde = desde[i];
    u.hasta = hasta[i];
  }
  guardarPendiente = true;
}

/**
 * @brief Guarda de forma incremental (un byte por ciclo) los cambios pendientes en EEPROM.
 */
void tareaEEPROM() {
  static Datos copia;
  static bool escribiendo = false;
  static unsigned int indice = 0;

  if (!escribiendo) {
    if (!guardarPendiente) {
      return;
    }
    copia = datos;
    guardarPendiente = false;
    escribiendo = true;
    indice = 0;
  }

  const byte* bytes = (const byte*)&copia;
  unsigned int pos = (indice + sizeof(copia.firma)) % sizeof(Datos);
  EEPROM.update(pos, bytes[pos]);
  indice++;

  if (indice >= sizeof(Datos)) {
    escribiendo = false;
    Serial.println(F("EEPROM: perfiles actualizados."));
  }
}

/**
 * @brief Verifica si el usuario tiene permiso de ingreso segun la franja horaria vigente.
 * @param i Indice del usuario (0..2).
 * @return true si el acceso esta dentro de su horario o si el usuario esta saliendo.
 */
bool horarioPermitido(byte i) {
  if (presentes[i]) {
    return true;
  }
  if (!horaValida) {
    return false;
  }
  uint16_t desde = datos.usuarios[i].desde;
  uint16_t hasta = datos.usuarios[i].hasta;
  if (desde < hasta) {
    return (minutoDia >= desde && minutoDia < hasta);
  }
  return (minutoDia >= desde || minutoDia < hasta);
}

/**
 * @brief Formatea una marca de tiempo en segundos a cadena HH:MM:SS.
 * @param hora Tiempo en segundos desde las 00:00.
 * @param salida Buffer de destino.
 * @param n Tamano del buffer.
 */
void imprimirHora(unsigned long hora, char* salida, size_t n) {
  snprintf(salida, n, "%02lu:%02lu:%02lu",
           hora / 3600UL, (hora / 60UL) % 60UL, hora % 60UL);
}

/* =========================================================================
 * TAREA: RELOJ INTERNO (32 BITS) Y COMANDOS SERIAL
 * ========================================================================= */

/**
 * @brief Procesa comandos de configuracion enviados por el Monitor Serie.
 */
void procesarComando() {
  if (largoComando == 5 && comando[0] == 'T') {
    bool valido = true;
    for (byte i = 1; i < 5; i++) {
      if (comando[i] < '0' || comando[i] > '9') {
        valido = false;
      }
    }
    int h = (comando[1] - '0') * 10 + (comando[2] - '0');
    int m = (comando[3] - '0') * 10 + (comando[4] - '0');
    if (valido && h >= 0 && h < 24 && m >= 0 && m < 60) {
      minutoDia = h * 60 + m;
      restoMs = 0;
      relojAnterior = millis();
      horaValida = true;
      Serial.println(F("Hora configurada."));
      return;
    }
  }
  if (largoComando == 2 && comando[0] == 'R' &&
      comando[1] >= '1' && comando[1] <= '3') {
    byte i = comando[1] - '1';
    if (estadoActual != ESTADO_IDLE) {
      Serial.println(F("Espere estado IDLE."));
    } else if (presentes[i]) {
      Serial.println(F("Usuario dentro de sala; registre salida primero."));
    } else {
      alta = i;
      Serial.print(F("Acerque tarjeta RFID para: "));
      Serial.println(datos.usuarios[i].nombre);
    }
    return;
  }
  if (strcmp(comando, "X") == 0) {
    alta = -1;
    Serial.println(F("Registro cancelado."));
    return;
  }
  if (strcmp(comando, "H") == 0) {
    usarHallPuerta = !usarHallPuerta;
    Serial.print(F("Supervision Hall: "));
    Serial.println(usarHallPuerta ? F("ACTIVA") : F("DESACTIVADA"));
    return;
  }
  if (strcmp(comando, "L") == 0) {
    for (byte i = 0; i < N_USUARIOS; i++) {
      Serial.print(datos.usuarios[i].nombre);
      Serial.print(F(": "));
      Serial.print(datos.usuarios[i].longitudUid ? F("RFID OK | PIN:") : F("Sin RFID | PIN:"));
      Serial.print(datos.usuarios[i].clave);
      Serial.print(F(" | Usos:"));
      Serial.println(datos.usuarios[i].usos);
    }
    return;
  }
  Serial.println(F("Comandos: T0800 (hora), R1/R2/R3 (RFID), H (Hall ON/OFF), L (lista), X"));
}

/**
 * @brief Actualiza el reloj de 24 horas usando millis() de 32 bits y lee comandos Serial.
 */
void tareaReloj() {
  unsigned long ahora = millis();
  unsigned long diferencia = ahora - relojAnterior;
  relojAnterior = ahora;

  if (horaValida) {
    restoMs += diferencia;
    minutoDia = (minutoDia + restoMs / 60000UL) % 1440;
    restoMs %= 60000UL;
  }

  for (byte i = 0; i < 16 && Serial.available(); i++) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (largoComando && !comandoLargo) {
        comando[largoComando] = 0;
        procesarComando();
      }
      largoComando = 0;
      comandoLargo = false;
    } else if (largoComando < sizeof(comando) - 1) {
      comando[largoComando++] = c;
    } else {
      comandoLargo = true;
    }
  }
}

/* =========================================================================
 * TAREAS: SENSOR HALL, LECTOR RFID Y TECLADO MATRICIAL
 * ========================================================================= */

/**
 * @brief Supervisa el sensor de efecto Hall KY-024 (DO en pin 2 y AO en A1) con filtro antirrebote.
 */
void tareaHall() {
  hall = analogRead(PIN_HALL_AO);
  int doEstado = digitalRead(PIN_HALL_DO);

  if (!usarHallPuerta) {
    puertaCerrada = true;
    hallListo = true;
    return;
  }

  /* Detecta iman tanto por salida digital DO (HIGH) como por variacion magnetica en AO */
  bool imanPresente = (doEstado == HIGH) || (abs(hall - hallBase) >= HALL_UMBRAL_DELTA);
  bool lectura = HALL_CERRADO_ALTO ? imanPresente : !imanPresente;

  if (lectura != hallCandidato) {
    hallCandidato = lectura;
    hallEstables = 1;
  } else if (hallEstables < 3) {
    hallEstables++;
  }

  if (hallEstables >= 3) {
    puertaCerrada = hallCandidato;
    hallListo = true;
  }
}

/**
 * @brief Lee tarjetas RFID-RC522 para alta/clonacion o inicio de autenticacion.
 */
void tareaRFID() {
  if (estadoActual != ESTADO_IDLE || input != NINGUNO) {
    return;
  }
  if (alta < 0 && usarHallPuerta && (!hallListo || !puertaCerrada)) {
    return;
  }
  if (!rfid.PICC_IsNewCardPresent() || !rfid.PICC_ReadCardSerial()) {
    return;
  }

  byte longitud = rfid.uid.size;
  int8_t encontrado = -1;

  if (longitud && longitud <= 10) {
    for (byte i = 0; i < N_USUARIOS; i++) {
      if (datos.usuarios[i].longitudUid == longitud &&
          memcmp(datos.usuarios[i].uid, rfid.uid.uidByte, longitud) == 0) {
        encontrado = i;
        break;
      }
    }

    if (alta >= 0) {
      if (encontrado < 0 || encontrado == alta) {
        Usuario &u = datos.usuarios[alta];
        memset(u.uid, 0, 10);
        memcpy(u.uid, rfid.uid.uidByte, longitud);
        u.longitudUid = longitud;
        guardarPendiente = true;
        pedido = (Sonido)(GERENTE + alta);
        Serial.print(F("Tarjeta registrada para: "));
        Serial.println(u.nombre);
        alta = -1;
        paginaLCD = 0;
      } else {
        strcpy(motivoError, "Tarj. en otro rol");
        input = FALLA;
      }
    } else if (encontrado >= 0) {
      if (horarioPermitido(encontrado)) {
        candidato = encontrado;
        horaTarjeta = (unsigned long)minutoDia * 60UL + restoMs / 1000UL;
        input = TARJETA;
        Serial.print(F("RFID reconocido: "));
        Serial.println(datos.usuarios[candidato].nombre);
      } else {
        intentos++;
        strcpy(motivoError, "Fuera de horario");
        input = FALLA;
        Serial.println(F("Acceso rechazado: fuera de horario."));
      }
    } else {
      intentos++;
      strcpy(motivoError, "RFID no regist.");
      input = FALLA;
      Serial.println(F("Tarjeta RFID no registrada."));
    }
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

/**
 * @brief Gestiona el teclado matricial 4x4 para navegacion, registro autonomo y validacion de PIN.
 */
void tareaTeclado() {
  char tecla = teclado.getKey();
  if (!tecla || input != NINGUNO) {
    return;
  }

  /* Modo de seleccion de perfil (1-3) para dar de alta o copiar tarjetas desde el teclado */
  if (estadoActual == ESTADO_IDLE && alta >= 0) {
    if (tecla == 'D' || tecla == '*') {
      alta = -1;
    } else if (tecla >= '1' && tecla <= '3') {
      alta = tecla - '1';
      tone(BUZZER, 1300, 60);
    }
    return;
  }

  if (estadoActual == ESTADO_IDLE) {
    if (tecla == 'A') {
      /* Alterna vistas ambientales: PMV -> Temp/Hum -> Luz/Hall */
      if (paginaLCD == 3) {
        paginaLCD = 1;
      } else if (paginaLCD == 1) {
        paginaLCD = 2;
      } else {
        paginaLCD = 3;
      }
    } else if (tecla == 'B') {
      paginaLCD = 0;
      pedirTarjeta = false;
    } else if (tecla == 'C') {
      paginaLCD = 4;
    } else if (tecla == 'D') {
      /* Inicia registro/clonacion autonoma de tarjetas RFID (Perfil 1 por defecto) */
      alta = 0;
      tone(BUZZER, 1400, 80);
      return;
    } else if (tecla == '*') {
      /* Activa o desactiva deteccion de puerta por sensor Hall para pruebas en mesa */
      usarHallPuerta = !usarHallPuerta;
      tone(BUZZER, usarHallPuerta ? 1500 : 900, 70);
      paginaLCD = 2;
    } else if (tecla == '#') {
      /* Avanza el reloj 2 horas para probar restricciones horarias sin necesidad de PC */
      minutoDia = (minutoDia + 120) % 1440;
      horaValida = true;
      paginaLCD = 1;
      tone(BUZZER, 1200, 60);
    } else {
      paginaLCD = 0;
      pedirTarjeta = true;
    }
    tiempoPagina = millis();
    return;
  }

  if (candidato < 0 ||
      (estadoActual != ESTADO_CLAVE && estadoActual != ESTADO_CAMBIO &&
       estadoActual != ESTADO_CONFIRMAR)) {
    return;
  }

  if (tecla == 'D') {
    input = CANCELAR;
    return;
  }
  if (tecla == '*') {
    digitos = 0;
    clave[0] = 0;
    return;
  }
  if (tecla >= '0' && tecla <= '9' && digitos < 4) {
    clave[digitos++] = tecla;
    clave[digitos] = 0;
    #if !BUZZER_ACTIVO
    tone(BUZZER, 1150, 30);
    #endif
    return;
  }
  if (tecla != '#') {
    return;
  }

  if (!horarioPermitido(candidato)) {
    intentos++;
    strcpy(motivoError, "Fuera de horario");
    input = FALLA;
    return;
  }

  Usuario &u = datos.usuarios[candidato];

  if (estadoActual == ESTADO_CLAVE) {
    if (digitos != 4 || strcmp(clave, u.clave) != 0) {
      intentos++;
      strcpy(motivoError, "Clave incorrecta");
      input = FALLA;
    } else if ((u.usos + 1) >= MAX_USOS) {
      /* Al alcanzar el 4to uso exige renovacion obligatoria de contrasena */
      input = RENOVAR;
    } else {
      input = CORRECTA;
    }
  } else if (estadoActual == ESTADO_CAMBIO) {
    bool distinta = (digitos == 4) &&
                    (strcmp(clave, u.clave) != 0) &&
                    (strcmp(clave, u.claveAnterior) != 0);
    for (byte i = 0; i < N_USUARIOS; i++) {
      if (strcmp(clave, datos.usuarios[i].clave) == 0) {
        distinta = false;
      }
    }
    if (distinta) {
      strcpy(nueva, clave);
      input = NUEVA;
    } else {
      intentos++;
      volverACambio = true;
      strcpy(motivoError, "No repetir PIN!");
      input = FALLA;
    }
  } else if (estadoActual == ESTADO_CONFIRMAR) {
    if (digitos == 4 && strcmp(clave, nueva) == 0) {
      strcpy(u.claveAnterior, u.clave);
      strcpy(u.clave, nueva);
      u.usos = 0;
      guardarPendiente = true;
      input = CAMBIADA;
    } else {
      intentos++;
      volverACambio = true;
      strcpy(motivoError, "No coinciden!");
      input = FALLA;
    }
  }
}

/* =========================================================================
 * ACCIONES Y CONFIGURACION DE LAS MAQUINAS DE ESTADOS (STATEMACHINELIB)
 * ========================================================================= */

/**
 * @brief Inicializa variables temporales al ingresar a un estado de la FSM.
 * @param estado Nuevo estado activo.
 */
void prepararEstado(Estado estado) {
  estadoActual = estado;
  tiempoEstado = millis();
  digitos = 0;
  clave[0] = 0;
}

/**
 * @brief Registra entrada/salida del usuario, incrementa contador de usos y guarda en EEPROM.
 */
void confirmarPaso() {
  if (candidato < 0) {
    return;
  }
  Usuario &u = datos.usuarios[candidato];
  presentes[candidato] = !presentes[candidato];
  if (u.usos < MAX_USOS) {
    u.usos++;
  }
  guardarPendiente = true;

  if (presentes[candidato]) {
    cantidad++;
    ultimoIngreso = candidato;
    horaIngreso[candidato] = horaTarjeta;
    char hora[12];
    imprimirHora(horaTarjeta, hora, sizeof(hora));
    Serial.print(F("INGRESO: "));
    Serial.print(u.nombre);
    Serial.print(F(" a las "));
    Serial.println(hora);
  } else {
    if (cantidad > 0) cantidad--;
    Serial.print(F("SALIDA: "));
    Serial.println(u.nombre);
  }

  pmvValido = false;
  solicitudVentilador = false;
  climaDeseado = cantidad ? SIN_DATOS : SIN_PERSONAS;
}

void entrarIdle() {
  prepararEstado(ESTADO_IDLE);
  candidato = -1;
  nueva[0] = 0;
  pedirTarjeta = false;
  volverACambio = false;
  paginaLCD = (cantidad > 0) ? 3 : 0;
}

void entrarClave() {
  prepararEstado(ESTADO_CLAVE);
}

void entrarCambio() {
  prepararEstado(ESTADO_CAMBIO);
  volverACambio = false;
}

void entrarConfirmar() {
  prepararEstado(ESTADO_CONFIRMAR);
}

void entrarOpen() {
  prepararEstado(ESTADO_OPEN);
  intentos = 0;
  nueva[0] = 0;
  volverACambio = false;
  pedido = (Sonido)(GERENTE + candidato);
  if (!usarHallPuerta) {
    confirmarPaso();
  }
  Serial.println(F("OPEN: Acceso autorizado."));
}

void entrarPuerta() {
  prepararEstado(ESTADO_PUERTA);
}

void entrarError() {
  prepararEstado(ESTADO_ERR);
  if (!volverACambio) {
    candidato = -1;
  }
  pedido = ERROR_SON;
  Serial.print(F("ERR: "));
  Serial.println(motivoError);
}

void entrarAlarma() {
  prepararEstado(ESTADO_ALR);
  candidato = -1;
  alta = -1;
  volverACambio = false;
  pedido = ALARMA;
  Serial.println(F("ALR: Alarma activada / Sistema bloqueado."));
}

/**
 * @brief Configura los 8 estados y 25 transiciones de la FSM de control de acceso.
 */
void configurarMaquina() {
  stateMachine.AddTransition(ESTADO_IDLE, ESTADO_ALR, []() {
    return input == INTRUSION || (input == FALLA && intentos >= MAX_INTENTOS);
  });
  stateMachine.AddTransition(ESTADO_IDLE, ESTADO_CLAVE, []() { return input == TARJETA; });
  stateMachine.AddTransition(ESTADO_IDLE, ESTADO_ERR,   []() { return input == FALLA; });

  stateMachine.AddTransition(ESTADO_CLAVE, ESTADO_ALR, []() {
    return input == INTRUSION || (input == FALLA && intentos >= MAX_INTENTOS);
  });
  stateMachine.AddTransition(ESTADO_CLAVE, ESTADO_ERR,    []() { return input == FALLA; });
  stateMachine.AddTransition(ESTADO_CLAVE, ESTADO_CAMBIO, []() { return input == RENOVAR; });
  stateMachine.AddTransition(ESTADO_CLAVE, ESTADO_OPEN,   []() { return input == CORRECTA; });
  stateMachine.AddTransition(ESTADO_CLAVE, ESTADO_IDLE,   []() {
    return input == CANCELAR || (millis() - tiempoEstado >= LIMITE_CLAVE);
  });

  stateMachine.AddTransition(ESTADO_CAMBIO, ESTADO_ALR, []() {
    return input == INTRUSION || (input == FALLA && intentos >= MAX_INTENTOS);
  });
  stateMachine.AddTransition(ESTADO_CAMBIO, ESTADO_ERR,       []() { return input == FALLA; });
  stateMachine.AddTransition(ESTADO_CAMBIO, ESTADO_CONFIRMAR, []() { return input == NUEVA; });
  stateMachine.AddTransition(ESTADO_CAMBIO, ESTADO_IDLE,      []() {
    return input == CANCELAR || (millis() - tiempoEstado >= LIMITE_CLAVE);
  });

  stateMachine.AddTransition(ESTADO_CONFIRMAR, ESTADO_ALR, []() {
    return input == INTRUSION || (input == FALLA && intentos >= MAX_INTENTOS);
  });
  stateMachine.AddTransition(ESTADO_CONFIRMAR, ESTADO_ERR,  []() { return input == FALLA; });
  stateMachine.AddTransition(ESTADO_CONFIRMAR, ESTADO_OPEN, []() { return input == CAMBIADA; });
  stateMachine.AddTransition(ESTADO_CONFIRMAR, ESTADO_IDLE, []() {
    return input == CANCELAR || (millis() - tiempoEstado >= LIMITE_CLAVE);
  });

  stateMachine.AddTransition(ESTADO_OPEN, ESTADO_PUERTA, []() {
    return usarHallPuerta && !puertaCerrada && (millis() - tiempoEstado < AUTORIZACION);
  });
  stateMachine.AddTransition(ESTADO_OPEN, ESTADO_ALR, []() {
    return usarHallPuerta && !puertaCerrada && (millis() - tiempoEstado >= AUTORIZACION);
  });
  stateMachine.AddTransition(ESTADO_OPEN, ESTADO_IDLE, []() {
    return millis() - tiempoEstado >= AUTORIZACION;
  });

  stateMachine.AddTransition(ESTADO_PUERTA, ESTADO_ALR, []() {
    return !puertaCerrada && (millis() - tiempoEstado >= LIMITE_PUERTA);
  });
  stateMachine.AddTransition(ESTADO_PUERTA, ESTADO_IDLE, []() { return puertaCerrada; });

  stateMachine.AddTransition(ESTADO_ERR, ESTADO_ALR,    []() { return input == INTRUSION; });
  stateMachine.AddTransition(ESTADO_ERR, ESTADO_CAMBIO, []() {
    return volverACambio && (millis() - tiempoEstado >= 1500UL);
  });
  stateMachine.AddTransition(ESTADO_ERR, ESTADO_IDLE,   []() {
    return !volverACambio && (millis() - tiempoEstado >= 1500UL);
  });

  stateMachine.AddTransition(ESTADO_ALR, ESTADO_IDLE, []() {
    return (millis() - tiempoEstado >= BLOQUEO) && (!usarHallPuerta || puertaCerrada);
  });

  stateMachine.SetOnEntering(ESTADO_IDLE,      entrarIdle);
  stateMachine.SetOnEntering(ESTADO_CLAVE,     entrarClave);
  stateMachine.SetOnEntering(ESTADO_CAMBIO,    entrarCambio);
  stateMachine.SetOnEntering(ESTADO_CONFIRMAR, entrarConfirmar);
  stateMachine.SetOnEntering(ESTADO_OPEN,      entrarOpen);
  stateMachine.SetOnEntering(ESTADO_PUERTA,    entrarPuerta);
  stateMachine.SetOnEntering(ESTADO_ERR,       entrarError);
  stateMachine.SetOnEntering(ESTADO_ALR,       entrarAlarma);
  stateMachine.SetState(ESTADO_IDLE, false, true);
}

/**
 * @brief Configura los 5 estados y 20 transiciones de la FSM de confort termico.
 */
void configurarMaquinaClima() {
  climaMachine.AddTransition(SIN_PERSONAS, SIN_DATOS, []() { return climaDeseado == SIN_DATOS; });
  climaMachine.AddTransition(SIN_PERSONAS, FRIO,      []() { return climaDeseado == FRIO; });
  climaMachine.AddTransition(SIN_PERSONAS, CONFORT,   []() { return climaDeseado == CONFORT; });
  climaMachine.AddTransition(SIN_PERSONAS, CALOR,     []() { return climaDeseado == CALOR; });

  climaMachine.AddTransition(SIN_DATOS, SIN_PERSONAS, []() { return climaDeseado == SIN_PERSONAS; });
  climaMachine.AddTransition(SIN_DATOS, FRIO,         []() { return climaDeseado == FRIO; });
  climaMachine.AddTransition(SIN_DATOS, CONFORT,      []() { return climaDeseado == CONFORT; });
  climaMachine.AddTransition(SIN_DATOS, CALOR,        []() { return climaDeseado == CALOR; });

  climaMachine.AddTransition(FRIO, SIN_PERSONAS, []() { return climaDeseado == SIN_PERSONAS; });
  climaMachine.AddTransition(FRIO, SIN_DATOS,    []() { return climaDeseado == SIN_DATOS; });
  climaMachine.AddTransition(FRIO, CONFORT,      []() { return climaDeseado == CONFORT; });
  climaMachine.AddTransition(FRIO, CALOR,        []() { return climaDeseado == CALOR; });

  climaMachine.AddTransition(CONFORT, SIN_PERSONAS, []() { return climaDeseado == SIN_PERSONAS; });
  climaMachine.AddTransition(CONFORT, SIN_DATOS,    []() { return climaDeseado == SIN_DATOS; });
  climaMachine.AddTransition(CONFORT, FRIO,         []() { return climaDeseado == FRIO; });
  climaMachine.AddTransition(CONFORT, CALOR,        []() { return climaDeseado == CALOR; });

  climaMachine.AddTransition(CALOR, SIN_PERSONAS, []() { return climaDeseado == SIN_PERSONAS; });
  climaMachine.AddTransition(CALOR, SIN_DATOS,    []() { return climaDeseado == SIN_DATOS; });
  climaMachine.AddTransition(CALOR, FRIO,         []() { return climaDeseado == FRIO; });
  climaMachine.AddTransition(CALOR, CONFORT,      []() { return climaDeseado == CONFORT; });

  climaMachine.SetOnEntering(SIN_PERSONAS, []() { estadoClima = SIN_PERSONAS; });
  climaMachine.SetOnEntering(SIN_DATOS,    []() { estadoClima = SIN_DATOS; });
  climaMachine.SetOnEntering(FRIO,         []() { estadoClima = FRIO; });
  climaMachine.SetOnEntering(CONFORT,      []() { estadoClima = CONFORT; });
  climaMachine.SetOnEntering(CALOR,        []() { estadoClima = CALOR; });
  climaMachine.SetState(SIN_PERSONAS, false, true);
}

/**
 * @brief Evalua intrusiones por puerta abierta, confirma pasos autorizados y actualiza ambas FSM.
 */
void tareaMaquina() {
  if (usarHallPuerta && hallListo && !puertaCerrada &&
      estadoActual != ESTADO_OPEN && estadoActual != ESTADO_PUERTA &&
      estadoActual != ESTADO_ALR) {
    input = INTRUSION;
  }

  if (usarHallPuerta && estadoActual == ESTADO_PUERTA && puertaCerrada) {
    confirmarPaso();
  }

  if (estadoActual == ESTADO_ALR && (millis() - tiempoEstado >= BLOQUEO) &&
      (!usarHallPuerta || puertaCerrada)) {
    intentos = 0;
  }

  stateMachine.Update();
  input = NINGUNO;
  climaMachine.Update();
}

/* =========================================================================
 * TAREAS: SENSORES AMBIENTALES Y MODELO TERMICO FANGER (PMV / PPD)
 * ========================================================================= */

/**
 * @brief Lee temperatura y humedad del DHT11 manteniendo tolerancia a fallos transitorios.
 */
void tareaDHT() {
  dhtIntentado = true;
  float h = dht.readHumidity();
  float t = dht.readTemperature();

  if (isfinite(t) && isfinite(h) && t >= 0.0f && t <= 50.0f && h >= 0.0f && h <= 100.0f) {
    temperatura = t;
    humedad = h;
    ultimaMedida = millis();
    ambienteValido = true;
  } else if (!(ambienteValido && (millis() - ultimaMedida < VIGENCIA_DHT))) {
    ambienteValido = false;
    pmvValido = false;
    solicitudVentilador = false;
    climaDeseado = cantidad ? SIN_DATOS : SIN_PERSONAS;
  }
}

/**
 * @brief Lee el sensor analogico de luz LDR (HW-486) y calcula el porcentaje de iluminacion.
 */
void tareaAnalogicos() {
  luz = analogRead(PIN_LDR);
  /* Calibracion HW-486: menor ADC = mayor intensidad luminica */
  luzPorcentaje = ((1023.0f - (float)luz) / 1023.0f) * 100.0f;
  if (luzPorcentaje < 0.0f) luzPorcentaje = 0.0f;
  if (luzPorcentaje > 100.0f) luzPorcentaje = 100.0f;
}

/**
 * @brief Calcula el Voto Medio Estimado (PMV) segun la norma ISO 7730 (Fanger).
 * @param ta  Temperatura del aire (C).
 * @param tr  Temperatura radiante media (C).
 * @param vr  Velocidad relativa del aire (m/s).
 * @param rh  Humedad relativa (%).
 * @param met Tasa metabolica (met).
 * @param clo Aislamiento termico de la ropa (clo).
 * @return Indice PMV en escala [-3.0, +3.0].
 */
float calcularPMV(float ta, float tr, float vr, float rh, float met, float clo) {
  float pa  = rh * 10.0f * expf(16.6536f - 4030.183f / (ta + 235.0f));
  float icl = 0.155f * clo;
  float m   = met * 58.15f;
  float mw  = m;
  float fcl = (icl <= 0.078f) ? (1.0f + 1.29f * icl) : (1.05f + 0.645f * icl);
  float hcf = 12.1f * sqrtf(vr);
  float taa = ta + 273.0f;
  float tra = tr + 273.0f;
  float tcla = taa + (35.5f - ta) / (3.5f * (6.45f * icl + 0.1f));

  float p1 = icl * fcl;
  float p2 = p1 * 3.96f;
  float p3 = p1 * 100.0f;
  float p4 = p1 * taa;
  float p5 = 308.7f - 0.028f * mw + p2 * powf(tra / 100.0f, 4);

  float xn = tcla / 100.0f;
  float xf = tcla / 50.0f;
  float hc = hcf;
  byte iter = 0;

  while (fabsf(xn - xf) > 0.00015f && iter < 150) {
    xf = (xf + xn) / 2.0f;
    float hcn = 2.38f * powf(fabsf(100.0f * xf - taa), 0.25f);
    hc = (hcf > hcn) ? hcf : hcn;
    xn = (p5 + p4 * hc - p2 * powf(xf, 4)) / (100.0f + p3 * hc);
    iter++;
  }

  if (fabsf(xn - xf) > 0.00015f || !isfinite(xn)) {
    return NAN;
  }

  float tcl = 100.0f * xn - 273.0f;
  float hl1 = 3.05f * 0.001f * (5733.0f - 6.99f * mw - pa);
  float hl2 = (mw > 58.15f) ? (0.42f * (mw - 58.15f)) : 0.0f;
  float hl3 = 1.7f * 0.00001f * m * (5867.0f - pa);
  float hl4 = 0.0014f * m * (34.0f - ta);
  float hl5 = 3.96f * fcl * (powf(xn, 4) - powf(tra / 100.0f, 4));
  float hl6 = fcl * hc * (tcl - ta);

  return (0.303f * expf(-0.036f * m) + 0.028f) * (mw - hl1 - hl2 - hl3 - hl4 - hl5 - hl6);
}

/**
 * @brief Calcula el Porcentaje Previsto de Insatisfechos (PPD) a partir del indice PMV.
 * @param voto Valor PMV calculado.
 * @return Porcentaje PPD (5%..100%).
 */
float calcularPPD(float voto) {
  return 100.0f - 95.0f * expf(-0.03353f * powf(voto, 4) - 0.2179f * voto * voto);
}

/**
 * @brief Calcula el PMV y PPD promedio de los perfiles presentes en la sala y define la demanda termica.
 */
void tareaConfort() {
  errorCalculoPMV = false;
  pmvValido = false;
  solicitudVentilador = false;

  if (!cantidad) {
    climaDeseado = SIN_PERSONAS;
    return;
  }
  if (!ambienteValido || (millis() - ultimaMedida >= VIGENCIA_DHT)) {
    climaDeseado = SIN_DATOS;
    return;
  }

  float sumaPMV = 0.0f;
  float sumaPPD = 0.0f;
  float velocidad = ventilador ? V_ENCENDIDO : V_APAGADO;

  /* Temperatura radiante media modulada por iluminacion (LDR) y carga termica por ocupacion */
  float aporteSolar = (luzPorcentaje / 100.0f) * 2.0f;
  float aporteOcupantes = (float)cantidad * 0.4f;
  float tempRadiante = temperatura + aporteSolar + aporteOcupantes;

  for (byte i = 0; i < N_USUARIOS; i++) {
    if (!presentes[i]) {
      continue;
    }
    Usuario &u = datos.usuarios[i];
    float vr = velocidad;
    if (u.met > 1.0f) {
      vr += 0.3f * (u.met - 1.0f);
    }
    float voto = calcularPMV(temperatura, tempRadiante, vr, humedad, u.met, u.clo);
    if (!isfinite(voto)) {
      errorCalculoPMV = true;
      climaDeseado = SIN_DATOS;
      return;
    }
    sumaPMV += voto;
    sumaPPD += calcularPPD(voto);
  }

  pmv = sumaPMV / (float)cantidad;
  ppd = sumaPPD / (float)cantidad;
  pmvValido = true;

  if (pmv > PMV_LIMITE) {
    climaDeseado = CALOR;
    solicitudVentilador = true;
  } else if (pmv < -PMV_LIMITE) {
    climaDeseado = FRIO;
  } else {
    climaDeseado = CONFORT;
    solicitudVentilador = ventilador && (pmv > PMV_APAGAR);
  }
}

/* =========================================================================
 * TAREAS: ACTUADORES (VENTILADOR, LED RGB, BUZZER Y PANTALLA LCD 16x2)
 * ========================================================================= */

/**
 * @brief Controla el rele del ventilador con histeresis y tiempo minimo de conmutacion.
 */
void tareaVentilador() {
  bool objetivo = pmvValido && cantidad && solicitudVentilador &&
                  ambienteValido && (millis() - ultimaMedida < VIGENCIA_DHT);
  if (objetivo == ventilador) {
    return;
  }
  bool inmediato = !pmvValido || !cantidad || (climaDeseado == FRIO) ||
                   !ambienteValido || (millis() - ultimaMedida >= VIGENCIA_DHT);
  if (!inmediato && (millis() - tiempoRele < MIN_RELE)) {
    return;
  }

  ventilador = objetivo;
  tiempoRele = millis();
  digitalWrite(RELE, ventilador ? RELE_ON : RELE_OFF);
  Serial.println(ventilador ? F("Ventilador: ENCENDIDO") : F("Ventilador: APAGADO"));
}

/**
 * @brief Controla el LED RGB de anodo comun segun el estado del sistema.
 */
void tareaIndicadores() {
  bool rojo  = false;
  bool verde = false;
  bool azul  = false;

  if (estadoActual == ESTADO_ALR) {
    /* Parpadeo rojo rapido en estado de alarma */
    rojo = ((millis() / 250UL) % 2UL) == 0;
  } else if (estadoActual == ESTADO_ERR) {
    rojo = true;
  } else if (estadoActual == ESTADO_OPEN || estadoActual == ESTADO_PUERTA) {
    verde = true;
  } else if (estadoActual == ESTADO_CLAVE) {
    verde = true;
    azul  = true;  /* Cian: esperando contrasena */
  } else if (estadoActual == ESTADO_CAMBIO || estadoActual == ESTADO_CONFIRMAR) {
    rojo  = true;
    azul  = true;  /* Magenta: renovacion de clave */
  } else if (alta >= 0) {
    rojo  = true;
    verde = true;
    azul  = true;  /* Blanco: modo registro de tarjetas */
  } else {
    azul  = true;  /* Azul: sistema en reposo IDLE */
  }

  digitalWrite(LED_R, rojo  ? LED_ON : LED_OFF);
  digitalWrite(LED_G, verde ? LED_ON : LED_OFF);
  digitalWrite(LED_B, azul  ? LED_ON : LED_OFF);
}

/**
 * @brief Genera o detiene la senal acustica del buzzer segun su tipo (pasivo/activo).
 * @param encendido true para emitir sonido; false para silenciar.
 * @param freq Frecuencia en Hz (aplicable a buzzer pasivo).
 */
void buzzerSalida(bool encendido, unsigned int freq) {
#if BUZZER_ACTIVO
  (void)freq;
  digitalWrite(BUZZER, encendido ? HIGH : LOW);
#else
  if (encendido) {
    tone(BUZZER, freq);
  } else {
    noTone(BUZZER);
  }
#endif
}

/**
 * @brief Ejecuta secuencias sonoras no bloqueantes para cada perfil y evento de seguridad.
 */
void tareaSonido() {
  if (pedido != SILENCIO) {
    sonidoActual = pedido;
    pedido = SILENCIO;
    faseSonido = 0;
    tiempoSonido = millis();
    buzzerSalida(true, frecuencias[sonidoActual - 1]);
  }
  if (sonidoActual == SILENCIO) {
    return;
  }
  byte fila = sonidoActual - 1;
  if (millis() - tiempoSonido < patrones[fila][faseSonido]) {
    return;
  }
  tiempoSonido = millis();
  faseSonido++;
  if (faseSonido >= pasos[fila]) {
    sonidoActual = SILENCIO;
    buzzerSalida(false, 0);
    return;
  }
  buzzerSalida((faseSonido % 2) == 0, frecuencias[fila]);
}

/**
 * @brief Escribe una linea exacta de 16 caracteres en la LCD sin limpiar toda la pantalla.
 * @param fila Numero de fila (0 o 1).
 * @param mensaje Cadena de texto a mostrar.
 */
void escribirLCD(byte fila, const char* mensaje) {
  char texto[17];
  snprintf(texto, sizeof(texto), "%-16.16s", mensaje);
  lcd.setCursor(0, fila);
  lcd.print(texto);
}

/**
 * @brief Actualiza la interfaz de usuario en la LCD 16x2 cumpliendo todos los criterios visuales.
 */
void tareaLCD() {
  char a[17] = "";
  char b[17] = "";

  if (paginaLCD != 0 && paginaLCD != 3 && (millis() - tiempoPagina >= 8000UL)) {
    paginaLCD = (cantidad > 0) ? 3 : 0;
  }

  if (estadoActual == ESTADO_ALR) {
    unsigned long trans = millis() - tiempoEstado;
    unsigned long rest  = (trans < BLOQUEO) ? (BLOQUEO - trans + 999UL) / 1000UL : 0;
    snprintf(a, sizeof(a), "ALR BLOQUEO %02lus", rest);
    if (!puertaCerrada && usarHallPuerta) {
      strcpy(b, "PUERTA ABIERTA! ");
    } else {
      snprintf(b, sizeof(b), "INTENTOS:%u/%u", intentos, MAX_INTENTOS);
    }
  } else if (estadoActual == ESTADO_ERR) {
    strcpy(a, "ERR ACCESO DENEG");
    snprintf(b, sizeof(b), "%-16.16s", motivoError);
  } else if (estadoActual == ESTADO_OPEN || estadoActual == ESTADO_PUERTA) {
    unsigned long limite = (estadoActual == ESTADO_OPEN) ? AUTORIZACION : LIMITE_PUERTA;
    unsigned long trans  = millis() - tiempoEstado;
    unsigned long rest   = (trans < limite) ? (limite - trans + 999UL) / 1000UL : 0;
    snprintf(a, sizeof(a), "OPEN %02lus PERMIT.", rest);
    if (!usarHallPuerta) {
      snprintf(b, sizeof(b), "BIENV. %-9.9s", datos.usuarios[candidato].nombre);
    } else {
      strcpy(b, (estadoActual == ESTADO_OPEN) ? "ABRA LA PUERTA  " : "CIERRE LA PUERTA");
    }
  } else if (estadoActual == ESTADO_CLAVE || estadoActual == ESTADO_CAMBIO ||
             estadoActual == ESTADO_CONFIRMAR) {
    unsigned long trans = millis() - tiempoEstado;
    unsigned long rest  = (trans < LIMITE_CLAVE) ? (LIMITE_CLAVE - trans + 999UL) / 1000UL : 0;

    if (estadoActual == ESTADO_CLAVE && candidato >= 0) {
      snprintf(a, sizeof(a), "PIN %02lus %.7s", rest, datos.usuarios[candidato].nombre);
    } else if (estadoActual == ESTADO_CAMBIO) {
      snprintf(a, sizeof(a), "NEW %02lus CLAVE 4", rest);
    } else {
      snprintf(a, sizeof(a), "CNF %02lus REPITA", rest);
    }

    if (!digitos) {
      if (estadoActual == ESTADO_CLAVE && candidato >= 0) {
        snprintf(b, sizeof(b), "USO %u/%u: DIG+#", datos.usuarios[candidato].usos + 1, MAX_USOS);
      } else {
        strcpy(b, "4 DIGITOS + #   ");
      }
    } else {
      for (byte i = 0; i < digitos; i++) {
        b[i] = '*';
      }
      b[digitos] = 0;
      if (digitos == 4) {
        strcat(b, "   [# OK]");
      }
    }
  } else if (alta >= 0) {
    snprintf(a, sizeof(a), "ALTA [1-3] %s", datos.usuarios[alta].longitudUid ? "OK" : "--");
    snprintf(b, sizeof(b), "%u:%-14.14s", alta + 1, datos.usuarios[alta].nombre);
  } else if (paginaLCD == 1) {
    if (!ambienteValido || (millis() - ultimaMedida >= VIGENCIA_DHT)) {
      strcpy(a, "IDLE DHT11 ERROR");
      strcpy(b, dhtIntentado ? "REVISE SENSOR   " : "LEYENDO DHT11...");
    } else {
      char t[9], h[9];
      dtostrf(temperatura, 1, 1, t);
      dtostrf(humedad, 1, 0, h);
      snprintf(a, sizeof(a), "T:%sC H:%s%% %uP", t, h, (unsigned)cantidad);
      snprintf(b, sizeof(b), "HORA %02u:%02u V:%s",
               (unsigned)(minutoDia / 60), (unsigned)(minutoDia % 60),
               ventilador ? "ON" : "OF");
    }
  } else if (paginaLCD == 2) {
    snprintf(a, sizeof(a), "LUZ:%2d%% HALL:%s",
             (int)luzPorcentaje,
             !usarHallPuerta ? "OFF" : (puertaCerrada ? "CER" : "ABI"));
    snprintf(b, sizeof(b), "AO:%4d DO:%d   ", hall, digitalRead(PIN_HALL_DO));
  } else if (paginaLCD == 3) {
    if (pmvValido && ambienteValido && (millis() - ultimaMedida < VIGENCIA_DHT)) {
      char v[9], p[9];
      dtostrf(pmv, 1, 2, v);
      dtostrf(ppd, 1, 0, p);
      snprintf(a, sizeof(a), "PMV:%s PPD:%s%%", v, p);
      const char* clima = (estadoClima == CALOR) ? "CALOR" :
                          (estadoClima == FRIO)  ? "FRIO " : "CONF ";
      snprintf(b, sizeof(b), "IDLE %s FAN:%s", clima, ventilador ? "ON" : "OF");
    } else {
      strcpy(a, "IDLE PMV ESPERA ");
      if (!cantidad) {
        strcpy(b, "SALA VACIA (0P) ");
      } else if (!ambienteValido) {
        strcpy(b, "SIN DATOS DHT11 ");
      } else {
        strcpy(b, "CALCULANDO...   ");
      }
    }
  } else if (paginaLCD == 4) {
    if (ultimoIngreso >= 0) {
      snprintf(a, sizeof(a), "ULT:%-12.12s", datos.usuarios[ultimoIngreso].nombre);
      imprimirHora(horaIngreso[ultimoIngreso], b, sizeof(b));
    } else {
      strcpy(a, "ULTIMO INGRESO  ");
      strcpy(b, "SIN REGISTROS   ");
    }
  } else {
    bool registrada = false;
    for (byte i = 0; i < N_USUARIOS; i++) {
      if (datos.usuarios[i].longitudUid) {
        registrada = true;
      }
    }
    if (!registrada) {
      strcpy(a, "IDLE SIN TARJETA");
      strcpy(b, "PULSE [D] ALTA  ");
    } else {
      snprintf(a, sizeof(a), "IDLE %02u:%02u %uP",
               (unsigned)(minutoDia / 60), (unsigned)(minutoDia % 60), (unsigned)cantidad);
      strcpy(b, pedirTarjeta ? "PASE RFID PRIM. " : "PASE TARJETA... ");
    }
  }

  escribirLCD(0, a);
  escribirLCD(1, b);
}

/* =========================================================================
 * SETUP Y LOOP PRINCIPAL
 * ========================================================================= */
void setup() {
  digitalWrite(RELE, RELE_OFF);
  pinMode(RELE, OUTPUT);

  digitalWrite(BUZZER, LOW);
  pinMode(BUZZER, OUTPUT);

  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(LED_B, OUTPUT);
  digitalWrite(LED_R, LED_OFF);
  digitalWrite(LED_G, LED_OFF);
  digitalWrite(LED_B, LED_OFF);

  pinMode(PIN_HALL_DO, INPUT_PULLUP);
  pinMode(PIN_HALL_AO, INPUT);
  pinMode(PIN_LDR, INPUT);

  Serial.begin(9600);
  lcd.begin(16, 2);
  escribirLCD(0, "Iniciando...    ");
  escribirLCD(1, "Control Acceso  ");

  /* Calibracion automatica del punto base magnetico del sensor Hall */
  long sumaHall = 0;
  for (byte i = 0; i < 16; i++) {
    sumaHall += analogRead(PIN_HALL_AO);
  }
  hallBase = (int)(sumaHall / 16L);

  cargarUsuarios();

#if RESTABLECER_CLAVES
  strcpy(datos.usuarios[0].clave, "1234");
  strcpy(datos.usuarios[1].clave, "5678");
  strcpy(datos.usuarios[2].clave, "9012");
  for (byte i = 0; i < N_USUARIOS; i++) {
    strcpy(datos.usuarios[i].claveAnterior, "0000");
    datos.usuarios[i].usos = 0;
  }
  guardarPendiente = true;
#endif

  SPI.begin();
  rfid.PCD_Init();
  dht.begin();

  configurarMaquina();
  configurarMaquinaClima();

  relojAnterior = millis();
  tiempoRele = millis() - MIN_RELE;

  Serial.println(F("=== SISTEMA LISTO ==="));
  Serial.println(F("Teclado IDLE: [A] Clima/PMV | [B] Inicio | [C] Ult.Ingreso | [D] Alta RFID | [*] Hall | [#] +2h"));

  tHall.Start();
  tRFID.Start();
  tTeclado.Start();
  tMaquina.Start();
  tDHT.Start();
  tAnalogicos.Start();
  tConfort.Start();
  tVentilador.Start();
  tIndicadores.Start();
  tSonido.Start();
  tLCD.Start();
  tReloj.Start();
  tEEPROM.Start();
}

void loop() {
  tReloj.Update();
  tHall.Update();
  tRFID.Update();
  tTeclado.Update();
  tMaquina.Update();
  tDHT.Update();
  tAnalogicos.Update();
  tConfort.Update();
  tVentilador.Update();
  tIndicadores.Update();
  tSonido.Update();
  tLCD.Update();
  tEEPROM.Update();
}