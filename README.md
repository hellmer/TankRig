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

## Licencia

MPL-2.0, como GalaxiaSDK y felucca-bsp. Créditos de terceros en [NOTICE](NOTICE).
