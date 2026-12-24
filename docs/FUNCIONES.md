# Funciones: lo que tenemos y lo que falta

Comparación con la lista de funciones de UltraRig (Alpha 14). Solo copiamos ideas: su licencia no permite usar su
código. Actualizado el 22 dic 2026, firmware `tankg_fx` protocolo v4.

Estado: **Hecho** (funciona en el firmware), **Parcial**, **Falta**, **No aplica**. «Probado en el ordenador»
quiere decir con pruebas en el PC (salida comparada bit a bit, simulación de la flash, editor con un pedal
simulado); lo que aún no se ha oído o medido en el Tank-G real lo indica la última columna.

## 1. Instalación, seguridad y recuperación

| Función | Estado | Cómo lo tenemos | En el pedal |
|---|---|---|---|
| Copia completa de 1 MiB antes de tocar nada | Hecho | `tools/gx_flash.py backup`, idéntica a la del instalador de UltraRig | Probado |
| Volver al firmware de fábrica | Hecho | `gx_flash.py restore` con el backup | Probado |
| Bootloader intacto, entrar por USB sin abrir el pedal | Hecho | soft key MIDI (`gx_softkey.py`) y la ROM de JieLi | Probado |
| No tocar los datos únicos (OTP 0xBE000) | Hecho | el instalador y el firmware no escriben fuera de sus zonas | Probado |
| Watchdog | Parcial | el del runtime de GalaxiaSDK | Sin probar |
| Modo seguro tras arranques fallidos | Falta | felucca-bsp tiene un guardián de arranque; sin activar en el Tank-G | — |
| Comprobar modelo y versión antes de instalar | Hecho | el instalador lee el modelo en la flash del pedal y no mezcla copias del Tank-G y del Tank-B | Reconoce los dos pedales reales; el rechazo de copias, con un pedal simulado |
| Instalador guiado para Linux, Windows y macOS | Parcial | `installer/` ([INSTALADOR.md](INSTALADOR.md)): copia de fábrica, instalar, actualizar y volver a fábrica, para los dos pedales | Probado en los dos pedales desde Linux (actualizar); falta instalar desde fábrica y volver a ella en un pedal real; sin ejecutar en Windows ni en macOS |

## 2. Motor de audio y capturas

| Función | Estado | Cómo lo tenemos | En el pedal |
|---|---|---|---|
| NAM A2-Lite nativo (`.nam` sin convertir) | Hecho | motor propio (`fx_nam.c`) en enteros, con el error entre 61 y 72 dB por debajo del sonido en siete capturas (señal fuerte). Carga total del pedal con dos núcleos (23 dic): 33 % a 44,1 kHz y 40 % a 48 kHz (57 % con drive, delay, reverb y pitch además). Con uno solo no se ha vuelto a medir | Medido; sin oír |
| Capturas de 48 kHz | Parcial | el bloque NAM remuestrea 44,1→48→44,1 kHz; el resto de la cadena sigue a 44,1 kHz | Sin oír |
| Todo el audio a 48 kHz | Falta | el reloj del códec va a 44,1 kHz; habría que cambiar la PLL del audio | — |
| Banco de capturas en el pedal | Hecho | 16 capturas (UltraRig: 15) | Sin probar |
| Capturas Full Rig (amp + pantalla) | Hecho | un `.nam` A2 con pantalla incluida se carga igual | Sin oír |
| Segundo núcleo para NAM | Hecho | tubería de dos etapas, salida idéntica bit a bit; si el núcleo falla sigue con uno. 4 pasos por bloque (con dos núcleos NAM va 0,73 ms tarde) | Medido: 10 min sin fallos |
| Sobremuestreo en distorsiones, «Ease it» | Falta | el overdrive va sin sobremuestreo | — |

## 3. Pantallas (IR)

| Función | Estado | Cómo lo tenemos | En el pedal |
|---|---|---|---|
| Cargar IR `.wav` propios | Hecho | bloque Pantalla (`fx_ir.c`): convolución por particiones, sin latencia añadida, 68 KiB de la reserva; el error queda en el último bit de la salida de 24 bits. El editor lee `.wav` de cualquier frecuencia (8 a 64 bits), quita el silencio inicial, los pasa a la frecuencia del pedal y los iguala de volumen; varios de una vez. En mono, como NAM: mejor antes de la reverb | Medido en el pedal (22 dic 2026): 10,8 % de CPU con una IR de 93 ms, sin bloques tarde; se conserva al reiniciar y reinstalar. Falta oírlo, y medirlo junto con delay, reverb o a 48 kHz |
| Banco de 8 IR, hasta 85 ms | Hecho | 8 huecos de hasta 93 ms (4096 muestras de 24 bits), con nombre; cada preset recuerda la suya | Sin instalar |

## 4. Cadena de efectos

| Función | Estado | Cómo lo tenemos | En el pedal |
|---|---|---|---|
| Orden libre de los bloques | Hecho | arrastrar en el editor; un bloque que se repite se intercambia | Sin probar la v4 |
| Bloques por sonido | Parcial | 8 a la vez (UltraRig: 16), limitados también por los 383 KiB de memoria | Sin probar |
| Memoria solo para los bloques de la cadena | Hecho | reserva común; el editor desactiva los que no caben | Sin probar |
| Efectos disponibles | Parcial | 14: overdrive, Tube Screamer, saturación, delay, reverb, NAM, pantalla (IR), pitch shifter, lo-fi, puerta de ruido, fuzz, ecualizador, antirresonancias, compresor (UltraRig: 40). Chorus, flanger, phaser, trémolo, eco de cinta, ping-pong y plate se quitaron el 2026-12-22 (siguen en la historia de git) | Sin oír los nuevos |
| Pedales clásicos (TS9, Klon, RAT, Big Muff, Fuzz Face…) | Parcial | Tube Screamer (`fx_m_ts.c`: el circuito del TS808, comparado con su simulación en SPICE; en el pedal, 73 ‰ de CPU), un overdrive genérico y un fuzz con dos tipos, Big Muff (el circuito del NYC, comparado con su simulación en SPICE) y Fuzz Face, genérico (`fx_m_fuzz.c`: sobremuestreo 2x y recorte antialiasing); Klon y RAT faltan | Sin oír |
| Saturación | Hecho | `fx_m_sat.c`: cinta, triodo, pentodo, transformador y transistor, con drive, tono, nivel y mezcla; sobremuestreo 2x y antialiasing. Puede saturar solo un rango de frecuencias (paso alto y paso bajo): lo de fuera pasa limpio. Modelos de lo que hace cada tipo, no de un aparato concreto; la cinta no tiene histéresis | Medido en el pedal (23 dic 2026): 5,5 % de CPU, 6,8 % con los dos límites del rango; sin oír |
| Puerta de ruido | Hecho | `fx_m_gate.c`: umbral, cierre y cuánto cierra; histéresis de 6 dB y 40 ms de espera, sin cortar un si grave que se apaga | Sin oír |
| Quitar el zumbido en silencio | Hecho | `fx_hum.c`, antes de la cadena, encendido de fábrica y para todos los presets (interruptor en la pestaña «Sistema» del editor): aprende solo el nivel del ruido en 1 s de silencio y cierra la entrada; distingue el zumbido de 50 Hz de una nota (compara con lo que sonaba 80 ms antes), así que no corta una nota que se apaga por debajo del zumbido. Mientras tocas, el zumbido sigue debajo. No quita ruido de la salida analógica, de la alimentación ni del ampli | Instalado: aprende el ruido real y cierra; sin oír |
| NAM callado en silencio | Hecho | tras 0,25 s de silencio a la entrada del bloque, su salida se funde a cero: antes dejaba un pitido flojo en múltiplos de 344,5 Hz (el redondeo de sus capas de 16 bits, que se repite en cada sub-bloque) | Medido en el pedal: salida a cero exacto en silencio |
| Vista en el editor | Hecho | con el panel del bloque abierto: el ecualizador muestra detrás de la curva el espectro de lo que entra (línea) y lo que sale (relleno); el antirresonancias, lo mismo en su propia gráfica; todos los bloques, un medidor de entrada (pico y RMS) y salida; la puerta con su umbral y si está abierta. En el pedal, unos 2 ‰ y 12 KiB de la reserva de bloques (383 KiB ahora) | Sin ver con señal |
| Limitador de salida | Hecho | la salida nunca pasa de −0,2 dBFS: un pico por encima baja la ganancia al momento (los dos lados igual) y vuelve en unos 50 ms; sin latencia añadida; 2 ‰ | Sin oír |
| Sin clics al cambiar | Hecho | NAM y el pitch se funden en 12 ms al encender y apagar; NAM arranca desde silencio (no con lo que oyó la última vez); al cambiar de captura la anterior se funde a silencio antes de cargar la nueva, y la carga no deja pasar la señal seca; cambiar 44,1/48 kHz se funde y arranca de nuevo; un orden nuevo de la cadena se funde 12 ms en cada sentido | Sin oír |
| Ecualizador | Hecho | `fx_m_eq.c` (CPU: plano 3 ‰, cada banda movida unos 4 ‰ más, las cuatro 19 ‰), paramétrico: estante de graves (30–500 Hz), dos campanas (40 Hz–10 kHz, Q 0,3–8) y estante de agudos (1–12 kHz), ±15 dB, y nivel de salida. En el editor se arrastran los cuatro puntos sobre la curva | Sin oír |
| Antirresonancias (quitar fizz y pitidos, como hacen plugins tipo OffFizzer) | Hecho | `fx_m_dereso.c`, diseño propio: cada 11,6 ms mira el espectro (FFT de 256), busca hasta 4 picos estrechos que sobresalen de lo que tienen alrededor (un tercio de octava a cada lado; antes, tan cerca que una resonancia de altavoz no contaba) y los corta con filtros estrechos mientras están. Además, cuatro cortes fijos (100 Hz–12 kHz, hasta −24 dB, cada uno con su Q) y un realce de agudos al final, para recuperar brillo, que el editor ayuda a colocar: detecta en 6 s de notas las resonancias que no se mueven con ellas y deja oír sola la zona que se elija (`tests/res_editor_test.mjs`) | Sin oír |
| Compresor | Hecho | `fx_m_comp.c`: umbral, ratio, ataque, recuperación y nivel, con rodilla suave de 6 dB; el nivel que mide es el pico de los últimos 33 a 44 ms (un periodo entero del si grave), así que una nota grave sale limpia también con los tiempos más rápidos; sin latencia añadida; en el editor, cuánto comprime y el umbral sobre el nivel | Probado en el ordenador (`tests/comp_test.c`). Instalado: 0,9 % de CPU; con ocho bloques y NAM a 48 kHz, 75–76 % de media y 82 % de pico; sin oír |
| Wah, Whammy | Falta | | — |
| Cadenas en paralelo A/B | Hecho | un tramo de la cadena se divide en dos caminos con nivel cada uno, y fase invertible en el B; los retardos de NAM y del fuzz se igualan para que no se borren frecuencias; 3 KiB de la reserva, solo al dividir. En serie, salida idéntica bit a bit a la de antes | Instalado: 1,3 % de CPU al dividir (pitch en A, NAM en B: 57,0 → 58,5 % en total); sin oír |
| L/R «Wide» | Falta | los dos caminos se suman; no van uno a cada salida | — |
| Herramientas de bajo (EQ 6 bandas, crossover) | Falta | (el Tank-B no es nuestro objetivo; el afinador sí llega al Si grave) | — |
| Optimización de CPU y memoria | Hecho, regla fija | docs/OPTIMIZACION.md; medidores por bloque en el editor; `tools/tg_cpu.py` | Medidos todos salvo la pantalla con otros bloques (23 dic): ocho bloques con NAM a 48 kHz, 68 % de media y 71 % de pico |

## 5. Estéreo

| Función | Estado | Cómo lo tenemos | En el pedal |
|---|---|---|---|
| Efectos estéreo | Hecho | la reverb abre a estéreo; antes de ella se calcula un solo canal | Sin oír |
| Salida estéreo en auriculares, interruptor por preset | Parcial | las dos salidas llevan L y R; no hay interruptor mono/estéreo | Sin comprobar |

## 6. Directo y control

| Función | Estado | Cómo lo tenemos | En el pedal |
|---|---|---|---|
| Presets | Hecho | 15 (UltraRig: 32), con cadena, parámetros, captura y pedales; vuelve el último al encender | Sin probar |
| Escenas por preset | Hecho | hasta 4: encendidos, mandos y niveles de los caminos, con la misma cadena, captura y pantalla; con los pedales (escena fija, siguiente, anterior) o en el editor; sin cortar las colas ni cargar nada; número en la pantalla y color en los aros | Medido por USB: ningún bloque de audio tarde al cambiar, y se guardan y cargan idénticas; falta oírlo y usar los pedales, las luces y la pantalla |
| Pedales configurables: toque, doble, largo, momentáneo | Hecho | por preset, salvo los cambios de preset, que son globales; en el editor, lo momentáneo tiene su propia lista | Sin probar |
| Colores de los LED de los pedales | Hecho | 3 LED por pedal: el color del bloque que enciende su toque (fuerte encendido, tenue apagado), rojo el mute, blanco los cambios de preset, amarillo el tap tempo, cian el afinador; en rojo o verde al afinar | El verde, visto en los cuatro aros; el resto coincide con el firmware de fábrica |
| Tap tempo | Hecho | el delay | Sin probar |
| Afinador | Hecho | YIN, 30 Hz a 1,4 kHz, ±0,2 cents en el ordenador; no toma por nota el zumbido de red de 50 Hz (sin probar en el pedal); silencia la salida; botón y acción de pedal; en el pedal, la nota en la pantalla (punto = sostenido); los LED de los knobs (de color fijo) apagados menos el de la posición actual (15 pasos) y, afinada la nota, todos apagados; el piloto de encima de la pantalla, y los aros de los pedales, en rojo si está lejos y en verde a ±3 cents; en el editor, unas 24 lecturas por segundo | Visto en el pedal y en el editor |
| Luces a elegir | Hecho | sección «Luces» del editor: 10 animaciones para los LED de los knobs (de color fijo: solo se encienden o se apagan) y qué knobs participan; 8 modos para los aros, brillo encendido y apagado, y color propio de cada pedal; iguales en todos los presets, se guardan solas. Con una animación de los knobs se enciende también el piloto verde de encima de la pantalla | Los knobs no se encendían (visto en el pedal, 23 dic): faltaba el bit del piloto, puesto como en el firmware de fábrica; sin ver aún |
| Pantalla y LED de los knobs | Parcial | registro de 29 bits, leído del firmware de fábrica; el afinador y el número de preset; los LED de los knobs, apagados fuera del afinador si no se elige otra cosa en «Luces». Los datos van invertidos (nivel bajo = encendido); hasta el 22 dic se enviaban al revés | Sin ver |
| Afinación virtual (pitch al principio) | Hecho | el pitch shifter en la primera posición, siempre en alta calidad y con los graves cuidados (bajo) | Sin oír |
| Knob MASTER al volumen | Hecho | knob 1 | Sin probar |
| Knobs 2 a 15 con función elegible | Hecho | en el editor, por preset: un mando de un bloque, su encendido o el nivel de un camino; toman el valor al girarlos, no al cargar el preset; sin asignar no hacen nada | Sin probar |
| Luz trasera como vúmetro | Falta | | — |
| Número de preset en la pantalla | Hecho | un dígito: presets 1..9 y A b C d E F (10..15); un guion sin preset | Sin ver |
| Cambio de preset sin cortes | Parcial | hay un fundido de un bloque al cambiar la cadena; un preset con otra captura NAM tarda en leerla | Sin medir |

## 7. Conectividad

| Función | Estado | Cómo lo tenemos | En el pedal |
|---|---|---|---|
| MIDI USB para el editor | Hecho | NRPN canal 16 (docs/EDITOR.md) | Sin probar |
| Cambiar presets desde un DAW o controlador MIDI (Program Change) | Falta | fácil: Program Change → cargar preset | — |
| MIDI por Bluetooth | Hecho | servicio estándar BLE-MIDI con una pila abierta (`bt/ble`, de Optimist, y la radio de felucca-bsp), `runtime/gx_ble.c`; de momento solo lleva los mensajes del editor; sin clave; unos 30 KB de flash y 8 KiB de la reserva de bloques | Funciona (22 dic); arranca tras cortar la corriente, 10 minutos sin fallos |
| Interfaz de audio USB (procesado, procesado + seco) | Falta | el runtime de GalaxiaSDK tiene audio USB; hay que activarlo y elegir los modos | — |
| Música por Bluetooth | Falta | | — |

## 8. Editor

| Función | Estado | Cómo lo tenemos | En el pedal |
|---|---|---|---|
| Editor en el ordenador | Hecho | página web (Chrome/Chromium) servida en localhost; Linux, Windows y macOS | Probado con un pedal simulado |
| Aplicación de escritorio | Hecho | `desktop/` (Electron) para Linux, Windows y macOS: el mismo editor, se conecta y reconecta solo | Probada con un pedal simulado |
| Interfaz por secciones | Hecho | Cadena, Presets, Capturas, Pantallas, Pedales, Afinador y Sistema; lista fija con los 13 bloques, para añadir con un clic o arrastrando | Probada con un pedal simulado |
| Medidores de CPU y memoria | Hecho | por bloque, reserva de memoria, segundo núcleo | Sin probar la v4 |
| Idiomas: español e inglés | Hecho | selector abajo a la derecha; también en el menú de la aplicación; preparado para añadir más | Probado con un pedal simulado |
| Editor en el móvil por Bluetooth | Hecho | la misma página, adaptada a pantallas pequeñas; en iPhone, con la app gratuita Bluefy y la página en una dirección `https://` (docs/EDITOR.md) | Funciona (22 dic) |
| Exportar / importar presets y bancos a archivos | Hecho | uno o todos en un `.tankg.json`, con las capturas NAM y las pantallas que usan dentro; al importar se elige el hueco, no se repite lo que el pedal ya tiene y no cambia lo que suena | Probado en el ordenador entre dos pedales simulados con el código del firmware; sin instalar |
| Cargar varios `.nam` / `.wav` arrastrando | Parcial | un `.nam` cada vez; varios `.wav` a la vez, eligiéndolos | — |

## Lo siguiente que propondría

1. Probar en el pedal lo de hoy: CPU de cada bloque nuevo, el segundo núcleo y que los presets sobreviven a un reinicio.
2. Program Change por MIDI: poco trabajo y muy útil.
3. Más pedales de distorsión con sobremuestreo (Klon, RAT).
