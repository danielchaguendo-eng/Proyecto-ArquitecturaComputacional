# Sistema de Confort Térmico y Control de Acceso (Arduino Mega 2560)

Proyecto de **Arquitectura Computacional** — Universidad del Cauca, Ingeniería de Sistemas.

**Autores:** David Santiago Bolaños López · Samuel Cerón Garcés · Daniel Alexander Chaguendo

Sistema embebido que controla el acceso con **tarjeta RFID + clave numérica** y mantiene el **confort térmico** calculando el índice **PMV/PPD** (ISO 7730, Fanger) para encender un ventilador. Se programa sin bloqueos con **dos máquinas de estados finitos** (`StateMachineLib`) y **13 tareas asíncronas** (`AsyncTaskLib`) controladas con `millis()`.

## Características

| Módulo | Qué hace |
|---|---|
| Control de acceso | Tarjeta RFID (RC522) y después clave de 4 dígitos. 3 intentos fallidos → bloqueo temporal de 15 s con alarma. |
| Perfiles y horarios | 3 perfiles en EEPROM (Gerente, Coordinador, Operario) con tarjeta, clave, franja horaria y parámetros térmicos propios. El reloj de 24 h se lleva con `millis()` (sin RTC). |
| Seguridad de la puerta | Sensor Hall KY-024 (AO + DO): puerta abierta sin autorización, o abierta más de 10 s tras un acceso, activa la alarma. |
| Claves | Renovación obligatoria en el 4.º uso, con confirmación; no se puede repetir la actual, la anterior ni la de otro perfil. |
| Confort térmico | DHT11 + LDR + ocupación → PMV/PPD promedio de los perfiles presentes → relé del ventilador con histéresis y tiempo mínimo de conmutación. |
| Interfaz | LCD 16x2 (estado, cuenta regresiva, clave enmascarada, ambiente, mensajes), LED RGB y buzzer pasivo con un patrón por perfil. |

## Hardware

Arduino Mega 2560, RC522 + 3 tarjetas, teclado matricial 4x4, LCD 16x2 (4 bits), DHT11, LDR HW-486, sensor Hall KY-024, LED RGB de ánodo común, buzzer pasivo, módulo relé (activo en LOW) y ventilador de 5 V.

| Componente | Pines |
|---|---|
| RC522 | SS 53, RST 49, MISO 50, MOSI 51, SCK 52 |
| Teclado 4x4 | Filas 36, 38, 40, 42 · Columnas 44, 46, 48, 34 |
| LCD 16x2 | RS 28, E 29, D4 30, D5 31, D6 32, D7 33 |
| DHT11 | 22 |
| LDR | A0 |
| Sensor Hall | AO → A1 · DO → 2 |
| LED RGB (ánodo común) | R 26, G 25, B 27 |
| Buzzer pasivo | 11 |
| Relé del ventilador | 8 |

Esquema: `docs/diagramas/conexiones.png`.

## Librerías (Arduino IDE → Administrador de bibliotecas)

`StateMachineLib` y `AsyncTaskLib` (Luis Llamas) · `Keypad` · `MFRC522` · `DHT sensor library` + `Adafruit Unified Sensor` · `LiquidCrystal`, `EEPROM` y `SPI` (incluidas con el IDE).

## Cómo usarlo

1. Abrir `firmware/ConfortTermico/ConfortTermico.ino`, seleccionar **Arduino Mega or Mega 2560** y cargar.
2. **Registrar tarjetas:** en reposo, tecla **D** y luego **1/2/3** para elegir el perfil; pasar la tarjeta. (También por serial: `R1`, `R2`, `R3`.)
3. **Entrar/salir:** pasar la tarjeta → digitar la clave de 4 dígitos + `#` (`*` borra, `D` cancela) → abrir y cerrar la puerta dentro del tiempo autorizado.
4. Claves y franjas por defecto:

| Perfil | Clave | Franja |
|---|---|---|
| Gerente | 1234 | 07:00 – 20:00 |
| Coordinador | 5678 | 08:00 – 18:00 |
| Operario | 9012 | 06:00 – 17:00 |

5. **Teclas en reposo:** `A` ambiente/PMV · `B` inicio · `C` último ingreso · `D` alta de tarjetas · `*` activa/desactiva el Hall (pruebas en mesa) · `#` avanza el reloj 2 h.
6. **Monitor serie (9600):** `T0800` fija la hora · `R1/R2/R3` alta de tarjeta · `H` Hall ON/OFF · `L` lista de perfiles · `X` cancela.

El reloj arranca a las 08:00 en cada reinicio; ajústelo con `T`.

## Máquinas de estados

| Control de acceso (8 estados, 25 transiciones) | Confort térmico (5 estados, 20 transiciones) |
|---|---|
| ![Acceso](docs/diagramas/maquina_acceso.png) | ![Clima](docs/diagramas/maquina_clima.png) |

## Pruebas

* `pruebas/`: un sketch por componente (DHT11, LDR, teclado, LCD, Hall, LED RGB, ventilador, RFID, buzzer, EEPROM).
* `docs/test_backlog.md`: Test Backlog con resultados.
* `test/sim/`: simula el firmware completo en el PC con hardware virtual (45 verificaciones: registro, acceso, puerta, alarma, intrusión, cambio de clave, horarios, PMV y ventilador).

```bash
cd test/sim
g++ -std=c++14 -w -Istubs sim_main.cpp sim_arduino.cpp -o sim && ./sim
```

> La simulación valida la lógica en el PC; **no sustituye** las pruebas en el hardware real. Las librerías `StateMachineLib` y `AsyncTaskLib` se reemplazan allí por réplicas mínimas.

## Documentación (Doxygen)

```bash
doxygen Doxyfile      # genera docs/doxygen/html/index.html
```

## Estructura

```
firmware/ConfortTermico/   código final (ConfortTermico.ino)
pruebas/                   sketches de prueba por componente
test/sim/                  simulación en PC
docs/                      diagramas (.dot y .png) y Test Backlog
Doxyfile                   configuración de Doxygen
```
