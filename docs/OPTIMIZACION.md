# Reglas de CPU y memoria para los bloques de efectos

Regla del proyecto (20 dic 2026): **todos los bloques, los actuales y los nuevos, optimizan al máximo CPU y
memoria sin restar calidad de sonido.** Un cambio de optimización se da por bueno solo si la salida es idéntica (o
difiere solo en el redondeo de la coma flotante, por debajo de −80 dB) comparada en el ordenador con la versión
anterior, con la misma entrada.

## El chip

- pi32v2 a 360 MHz: unos 8.100 ciclos por muestra a 44,1 kHz para toda la cadena.
- Los float viven en los 16 registros generales y no hay multiplicación-suma fusionada. Un bucle que necesita más de
  unos 13 valores vivos hace *spills* a la pila: hay que mirarlo en el ensamblador
  (`clang -target pi32v2 -mcpu=r3 -mfprev1 -O2 -S`), contar instrucciones por multiplicación y buscar `Folded Spill`.
- 452 KiB de RAM para todo (`.data` + `.bss`). El editor enseña cuánta queda.
- Coma flotante solo en la interrupción de audio. El bucle principal no guarda el estado de la FPU, así que ahí solo
  enteros, también para mover pesos (como palabras de 32 bits).

## Qué hacemos

- **Un bloque apagado no gasta**: NAM no corre; el pitch solo mantiene su línea al día; el delay, cuando sus
  repeticiones ya no se oyen durante una línea entera, la limpia y deja de correr; la reverb, una vez terminado su
  fundido, deja de correr y se limpia al volver.
- **Mono mientras se pueda**: hasta la reverb las dos salidas son iguales, así que el overdrive, el delay, NAM y el
  pitch trabajan sobre un solo lado y lo copian.
- **Memoria justa**: historiales del tamaño justo (NAM: lookback + 64 columnas por capa, en sub-bloques de 32
  muestras), sin copias de recepción y un solo juego de pesos NAM (llegan ya colocados; mientras llega una captura
  nueva el bloque NAM se calla, y arranca con fundido como siempre), líneas de retardo del tamaño de la lectura más
  lejana (pitch: 4096 muestras). Los filtros del remuestreo guardan solo media tabla: la fase PH − p es la fase p
  al revés.
- **Remuestreo con fases exactas y en enteros** (21 dic): 160/147 da 160 fases de subida y 147 de bajada, cada una con
  sus tomas (16 bits), en vez de calcular dos fases vecinas e interpolar: la mitad de tomas por muestra, y cada una con
  un producto-suma de 64 bits. Misma respuesta y mismo residuo (`tests/resample_test.c`). En el
  pedal, NAM a 48 kHz con dos núcleos: 72 % → 63 % de carga total. Con sus bucles en ensamblador (el compilador
  gastaba el triple por toma) y lo siguiente, 53 %.
- **NAM: trozos iguales y cabeza en enteros** (21 dic): a 48 kHz un bloque son 139 muestras; en cuatro trozos de 32 y
  uno de 11, un núcleo acababa el corto y esperaba al otro, así que ahora van cinco de 28. La cabeza (16 tomas) lleva
  sus pesos en 27 bits y sumas de 64, dos muestras a la vez. Las dos mitades cuestan casi lo mismo (39 % y 38 % de un
  bloque a 44,1 kHz), así que bajar más pide abaratar las capas de las dos.
- **NAM en enteros** (21 dic): medido instrucción a instrucción en el pedal (360 MHz), una suma o un producto float
  cuesta 2 ciclos; un producto-suma de 64 bits, 2; una instrucción con dos productos-suma de 16 bits, 1; leer una
  palabra, 2. Por eso las convoluciones van en 16 bits (un peso por dos muestras en cada instrucción, con el error de
  redondeo sumado a la muestra siguiente) y la activación, la mezcla y el 1x1 en 32 bits con productos de 64. Los
  bucles están en ensamblador (`tools/gen_nam_conv.py` genera `fx_nam_conv.h`) y `fx_nam.c` lleva la misma cuenta en
  C, igual bit a bit. Las escalas se ajustan solas por capa. `nam_process` con un núcleo: 174 % → 81 %. Lo que manda
  ahora son las lecturas de memoria.
- **Historiales sin vuelta**: cada anillo repite al final sus 32 primeras columnas, así ninguna lectura de un
  sub-bloque da la vuelta y no hay que partir los bucles (ahorró unos 1300 ciclos por muestra).
- **Un primer intento en coma fija fue más lento** (commit 42660c4, revertido): señales Q23 y todo con productos de 64
  bits, sin los de 16 (278 % con un núcleo).
- **Memoria según la cadena**: los buffers grandes (delay, reverb, historial NAM con su remuestreo, línea del pitch)
  están en una reserva común (`pool` en fx_chain.c) y solo los ocupa un bloque que está en la cadena. Un bloque
  nuevo pide su memoria con un `X_attach(mem)` y declara su tamaño; `fx_init` comprueba que cuadra.
- **Reverb en 16 bits** (2026-12-21): sus líneas y el predelay guardan 16 bits redondeados (114 → 62 KiB). Frente a
  las líneas en float la diferencia queda 70 dB por debajo de la reverb, las colas duran lo mismo y acaban en silencio
  (prueba en el ordenador). Cuesta CPU: en el pedal 115 ‰ en float y entre 125 y 165 ‰ en 16 bits según
  cómo quede el código en la caché de la flash (la conversión y el recorte son pocas instrucciones; lo que varía es la
  caché).
- **Reverb y fuzz por etapas** (2026-12-22): antes cada muestra pasaba por todo el bloque; ahora cada etapa trabaja 32
  muestras seguidas, su estado cabe en los registros y las vueltas de las líneas se miran una vez por tramo. La reverb pasa de
  unas 700 a unas 300 instrucciones por muestra, trabaja en la escala de sus líneas (sin multiplicar al entrar y salir de
  ellas) y solo recalcula sus coeficientes si se mueve un control. La misma salida (`tests/reverb_test.c`; el fuzz, bit a
  bit). Medido en el pedal: reverb 163 → 79 ‰, fuzz 83 → 68 (Big
  Muff) y 67 → 61 ‰ (Fuzz Face). Una cadena de ocho bloques con NAM a 48 kHz, de 864 de media y 1033 de pico a 760 y 802.
- **Bluetooth**: cada vez que un móvil o un ordenador cercano buscaba dispositivos, la interrupción de la radio esperaba
  0,4 ms al final del paquete y paraba el audio: picos de 140 ‰ (medido: 620 ‰ de pico con el Bluetooth apagado, 720 a 886
  encendido). Ahora las búsquedas se atienden al acabar el anuncio, sin esperar (`ble_isr_max_us` en la
  consola: unos 12 µs, medido): el pico queda en 620 ‰ también con un PC buscando. Al conectar sigue habiendo una de 0,44 ms.
- **Medir**: `tools/tg_cpu.py` da la CPU de cada preset y de cada bloque en el pedal, por USB, y lo deja como estaba.
- **Lo que no se toca**: el delay ya guarda en 16 bits (decisión de GalaxiaSDK, 90 dB de rango); el remuestreo
  44,1↔48 kHz mantiene sus 16 y 20 tomas.

- **Bloques de cuatro knobs** (`fx_mfx.c`: el lo-fi de GalaxiaSDK, tal cual, y los nuestros): apagado no se calcula,
  memoria solo en la cadena, en mono un solo lado. Encendido y con la mezcla al máximo no se copia la señal seca ni
  se mezcla: el lo-fi bajó de 29 a 14 ‰ en el pedal. (Chorus, flanger, phaser, trémolo, eco de cinta, ping-pong y
  plate, de GalaxiaSDK, se quitaron el 2026-12-22.)
- **Puerta de ruido y fuzz** (`fx_m_gate.c`, `fx_m_fuzz.c`, nuestros): en mono calculan un solo lado. Puerta 14 ‰. El
  fuzz corre a 88,2 kHz (media banda de 39 tomas, simétrica: 10 productos por muestra en cada sentido) con recorte
  antialiasing de primer orden (la media del recorte entre dos muestras, con su primitiva): el aliasing de una nota de
  2,5 kHz con todo el fuzz baja de −25 a −38 dB (Big Muff) y de −26 a −47 dB (Fuzz Face). Big Muff 84 ‰, Fuzz Face
  68 ‰; sin el antialiasing serían 62 y 53. (Las cifras del Big Muff son del anterior al siguiente punto.)
- **Big Muff, el circuito** (2026-12-22, `fx_m_fuzz.c`): cada etapa de recorte es la ecuación de su realimentación (470 pF y dos
  diodos detrás de 1 µF), implícita. En vez de iterar, una tabla en la flash (`tools/gen_fuzz_diode.py`, 512 tramos rectos, 6 KB) la da
  resuelta con una lectura: se entra por los bits del float. Las corrientes van divididas por C/T, que ahorra un producto por
  paso. La salida es la media entre dos muestras (con la primitiva de la tabla): el aliasing por debajo de 16 kHz baja de 10 a
  17 dB frente a no hacerlo. El control de tono es un filtro de segundo orden que solo se recalcula al mover el knob. Medido en
  el pedal, en silencio: 115 ‰ (el anterior, 69).
- **Big Muff y sobremuestreo, segunda pasada** (2026-12-23): Big Muff 115 → 103 ‰ en el pedal. Un 20 % menos de instrucciones por muestra. La división
  de la media solo se hace en los flancos: entre muestras cercanas basta el punto medio. Las tablas dan la recta entera (valor y
  pendiente), sin restas ni vuelta de entero a float. El Big Muff sube a 88,2 kHz con 6 tomas en vez de 39, porque su
  primer transistor ya ha quitado los agudos. Los historiales de la media banda van en línea, sin dar la vuelta. Sus tomas se probaron
  de dos en dos salidas, compartiendo lecturas (65 instrucciones por muestra), y de una en una (52, como quedan): en el pedal gastan
  lo mismo, Fuzz Face 72 ‰ en los dos casos (antes de esta pasada, 65; causa sin encontrar). Contar instrucciones no lo predijo. Misma salida bit a bit. Frente al circuito, el Big Muff
  da la misma diferencia que antes (0,1 dB) y el mismo aliasing (como mucho 0,3 dB peor donde queda a −40 dB; 7 dB donde está a −80).
- **Tube Screamer** (`fx_m_ts.c`, 2026-12-22): la realimentación (51 pF, dos diodos y de 51 a 551 k según el drive) también es una ecuación
  implícita, y su curva cambia con el knob. En vez de una tabla por posición, una sola (`tools/gen_ts_diode.py`, 416 tramos, 5 KB de
  flash): con un diodo cada vez, todas las curvas son la misma, desplazada. Un solo recorte a 88,2 kHz; los filtros, a 44,1. El sobremuestreo
  es el del fuzz, ahora en `fx_twice.h` (el fuzz da la misma salida bit a bit). La señal limpia de la mezcla sale de un retardo de 19
  muestras, así que no se cancela con el efecto. 1,3 KiB de la reserva. Aliasing de una nota de 2,5 kHz con todo el drive: −54 dB. Medido en
  el pedal, en silencio: 73 ‰ (contando instrucciones se habían estimado 55).
- **Ecualizador y antirresonancias** (`fx_m_eq.c`, `fx_m_dereso.c`): el ecualizador calcula sus coeficientes solo
  cuando se mueve un knob (17 ‰). Las antirresonancias miran el espectro cada cuatro bloques, con la FFT repartida en
  dos bloques para no hacer un pico de carga, y un filtro que no corta no se calcula. Sus cortes fijos solo se calculan si cortan,
  y con la profundidad del automático a 0 ni siquiera se mira el espectro.
- **Compresor** (`fx_m_comp.c`): por muestra solo se busca el pico (los floats sin signo se comparan como enteros) y se aplica la
  ganancia; la curva, en logaritmos, va cada 8 muestras, con la ganancia en línea recta entre una y otra. El logaritmo no se repite si el
  pico no cambia, ni los tiempos si los knobs están quietos. 72 B de la reserva, 48 B para sus mandos en las cuatro escenas. Medido en el pedal, en silencio: 9 ‰.
  Rehacer de golpe una cadena de ocho bloques con fuzz a 48 kHz deja de 3 a 5 bloques tarde en seis cambios, igual con la puerta en
  lugar del compresor; con siete bloques, ninguno.
- **Saturación** (`fx_m_sat.c`, 2026-12-23): los cinco tipos son un solo bucle con otra tabla (`tools/gen_sat_curve.py`, 192 tramos y 2,3 KB de flash
  cada una) y otras constantes: un filtro de primer orden, la curva a 88,2 kHz (con antialiasing por primitiva) y el filtro inverso.
  La tabla guarda media pendiente: una multiplicación menos por muestra que la del Tube Screamer. Lo que cambia al tocar fuerte (la
  polarización del triodo, la caída del pentodo) se calcula cada 32 muestras. 1,7 KiB de la reserva. Aliasing de una nota de 2,5 kHz con todo el
  drive: −50 a −54 dB. Estimado con `tests/post_test.sh`, sin la media banda: 233 a 244 ciclos por muestra (el Tube Screamer, 250). Medido en el
  pedal, en silencio: 55 a 56 ‰ los cinco.
  El rango que satura son dos filtros de variables de estado (sus coeficientes se pueden mover) que solo se calculan si están puestos;
  lo de fuera es la entrada menos el rango, sumado con las mismas 19 muestras de retraso: con la señal floja, la suma es la de sin rango.
  Sin rango, ni un ciclo de más y los mismos bits; estimado, 43 ciclos por muestra con un límite y 78 con los dos (5 y 10 ‰). Medido en un Tank-B: de 55 a 57 ‰ sin
  rango, 65 con un límite y 68 con los dos.
  El tono no va en una bicuadrática: con los coeficientes en movimiento daba un pico de una muestra en cada paso.
- **Segundo núcleo** (NAM): tubería de dos etapas dentro de cada bloque de audio (capas 0..12 en el núcleo 1, 13..22
  y la cabeza en el 0, trozos de 32 muestras alternando dos juegos de buffers): misma aritmética en el mismo orden,
  misma salida bit a bit. La segunda mitad del último trozo pasa al bloque siguiente: 4 pasos por bloque en vez de 5
  (uno solo con primera mitad y otro solo con segunda), a cambio de 32 muestras (0,73 ms) de retardo. Si el núcleo 1 falla a mitad de un trabajo, el 0 lo repite desde el
  principio (los punteros de escritura de esas capas se restauran: cada capa reescribe las mismas columnas).
- **Afinador**: la ISR solo diezma por 2 a int16 en un anillo de 4 KiB; YIN va en el bucle principal, en enteros,
  cada 40 ms y solo con el afinador encendido. Los retardos largos (menos de 345 Hz) se buscan a un cuarto de la
  frecuencia y solo los valles se miden a la completa: unas 6 veces menos operaciones, con el mismo error en `tests/tuner_test.c`.
  Por debajo de −30 dBFS, antes de buscar se resta la señal de 20 ms antes: si casi no queda nada es zumbido de red (50 Hz y sus armónicos), no
  una nota. Es una pasada de 813 muestras, menos que dos retardos de la búsqueda, y con zumbido se ahorra la búsqueda entera.
- **Pantalla (IR)** (`fx_ir.c`): convolución por particiones de 128 muestras, el bloque de audio, así que no añade
  latencia. La transformada trabaja en las frecuencias intermedias (los impares de una de 512), donde 256 muestras reales
  son 128 valores complejos independientes: sobran el paso de separar pares e impares y los casos de continua y
  Nyquist, y los valores se quedan en el orden en que salen, sin reordenar. Los espectros van en enteros de 32 bits
  con sumas de 64 (un producto-suma cuesta la mitad que en float) y valor a valor por todas las particiones: las sumas
  no salen de los registros. En ensamblador (`tools/gen_ir_mac.py`), cada producto-suma va en paralelo con la lectura del
  siguiente. La CPU va con la duración de la IR, y con la entrada en silencio no calcula nada. La IR se guarda en el
  tiempo (24 bits) y el audio la transforma al cargarla, una partición por bloque. 68 KiB. Error frente a la
  convolución directa en doble precisión: el último bit de la salida (`tests/ir_test.c`). Medido en el pedal: 10,8 % de CPU con 93 ms (cadena con NAM, 58,1 a 69,1 %
  de media y 64,1 a 75,0 % de pico).
- **Cambiar de preset o de cadena**: poner a cero la memoria de los bloques nuevos, calcular los filtros del
  remuestreo y arrancar NAM caía todo en un solo bloque de audio, con la cadena nueva encima, y llegaba tarde (posible chasquido).
  Ahora la memoria se limpia repartida entre varios bloques, un cuarto de bloque cada vez y en silencio (`lay_go` en
  `fx_chain.c`); los filtros del remuestreo vienen calculados en la flash (`tools/gen_resample_taps.py`), con lo que
  además su residuo baja (a 5 kHz, de −66 a −82 dB); y NAM dedica un bloque en silencio a empezar de cero antes de calcular nada. Una captura
  se lee de la flash en 30 bloques de audio en vez de 118. `tests/switch_test.c`; en el pedal, `tools/tg_cpu.py changes`
  (seis cambios de cada tipo): de 44 a 33 bloques tarde. Lo que quedaba, dos por cada arranque de NAM: al empezar, cada capa ajusta
  su escala reduciendo su anillo a la mitad varias veces, y lo hacía con el anillo entero, casi todo ceros. Ahora solo toca lo escrito
  hasta entonces (misma salida bit a bit; en el peor modelo de prueba, 142.000 muestras pasan a 28.000 en ese bloque).
  Con eso, en el pedal: ninguno tarde en dos pasadas (picos de 925 ‰; antes 2809), ni en el arranque.
- **Escenas** (`fx_scene.c`): solo son valores, 126 bytes cada una (504 en total); la que suena vive en `fx_p`, así
  que el audio no sabe que existen y no cuestan CPU. Cambiar escribe `fx_p` justo después de un bloque de audio. Como mueve
  muchos mandos de golpe y muy lejos, los que saltaban ahora se deslizan: entrada y salida de NAM, filtros del
  ecualizador, del fuzz y de las antirresonancias (coeficientes interpolados, solo en el bloque en que cambian), mezcla del pitch; el
  tipo de fuzz y el tamaño y el predelay de la reverb pasan por un fundido. Con los mandos quietos, la misma salida de antes
  y el mismo trabajo. `tests/scene_test.c`. Medido en el pedal (`tools/tg_cpu.py changes`, dos pasadas): encender y apagar seis bloques de una
  vez, ninguno tarde y 879 ‰ de pico; la carga de un preset, igual que antes (588 y 591 ‰).
- **Reserva**: 383 KiB (12 KiB van a la vista del editor, 8 al Bluetooth y 1 al quitazumbidos), lo que deja libre el resto del firmware. Los bloques empiezan
  alineados a 8 bytes. La cadena de ocho bloques que más pide hoy ocupa 357 KiB.
- **Rincones de RAM** (runtime/app.ld): `.bss.ram2` es lo que sobra de la ventana de código en RAM (16 KiB) y
  `.bss.ram3`, 11 KiB entre los datos que sobreviven a un reinicio y los del cargador. Se ponen a cero al arrancar,
  como `.bss`. Ahí están los pesos NAM, el afinador, el detector del pitch, el anillo de grabación USB y los buffers
  de un bloque de audio: 24 KiB más para la reserva. Los de DMA no se han movido.
- **Pitch**: línea en enteros de 32 bits (2^24 = 1,0) con las primeras 16 muestras repetidas al final,
  tomas de 16 bits copiadas a la RAM y el bucle en ensamblador. Al empalmar, las dos ventanas se copian juntas una vez
  y se comparan en 9 sitios. En el pedal, en milésimas del bloque: 24 a 46 según los semitonos
  (+12: 39), con picos de 68 al empalmar.

- **Memoria liberada** (2026-12-22): de 0,8 a 23,8 KiB libres de RAM principal y de 52 B a 1,3 KiB en `.bss.ram3`, sin
  tocar el audio ni el formato de los presets.
  - La pila del bucle principal tenía 23,75 KiB y como mucho usa 1,1 (`tools/stack_use.py` suma, en el binario, lo que ocupa cada función
    por la cadena de llamadas más honda): ahora 3,75 KiB. Si se desbordara, la protección del chip reinicia el pedal; `main_stack_free`, en
    la línea de estado, dice cuánto no se ha usado nunca.
  - El espectro del editor: la FFT de 1024 muestras reales se hace como una de 512 complejas. 4 KiB menos y la mitad de cálculo en el
    bucle principal; comparado con el anterior en 297.000 valores, 32 cambian en un paso (0,75 dB) y el resto son iguales.
  - La escritura en la flash ya no copia cada página: 256 B.
  - Medido en el pedal (en silencio): la pila principal usó 1076 B como mucho (`main_stack_free` 2764); un preset con NAM, 594 → 601 ‰
    de media y 637 → 632 de pico, sin causa buscada para la subida; `tools/tg_cpu.py changes`, dos pasadas, ningún bloque tarde y 918 ‰ de pico (antes 907).

- **Leer y calcular a la vez** (2026-12-23): el pi32v2 empieza dos instrucciones juntas («#») si la primera es de cálculo y la segunda una
  lectura o escritura corta con registros r0..r7. El compilador casi no lo usa (1.021 pares en 41.800 instrucciones). `tools/pi32v2_pack.py` ordena un
  tramo de código para que salgan pares, elige los registros y lo ejecuta en un simulador. Lo usan `tools/gen_nam_conv.py` (NAM y el remuestreo) y
  `tools/gen_fuzz_halfband.py` (la media banda del fuzz y del Tube Screamer, `fx_twice.c`); los dos tienen un modo `test`. Misma salida bit a bit,
  también comparada en el pedal con los bucles anteriores (`tools/lab`). Tiempo de cada bucle: convolución de NAM 386 → 292 (6 tomas) y 664 → 496
  (15), historial 89 → 68, cabeza 360 → 286, remuestreo 1004 → 855 y 1179 → 999, media banda 239 → 166. En milésimas del bloque: NAM a 48 kHz
  481 → 384, a 44,1 kHz 402 → 317; Fuzz Face 72 → 64; Tube Screamer 73 → 68; Big Muff 103 → 101. Preset 1, de 589 / 630 (media / pico) a
  497 / 520; preset 2, de 806 / 866 a 702 / 754; ocho bloques con NAM a 48 kHz, de 776 / 819 a 676 / 708. `tg_cpu.py changes`: ninguno tarde.
  El pitch, sin tocarlo, marcó 43 en la primera medida y 55 en las siguientes, también con el firmware anterior vuelto a instalar.
- **Lo que tarda cada cosa** (`tools/lab`, ciclos): leer una palabra de la RAM 2, y dos (`d[...]`) 4; de la flash, si está en la caché, 1; un producto-suma
  doble de 16 bits 1 (2 si el siguiente espera su suma); uno de 64 bits 2 (3 si espera); suma o producto float, `smax`, `umin` 2;
  `r += r * r (f)` 4, sin ventaja; lo demás 1. Una lectura en pareja con un float sale gratis.
- **Lo que no funcionó**: una segunda pasada a NAM con menos lecturas de RAM y el orden elegido por esa cuenta de ciclos prometía un
  10 % menos y gastó de 7 a 19 milésimas más (convolución 292 → 310). Lo que manda es el número de pares e instrucciones sueltas.
- **Reverb, Big Muff, Fuzz Face y Tube Screamer** (2026-12-23; misma salida bit a bit en el ordenador):
  - `fx_twice.h` ya no copia: el bloque escribe directamente en la historia de la media banda, lee de ella las muestras impares y deja las
    suyas en la siguiente. Los recortadores hacen dos muestras por vuelta, sin pasarse valores de un registro a otro.
  - La reverb escribe dos líneas por vuelta (comparten las lecturas) y hace cuatro muestras por vuelta en los demás bucles.
  - `held(x)`: una constante que el compilador no conoce. Si no, la vuelve a escribir en cada uso (1,4 ciclos); así la guarda en un registro o
    en la pila, de donde leerla junto a un cálculo casi no cuesta. Solo si está en los primeros 128 bytes de la pila: los bucles
    grandes van en función propia (`ALONE`) y los arrays de trabajo en el estado, no en la pila.
  - `tools/pi32v2_post.py` reordena lo que escribe el compilador para que salgan más pares (la reverb y el Tube Screamer: 5 y 4 % menos; en el fuzz
    no ganaba y no se usa). `APART` en un bucle le dice que sus punteros no se pisan.
  - `tests/post_test.sh` traduce a C el ensamblador de cada bloque (`tools/pi32v2_to_c.py`), lo compara bit a bit con el C y cuenta lo que gasta según los
    tiempos de `tools/lab`. En ciclos por muestra, sin la media banda: reverb 538 → 454, Big Muff 688 → 594, Fuzz Face 207 → 152, Tube Screamer
    330 → 250. Medido en el pedal, en milésimas del bloque: reverb 80 → 62, Big Muff 101 → 90, Fuzz Face 63 → 54, Tube Screamer 68 → 55.
    Preset 2 (media / pico), 690 / 772 → 670 / 748; ocho bloques con NAM a 48 kHz, 646 / 705 → 631 / 682. `tg_cpu.py changes`: ninguno tarde
    en 96 cambios, pico 968. Con un zumbido fuerte en la entrada, que sube el antirresonancias (8 → 34): no comparar con las medidas de antes.

## Para un bloque nuevo

1. Estado mínimo y del tamaño exacto; nada de buffers "por si acaso". Los buffers grandes, de la reserva común
   (`X_attach`), no estáticos.
2. Coeficientes una vez por bloque de audio, con rampa por muestra; nada de `exp`/`sin` por muestra.
3. Si está apagado, que no haga nada (o lo mínimo para volver sin ruido).
4. Mono si la señal que le llega es mono (`stereo` en `fx_chain.c`).
5. Mirar el bucle interior en ensamblador: sin spills, instrucciones por operación anotadas en el comentario.
6. Su CPU y su memoria aparecen en el editor (bloque 6 del protocolo): medirlo en el pedal. Quedan 3 medidores sin usar y cada
   bloque gasta 2 (`stats_dirty` es de 64 bits): un bloque más. El número 24 es de las luces.
7. Sitio en el preset: puede ocupar 3840 B (15 páginas, lo que admite su sector) y ocupa 936 (de 1024, cuatro páginas). Cada parámetro nuevo son 2 B por escena, 8 en
   total, y otros tantos de RAM; las páginas de más también ocupan RAM (`page` en fx_store.c). Cambiar el formato pide número nuevo
   (`TGPE` es el último: tras el 9, letras), seguir leyendo los anteriores y su tamaño en `PRESET_BYTES` del editor.
8. Si el bucle principal estrena arrays locales grandes, `tools/stack_use.py`.
