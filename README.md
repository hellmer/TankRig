# tankg-fw

Firmware propio para los pedales **M-VAVE Tank-G v2** y **Tank-B v2** (JieLi AC791N). Los convierte en un multiefectos con
capturas NAM, pantallas con IR, presets y escenas, que se maneja desde el ordenador o el móvil.

![El editor, con una cadena de siete bloques](docs/img/editor-cadena.png)

> [!WARNING]
> Software no oficial y experimental, sin garantía (secciones 6 y 7 de la [licencia](LICENSE)). Instalar un
> firmware que no es de M-VAVE puede dejar el pedal sin funcionar y anular la garantía. Sin relación con M-VAVE
> ni JieLi. **Guarda una copia del firmware de fábrica antes de nada**: es la única forma de volver a él. No la publiques:
> es el firmware de M-VAVE y contiene datos únicos de tu unidad.

**Contenido:** [Funciones](#funciones) · [Instalar](#instalar) · [Primeros pasos](#primeros-pasos) · [Actualizar](#actualizar) ·
[Volver al firmware de fábrica](#volver-al-firmware-de-fábrica) · [Problemas frecuentes](#problemas-frecuentes) ·
[Estado](#estado) · [Compilar](#compilar) · [Documentación](#documentación) · [Créditos](#créditos)

## Funciones

### Efectos

Hasta 8 bloques a la vez, en el orden que quieras. Cada uno se usa una sola vez en la cadena.

| Bloque | Qué hace |
|---|---|
| Puerta de ruido | Silencio entre notas: umbral, cierre y cuánto cierra |
| Compresor | Umbral, ratio, ataque, recuperación y nivel |
| Overdrive | Saturación suave: drive, tono y nivel |
| Tube Screamer | El circuito del TS808 |
| Saturación | Cinta, triodo, pentodo, transformador o transistor; puede actuar solo en un rango de frecuencias |
| Fuzz | Big Muff (el circuito del NYC) o Fuzz Face |
| Lo-fi | Menos bits y menos frecuencia de muestreo, con drive |
| NAM | Tu ampli capturado, desde un archivo `.nam` (A2) |
| Pantalla | Tu altavoz, desde una IR en `.wav` de hasta 93 ms |
| Ecualizador | Paramétrico de 4 bandas; se arrastran los puntos sobre la curva, con el espectro detrás |
| Antirresonancias | Quita picos y siseo: cortes automáticos y hasta cuatro fijos, que el editor te ayuda a encontrar |
| Pitch | De −24 a +24 semitonos, pensado también para las notas graves de un bajo |
| Delay | De 40 ms a 1,2 s, con tono en las repeticiones y tap tempo |
| Reverb | De sala corta a enorme, con predelay |

Aparte de la cadena, siempre están el limitador de salida, que evita la saturación digital, y el quitazumbidos, que cierra la entrada
en los silencios y se puede apagar en **Sistema**.

### Cadena, presets y escenas

- **Dos caminos en paralelo**, A y B, con su nivel; por ejemplo, octava con fuzz por uno y ampli limpio por el otro.
- **15 presets**, cada uno con su cadena, sus mandos, su captura, su pantalla y sus pedales.
- **Hasta 4 escenas por preset**: con una pisada cambian varios bloques a la vez, sin cortar las colas del delay ni la reverb.
- **16 capturas NAM y 8 pantallas** guardadas en el pedal.
- **Exportar e importar** presets en archivos, con sus capturas y pantallas dentro.

![Dos caminos en paralelo](docs/img/editor-paralelo.png)

### En el pedal

- **Cuatro pedales configurables** (A–D), con toque, doble toque, pulsación larga o momentáneo: encender un bloque, cambiar de preset o
  de escena, mute, tap tempo o afinador.
- **Knob 1**: volumen general. **Knobs 2 a 15**: lo que elijas para cada preset.
- **Afinador**, desde 30 Hz (el Si grave de un bajo de 5 cuerdas), con la nota en la pantalla y las luces en rojo o verde.
- **Luces a elegir**: animaciones de los knobs, y modo, brillo y color de los aros.

### Editor

- En el navegador, en una aplicación de escritorio o en el móvil por Bluetooth. En español y en inglés.
- Enseña la CPU y la memoria que gasta cada bloque, y el nivel de entrada y salida del que tengas abierto.

![El ecualizador, con el espectro de la señal](docs/img/editor-ecualizador.png)

### Lo que no hace

- No es una interfaz de audio USB: por USB solo van los mensajes del editor.
- No cambia de preset con mensajes MIDI (Program Change) de otro equipo.
- El audio del pedal va a 44,1 kHz. Las capturas NAM de 48 kHz se convierten dentro de su bloque.
- El Tank-B **v1** y otros pedales de M-VAVE no son compatibles con este firmware.

## Instalar

### Antes de empezar

- Un Tank-G **v2** o un Tank-B **v2**, y solo ese pedal conectado.
- Un cable USB **de datos**; los que solo cargan no sirven.
- Baja el volumen del amplificador o quítate los auriculares.
- Cierra el editor y cualquier programa que use el MIDI del pedal.
- Si lleva UltraRig, vuelve antes al firmware de fábrica con su propio instalador: UltraRig no deja entrar en el modo de instalación.

### Con el instalador (recomendado)

1. Descarga el tuyo de [Releases](https://github.com/hellmer/tankg-fw/releases):

   | Sistema | Archivo | Cómo abrirlo |
   |---|---|---|
   | Linux (x86-64) | `TankFX-Installer-…-linux-x86_64.AppImage` | Dale permiso de ejecución (`chmod +x`) y ábrelo |
   | Windows (x64) | `TankFX-Installer-…-win-x64.zip` | Descomprímelo y abre `Tank FX Installer.exe`. Si SmartScreen avisa: «Más información», «Ejecutar de todas formas» |
   | macOS (Apple silicon) | `TankFX-Installer-…-mac-arm64.zip` | Descomprímelo y ábrelo. Si no te deja: Ajustes del Sistema, Privacidad y seguridad, «Abrir igualmente» |
   | macOS (Intel) | `TankFX-Installer-…-mac-x64.zip` | Igual |

   Los paquetes no llevan firma de desarrollador, por eso avisa el sistema. **En Windows y macOS aún no se ha probado.**
2. Conecta el pedal por USB. El programa reconoce cuál es.
3. Pulsa **Instalar Tank FX** y acepta el permiso que pida el sistema. Si Windows ofrece formatear un disco, pulsa «Cancelar»; si
   macOS dice que no puede leer un disco, «Ignorar». Es el pedal en modo de instalación.
4. No lo desenchufes hasta que termine. Antes de escribir guarda la copia de fábrica en `Documentos/Tank FX`.
5. **Copia ese archivo también en otro sitio.** Es solo de ese pedal: no lo uses en otro.

![El instalador, con un Tank-G v2 encontrado](docs/img/instalador.png)

Más detalle: [docs/INSTALADOR.md](docs/INSTALADOR.md).

### Desde la terminal (Linux)

Hace falta el firmware [compilado](#compilar). Los comandos se ejecutan en la carpeta del repositorio.

1. Dependencias. Arch y derivadas: `sudo pacman -S --needed python-yaml python-crcmod alsa-utils`. Debian y Ubuntu:
   `sudo apt install python3-yaml python3-crcmod alsa-utils`.
2. Permiso para el pedal, una sola vez:

   ```
   printf '%s\n' 'SUBSYSTEMS=="usb", ATTRS{idVendor}=="4c4a", TAG+="uaccess"' \
       'SUBSYSTEMS=="usb", ATTRS{idVendor}=="3654", TAG+="uaccess"' \
       'SUBSYSTEMS=="usb", ATTRS{idVendor}=="1209", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/70-tankg.rules
   sudo udevadm control --reload-rules; sudo udevadm trigger
   sudo modprobe sg
   ```
3. Pasa el pedal al modo de instalación y guarda la copia de fábrica:

   ```
   python3 tools/gx_softkey.py
   python3 tools/gx_flash.py backup copia_de_fabrica.bin
   ```

   Si no encuentra el pedal, mira su número con `amidi -l` e indícalo: `python3 tools/gx_softkey.py --port /dev/snd/midiC1D0`.
4. Instala, con el pedal aún en ese modo. Para el Tank-G:

   ```
   python3 tools/gx_flash.py install build/tankg_fx/tankg_fx.bin copia_de_fabrica.bin
   ```

   Para el Tank-B:

   ```
   python3 tools/gx_flash.py install build/tankg_fx-tankb/tankg_fx-tankb.bin copia_de_fabrica.bin
   ```

   Usa siempre la copia de ese mismo pedal. El programa escribe, comprueba lo escrito y reinicia el pedal.

## Primeros pasos

### 1. Abre el editor

- **En el navegador**: Chrome, Chromium o Edge (Firefox y Safari no sirven). En la carpeta del repositorio,
  `python3 -m http.server 8000 --bind 127.0.0.1 -d tools/editor`, y abre <http://localhost:8000/>.
- **Aplicación de escritorio**: se crea con `npm ci` y `npm run dist` en `desktop/`
  ([cómo](docs/EDITOR.md#aplicación-de-escritorio)).
- **En el móvil**: por Bluetooth, con la página en una dirección `https://`. En Android, con Chrome; en iPhone, con la app gratuita Bluefy
  ([cómo](docs/EDITOR.md#bluetooth)).

Pulsa **Conectar** y acepta el permiso de MIDI.

### 2. Monta tu sonido

1. En **Cadena**, añade bloques con un clic y arrástralos para ordenarlos.
2. Para un ampli, carga un `.nam` en **Capturas** y añade el bloque NAM. Si la captura es solo del ampli, carga una IR en
   **Pantallas** y pon el bloque Pantalla detrás.
3. En **Pedales** y **Knobs**, elige qué hace cada uno.
4. Pulsa **Guardar**. Lo que no guardes en un preset se pierde al apagar.

### 3. Los mandos, recién instalado

| Mando | Función |
|---|---|
| Knob 1 | Volumen general |
| Knobs 2 a 15 | Nada, hasta que les des una función |
| Pedal A | Overdrive |
| Pedal B | Delay |
| Pedal C | Reverb |
| Pedal D | Mute |

El manual del editor, sección por sección: [docs/EDITOR.md](docs/EDITOR.md).

## Actualizar

Abre el instalador de la versión nueva y pulsa **Actualizar Tank FX**, o repite el paso 4 de la terminal tras
`python3 tools/gx_softkey.py`. Los presets, las capturas y las pantallas se conservan. Un firmware más antiguo no lee los presets
guardados con uno más nuevo; expórtalos antes si vas a probar versiones.

## Volver al firmware de fábrica

**Borra los presets, las capturas y las pantallas del pedal**: expórtalos antes desde el editor si los quieres.

- Con el instalador: **Volver al firmware de fábrica**, y elige la copia de ese pedal.
- Desde la terminal: `python3 tools/gx_softkey.py` y después `python3 tools/gx_flash.py restore copia_de_fabrica.bin`.

## Problemas frecuentes

| Qué pasa | Qué hacer |
|---|---|
| No aparece el pedal | Prueba otro cable, de datos, y enchúfalo directamente al ordenador, sin concentrador USB |
| El MIDI está ocupado | Cierra el editor y los demás programas de audio. Solo uno puede usar el pedal a la vez |
| La instalación se corta a mitad | No desenchufes el pedal y vuelve a escribir. Si ya lo has desenchufado, enchúfalo y prueba otra vez con el instalador |
| `gx_flash.py` no encuentra el pedal | Ejecuta `sudo modprobe sg` y repite `gx_softkey.py` |
| El editor avisa de que el pedal se quedaba sin CPU | Quita bloques o apaga «Correr a 48 kHz» en NAM |
| Un bloque no se puede añadir | No queda memoria: quita otro de la cadena |

## Estado

Proyecto en desarrollo, probado en una unidad de cada pedal.

| Parte | Estado |
|---|---|
| Tank-G v2 y Tank-B v2 | `tankg_fx` instalado y funcionando |
| CPU de los efectos | Medida en el pedal ([docs/OPTIMIZACION.md](docs/OPTIMIZACION.md)) |
| Sonido | Pendiente de valorar de oído en buena parte de los bloques, los más nuevos sobre todo |
| Copia de fábrica y vuelta a ella | Probadas desde la terminal en un Tank-G, en Linux; en el Tank-B, solo la copia |
| Instalador | Probado desde Linux en los dos pedales, al actualizar; falta probarlo desde el firmware de fábrica y para volver a él, y en Windows y macOS |

Función por función: [docs/FUNCIONES.md](docs/FUNCIONES.md). Cambios: [CHANGELOG.md](CHANGELOG.md).

## Compilar

Linux x86-64 (en macOS, `build.sh` usa Docker como en GalaxiaSDK):

```
git clone --recurse-submodules https://github.com/hellmer/tankg-fw.git
cd tankg-fw
tools/get_toolchain.sh                                                      # -> ~/.jieli/toolchain
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx                      # Tank-G
env BOARD=tankb JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx      # Tank-B
```

Salen en `build/tankg_fx/tankg_fx.bin` y `build/tankg_fx-tankb/tankg_fx-tankb.bin`. Los paquetes del instalador:
[docs/INSTALADOR.md](docs/INSTALADOR.md#crear-los-paquetes).

| Carpeta | Qué hay |
|---|---|
| `examples/tankg_fx/` | El multiefectos |
| `tools/editor/`, `desktop/` | El editor y su aplicación de escritorio |
| `installer/` | El instalador |
| `boards/`, `runtime/`, `bt/` | Las placas, el arranque y el USB, y el Bluetooth |
| `tools/` | Copia, instalación y generadores de tablas |
| `tests/` | Pruebas en el ordenador, con un pedal simulado |

El proyecto parte de [GalaxiaSDK](https://github.com/dhilowitz/GalaxiaSDK) `60820d5`, el SDK no oficial de David Hilowitz para el pedal
M-VAVE Galaxia, que usa el mismo chip, sobre [felucca-bsp](https://github.com/hugelton/felucca-bsp). Su documentación original está en
[docs/GALAXIA_SDK_README.md](docs/GALAXIA_SDK_README.md).

## Documentación

- [EDITOR.md](docs/EDITOR.md): manual del editor y protocolo MIDI.
- [INSTALADOR.md](docs/INSTALADOR.md): qué hace el instalador, paso a paso.
- [FUNCIONES.md](docs/FUNCIONES.md): qué hay, qué falta y qué está probado.
- [OPTIMIZACION.md](docs/OPTIMIZACION.md): CPU y memoria de cada bloque.
- [TANKG.md](docs/TANKG.md) y [TANKB.md](docs/TANKB.md): notas de cada pedal (chip, pines, flash).

## Créditos

- [TOTEMui](https://totem.iltim.as), de Iltimas Doha: el aspecto y los mandos del editor.
- [Departure Mono](https://departuremono.com), de Helena Zhang: la letra.
- [Svelte](https://svelte.dev), de los Svelte Contributors: lo que mueve los mandos de TOTEMui.
- [GalaxiaSDK](https://github.com/dhilowitz/GalaxiaSDK), de David Hilowitz: la base del firmware, la reverb y el lo-fi.
- [felucca-bsp](https://github.com/hugelton/felucca-bsp), de Leo Kuroshita, Charles Vestal y Kerem Kilic: el chip, el USB y el arranque.
- [optimist](https://github.com/w0ts/optimist) y [fm1-base](https://github.com/charlesvestal/fm1-base), de Henri David y Charles Vestal: el Bluetooth del pedal.
- [jl-uboot-tool](https://github.com/kagaimiq/jl-uboot-tool), de Andrey Grigoryev (kagaimiq): el modo de instalación del chip.
- [MvaveFM1Unbricker](https://github.com/Quixotic7/MvaveFM1Unbricker), de Michael P Jones: cómo entrar en la memoria del pedal.
- [FM-1-RE](https://github.com/AL-255/FM-1-RE), de AL-255: el estudio del FM-1, de la misma familia.
- [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore), de Steven Atkinson: la forma de los modelos NAM.
- [Audio EQ Cookbook](https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html), de Robert Bristow-Johnson: las fórmulas del ecualizador.
- YIN, de Alain de Cheveigné y Hideki Kawahara: el método del afinador.
- [ElectroSmash](https://www.electrosmash.com): los circuitos del Big Muff y del Tube Screamer, analizados.
- [M-VAVE FM1 Open SDK](https://github.com/m-vave/fm1_open), de Andrey Grigoryev y M-VAVE: el formato de los paquetes de firmware.

Las licencias y el detalle de qué se usa de cada uno, en [NOTICE](NOTICE). Los del editor salen también en su sección Sistema.

## Licencia

MPL-2.0, como GalaxiaSDK y felucca-bsp.
