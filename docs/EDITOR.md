# Editor de la cadena de efectos

`tools/editor/index.html` es una página web que habla con el firmware `tankg_fx` por USB MIDI (Web MIDI). Sirve para:
montar la cadena (hasta 8 bloques de 13: overdrive, delay, reverb, NAM, pitch shifter y los efectos de GalaxiaSDK:
chorus, flanger, phaser, trémolo, eco de cinta, ping-pong, plate y lo-fi), ordenarla arrastrando o con las flechas,
encender y apagar cada bloque, mover sus parámetros, el volumen general o el mute, usar el afinador, encender el
segundo núcleo para NAM, guardar presets y capturas NAM en el pedal y configurar los pedales. Lo que haces en el pedal (pedales A–D, knob 1, knob 10) aparece en la
página al momento. La idea de una página de control en el navegador es la de UltraRig; el código es propio (la licencia
de UltraRig no permite reutilizar el suyo).

Lo que no guardes en un preset se pierde al apagar (salvo la configuración de los pedales, que se guarda sola). Al
encender vuelve el último preset cargado o guardado.

## Afinador

Botón **Afinador** (o un pedal con la acción «Afinador»). Mientras está encendido la salida queda en silencio, el
pedal enseña la nota en su pantalla y usa los LED de los knobs como aguja (el del centro: afinado), y
manda la frecuencia de la nota cada 40 ms; la página la convierte en nota y cents (La4 = 440 Hz). Detecta de 30
Hz (Si grave de un bajo de 5 cuerdas) a 1,4 kHz con YIN sobre la entrada a media frecuencia de muestreo. En el
ordenador, con señales sintéticas: error de ±0,2 cents de 31 a 660 Hz, −1,8 cents a 1320 Hz.

## Efectos de GalaxiaSDK

Ocho efectos de `examples/multifx` de GalaxiaSDK (MPL-2.0, David Hilowitz), copiados sin cambios (`fx_m_*.c`) y
puestos como bloques: cada uno con sus cuatro knobs y una mezcla (el seco a tope hasta la mitad mientras entra el
efecto, luego el seco baja, como en GalaxiaSDK). Comprobado en el ordenador: con el bloque encendido la salida es
idéntica bit a bit a la de GalaxiaSDK con los mismos knobs. Lo que añade el bloque (`fx_mfx.c`), para la CPU y la
memoria: apagado, deja de calcularse en cuanto se ha desvanecido (los ecos y el plate dejan sonar su cola y paran
cuando lleva en silencio tanto como su línea); solo ocupa memoria mientras está en la cadena; y el eco de cinta, el
lo-fi y el trémolo sin paneo no convierten la señal en estéreo, así que lo que va detrás sigue calculando un solo canal.

## Segundo núcleo

El AC791N tiene dos núcleos. Con **Segundo núcleo para NAM** (en General) el bloque NAM reparte su trabajo: el segundo
núcleo calcula la primera mitad de las capas de un trozo de 32 muestras mientras el primero calcula la segunda mitad
del trozo anterior. La salida es idéntica bit a bit (comprobado en el ordenador, también con un hilo real haciendo de
segundo núcleo). Cada bloque de audio termina el último trozo del anterior, así que los dos núcleos trabajan a la vez
todo el tiempo; a cambio, con dos núcleos NAM va 32 muestras (0,73 ms) tarde (al cambiar de uno a dos, NAM vuelve a
entrar desde el silencio). En algunas unidades de esta familia de chips el segundo núcleo lee mal la RAM
compartida bajo carga: el firmware lo vigila y, si falla, lo retira y sigue con un núcleo hasta apagar (el medidor dice
«no disponible»). Viene encendido. Medido en un Tank-G v2: 10 minutos con NAM a 48 kHz sin un solo fallo.

## NAM

Botón **Cargar modelo .nam…** en el bloque NAM. Vale un `.nam` de A2 (como los de TONE3000: lleva dentro A2 Lite y A2
Full, y se usa el Lite, de 3 canales) o un WaveNet suelto con la forma A2 Lite. La página comprueba la forma (23 capas,
núcleos y dilataciones de A2, 1871 pesos) antes de enviarlo, y ajusta la salida para dejar el modelo a unos −18 dBFS
según su `loudness`, como el normalizado del plugin de NAM.

El pedal funciona a 44,1 kHz y las capturas suelen ser de 48 kHz. Corrida tal cual, una captura de 48 kHz suena con
toda su ecualización un 8 % más grave (casi semitono y medio). Con **Correr a 48 kHz** (se activa solo si el `.nam`
dice 48 kHz) el bloque remuestrea a 48 kHz, corre el modelo ahí y vuelve a 44,1 kHz (`fx_resample.c`: sinc con
ventana, plano hasta 15 kHz, −0,3 dB a 15 kHz, residuo por debajo de −50 dB, 0,4 ms de retardo). En el pedal
sube la carga total unos 8 puntos (45 % → 53 %), así que pide el segundo núcleo: con uno solo no cabe.

El motor (`examples/tankg_fx/fx_nam.c`) es código nuevo en C que sigue la forma y el orden de pesos de `a2_fast` de
NeuralAmpModelerCore (MIT). Comprobado en el ordenador contra una implementación de referencia: error máximo 3·10⁻⁷.

## Pitch shifter

Dos cabezas de lectura sobre una línea de retardo, con fundido entre ellas (bajo retardo, unos 2 a 50 ms). Con
**Tracking de notas graves** activado, el pedal mide la nota (YIN) y hace que la distancia entre las dos cabezas sea un
número entero de periodos, con ventanas más largas: el fundido queda en fase y las notas graves dejan de "batir" y
perder cuerpo. En el ordenador: un Mi grave (82 Hz) +12 da 164,6 Hz con tracking y un pico falso a 149 Hz sin él.

Con **Alta calidad** suena una sola cabeza y solo se cambia a otra, en un fundido de 10 ms, cuando se le acaba la
línea; el salto cae donde la señal más se parece a sí misma, y lee con un filtro de 16 tomas en vez de interpolar en
línea recta (el tracking no hace falta: no se usa). Gasta de media lo mismo que el modo normal. En el ordenador
(`tests/pitch_test.c` y tonos de prueba), lo que sobra en una nota suelta queda entre 50 y 75 dB por debajo hasta ±12
semitonos (con el modo normal, entre 60 dB por debajo y más fuerte que la nota); en acordes la mejora es pequeña y
depende del acorde: un acorde no se repite nunca igual, y ningún empalme lo arregla del todo. Las quintas y cuartas sí
salen limpias, hasta la de Mi grave de un bajo (41 Hz): el salto llega a 55 ms, lo que tardan en repetirse. El retardo
va de casi nada a lo que dura el salto: a +12, de media, 14 ms en un Mi de bajo y 26 ms en su quinta; los ataques, unos 16 ms y 20 ms.

Al subir de tono, cada trozo de sonido se lee más de una vez, y un ataque leído dos veces se oye doble. En alta calidad
el pedal detecta cada ataque, retrocede antes de llegar a él y ya no salta por encima (en `tests/pitch_test.c`, una
púa repetida queda por debajo de lo medible; en el modo normal suena casi igual de fuerte que la primera).

**Bajo y guitarra a la vez** (octava arriba): Semitonos +12, Alta calidad, y Mezcla al 50 % para sumar bajo y octava.

## Abrirlo

Web MIDI solo funciona en Chrome, Chromium o Edge, y desde `localhost` o https. En la raíz del repo:

```
python3 -m http.server 8000 --bind 127.0.0.1 -d tools/editor
```

y abre <http://localhost:8000/> en Chrome o Chromium. Pulsa **Conectar** y acepta el permiso de MIDI. Para instalar un firmware, cierra antes la pestaña del editor: tiene ocupado el MIDI del pedal.

## Protocolo

NRPN en el canal MIDI 16 (status `0xBF`), en los dos sentidos:

| CC | Valor |
|---|---|
| 99 | bloque |
| 98 | parámetro |
| 6 | valor, 7 bits altos |
| 38 | valor, 7 bits bajos: aplica el cambio |
| 119 | `1` (al pedal): pide el estado entero. `2` (del pedal): fin del estado |
| 118 | (del pedal) versión del protocolo, ahora `4`, antes del estado |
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

Versión 4 del protocolo (la 3 tenía 5 posiciones y 5 bloques; el bloque 0 cambió de numeración). Bloque 7, solo
escritura: órdenes de la memoria del pedal, con el número (desde 0) como valor. 0 cargar preset; 1 guardar preset
(cadena, parámetros de todos los bloques, la captura en uso y los pedales; el volumen, el mute, el afinador y el
segundo núcleo no); 2 borrar preset; 3 usar captura (con su entrada, salida y 48 kHz); 4 borrar captura; 5 hueco donde se
guardará la próxima captura que se suba (`127`: ninguno). Para subir una captura el editor envía su salida y 48 kHz,
el nombre (CC 28 y CC 25), el hueco (7.5) y luego el modelo (CC 20 a 22). El pedal manda el directorio entero al pedir
el estado, y cada entrada que cambia.

Bloque 8, lectura y escritura: los pedales (examples/tankg_fx/fx_switch.h). Parámetros 0 a 11: pedal × 3 + gesto
(0 toque, 1 doble toque, 2 pulsación larga), A = 0..2, B = 3..5, C = 6..8, D = 9..11; 12 pulsación larga en ms
(300..2000); 13 ventana de doble toque en ms (150..600). Una acción vale `tipo << 7 | argumento`: 0 nada; 1
encender/apagar el bloque (argumento 1..5 o 9..16); 2 bloque momentáneo; 3 mute; 4 mute momentáneo; 5 preset
siguiente; 6 preset anterior; 7 preset fijo (argumento 0..14); 8 tap tempo del delay; 9 afinador. Con el afinador encendido, pisar cualquier pedal solo lo apaga (sin su acción). Los momentáneos solo van en el toque y
dejan ese pedal sin doble toque ni pulsación larga (el pedal los borra). Cada preset guarda las 12 acciones
(formato de preset 3). Al cargarlo, cada hueco toma la del preset salvo que la
actual o la del preset sea un cambio de preset (5, 6, 7): esas se quedan como están en todos los presets. Lo que hay
ahora, con los tiempos, se guarda además en flash 1,5 s después del último cambio (0x81000/0x82000, docs/TANKG.md). Dónde se guarda en la flash: docs/TANKG.md.

Cadena: poner en una posición un bloque que ya está en otra las intercambia; poner un bloque que no estaba sustituye
al de esa posición; 0 la vacía. Un bloque fuera de la cadena no gasta CPU ni memoria: los bloques comparten una
reserva de RAM (404 KiB) y solo ocupan sitio los que están en la cadena. El pedal rechaza una cadena cuyos bloques no
quepan (el editor desactiva «Añadir» de los que no caben). Un bloque que entra o cambia de sitio en la reserva
empieza en silencio (sin colas); reordenar solo no mueve nada. El editor envía primero a 0 las posiciones de los
bloques que salen (así una cadena que cabe no pasa por una que no) y luego la cadena entera de delante atrás. Un
preset cambia las 8 posiciones de una vez.

El pedal envía con el mismo formato cada parámetro que cambia (pedales, knobs o un valor que rechaza, para que la
página muestre el que vale).

| Bloque | Parámetros (0..1023 salvo que se diga) |
|---|---|
| 0 general | 0 volumen; 1 mute (0/1); 2 afinador (0/1, silencia la salida); 3 segundo núcleo para NAM (0/1); 4 a 11 el bloque en la posición 1 a 8 de la cadena (número de bloque; 0 vacía) |
| 1 overdrive | 0 on (0/1); 1 drive; 2 tono (600 Hz–8 kHz); 3 nivel |
| 2 delay | 0 on; 1 tiempo (40 ms–1,2 s); 2 repeticiones; 3 mezcla; 4 tono de las repeticiones (800 Hz–12 kHz) |
| 3 reverb | 0 on; 1 decay (0,3–12 s); 2 tono (1,5–12 kHz); 3 mezcla; 4 predelay (0–120 ms); 5 tamaño (9 pasos) |
| 4 NAM | 0 on; 1 entrada (−12 a +24 dB); 2 salida (−30 a +12 dB); 3 hay modelo (solo lectura); 4 correr a 48 kHz (0/1) |
| 5 pitch | 0 on; 1 semitonos (0..48: −24 a +24); 2 cents (0..200: −100 a +100); 3 mezcla; 4 tracking de graves (0/1); 5 alta calidad (0/1) |
| 9 chorus | 0 on; 1 profundidad (0,2–4 ms); 2 velocidad (0,08–6 Hz); 3 anchura; 4 tono (1,5–16 kHz); 5 mezcla |
| 10 flanger | 0 on; 1 manual (0,25–8 ms); 2 velocidad (0,03–4 Hz); 3 profundidad; 4 realimentación (− a la izquierda, + a la derecha); 5 mezcla |
| 11 phaser | 0 on; 1 velocidad (0,05–8 Hz); 2 profundidad (0,5–5 octavas); 3 resonancia; 4 etapas (2, 4, 6, 8); 5 mezcla |
| 12 trémolo | 0 on; 1 velocidad (0,5–12 Hz); 2 profundidad; 3 forma (seno a cuadrada); 4 paneo; 5 mezcla |
| 13 eco de cinta | 0 on; 1 tiempo (60 ms–1 s); 2 realimentación; 3 wow y flutter; 4 saturación; 5 mezcla |
| 14 ping-pong | 0 on; 1 tiempo (20 ms–1,5 s); 2 realimentación; 3 tono de las repeticiones; 4 apertura; 5 mezcla |
| 15 plate | 0 on; 1 decay; 2 predelay (0–200 ms); 3 amortiguación; 4 modulación; 5 mezcla |
| 16 lo-fi | 0 on; 1 crush (44,1 kHz a 1,5 kHz); 2 bits (16 a 3); 3 tono; 4 drive; 5 mezcla |

Bloque 6, solo lectura y del pedal al editor cada 0,5 s una vez que el editor ha pedido el estado: los medidores.
0 CPU media y 1 pico, en milésimas del tiempo de un bloque de audio; 2 RAM usada y 3 RAM total, en KiB; 4 bloques de
audio que llegaron tarde desde el arranque; 5 segundo núcleo (0 apagado, 1 funcionando, 2 retirado: un núcleo); 6
memoria de la reserva de bloques en uso y 7 su tamaño, en KiB; 8 + b la CPU del bloque b (1..16), en milésimas;
25 + b su memoria, en KiB. Y el afinador, en cuanto tiene una lectura nueva: 42 y 43 la frecuencia en centésimas de
hercio (14 bits altos y bajos; 0: sin nota) y 44 un contador; la lectura está completa cuando llega el contador. 45: veces que la protección de carga apagó bloques (tres bloques de audio seguidos por encima del 90 % de su tiempo: primero NAM, si no era él todos), para que el bucle principal, el USB y el watchdog sigan vivos; 46: `1` si el pedal arrancó tras un reinicio por watchdog (arranca con NAM apagado aunque el preset lo tenga encendido).
