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
- 432 KiB de RAM para todo (`.data` + `.bss`). El editor enseña cuánta queda.
- Coma flotante solo en la interrupción de audio. El bucle principal no guarda el estado de la FPU, así que ahí solo
  enteros, también para mover pesos (como palabras de 32 bits).

## Qué hacemos

- **Un bloque apagado no gasta**: NAM no corre; el pitch solo mantiene su línea al día; el delay, cuando sus
  repeticiones ya no se oyen durante una línea entera, la limpia y deja de correr; la reverb, una vez terminado su
  fundido, deja de correr y se limpia al volver.
- **Mono mientras se pueda**: hasta la reverb las dos salidas son iguales, así que el overdrive, el delay, NAM y el
  pitch trabajan sobre un solo lado y lo copian.
- **Memoria justa**: historiales del tamaño exacto (NAM: lookback + 32 columnas por capa, en sub-bloques de 32
  muestras), sin copias de recepción y un solo juego de pesos NAM (llegan ya colocados; mientras llega una captura
  nueva el bloque NAM se calla, y arranca con fundido como siempre), líneas de retardo del tamaño de la lectura más
  lejana (pitch: 3000 muestras). Los filtros del remuestreo guardan solo media tabla: la fase PH − p es la fase p
  al revés.
- **Bucles sin spills**: en NAM cada muestra lleva sus tres sumas en registros por todas las tomas de la capa; las
  muestras van en tramos donde ninguna toma da la vuelta al anillo, así cada lectura es puntero más desplazamiento
  (3,9 instrucciones por multiplicación-suma, antes 5). Procesar dos muestras a la vez para compartir las cargas de
  pesos se probó y fue peor: no caben en los registros.
- **NAM en coma fija** (21 dic): en el pedal la versión float gastaba el 174 % de un bloque (cada operación float
  tarda unos 4 ciclos y no se solapan). Ahora las señales van en enteros de 32 bits (Q23; la suma de la cabeza Q21),
  los pesos de cada capa en 32 bits con su propia escala, y las sumas en 64 bits con la instrucción
  `r1_r0 += a * b (s)`, que multiplica y acumula de una vez: unas 2,8 instrucciones por multiplicación-suma, sin
  spills. Error frente a la referencia en double: −117 dBFS con entrada a −40 dB y −134 dBFS a nivel normal (la
  versión float: −122 y −138). Los valores guardados se saturan en vez de dar la vuelta; con una captura empujada
  +24 dB con onda cuadrada llegan a 110 de 256 (capas) y 390 de 1024 (cabeza). La copia en coma fija de los pesos
  ocupa 7,3 KiB, que salen de la reserva.
- **Memoria según la cadena**: los buffers grandes (delay, reverb, historial NAM con su remuestreo, línea del pitch)
  están en una reserva común (`pool` en fx_chain.c) y solo los ocupa un bloque que está en la cadena. Un bloque
  nuevo pide su memoria con un `X_attach(mem)` y declara su tamaño; `fx_init` comprueba que cuadra.
- **Lo que no se toca**: el delay ya guarda en 16 bits (decisión de GalaxiaSDK, 90 dB de rango); la reverb y el
  predelay siguen en float, y el remuestreo 44,1↔48 kHz mantiene sus 64 fases. Bajar cualquiera de ellos ahorraría
  memoria pero empeoraría el sonido.

- **Efectos de GalaxiaSDK** (`fx_mfx.c`): el código de cada efecto queda tal cual (su salida es idéntica bit a bit a
  la de GalaxiaSDK, comprobado); el ahorro está alrededor: apagado no se calcula (los de cola, cuando la cola lleva en
  silencio tanto como su línea), memoria solo en la cadena, y el eco de cinta, el lo-fi y el trémolo sin paneo dejan
  la señal en mono para lo que va detrás. Coste medido en el ordenador, por muestra y relativo (el pedal lo dirá en
  el editor): chorus 28, plate 31, cinta 26, flanger 20, phaser 18, ping-pong 13, lo-fi 11, trémolo 10, frente a la
  reverb 34 y el overdrive 6.
- **Segundo núcleo** (NAM): tubería de dos etapas dentro de cada bloque de audio (capas 0..12 en el núcleo 1, 13..22
  y la cabeza en el 0, trozos de 32 muestras alternando dos juegos de buffers): misma aritmética en el mismo orden,
  misma salida bit a bit, sin retardo añadido. Si el núcleo 1 falla a mitad de un trabajo, el 0 lo repite desde el
  principio (los punteros de escritura de esas capas se restauran: cada capa reescribe las mismas columnas).
- **Afinador**: la ISR solo diezma por 2 a int16 en un anillo de 4 KiB; YIN va en el bucle principal, en enteros,
  cada 40 ms y solo con el afinador encendido.
- **Reserva**: 372 KiB (antes 380: 8 KiB pasaron a los pesos de NAM en coma fija), lo que deja libre el resto del
  firmware (quedan ~3 KiB de RAM). Los bloques empiezan
  alineados a 8 bytes.

## Para un bloque nuevo

1. Estado mínimo y del tamaño exacto; nada de buffers "por si acaso". Los buffers grandes, de la reserva común
   (`X_attach`), no estáticos.
2. Coeficientes una vez por bloque de audio, con rampa por muestra; nada de `exp`/`sin` por muestra.
3. Si está apagado, que no haga nada (o lo mínimo para volver sin ruido).
4. Mono si la señal que le llega es mono (`stereo` en `fx_chain.c`).
5. Mirar el bucle interior en ensamblador: sin spills, instrucciones por operación anotadas en el comentario.
6. Su CPU y su memoria aparecen en el editor (bloque 6 del protocolo): medirlo en el pedal.
