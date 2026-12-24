# Editor de la cadena de efectos

`tools/editor/index.html` es una página web que habla con el firmware `tankg_fx` por USB MIDI (Web MIDI)
o por Bluetooth (Web Bluetooth, también desde un móvil: ver [Bluetooth](#bluetooth)). Sirve para:
montar la cadena (hasta 8 bloques de 11: puerta de ruido, fuzz, ecualizador, antirresonancias, overdrive,
delay, reverb, NAM, pantalla, pitch shifter y el lo-fi de GalaxiaSDK), ordenarla arrastrando o con las flechas,
encender y apagar cada bloque, mover sus parámetros, el volumen general o el mute, usar el afinador, encender el
segundo núcleo para NAM, guardar presets, capturas NAM y pantallas (IR) en el pedal y configurar los pedales. Lo que haces en el pedal (pedales A–D, knob 1) aparece en la
página al momento. La idea de una página de control en el navegador es la de UltraRig; el código es propio (la licencia
de UltraRig no permite reutilizar el suyo).

Vale para el Tank-G y el Tank-B: abajo pone con cuál está conectado. Con los dos enchufados a la vez se conecta a uno
cualquiera, así que conviene dejar solo el que quieras editar. Los presets exportados de uno se importan en el otro.

**Resonancias**: con el bloque Antirresonancias detrás del ampli o la pantalla, «Detectar resonancias» escucha 6 s de lo que
toques (notas distintas, por todo el mástil) y marca hasta cuatro zonas, de 500 Hz a 8 kHz, que sobresalen siempre, sea cual sea la nota. «Escuchar» deja
oír solo esa zona y «Cortar» pone un corte fijo ahí. A mano: «Escuchar una zona» y arrastrar por la gráfica. Los
puntos de los cortes también se arrastran, y la rueda sobre uno cambia su ancho (Q). «Recuperar brillo» sube los agudos al final, después de los cortes. Los cortes se guardan en el preset, y cada escena tiene los suyos.
El botón de «Automático» apaga los cortes automáticos (pone su profundidad a 0) y los vuelve a encender como estaban; los fijos siguen.

Está separado en secciones: **Cadena** (la lista con todos los bloques a la izquierda; la cadena y los controles del bloque
elegido a la derecha), **Presets**, **Capturas** (los modelos NAM), **Pantallas** (las IR), **Pedales**, **Knobs**, **Afinador** y **Sistema** (volumen, segundo
núcleo y carga). Arriba quedan siempre el preset en uso, el volumen y el mute; abajo, la conexión, la CPU y la memoria.

Un bloque de la lista se añade al final con un clic, o en un sitio concreto arrastrándolo. Los mandos se giran arrastrando
arriba o abajo (con Mayús, más fino), con las flechas del teclado o, tras tocarlos, con la rueda; doble clic, valor inicial.

En **Pedales**, cada pedal tiene tres listas (toque, doble toque y pulsación larga) y, aparte, la de **Momentáneo**: el bloque o
el mute que cambia solo mientras lo pisas. Elegir algo ahí quita lo de las otras tres.

El idioma se elige abajo a la derecha: español o inglés (la primera vez, el del sistema; si no es español, inglés). La
aplicación de escritorio cambia también su menú. Para añadir otro idioma: su tabla en `LANGS`, al principio del script de
`tools/editor/index.html` (y la del menú en `MENU`, `desktop/main.js`); el test de `desktop/` dice qué textos le faltan.

Lo que no guardes en un preset se pierde al apagar (salvo la configuración de los pedales, que se guarda sola). Al
encender vuelve el último preset cargado o guardado.

## Escenas

Un preset puede tener hasta cuatro escenas: cuatro juegos de encendidos y mandos para la misma cadena. Con una pisada
cambian varios bloques a la vez (de estrofa a estribillo, por ejemplo) sin cambiar de preset: no se carga nada, las colas del
delay y la reverb siguen y los mandos van a su sitio sin saltos.

- La barra **Escena**, encima de la cadena, las enseña. **Añadir escena** crea una, copia de la que suena, y pasa a ella;
  **Copiar a…** pone la que suena encima de otra, y **Borrar escena** borra la que suena.
- Lo que tocas (en la página, con los pedales o con los knobs) cambia solo la escena en la que estás, y sigue ahí al
  volver a ella. **Igual en todas las escenas**, en el panel de un bloque, pone sus valores en todas.
- Cada escena guarda qué bloques están encendidos, todos sus mandos y los niveles y la fase de los dos caminos. Es común a
  todas: la cadena, la captura NAM con sus 48 kHz, la pantalla (IR) y los pedales. El tap tempo cambia el tiempo en
  todas, y usar otra captura pone su entrada y su salida en todas.
- **Guardar** el preset guarda todas sus escenas. Al cargarlo suena la 1.
- En **Pedales**, «Cambiar de escena» ofrece ir a la escena 1, 2, 3 o 4, a la siguiente o a la anterior (dan la vuelta). Son del
  preset, como las acciones de los bloques. El aro del pedal tiene el color de su escena (1 verde, 2 ámbar, 3 azul, 4
  magenta): fuerte si es la que suena, tenue si no, apagado si el preset no la tiene.
- La pantalla del pedal enseña el número de la escena, con el punto encendido, algo más de un segundo; luego vuelve el del preset.

El delay cambia de tiempo como al girar su knob: deslizando el tono, como una cinta.

**Al volver a un firmware sin escenas, sin el compresor, sin el Tube Screamer, sin la saturación o sin su rango**, los presets guardados con este no se ven (los anteriores sí). Este lee todos.

## Knobs del pedal

En **Knobs** se elige qué mueve cada knob del 2 al 15: cualquier mando de un bloque, su encendido, o los niveles y la fase de los
caminos en paralelo. Sin función no hacen nada; el 1 es siempre el volumen general. Al girar un knob, su recuadro se marca. En el
panel de cada bloque, el mando que mueve un knob lleva su número (K2).

- La asignación va con cada preset: hay que guardarlo para conservarla. Es la misma en todas sus escenas.
- Al cargar un preset o cambiar de escena, el valor es el guardado: el knob lo toma cuando lo giras (algo más de un 1 %), y salta a
  donde esté el knob. Si mueves ese mando en la página, el knob lo suelta hasta que lo vuelvas a girar.
- Lo que mueves con un knob cambia la escena en uso, como lo que tocas en la página.
- El ajuste de 48 kHz de NAM no se puede asignar: es de la captura.

## Presets en archivos

En **Presets**, **Exportar** guarda un preset en un archivo y **Exportar todos**, todos en uno. El archivo lleva los presets
como están guardados en el pedal (los cambios sin guardar no) y, dentro, las capturas NAM y las pantallas que usan: sirve
de copia de seguridad y para pasarlos a otro pedal. Exportar e importar no cambia lo que está sonando.

**Importar…** abre un archivo y enseña qué hará antes de escribir nada: a qué hueco va cada preset (el suyo de origen si está
vacío, o el siguiente libre; se puede cambiar o dejar fuera), y sus capturas y pantallas. Las que el pedal ya tiene no se
repiten, aunque estén en otro hueco o con otro nombre; las demás van a huecos libres, nunca encima de otra. Si no quedan, lo
avisa, y el preset se importa sin ella. Un preset guardado solo se sustituye tras confirmarlo. Con varios presets, «Cada uno
a su hueco de origen» los devuelve todos a su sitio, para restaurar una copia.

Una captura o una pantalla solo va en el archivo si su bloque está en la cadena del preset. Los pedales que cambian de
preset son los del pedal, como al cargar cualquier preset. En iPhone, el archivo se guarda con el botón
**Guardar archivo**, que abre el menú de compartir.

El archivo (`.tankg.json`) es JSON: `format` (`tankg-fx-presets`), `version` (1), y las listas `presets` (`name`, `slot` de
origen desde 1, `data`, y `capture` y `cabinet`: su lugar en las otras dos listas o `null`), `captures` y `cabinets` (`name` y
`data`). `data` son los bytes de la flash (docs/TANKG.md) en base64, cada uno con su CRC-32, que comprueban el editor y el pedal.

## Dos caminos en paralelo

La cadena puede ir en serie o partirse en dos caminos, A y B, que se mezclan después; por ejemplo, la octava con fuzz por
uno y NAM limpio por el otro. **Dividir en paralelo** manda el bloque elegido por el camino A y deja el B con la señal
limpia. Los bloques se reparten arrastrándolos o con los botones **Antes · A · B · Después** de su panel: los de «Antes» y
«Después» siguen en serie. Cada camino tiene su nivel (−47,5 a +12 dB; de fábrica −6 dB, así dos caminos iguales suman lo mismo
que uno) y el B se puede invertir de fase, por si los dos se restan. Cada bloque existe una sola vez, así que está en
un camino o en el otro. Dividir solo cuesta la mezcla y 3 KiB de la reserva. Los presets lo guardan.

NAM y el fuzz contestan un poco tarde (hasta 1,1 ms y 0,4 ms), y mezclados con el otro camino borrarían algunas frecuencias: el
pedal retrasa lo justo el camino que va por delante (`tests/parallel_test.c` mide los retardos). El pitch no se iguala: a
+12 llega unos 16 ms después, un retardo que cambia todo el rato, y toca otra nota, así que no se borra con la original.

## Bluetooth

El pedal se anuncia como «Tank-G» o «Tank-B», según cuál sea, con el servicio estándar de MIDI por Bluetooth LE y lleva los mismos mensajes que el
USB. Probado en un pedal el 22 de diciembre de 2026; cargar capturas NAM por Bluetooth solo se ha
probado con un pedal simulado.

- **iPhone o iPad**: Safari no tiene Web Bluetooth. Instala [Bluefy](https://apps.apple.com/app/id1492822055) (gratis) y abre
  en ella la página desde una dirección `https://`; una copia abierta como archivo o desde un `http://` de la red de casa
  no puede usar Bluetooth. Pulsa **Conectar por Bluetooth** y elige «Tank-G» o «Tank-B». No hay que enlazarlo antes en Ajustes.
- **Dirección `https://`**: vale cualquier alojamiento de páginas estáticas; solo hace falta `index.html`. Para probar,
  [Cloudflare Drop](https://cloudflare.com/drop) (se suelta un `.zip` con `index.html`; dura una hora sin cuenta y se queda
  fija al reclamarla con una cuenta gratuita).
- **Android y ordenador**: Chrome o Edge, igual, si el equipo tiene Bluetooth. La aplicación de escritorio sigue solo por USB.
- La página vuelve a conectar sola si se corta. Cargar una captura NAM es más lento que por USB.
- **Sin clave**: quien esté cerca y conozca la página puede conectarse, de uno en uno. En la consola, `b` + Intro apaga o
  enciende el Bluetooth hasta el próximo arranque.
- **USB y Bluetooth a la vez**: el pedal contesta al último editor que ha enviado algo, y al cambiar le manda el estado
  entero. El otro no se entera de los cambios hasta que se usa.

## Afinador

Sección **Afinador** (o un pedal con la acción «Afinador»). Mientras está encendido la salida queda en silencio, el
pedal enseña la nota en su pantalla, pone los aros de los pedales y el piloto en rojo si está lejos y en verde si está afinada,
enciende un solo LED de los knobs, el de la posición actual, con su color fijo (afinada, todos apagados), y
manda la frecuencia de la nota cada 40 ms; la página la convierte en nota y cents (La4 = 440 Hz). Detecta de 30
Hz (Si grave de un bajo de 5 cuerdas) a 1,4 kHz con YIN sobre la entrada a media frecuencia de muestreo. En el
ordenador, con señales sintéticas: error de ±0,2 cents de 31 a 660 Hz, −1,8 cents a 1320 Hz.

## Efectos de GalaxiaSDK

Ocho efectos de `examples/multifx` de GalaxiaSDK (MPL-2.0, David Hilowitz), copiados sin cambios (`fx_m_*.c`) y
puestos como bloques: cada uno con sus cuatro knobs y una mezcla (el seco a tope hasta la mitad mientras entra el
efecto, luego el seco baja, como en GalaxiaSDK). Comprobado en el ordenador: con el bloque encendido la salida es
idéntica bit a bit a la de GalaxiaSDK con los mismos knobs. Lo que añade el bloque (`fx_mfx.c`), para la CPU y la
memoria: apagado, deja de calcularse en cuanto se ha desvanecido; encendido y con la mezcla al máximo solo se calcula
el efecto; solo ocupa memoria mientras está en la cadena; y no convierte la señal en estéreo, así que lo que va detrás
sigue calculando un solo canal.

## Segundo núcleo

El AC791N tiene dos núcleos. Con **Segundo núcleo para NAM** (en Sistema) el bloque NAM reparte su trabajo: el segundo
núcleo calcula la primera mitad de las capas de un trozo de 32 muestras mientras el primero calcula la segunda mitad
del trozo anterior. La salida es idéntica bit a bit (comprobado en el ordenador, también con un hilo real haciendo de
segundo núcleo). Cada bloque de audio termina el último trozo del anterior, así que los dos núcleos trabajan a la vez
todo el tiempo; a cambio, con dos núcleos NAM va 32 muestras (0,73 ms) tarde (al cambiar de uno a dos, NAM vuelve a
entrar desde el silencio). En algunas unidades de esta familia de chips el segundo núcleo lee mal la RAM
compartida bajo carga: el firmware lo vigila y, si falla, lo retira y sigue con un núcleo hasta apagar (el medidor dice
«no disponible»). Viene encendido. Medido en un Tank-G v2: 10 minutos con NAM a 48 kHz sin un solo fallo.

## NAM

Botón **Cargar archivo .nam…** en la sección Capturas. Vale un `.nam` de A2 (como los de TONE3000: lleva dentro A2 Lite y A2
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

## Pantallas (IR)

En la sección **Pantallas**, **Cargar archivos .wav…** guarda una o varias respuestas de altavoz en los huecos libres (hay
8); «Cargar aquí» y «Sustituir» eligen el hueco. La última que se carga queda en uso, y suena si el bloque
**Pantalla** está en la cadena y encendido. Cada preset recuerda la suya. El sitio normal del bloque es detrás de NAM (con
una captura solo de ampli, no una que ya lleve pantalla) o del fuzz, y antes de la reverb: trabaja en mono.

La página prepara cada archivo: coge el primer canal (el izquierdo), quita el silencio inicial, que solo sería
retardo, lo pasa a la frecuencia del pedal, lo corta en 93 ms (4096 muestras) con un fundido si es más largo y ajusta el
nivel para que la media entre 100 Hz y 5 kHz sea 0 dB: así cambiar de pantalla no cambia el volumen. Vale PCM de 8, 16, 24
y 32 bits y coma flotante de 32 y 64, a cualquier frecuencia. Las cortas gastan menos CPU.

Al instalar un firmware con `gx_flash.py`, las pantallas se conservan si el `gx_flash.py` es de esta versión o posterior; uno
más antiguo las borra (los presets y las capturas no).

## Pitch shifter

Pensado para notas graves, hasta el Si de un bajo de 5 cuerdas (31 Hz). Suena una sola cabeza de lectura sobre una línea
de retardo y solo se cambia a otra, en un fundido de 10 ms, cuando se le acaba la línea. El salto cae donde la señal más
se parece a sí misma: no hay que adivinar la nota. Lee con un filtro de 16 tomas.

En el ordenador (`tests/pitch_test.c` y tonos de prueba), lo que sobra en una nota suelta queda entre 50 y 75 dB por
debajo hasta ±12 semitonos. Las quintas y cuartas también salen limpias, hasta la de Mi grave de un bajo (41 Hz): el
salto llega a 55 ms, lo que tardan en repetirse. Un acorde de más notas no se repite nunca igual, y ningún empalme lo
arregla del todo.

Al subir de tono, cada trozo de sonido se lee más de una vez, y un ataque leído dos veces se oye doble. El pedal detecta
cada ataque, retrocede antes de llegar a él y ya no salta por encima. En quintas muy rápidas puede escapársele alguno.
A +12, los ataques salen unos 16 ms después en notas sueltas y unos 20 ms en quintas.

**Bajo y octava a la vez**: Semitonos +12 y Mezcla al 50 %.

## Aplicación de escritorio

La misma página, como aplicación para Linux, Windows y macOS (`desktop/`, Electron: lleva dentro el Chromium que hace
falta para Web MIDI). Se conecta sola al abrirla y vuelve a conectarse si el pedal se desenchufa o se reinicia.
**Desconectar** suelta el MIDI del pedal, para instalar un firmware sin cerrar la aplicación; después, **Conectar**.

Los paquetes se crean a mano, cada uno en su sistema (abajo), y salen en `desktop/dist/`:

- **Linux** (x86-64): el `.AppImage`. Dale permiso de ejecución (`chmod +x`) y ábrelo; no se instala nada.
- **Windows** (x64): el instalador `.exe`; desde Linux se puede crear un `.zip` que se descomprime y se abre sin
  instalar (`npx electron-builder --win zip`). No va firmado, así que SmartScreen avisa: «Más información», «Ejecutar de todas formas».
  Allí el MIDI suele ser de un solo programa a la vez: cierra la pestaña del editor web u otro programa que lo use.
- **macOS**: el `.dmg` (`arm64` para Apple silicon, `x64` para Intel). Sin firma de Apple: la primera vez macOS lo
  bloquea; permítelo en Ajustes del Sistema, Privacidad y seguridad, «Abrir igualmente».

Para trabajar en ella (Node 22): `cd desktop`, `npm ci` y `npm start`, que abre `tools/editor/index.html` tal cual está en
el repo. `npm test` la prueba con un pedal simulado y `npm run dist` crea el instalador del sistema en el que estás
(en `desktop/dist/`; el de macOS solo sale en un Mac). El número de versión está en `desktop/package.json`.

## Aspecto

El aspecto es el de [TOTEMui](https://totem.iltim.as) (MIT), con su letra, Departure Mono. Los knobs, los faders, los interruptores y los
medidores son sus componentes de Svelte; los botones, las listas y los paneles son HTML normal con su estilo, en el CSS de la página. Cada
bloque conserva su color, el mismo que pone su aro en el pedal.

`index.html` sigue siendo un solo archivo que funciona sin red: los componentes van dentro, entre las marcas `totem:css` y `totem:js`.
Esa parte no se toca a mano. Sale de `tools/editor-ui/` (Node 22): `npm ci` y `npm run build`; `npm run check` dice si la página
lleva la última. El resto de la página se edita como siempre, sin compilar nada. En su HTML se escriben como `<tt-knob>`, `<tt-fader>`,
`<tt-switch>` y `<tt-meter>` (`tools/editor-ui/src/elements.svelte.js`). `tests/totem_editor_test.mjs` prueba los mandos.

## Abrirlo en el navegador

Web MIDI solo funciona en Chrome, Chromium o Edge, y desde `localhost` o https. En la raíz del repo:

```
python3 -m http.server 8000 --bind 127.0.0.1 -d tools/editor
```

y abre <http://localhost:8000/> en Chrome o Chromium. Pulsa **Conectar** y acepta el permiso de MIDI. Para instalar un firmware, pulsa antes **Desconectar** o cierra la pestaña: el editor tiene ocupado el MIDI del pedal.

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
| 24 | (del pedal) empieza una entrada del directorio: `0`..`14` preset 1..15, `64`..`79` captura NAM 1..16, `96`..`103` pantalla 1..8 |
| 25 | carácter ASCII de un nombre: del pedal, de la entrada en curso; al pedal, se añade al nombre del próximo guardado |
| 26 | (del pedal) fin de la entrada: `1` ocupada, `0` vacía |
| 27 | (del pedal) resultado de una orden de guardado: `1` hecho, `2` no se pudo, `3` ocupado |
| 28 | (al pedal) borra el nombre del próximo guardado (máx. 16 caracteres) |
| 30 | (del pedal) preset en uso (`127`: ninguno) |
| 31 | (del pedal) captura NAM en uso (`127`: ninguna o sin guardar) |
| 32 | (del editor) mirar el bloque `v` (cualquiera de la cadena; un firmware anterior al 2026-12-23 solo mira del 17 al 22; `0`: ninguno); se repite cada segundo mientras el panel está abierto, y el pedal deja de mandar a los 3 s sin oírlo. (Del pedal) empieza una vista de ese bloque; `v` = 84 (20 + 64): la vista fina del antirresonancias, para detectar |
| 33 | (del pedal) los 99 valores de la vista, uno tras otro: 48 bandas de 30 Hz a 16 kHz antes del bloque, 48 después (solo ecualizador y antirresonancias; si no, 0), pico de entrada, pico de salida, RMS de entrada; cada valor en pasos de 0,75 dB desde −96 dBFS. Unas 15 vistas por segundo, de 1024 muestras (23 ms) del lado izquierdo; el análisis lo hace el bucle principal, el audio solo copia. En la vista fina, 96 bandas de 200 Hz a 12 kHz antes del bloque y los mismos tres niveles |
| 35 | (del pedal) pantalla (IR) en uso (`127`: ninguna). Un firmware sin el bloque Pantalla no lo manda, y el editor no lo ofrece |
| 36 | (al pedal) empieza la subida de una IR al hueco `v` (0..7) |
| 37 | (al pedal) 7 bits de la página de 256 bytes en curso, los bajos primero |
| 39 | (al pedal) fin de la página; el valor es la suma de sus trozos módulo 128. (Del pedal) `1` manda la página siguiente, `2` rechazada, `3` ocupado, `4` guardada |
| 40 | (del pedal, tras el 118) `1`: sabe entregar y recibir objetos enteros; sin él, el editor no ofrece exportar. (Al pedal) empieza a guardar el objeto `v` (número del directorio, como en el 24): como el 36, con las mismas páginas (37 y 39), pero sin cambiar lo que suena |
| 41 | (al pedal) el objeto que se quiere leer. (Del pedal) no está |
| 42 | (al pedal) manda la página `v` de ese objeto: el pedal contesta con sus 256 bytes en mensajes 37. (Del pedal) fin de la página; el valor es la suma de sus trozos módulo 128 |
| 43 | (al pedal) el antirresonancias solo deja oír la zona `v` de lo que le entra (1..127: de 100 Hz a 12 kHz, exponencial; `0`: todo otra vez); se repite cada segundo, y a los 3 s sin oírlo el pedal lo deja. No se guarda en ningún preset |
| 34 | (del pedal, solo por Bluetooth, tras el 118) la mitad del paquete BLE-MIDI más grande que admite la conexión, para que el editor llene los suyos |

Versión 4 del protocolo (la 3 tenía 5 posiciones y 5 bloques; el bloque 0 cambió de numeración). Bloque 7, solo
escritura: órdenes de la memoria del pedal, con el número (desde 0) como valor. 0 cargar preset; 1 guardar preset
(cadena, parámetros de todos los bloques, la captura en uso y los pedales; el volumen, el mute, el afinador y el
segundo núcleo no); 2 borrar preset; 3 usar captura (con su entrada, salida y 48 kHz); 4 borrar captura; 5 hueco donde se
guardará la próxima captura que se suba (`127`: ninguno); 6 usar pantalla; 7 borrar pantalla. Para subir una captura el editor envía su salida y 48 kHz,
el nombre (CC 28 y CC 25), el hueco (7.5) y luego el modelo (CC 20 a 22). Una IR va por páginas, cada una cuando el pedal la pide (CC 36, 37 y 39): primero la cabecera, luego las muestras
(docs/TANKG.md); si pasan 5 s sin una página, el pedal lo deja. Un preset son 3 páginas (2 en un firmware sin escenas), una captura 30 y una pantalla la cabecera y sus muestras: tal como están en la flash. El pedal escribe la primera página la última y solo si el CRC-32 coincide; hasta entonces el hueco queda vacío. El pedal manda el directorio entero al pedir
el estado, y cada entrada que cambia.

Bloque 8, lectura y escritura: los pedales (examples/tankg_fx/fx_switch.h). Parámetros 0 a 11: pedal × 3 + gesto
(0 toque, 1 doble toque, 2 pulsación larga), A = 0..2, B = 3..5, C = 6..8, D = 9..11; 12 pulsación larga en ms
(300..2000); 13 ventana de doble toque en ms (150..600). Una acción vale `tipo << 7 | argumento`: 0 nada; 1
encender/apagar el bloque (argumento 1..5, 10 o 16..22); 2 bloque momentáneo; 3 mute; 4 mute momentáneo; 5 preset
siguiente; 6 preset anterior; 7 preset fijo (argumento 0..14); 8 tap tempo del delay; 9 afinador; 10 ir a la escena `argumento` (0..3); 11 escena siguiente; 12 escena anterior. Con el afinador encendido, pisar cualquier pedal solo lo apaga (sin su acción). Los momentáneos solo van en el toque y
dejan ese pedal sin doble toque ni pulsación larga (el pedal los borra). Cada preset guarda las 12 acciones
(desde el formato de preset 3). Al cargarlo, cada hueco toma la del preset salvo que la
actual o la del preset sea un cambio de preset (5, 6, 7): esas se quedan como están en todos los presets. Lo que hay
ahora, con los tiempos, se guarda además en flash 1,5 s después del último cambio (0x81000/0x82000, docs/TANKG.md). Dónde se guarda en la flash: docs/TANKG.md.

Bloque 12: los knobs (examples/tankg_fx/fx_knob.h). Parámetros 0 a 13: qué hace el knob 2 a 15, `bloque << 5 | parámetro` con los números
de la tabla de abajo; 0 nada. El pedal rechaza lo que no va en las escenas (la cadena, la captura y sus 48 kHz, el bloque 0). 14 (solo del
pedal): el knob que se acaba de girar, 2..15, tenga función o no. Un firmware anterior no manda este bloque.

Bloque 24, lectura y escritura: las luces (examples/tankg_fx/fx_light.h), iguales en todos los presets. 0 animación de los
LED de los knobs (0 apagados, 1 fijos, 2 recorrido, 3 ida y vuelta, 4 llenar y vaciar, 5 parpadeo, 6 alternos, 7 al azar,
8 nivel de salida, 9 al tempo del delay, 10 solo los que hacen algo); 1 su velocidad (0..100: una vuelta en 4 s a 0,3 s);
2 y 3 qué knobs participan (bits de los knobs 1 a 8 y 9 a 15); 4 animación de los aros (0 fijos, 1 respiración, 2 ola de A
a D, 3 giro, 4 parpadeo, 5 nivel de salida, 6 al tempo del delay, 7 arcoíris); 5 su velocidad; 6 y 7 brillo de un pedal
encendido y de uno apagado (0..100; a 100, un cuarto de lo que dan los LED); 8 a 11 color de los pedales A a D (0 el de su
función, o `4096 | rojo << 8 | verde << 4 | azul`, de 0 a 15 cada uno). Se guardan en flash 1,5 s después del último cambio.
Con una animación en los LED de los knobs se enciende también, fijo y en verde, el piloto de encima de la pantalla: el
firmware de fábrica no enciende esos LED sin él. Con el afinador encendido mandan sus luces. El editor las dibuja con las mismas cuentas (`lightKnobs`, `lightRings`;
`tests/light_editor_test.mjs` las compara). Un firmware anterior no manda este bloque.

Cadena: poner en una posición un bloque que ya está en otra las intercambia; poner un bloque que no estaba sustituye
al de esa posición; 0 la vacía. Un bloque fuera de la cadena no gasta CPU ni memoria: los bloques comparten una
reserva de RAM (383 KiB) y solo ocupan sitio los que están en la cadena. El pedal rechaza una cadena cuyos bloques no
quepan (el editor marca en la lista los que no caben). Un bloque que entra o cambia de sitio en la reserva
empieza en silencio (sin colas); reordenar solo no mueve nada. El editor envía primero a 0 las posiciones de los
bloques que salen (así una cadena que cabe no pasa por una que no), pone los nuevos en posiciones vacías (encima de otro lo
echarían, con sus colas) y luego la cadena entera de delante atrás. Un
preset cambia las 8 posiciones de una vez.

El pedal envía con el mismo formato cada parámetro que cambia (pedales, knobs o un valor que rechaza, para que la
página muestre el que vale).

| Bloque | Parámetros (0..1023 salvo que se diga) |
|---|---|
| 0 general | 0 volumen; 1 mute (0/1); 2 afinador (0/1, silencia la salida); 3 segundo núcleo para NAM (0/1); 4 a 11 el bloque en la posición 1 a 8 de la cadena (número de bloque; 0 vacía); 12 quitar el zumbido en silencio (0/1; 1 de fábrica; no va en los presets, se guarda con los pedales) |
| 9 caminos en paralelo | 0 posiciones del camino A (bit s: la posición s + 1) y 1 las del B; las dos a 0, todo en serie. 2 nivel de A y 3 de B (0 nada; 1..120: −47,5 a +12 dB en medios dB); 4 invertir la fase de B (0/1). La señal se divide en la primera posición de un camino y se mezcla tras la última; en medio, una posición de ninguno (o de los dos) va por A; las vacías no cuentan. Un camino sin bloques lleva la señal tal cual. Un firmware anterior no manda este bloque, y el editor no enseña los caminos |
| 11 escenas | 0 la escena en uso (0..3; escribirla es ir a ella) y 1 cuántas hay (1..4, solo lectura). Órdenes, solo escritura: 2 añadir una, copia de la que suena, e ir a ella; 3 borrar la escena `v` (la única no); 4 copiar la que suena sobre la `v`; 5 igualar en todas `bloque << 4 | parámetro` (parámetro 15: el bloque entero). Tras cambiar de escena el pedal manda los valores que cambian; si rechaza una orden, manda otra vez el 0 y el 1. Un firmware sin escenas no manda este bloque, y el editor no las enseña |
| 1 overdrive | 0 on (0/1); 1 drive; 2 tono (600 Hz–8 kHz); 3 nivel |
| 2 delay | 0 on; 1 tiempo (40 ms–1,2 s); 2 repeticiones; 3 mezcla; 4 tono de las repeticiones (800 Hz–12 kHz) |
| 3 reverb | 0 on; 1 decay (0,3–12 s); 2 tono (1,5–12 kHz); 3 mezcla; 4 predelay (0–120 ms); 5 tamaño (9 pasos) |
| 4 NAM | 0 on; 1 entrada (−12 a +24 dB); 2 salida (−30 a +12 dB); 3 hay modelo (solo lectura); 4 correr a 48 kHz (0/1) |
| 5 pitch | 0 on; 1 semitonos (0..48: −24 a +24); 2 cents (0..200: −100 a +100); 3 mezcla |
| 10 pantalla | 0 on; 1 nivel (−24 a +24 dB, 0 en 512) |
| 16 lo-fi | 0 on; 1 crush (44,1 kHz a 1,5 kHz); 2 bits (16 a 3); 3 tono; 4 drive; 5 mezcla |
| 17 puerta de ruido | 0 on; 1 umbral (−80 a −30 dBFS); 2 cierre (20 ms–0,8 s); 3 cuánto cierra (10 a 90 dB); 5 mezcla. Mejor la primera de la cadena |
| 18 fuzz | 0 on; 1 fuzz; 2 tono (Big Muff: graves a agudos pasando por el hueco de medios; Fuzz Face: oscuro a brillante); 3 volumen; 4 tipo (hasta la mitad Big Muff, desde la mitad Fuzz Face; el Big Muff es el circuito del NYC, y sus tres mandos los del pedal: Sustain, Tone y Volume); 5 mezcla (a la mitad entra el limpio entero: los graves del bajo) |
| 19 ecualizador | 0 on; 1 graves: frecuencia (estante, 30–500 Hz); 2 graves: ganancia; 3 campana 1: frecuencia (40 Hz–10 kHz); 4 su ganancia; 5 su ancho (Q 0,3–8); 6, 7, 8 campana 2, igual; 9 agudos: frecuencia (estante, 1–12 kHz); 10 agudos: ganancia; 11 nivel de salida. Ganancias ±15 dB, 0 a la mitad (512). Sin mezcla. En el editor, cuatro puntos sobre la curva: arrastrar cambia frecuencia y ganancia, la rueda el ancho de una campana |
| 20 antirresonancias | 0 on; 1 sensibilidad (un pico cuenta si sobresale 12 a 3 dB de lo de alrededor); 2 profundidad (corte máximo, 0 a 18 dB; 0: sin cortes automáticos); 3 desde (300 Hz–4 kHz, hasta 12 kHz); 4 recuperación (1 s a 55 ms); 5 mezcla. Muy sensible y desde abajo también toca los armónicos de las notas. Cortes fijos, antes que los automáticos: 6, 8, 10 y 12 frecuencia (100 Hz–12 kHz); 7, 9, 11 y 13 cuánto (0 a −24 dB); 14 a 17 el ancho de cada uno (Q 1,5–16); 18 recuperar brillo: estante de agudos en 3 kHz, 0 a +12 dB, después de todos los cortes |
| 21 compresor | 0 on; 1 umbral (−50 a 0 dBFS, de pico); 2 ratio (1,5:1 a 20:1); 3 ataque (0,5–50 ms); 4 recuperación (40 ms–1 s); 5 nivel de salida (−10 a +30 dB). Sin mezcla: para sumarle la señal sin comprimir, los caminos en paralelo. Antes del fuzz, de la octava o de NAM; detrás de la puerta de ruido, porque el nivel también sube el ruido |
| 22 Tube Screamer | 0 on; 1 drive; 2 tono; 3 nivel; 4 mezcla (a la mitad entra el limpio entero, retrasado lo mismo que el efecto, para que al sumarse no se borren frecuencias) |
| 23 saturación | 0 on; 1 drive (−6 a +30 dB); 2 tono (inclina en torno a 700 Hz: ±6 dB, plano a la mitad); 3 nivel (0 dB en 640); 4 mezcla (como la del Tube Screamer); 5 tipo: 0 cinta (los agudos saturan antes, un poco más de graves), 1 triodo (armónicos pares; más asimétrico cuanto más fuerte se toca), 2 pentodo (impares, más firme; deja pasar el ataque y cede), 3 transformador (saturan los graves), 4 transistor (limpio casi hasta el final, y recorta de golpe). Más drive apenas sube el volumen. Cambiar de tipo funde 12 ms de bajada y 12 de subida; 6 y 7 el rango que satura: desde (paso alto, 0 sin límite, 30 Hz a 5 kHz) y hasta (paso bajo, 200 Hz a 16 kHz, 1023 sin límite), de 12 dB por octava. Lo de fuera del rango pasa limpio: ni el drive, ni el tono, ni el nivel lo tocan |

Bloque 6, solo lectura y del pedal al editor cada 0,5 s una vez que el editor ha pedido el estado: los medidores.
0 CPU media y 1 pico, en milésimas del tiempo de un bloque de audio; 2 RAM usada y 3 RAM total, en KiB; 4 bloques de
audio que llegaron tarde desde el arranque; 5 segundo núcleo (0 apagado, 1 funcionando, 2 retirado: un núcleo); 6
memoria de la reserva de bloques en uso y 7 su tamaño, en KiB; 8 + b la CPU del bloque b (1..16; b = 9, dividir y mezclar los caminos), en milésimas;
25 + b su memoria, en KiB. Y el afinador, en cuanto tiene una lectura nueva: 42 y 43 la frecuencia en centésimas de
hercio (14 bits altos y bajos; 0: sin nota) y 44 un contador; la lectura está completa cuando llega el contador. 45: veces que la protección de carga apagó bloques (tres bloques de audio seguidos por encima del 90 % de su tiempo: primero NAM, si no era él todos), para que el bucle principal, el USB y el watchdog sigan vivos; 46: `1` si el pedal arrancó tras un reinicio por watchdog (arranca con NAM apagado aunque el preset lo tenga encendido). 47 y 48: la CPU de los bloques 17 y 18; 49 y 50: su memoria; 51 y 52: la CPU de los bloques 19 y 20; 53 y 54: su memoria; 55: la memoria del 21, y 56 su CPU; 57: la CPU del 22, y 58 su memoria; 59: la CPU del 23, y 60 su memoria.
