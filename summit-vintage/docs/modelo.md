# Modelo vintage de osciladores: Diverge y Drift

Este documento explica qué hace el parche `vintage`, en qué datos se basa
cada número, cómo se aplica dentro del firmware, qué se probó y qué falta.

## Qué cambia

En el Summit original, los controles **Diverge** y **Drift** de cada sonido
hacen esto (del firmware, `docs/findings` de gipfel_mpe, y de la
lectura de `osc_drift_update` en 0x08013844):

- **Diverge:** suma a cada oscilador un desvío fijo de una tabla de 48
  valores (`diverge_rand`) por la cantidad del control. Las voces 9 a 16
  repiten los valores de las voces 1 a 8.
- **Drift:** un solo valor al azar por parte y por oscilador, compartido por
  todas las voces. Cada oscilador elige un objetivo nuevo cada 10, 13,1 o
  15,7 segundos y se acerca de a poco (1/64 del camino cada 100 ms, de la
  lectura de `osc_drift_update`). Todo el acorde sube y baja junto. Al máximo
  llega a ±50 cents.
- Los dos son una fracción fija de semitono: los mismos cents en todas las
  octavas.

Con el parche, esos dos controles manejan un modelo de un oscilador analógico
real (clase Prophet-5 / OB-Xa). Diverge, además, le da a cada voz su propio
volumen y su propia profundidad de envolventes, apenas distintos (ver
[Volumen y envolventes por voz](#volumen-y-envolventes-por-voz-3-4-y-5)).
Si un sonido tiene Diverge y Drift en 0, suena exactamente igual que en el
original.

## El modelo

Para cada voz `v` y oscilador `o`, en cents:

**Parte fija (control Diverge).** Errores de calibración que quedan para
siempre en cada oscilador:

1. **Residuo del autotune:** un desvío fijo, distinto en cada oscilador.
2. **Error de seguimiento (tracking):** cada oscilador tiene una escala de
   volt/octava apenas distinta, así que el error crece a medida que te alejás
   de C4, para arriba y para abajo. Esto es la mejora #5.
3. **Agudos bemoles:** el oscilador tarda un tiempo fijo en reiniciar cada
   ciclo, así que en las notas agudas cada ciclo dura un poco más y la nota
   baja. Casi nada en los graves, notable arriba.

**Parte que se mueve (control Drift).** Cambios mientras tocás:

4. **Temperatura:** una del equipo entero, que cambia muy despacio (unos
   50 s), más una propia de cada voz (unos 6 s). Cada oscilador reacciona
   distinto (su coeficiente de temperatura), y el efecto crece cuanto más
   aguda es la nota.
5. **Deriva 1/f:** un movimiento lento y aleatorio propio de cada oscilador,
   en dos bandas (unos 0,1 Hz y 0,4 Hz).

**Escala por octava (#2).** Un ajuste de gusto, no parte del modelo físico:
multiplica todo por `2^(escala × octavas desde C4)`. Con −100% el batido entre
osciladores queda parejo en todo el teclado. Por defecto está en 0 (el modelo
tal cual).

**Límite:** el desvío total nunca pasa de ±49,6 cents.

### Cómo responden los controles

| Control | Efecto |
|---|---|
| 0 | Sin efecto: el sonido queda como en el original |
| 32 | Un instrumento real típico, bien mantenido |
| 64 | El doble de un instrumento típico |
| 65 a 127 | Crece rápido: un instrumento descuidado. A 127 es 19,5 veces lo típico |

## Valores y fuentes

Los valores son a control 32. Tipo: **dato** = sale de una hoja de datos o de
un manual; **derivado** = cálculo a partir de un dato; **supuesto** = no
encontré datos, es una estimación razonable.

| Parámetro | CEM3340 (Prophet-5 rev3, OB-Xa) | SSM2030 (Prophet-5 rev1/2) | Fuente | Tipo |
|---|---|---|---|---|
| Residuo del autotune | ±0,65 c | ±0,65 c | Paso del autotune del Prophet-5, unos 1,3 c ("un poco más de un semitono" en 0–100 cuentas del firmware), según Profit-5; el residuo es medio paso | derivado |
| Error de seguimiento | hasta ±0,75 c/octava (desvío típico 0,3) | hasta ±1,5 c/octava (desvío típico 0,6) | Hoja de datos del AS3340 (clon del CEM3340): error de escala exponencial ajustado 0,05–0,3 %. 0,05 % = 0,6 c/octava. SSM: el doble | CEM derivado, SSM supuesto |
| Reset que queda tras el ajuste de agudos | 20 ns | 150 ns | SSM2030: 500 ns de bajada del diente de sierra (hoja de datos) × 30 % que deja el ajuste HI V/OCT; CEM: 0,2 µs × 10 %. Ambos según Profit-5 | SSM dato + supuesto, CEM supuesto |
| Efecto a 8,4 kHz | −0,3 c | −2,1 c | Calculado; Profit-5 da −0,2 y −1,8 c | derivado |
| Coeficiente de temperatura | ±0,18 c/octava/°C | ±0,36 c/octava/°C | AS3340: compensación de temperatura ±150 ppm/°C = 0,18 c por octava por °C. SSM: el doble | CEM dato, SSM supuesto |
| Temperatura del equipo | desvío típico 1 °C, unos 50 s | igual | Sin datos | supuesto |
| Temperatura de cada voz | desvío típico 0,5 °C, unos 6 s | igual | Sin datos | supuesto |
| Deriva 1/f | 0,9 c de desvío típico | 1,8 c | Profit-5 (1,5 y 3,0 c × su valor por defecto 0,6), forma en bandas de Profit-5 | estimación de otra emulación |

Dónde está cada fuente:

- **AS3340:** hoja de datos de Alfa RPAR, por ejemplo
  [alfatriode.lv](https://alfatriode.lv/eng/sc/AS3340.pdf) o la copia de
  [Synthrotek](https://store.synthrotek.com/assets/images/AS3340-datasheet.pdf).
  No la pude abrir completa (red bloqueada); los valores vienen del resumen
  del buscador. Conviene verificarlos con el PDF.
- **Profit-5:** [sd88me/mpc-vst-profit5](https://github.com/sd88me/mpc-vst-profit5)
  (MIT), `docs/ENGINE.md` y `src/engine.c`. Emulación de un Prophet-5 con SSM,
  que cita la hoja de datos del SSM2030 y el manual de servicio del Prophet-5
  (secciones 3.3 y 3.4). Su autor dice que varias leyes son "estimaciones
  medidas", no una copia calibrada.
- **OB-Xf:** [surge-synthesizer/OB-Xf](https://github.com/surge-synthesizer/OB-Xf)
  (GPL-3). Varía por voz el filtro, las envolventes, el glide y el volumen,
  pero no modela el drift de los osciladores. Solo lo leímos.
- **Surge XT:** su drift es un único ruido filtrado lento por oscilador, con
  la cantidad que elige el usuario. Confirma el enfoque, no aporta números.

No encontré una medición sistemática de un Prophet-5 o un Oberheim real. Para
llegar más cerca habría que medir uno: grabar cada voz en varias octavas
durante 30–60 minutos y sacar estos mismos números. El banco de pruebas de
gipfel_mpe (`tools/hwrig`) ya mide la afinación de cada voz a partir del audio.

## Cómo se aplica dentro del firmware

El firmware original ya suma a cada voz y oscilador un término propio:
`diverge_amount[parte] × diverge_rand[3v + o] >> 5` (en 1/256 de semitono).
El parche usa ese mismo camino en vez de agregar código en cada cálculo de
afinación.

Solo para una parte cuyo sonido tiene Diverge o Drift por encima de 0 (en
modo Single, solo la parte 0):

1. Pone `diverge_amount` en 32. Así, cada entrada de la tabla es exactamente
   el desvío (1/256 de semitono = 0,39 cents, hasta ±127 = ±49,6 cents).
2. Pone `drift_amount` en 0. El Drift de fábrica multiplica por ese valor
   (0x08013876), así que queda en 0.
3. Escribe en la tabla el desvío del modelo.

Lo hace en tres puntos del firmware, cada uno con un enganche de una sola
llamada:

| Punto | Cuándo | Qué hace el parche |
|---|---|---|
| `mod_tick` → `mod_update(1)` (0x0801457E, el mismo que usa el MPE) | Cada milisegundo | Pone 32/0, avanza la deriva de un oscilador y escribe su entrada (cada oscilador cada 48 ms). Cuando una parte se activa o cambia Single/Multi, escribe todas sus entradas, 12 por milisegundo |
| `voice_alloc` → `voice_glide` (0x08016F5C, también lo usa el MPE) | Al asignar una nota a una voz, antes de calcular su afinación | Escribe las 3 entradas de esa voz para la nota nueva: su primera afinación ya sale con el modelo |
| La rutina que aplica los parámetros → `patch_apply_osc` (0x08017B54, su única llamada) | Cada vez que cambia cualquier parámetro de oscilador | Esa función vuelve a poner los valores de los controles; el parche pone 32/0 de nuevo en el mismo momento |

La octava que necesita el modelo sale de la nota, los desplazamientos del
oscilador y la afinación general, como los suma `osc_pitch` (sin bend ni
Diverge). Una parte con los dos controles en 0 no se toca. Con
`vintage_off`, se devuelven la tabla y los valores originales.

### Por qué así, y no enganchando cada cálculo

La primera versión envolvía las 48 llamadas por milisegundo a `osc_pitch`.
Medido en el simulador a la velocidad de procesador que reproduce al Summit
real (0,3 con el costo del bus SPI, el mismo calibrado que usa gipfel_mpe),
eso no alcanzaba:

| Diseño | Ciclos de 1 ms perdidos cada 300 ms (MPE + vintage, controles en 32) |
|---|---|
| Envolver cada `osc_pitch` | 44 (15 %) |
| Escribir la tabla una vez por milisegundo | 0 |

## Seguridad

Las reglas, y cómo se cumplen:

1. **En 0, igual al original.** Con Diverge y Drift en 0, el parche no
   escribe nada. En la PC: 96.000 de 96.000 afinaciones iguales, la tabla y
   los valores sin tocar. En el simulador: igual que el firmware original.
2. **Cero mensajes nuevos al chip de sonido.** El firmware manda la
   afinación como siempre. Los únicos mensajes que pasan por el parche son
   los 3 niveles de envolvente que el firmware ya manda al empezar cada
   nota: el parche hace ese mismo envío, a la misma voz y al mismo
   parámetro, con un valor que nunca supera al original. En el simulador,
   los mismos tipos de mensaje y la misma cantidad que el original; en la
   PC se verifica que el código del parche llama al chip de sonido desde
   una sola función.
3. **No toca el manejo de notas** ni los tiempos de las envolventes, y no
   reemplaza ninguna función de afinación: seis enganches de una llamada
   cada uno, que llaman a la función original (o a la del MPE) y hacen su
   parte antes o después.
4. **Todo con límites:** ±127 en la tabla (±49,6 cents).
   `vintage_clamp_hits` cuenta cada vez que actúa el límite; en 30 minutos
   simulados a control 32 quedó en 0.
5. **No cambia cómo se guardan los sonidos ni los settings.**

Además: usa solo enteros y no usa memoria con valor inicial (el armador de
parches la rechaza). Ocupa 2,5 KB de código y 1,2 KB de RAM (hay 64 KB
libres de cada uno). En el simulador usa cerca de 0,1 % del procesador con
los controles en 0 y 0,5 % con los controles en 32, y ningún milisegundo
pasa de 6.000 instrucciones. Esas cifras son a una instrucción por ciclo; el
Summit real ejecuta más lento (el calibrado del proyecto es 0,3), así que en
el equipo pesan unas tres veces más. A esa velocidad, con MPE y los controles
en 32, no se pierde ningún ciclo.

**Al activar:** cuando un sonido pasa de 0 a activo (o cambia Single/Multi),
las entradas de esa parte van a 0 en el acto y los valores del modelo llegan
en los 4 ms siguientes: un arranque afinado que en seguida toma su carácter,
nunca valores viejos de un ajuste anterior.

**Lo que el modelo no ve:** la octava de cada oscilador sale de la nota sin
el pitch bend. Con bends grandes del MPE, la parte que depende de la octava
se calcula en la nota sin doblar: unos pocos cents de diferencia a control 32.

## Tests

**En la PC** (`tests/host/run.sh`): el código del parche contra un firmware
simulado que sigue el código documentado de `osc_pitch`, `osc_drift_update` y
`patch_apply_osc`, en el orden real de `mod_tick` (la deriva de fábrica se
actualiza después de las afinaciones). 47 chequeos, todos pasan. Entre ellos:

- Diverge y Drift en 0: nada tocado, idéntico al original (96.000 de 96.000).
- Parche apagado: idéntico al original, aunque los controles estén arriba.
- Apagado mientras estaba activo: vuelven la tabla y los valores originales.
- Cada afinación es la nota más su entrada de la tabla, y el Drift de fábrica
  queda en 0.
- Las 16 voces se mueven cada una por su cuenta (correlación media 0,09).
- Drift 32 en C4 (CEM3340): 0,99 cents de desvío típico.
- Una nota nueva sale con sus valores desde la primera afinación (Diverge 127,
  de C1 a C8): error 0.
- Cambiar cualquier parámetro de oscilador con el modelo activo: ningún salto
  y ninguna deriva de fábrica (Diverge 127, 100 y 64).
- Apagado después de llevar los controles a 0: vuelve la tabla original.
- Diverge 127 → 0 → 1 con notas sonando: ningún valor viejo (error 0).
- Volumen y envolventes por voz: con Diverge en 0 o el parche apagado, los
  valores del original; con Diverge arriba, un solo envío por envolvente,
  nunca por encima del original ni por debajo de la mitad, la misma
  fracción en cada nota de una voz, cada parte según su propio Diverge.
- Modo Single: la parte 2 queda intacta. Modo Multi: una parte con los
  controles en 0 queda intacta; al pasar de Single a Multi se rehacen las
  entradas.
- 30 minutos simulados: temperatura y deriva estables, sin usar el límite.

Con `GIPFEL=<carpeta de gipfel_mpe>` también compila para el Cortex-M4 con
los flags del proyecto y verifica que la única llamada al chip de sonido sea
`fpga_voice_write` desde `vintage_env_write`, y que no haya punto flotante,
librería de C ni `.data`. (Ese chequeo tenía un error: por cómo estaba
escrito el comando, nunca podía fallar. Está arreglado y probado con una
llamada de más agregada a propósito.)

**En el simulador del Summit de gipfel_mpe** (con el firmware oficial 2.2):

- El parche se arma y verifica contra el firmware real, solo y junto al MPE.
- `tests/sim/test_vintage.py`: 24 tests, todos pasan. Incluyen: con los
  controles en 0 idéntico al original; los mismos mensajes al chip de sonido;
  apagado devuelve lo original (también después de llevar los controles a 0);
  cambiar un parámetro de oscilador no mueve la afinación; la primera
  afinación de una nota nueva ya tiene sus valores; menos de 1 % de
  procesador y ningún milisegundo por encima de 6.000 instrucciones; ningún
  ciclo perdido a la velocidad del Summit real, con MPE y los controles en 32;
  el Filter Diverge.
- Volumen y envolventes por voz, en el simulador con notas en poly, unison
  y mono legato, cada una con su velocity: las 3 escrituras enganchadas son
  las únicas que mandan esos valores al chip de sonido (ninguna otra ruta,
  tampoco la cola); con Diverge en 0, iguales al original; con Diverge 32,
  las mismas escrituras en el mismo orden, cada valor como mucho el
  original, una fracción fija por voz, y la voz más fuerte igual al
  original.
- Los tests de los problemas A, B, de la reactivación y del volumen por voz
  se probaron con cada arreglo desactivado (o roto) a propósito: todos
  fallan, así que de verdad los detectan.
- Los tests del propio MPE contra MPE + vintage (`tests/sim/vintage_as_mpe.py`):
  156 pasan. Las 3 diferencias son la etiqueta de versión, que el build
  cambia a propósito a "MPV1". Una prueba ("la parte normal suena exactamente
  como el original") depende del momento exacto de cada nota: el MPE solo
  falla igual si la entrada llega 0,2 ms más tarde, así que según el código
  armado pasa o no; en la última corrida pasó. En esa prueba los controles
  están en 0.

**El Drift de fábrica en el simulador:** sí se mueve, pero elige su primer
objetivo recién a los 10 segundos, así que las pruebas cortas no lo ven
(antes decíamos, por error, que no se movía nunca). En una captura de 32
segundos a Drift 32, las tres voces de un acorde suben juntas hasta unos
8 cents; con el parche, cada voz se mueve por su cuenta dentro de unos
±3 cents. Gráfico: [reddit/stock-vs-vintage.png](reddit/stock-vs-vintage.png).
Que el parche lo apague se probó en la PC, con un firmware simulado que
sigue el código real de `osc_drift_update`.

**Lo que todavía no se probó:** el equipo real.

## Filter Diverge realista

Cómo funciona en el original (firmware y simulador):

- Es el parámetro **FltDiverge**: byte 0x08B del sonido, NRPN 0:48, de 0 a 127.
- Al arrancar y cada vez que cambia el parámetro, la función en 0x080168EE
  manda un valor por voz al chip de sonido (registro 0x4F):
  `853 + FltDiverge × factor[voz] >> 5`. No lo vuelve a mandar en cada nota y
  no se mueve con el tiempo.
- Los 16 factores están en la memoria de programa (flash, 0x08049828).
  **Alternan**: una voz más brillante, la siguiente más oscura (correlación
  entre voces vecinas −0,89), y dos voces comparten el mismo factor. Como el
  Summit reparte las notas de a una voz por vez, notas seguidas alternan
  brillante/oscuro.

Qué hace el parche: **cambia esos 16 bytes al armar el firmware.** No agrega
código ni mensajes al chip de sonido; el firmware hace exactamente lo mismo
con otros factores.

- Los factores nuevos son un sorteo con semilla fija
  (`tools/flt_diverge_table.py`, semilla 6213): 19, 38, 62, −60, −58, 20,
  −51, 30, −61, 46, −16, −65, −44, 42, 57, 41.
- **Misma dispersión total que el original** (media cuadrática 47,1), así el
  control cubre el mismo rango. Sin patrón entre voces vecinas (correlación
  +0,02) y las 16 distintas.
- **Cada motor equilibrado:** las voces 1–8 y las 9–16 promedian 0 cada una,
  así en modo Multi ninguna parte queda más oscura que la otra.
- **Dentro del rango de los factores originales** (−65 a 70): el chip de
  sonido nunca recibe un valor que el original no mandaría con el mismo
  control (no sabemos qué límites acepta).
- Con FltDiverge en 0 el valor es 853 para todas las voces: **igual al
  original**.

Verificado:

- En el simulador, con un vigía de lectura sobre esos 16 bytes durante el
  arranque, notas, varios NRPN, modo Multi y cambio de programa: **solo** los
  lee la función del Filter Diverge (0x080168EE).
- En el simulador: con 32, 64 y 127, el firmware manda las mismas 16
  escrituras que el original, con los valores de la tabla nueva; en 0, igual
  al original.

Límites:

- No se puede apagar con `vintage_off`: es un cambio fijo del firmware. El
  "apagado" es el propio control en 0.
- Todos los Summit con este build tienen la misma dispersión (semilla fija).
- No sé en qué unidad está el registro 0x4F, así que no puedo llevar la
  dispersión a "±3 % de octava" como un Prophet. Por eso mantuve la del
  original: cambia el patrón, no la cantidad.
- Sigue sin haber deriva del filtro. Agregarla sí necesitaría mensajes nuevos
  al chip de sonido (unos pocos por segundo).

## Volumen y envolventes por voz (#3, #4 y #5)

Cómo funciona en el original (firmware y simulador):

- Los **tiempos** de las envolventes (ataque, caída, sostenido, relajación)
  se mandan **una vez por parte**, a un destino común (0x1A, parámetros
  0x15–0x1D y 0x29): el chip de sonido calcula la misma envolvente para
  todas las voces de la parte. El firmware nunca manda tiempos a una voz.
- Al empezar cada nota, `voice_alloc` manda a esa voz el **nivel máximo** de
  sus 3 envolventes ya con la velocity aplicada: volumen (0x40), envolvente
  de modulación 1 (0x43) y 2 (0x46), de 0 a 0x7FFF (0x08016FC2, 0x08016FDA,
  0x08016FF2). Con el control Velocity de la envolvente en 64 (sin efecto de
  velocity) es siempre 0x7FFF, el máximo.
- Que el chip de sonido use ese valor como amplitud lineal es inferido: el
  firmware eleva la velocity al cuadrado antes de mandarla (velocity 64 →
  26 %), la ley habitual para una amplitud lineal.

Qué hace el parche, solo con Diverge por encima de 0:

- En esos 3 envíos, cada voz manda su nivel un poco más bajo, por una
  fracción fija propia. **Nunca más alto que el original**, porque el
  original ya puede estar en el máximo; y nunca menos de la mitad. La voz
  con el sorteo más bajo queda igual que el original.
- La fracción sale de los valores por voz que el modelo ya sortea al
  arrancar, con una semilla fija: **cada voz tiene siempre el mismo
  carácter**, cada vez que se prende el equipo (#5), como un instrumento
  real. Escala con Diverge igual que la afinación (32 típico, 64 el doble).
- En modo Multi, cada parte según su propio Diverge.

| Valor | A Diverge 32 | A Diverge 64 | Fuente | Tipo |
|---|---|---|---|---|
| Volumen por voz | de 0 a −8,6 % (0 a −0,8 dB), −0,4 dB en promedio | de 0 a −1,7 dB | OB-Xf (emulación de Oberheim OB-X): "Level Slop", ±8,4 % al azar por voz en su valor por defecto. Acá, el mismo rango total (16,8 %) hacia abajo | estimación de otra emulación |
| Profundidad de las envolventes de modulación | de 0 a −2,2 % | de 0 a −4,4 % | Sin datos. Pequeña a propósito: en un analógico la fija una resistencia de 1 % y el amplificador de cada voz, y una envolvente de modulación puede ir a la afinación (24 semitonos × 2 % = medio semitono) | supuesto |
| Tiempos de las envolventes | — | — | Profit-5: 3 % entre voces (CEM) y 8 % (SSM), según el manual de servicio 3.4. **No se puede hacer:** el chip de sonido recibe los tiempos por parte; habría que mandar mensajes nuevos a registros que el original nunca usa | no aplicable |

Los valores de cada voz a Diverge 32 (volumen; envolventes 1 y 2):

| Voz | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Volumen (dB) | −0,5 | 0 | −0,2 | −0,3 | −0,7 | −0,6 | −0,1 | −0,4 | −0,3 | −0,4 | −0,5 | −0,7 | −0,4 | −0,2 | −0,1 | −0,8 |
| Env 1 (%) | −0,8 | −0,9 | −0,9 | −1,6 | −0,2 | −2,1 | −1,5 | −1,9 | −0,6 | −1,6 | −1,9 | 0 | −1,3 | −0,8 | −1,3 | −0,5 |
| Env 2 (%) | −0,6 | −0,9 | −0,2 | −0,4 | −0,7 | −0,3 | −2,2 | −1,2 | −1,1 | −0,7 | −1,4 | 0 | −1,1 | −1,1 | −1,0 | −0,7 |

Qué se escucha: con notas repetidas y arpegios (el Summit rota las voces),
cada nota sale apenas más fuerte o más suave que la anterior, como en un
analógico. En un acorde, las notas no pesan todas igual. Es sutil a
propósito.

Límites:

- Los tiempos de las envolventes siguen iguales para todas las voces (ver
  la tabla).
- Con Diverge arriba, el volumen promedio baja unos 0,4 dB (a 32), porque
  ninguna voz puede pasar del original.
- Si una envolvente de modulación va a la afinación, la diferencia entre
  voces se escucha como afinación (hasta medio semitono con 24 semitonos de
  profundidad a Diverge 32).
- El rango del volumen sale de otra emulación, no de una medición. El banco
  de pruebas de gipfel_mpe (`tools/hwrig`) puede medir el nivel de cada voz
  en el equipo.

## Revisión independiente

Un agente nuevo, sin el contexto de esta conversación, revisó el parche
(Diverge/Drift, antes del Filter Diverge). Resultado: nada que pueda colgar
el Summit, romper memoria ni guardarse en los sonidos; verificó que lo único
que lee o escribe los valores que el parche cambia es `patch_apply_osc`,
`osc_pitch` y `osc_drift_update`, y que guardar un sonido o mandar un volcado
por MIDI solo lee los bytes del sonido. Encontró problemas que ya están
arreglados y con tests:

| Hallazgo | Arreglo |
|---|---|
| **A.** Cambiar cualquier parámetro de oscilador con el modelo activo hacía un salto de afinación de 2–4 ms (hasta 76 cents a Diverge 127), y en el equipo dejaría pasar la deriva de fábrica | Enganche en `patch_apply_osc`: el parche vuelve a poner 32/0 en el mismo momento. Medido: 0 |
| **B.** Los primeros 2–3 ms de una nota nueva usaban la entrada de la nota anterior (hasta 72 cents a Diverge 127) | Enganche en `voice_alloc`: la voz recibe sus entradas antes de calcular su afinación. Medido: 0 |
| **C.** Apagar el parche no devolvía la tabla si antes los controles habían ido a 0 | La tabla se marca como modificada en cada escritura |
| **E.** El milisegundo más cargado (el primero activo después de arrancar) llegaba a 18.445 instrucciones | El sorteo inicial se hace al arrancar y la activación se reparte en varios milisegundos: ninguno pasa de 6.000 |
| **F.** En modo Single tocaba la parte 2 si el sonido de esa parte tenía los controles arriba | En Single solo se toca la parte 0 |
| **G.** Algunos tests no probaban lo que decían | Corregidos y con tests nuevos (ver Tests) |
| **H.** Detalles de la documentación | Corregidos |
| Filter Diverge: la tabla nueva podía mandar valores fuera del rango del original | Factores dentro de −65 a 70 |

**Segunda revisión** (los arreglos y el Filter Diverge): A, B, C, E y F
quedaron cerrados; el revisor intentó romperlos con cambio de sonido, modo
Multi, unison, mono/legato, FixedNote, notas MPE y un barrido continuo de un
parámetro de oscilador, y midió 0 cents en todos. Verificó en el
desensamblado que los tres enganches pasan los registros sin tocarlos, que
ninguno puede correr al mismo tiempo que el trabajo de cada milisegundo
(todos vienen del bucle principal, no de una interrupción), y que el cálculo
de la octava da lo mismo que `osc_pitch` en 36 de 36 casos. Encontró tres
cosas más, ya arregladas:

| Hallazgo | Arreglo |
|---|---|
| Al reactivar un sonido con notas sonando, hasta 4 ms con valores viejos (hasta 26 cents) | Las entradas van a 0 en el acto. Medido: 0 |
| Filter Diverge: las voces 1–8 en promedio más oscuras que las 9–16 | Tabla nueva con cada mitad en promedio 0 |
| Al apagar en modo Single, la parte 2 usaba el sonido equivocado | Misma correspondencia de partes que el firmware |

**Lo que el revisor no pudo verificar:** cuánto se escaparía la deriva de
fábrica en el equipo real (el simulador no la mueve), el margen real de
procesador del Summit, la hoja de datos completa del AS3340 (sitio bloqueado
en esta sesión), si los sonidos de fábrica usan Diverge o Drift, y qué
límites acepta el chip de sonido en el registro del filtro.

## Lo que queda por hacer

- **#5 Voces únicas + error por octava:** hecho (afinación, volumen y
  envolventes, con carácter fijo por voz).
- **#3 Envolventes por voz:** hecha la profundidad; los **tiempos** no se
  pueden variar sin mandar mensajes nuevos al chip de sonido.
- **#4 Volumen por voz:** hecho.
- **Deriva del filtro con el tiempo:** necesitaría mandar mensajes nuevos al
  chip de sonido (unos pocos por segundo). No está hecha.
- El valor `cutoff_u` de cada voz queda reservado: el corrimiento fijo del
  filtro por voz ya lo hace el Filter Diverge.

## Próximos pasos

1. **Una página en Settings** para elegir el modelo (Original, CEM3340,
   SSM2030), la escala por octava y apagar el parche.
2. **Probarlo en el equipo** con el banco de pruebas, siguiendo las reglas de
   gipfel_mpe (`docs/hardware.md`): solo con una imagen armada y verificada
   por `scripts/build-image.sh` en su entorno con el compilador fijado.
3. Medir en el equipo el volumen de cada voz y comparar con la tabla de
   arriba.
