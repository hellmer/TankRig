# tankg-fw

Firmware propio para el **M-VAVE Tank-G v2** (JieLi AC791N), sobre
[felucca-bsp](https://github.com/hugelton/felucca-bsp) y partiendo de
[GalaxiaSDK](https://github.com/dhilowitz/GalaxiaSDK) (David Hilowitz), el SDK no oficial para el pedal
M-VAVE Galaxia, que usa el mismo chip. Este repositorio empezó como una copia sin cambios de GalaxiaSDK
`60820d5` (ver el historial de git), y su documentación original está en
[docs/GALAXIA_SDK_README.md](docs/GALAXIA_SDK_README.md).

> [!WARNING]
> Software no oficial y experimental, sin garantía (secciones 6 y 7 de la [licencia](LICENSE)). Instalar un
> firmware que no es de M-VAVE puede dejar el pedal sin funcionar y anular la garantía. Sin relación con M-VAVE
> ni JieLi. **Haz un backup antes de nada** y no lo subas nunca a este repositorio: es el firmware de M-VAVE
> y contiene datos únicos de tu unidad (`.gitignore` ya excluye los `*.bin`).

## Estado

| Fase | Estado |
|---|---|
| 0. Backup y acceso al bootloader desde Linux | Hecho (2026-12-20) |
| 1a. Sonda de pines (`examples/tankg_probe`) | Hecho: 15 knobs y 4 footswitches mapeados |
| 1b. Placa `boards/tankg` | Hecha (audio sacado del firmware de fábrica, sin oír aún) |
| 1c. Passthrough de audio (`examples/tankg_passthrough`) | Hecha: suena (20 dic 2026) |

Notas del Tank-G (chip, flash, procedimiento): [docs/TANKG.md](docs/TANKG.md). El mismo firmware para el **Tank-B v2** (aún sin
probar en el pedal): [docs/TANKB.md](docs/TANKB.md). Para instalarlo sin terminal en Linux, Windows o macOS:
[docs/INSTALADOR.md](docs/INSTALADOR.md).

## Compilar

Linux x86-64 (en macOS, `build.sh` usa Docker como en GalaxiaSDK):

```
git clone --recurse-submodules https://github.com/hellmer/tankg-fw.git
cd tankg-fw
tools/get_toolchain.sh                                        # -> ~/.jieli/toolchain
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_probe     # -> build/tankg_probe/tankg_probe.bin
```

Cada ejemplo puede tener un fichero `BOARD` con la placa (`boards/<nombre>/gx_board.h`); sin él, `galaxia`.

## Cambios respecto a GalaxiaSDK

- `build.sh`: placa elegible por ejemplo (`examples/<x>/BOARD`) o con `BOARD=...`.
- `runtime/gx_runtime.c`: `GX_SETTINGS 0` desactiva los ajustes guardados y prohíbe al runtime escribir en su
  zona de flash; `gx_quiet` apaga la línea de estado periódica de la consola.
- `boards/tankg_probe/`, `examples/tankg_probe/`: la sonda de pines del Tank-G.
- `boards/tankg/`, `examples/tankg_passthrough/`: la placa del Tank-G y el primer firmware con sonido.
- `tools/gx_flash.py`: espera hasta 10 s a que el pedal aparezca en el bootloader.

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
