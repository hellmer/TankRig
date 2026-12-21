# Editor de la cadena de efectos

`tools/editor/index.html` es una página web que habla con el firmware `tankg_fx` por USB MIDI (Web MIDI). Sirve para:
ver y cambiar el orden de la cadena (overdrive, delay, reverb, NAM y pitch shifter, arrastrando o con las flechas),
encender y apagar cada bloque, mover sus parámetros y el volumen general o el mute, y cargar un modelo NAM A2 Lite. Lo que haces en el pedal (pedales A–D, knob 1, knob 10) aparece en la
página al momento. La idea de una página de control en el navegador es la de UltraRig; el código es propio (la licencia
de UltraRig no permite reutilizar el suyo).

Los cambios no se guardan todavía en el pedal: al apagarlo vuelve a los valores de fábrica del firmware, y el
modelo NAM se pierde.

## NAM

Botón **Cargar modelo .nam…** en el bloque NAM. Vale un `.nam` de A2 (como los de TONE3000: lleva dentro A2 Lite y A2
Full, y se usa el Lite, de 3 canales) o un WaveNet suelto con la forma A2 Lite. La página comprueba la forma (23 capas,
núcleos y dilataciones de A2, 1871 pesos) antes de enviarlo, y ajusta la salida para dejar el modelo a unos −18 dBFS
según su `loudness`, como el normalizado del plugin de NAM.

El pedal funciona a 44,1 kHz y las capturas suelen ser de 48 kHz. Corrida tal cual, una captura de 48 kHz suena con
toda su ecualización un 8 % más grave (casi semitono y medio). Con **Correr a 48 kHz** (se activa solo si el `.nam`
dice 48 kHz) el bloque remuestrea a 48 kHz, corre el modelo ahí y vuelve a 44,1 kHz (`fx_resample.c`: sinc con
ventana, plano hasta 15 kHz, −0,3 dB a 15 kHz, residuo por debajo de −50 dB, 0,4 ms de retardo). Cuesta un 10 % más
de CPU en el bloque NAM.

El motor (`examples/tankg_fx/fx_nam.c`) es código nuevo en C que sigue la forma y el orden de pesos de `a2_fast` de
NeuralAmpModelerCore (MIT). Comprobado en el ordenador contra una implementación de referencia: error máximo 3·10⁻⁷.

## Pitch shifter

Dos cabezas de lectura sobre una línea de retardo, con fundido entre ellas (bajo retardo, unos 2 a 50 ms). Con
**Tracking de notas graves** activado, el pedal mide la nota (YIN) y hace que la distancia entre las dos cabezas sea un
número entero de periodos, con ventanas más largas: el fundido queda en fase y las notas graves dejan de "batir" y
perder cuerpo. En el ordenador: un Mi grave (82 Hz) +12 da 164,6 Hz con tracking y un pico falso a 149 Hz sin él.

## Abrirlo

Web MIDI solo funciona en Chrome, Chromium o Edge, y desde `localhost` o https. En la raíz del repo:

```
python3 -m http.server 8000 --bind 127.0.0.1 -d tools/editor
```

y abre <http://localhost:8000/> en Chrome o Chromium. Pulsa **Conectar** y acepta el permiso de MIDI.

## Protocolo

NRPN en el canal MIDI 16 (status `0xBF`), en los dos sentidos:

| CC | Valor |
|---|---|
| 99 | bloque |
| 98 | parámetro |
| 6 | valor, 7 bits altos |
| 38 | valor, 7 bits bajos: aplica el cambio |
| 119 | `1` (al pedal): pide el estado entero. `2` (del pedal): fin del estado |
| 118 | (del pedal) versión del protocolo, ahora `2`, antes del estado |
| 20 | (al pedal) empieza un modelo NAM: el bloque NAM se calla hasta el fin; si el modelo se rechaza queda sin modelo (pasa la señal) |
| 21 | (al pedal) 7 bits del modelo: 1871 palabras float32, cada una en 5 trozos, el bajo primero |
| 22 | (al pedal) fin del modelo; el valor es la suma de todos los trozos módulo 128 |
| 23 | (del pedal) `1` modelo cargado, `2` rechazado, `3` el pedal está ocupado con la flash (reintentar) |
| 24 | (del pedal) empieza una entrada del directorio: `0`..`14` preset 1..15, `64`..`79` captura NAM 1..16 |
| 25 | carácter ASCII de un nombre: del pedal, de la entrada en curso; al pedal, se añade al nombre del próximo guardado |
| 26 | (del pedal) fin de la entrada: `1` ocupada, `0` vacía |
| 27 | (del pedal) resultado de una orden de guardado: `1` hecho, `2` no se pudo, `3` ocupado |
| 28 | (al pedal) borra el nombre del próximo guardado (máx. 16 caracteres) |
| 30 | (del pedal) preset en uso (`127`: ninguno) |
| 31 | (del pedal) captura NAM en uso (`127`: ninguna o sin guardar) |

Versión 3 del protocolo. Bloque 7, solo escritura: órdenes de la memoria del pedal, con el número (desde 0) como
valor. 0 cargar preset; 1 guardar preset (cadena, parámetros de los bloques 1 a 5 y la captura en uso; el volumen y
el mute no); 2 borrar preset; 3 usar captura (con su entrada, salida y 48 kHz); 4 borrar captura; 5 hueco donde se
guardará la próxima captura que se suba (`127`: ninguno). Para subir una captura el editor envía su salida y 48 kHz,
el nombre (CC 28 y CC 25), el hueco (7.5) y luego el modelo (CC 20 a 22). El pedal manda el directorio entero al pedir
el estado, y cada entrada que cambia.

Bloque 8, lectura y escritura: los pedales (examples/tankg_fx/fx_switch.h). Parámetros 0 a 11: pedal × 3 + gesto
(0 toque, 1 doble toque, 2 pulsación larga), A = 0..2, B = 3..5, C = 6..8, D = 9..11; 12 pulsación larga en ms
(300..2000); 13 ventana de doble toque en ms (150..600). Una acción vale `tipo << 7 | argumento`: 0 nada; 1
encender/apagar el bloque (argumento 1..5); 2 bloque momentáneo; 3 mute; 4 mute momentáneo; 5 preset siguiente;
6 preset anterior; 7 preset fijo (argumento 0..14); 8 tap tempo del delay. Los momentáneos solo van en el toque y
dejan ese pedal sin doble toque ni pulsación larga (el pedal los borra). Cada preset guarda las 12 acciones
(formato de preset 2; un preset de formato 1 no las cambia). Al cargarlo, cada hueco toma la del preset salvo que la
actual o la del preset sea un cambio de preset (5, 6, 7): esas se quedan como están en todos los presets. Lo que hay
ahora, con los tiempos, se guarda además en flash 1,5 s después del último cambio (0x81000/0x82000, docs/TANKG.md). Dónde se guarda en la flash: docs/TANKG.md.

Cadena: poner en una posición un bloque que ya está en otra las intercambia; poner un bloque que no estaba sustituye
al de esa posición; 0 la vacía. Un bloque fuera de la cadena no gasta CPU ni memoria: los bloques comparten una
reserva de RAM y solo ocupan sitio los que están en la cadena. El pedal rechaza una cadena cuyos bloques no quepan
(con los cinco de hoy no pasa: la reserva es su suma). Un bloque que entra o cambia de sitio en la reserva empieza
en silencio (sin colas); reordenar solo no mueve nada. El editor envía la cadena entera de delante atrás.

El pedal envía con el mismo formato cada parámetro que cambia (pedales, knobs o un valor que rechaza, para que la
página muestre el que vale).

| Bloque | Parámetros (0..1023 salvo que se diga) |
|---|---|
| 0 general | 0 volumen; 1 a 5 el bloque en la posición 1 a 5 de la cadena (1 overdrive, 2 delay, 3 reverb, 4 NAM, 5 pitch; 0 vacía); 6 mute (0/1) |
| 1 overdrive | 0 on (0/1); 1 drive; 2 tono (600 Hz–8 kHz); 3 nivel |
| 2 delay | 0 on; 1 tiempo (40 ms–1,2 s); 2 repeticiones; 3 mezcla; 4 tono de las repeticiones (800 Hz–12 kHz) |
| 3 reverb | 0 on; 1 decay (0,3–12 s); 2 tono (1,5–12 kHz); 3 mezcla; 4 predelay (0–120 ms); 5 tamaño (9 pasos) |
| 4 NAM | 0 on; 1 entrada (−12 a +24 dB); 2 salida (−30 a +12 dB); 3 hay modelo (solo lectura); 4 correr a 48 kHz (0/1) |
| 5 pitch | 0 on; 1 semitonos (0..48: −24 a +24); 2 cents (0..200: −100 a +100); 3 mezcla; 4 tracking de graves (0/1) |

Bloque 6, solo lectura y del pedal al editor cada 0,5 s una vez que el editor ha pedido el estado: los medidores.
0 CPU media y 1 pico, en milésimas del tiempo de un bloque de audio; 2 RAM usada y 3 RAM total, en KiB; 4 bloques de
audio que llegaron tarde desde el arranque; 5 a 9 la CPU de cada bloque (overdrive, delay, reverb, NAM, pitch), en
milésimas; 10 a 14 la memoria de cada bloque, en KiB.

Poner un bloque en una posición lo intercambia con el que estaba en ella: la cadena siempre tiene los cinco.
