# Instalador del firmware

Una aplicación aparte del editor (`installer/`, Electron) para poner `tankg_fx` en un **Tank-G v2** o un **Tank-B v2** sin terminal, en
Linux, Windows y macOS. Está en español y en inglés. Reconoce el pedal, guarda una copia de su flash, instala y comprueba; también actualiza
y vuelve al firmware de fábrica. Lleva dentro los dos firmwares.

## Qué hace, por orden

1. Encuentra el pedal por el nombre de su puerto MIDI (`TANK-Gv2`, `TANK-Bv2`, `Tank-G FX`, `Tank-B FX`) y le manda la soft key. Con UltraRig lo
   explica y para: UltraRig no la obedece.
2. Lee la flash entera dos veces y las compara.
3. Mira qué pedal es **en la propia flash**, no solo en el nombre: si no coinciden, o el firmware no es de un Tank v2, no escribe nada.
4. Guarda la copia en `Documentos/Tank FX`. Si el pedal ya llevaba `tankg_fx` y no hay copia de fábrica suya, avisa y pregunta.
5. Escribe solo `0x4000`–`0x7BFFF` (hasta `0x5BFFF` si hay pantallas guardadas, para conservarlas), lo vuelve a leer y lo compara. Si el pedal ya
   tenía esa versión, no escribe.
6. Lo reinicia y espera a que vuelva.

Volver a fábrica escribe `0x4000`–`0xFEFFF`, solo con una copia del mismo modelo, con la misma cabecera de arranque y la misma zona `OTP`. **La
`OTP` del Tank-B viene en blanco, así que no distingue dos Tank-B entre sí.** La cabecera de arranque y la zona de claves no se escriben nunca.

Si no llega a escribir, reinicia el pedal con lo que tenía. Si falla a mitad, ofrece escribir otra vez con el pedal enchufado. Si se
corta la corriente a mitad, no sabemos si el chip vuelve solo al bootloader: sin probar.

La imagen que escribe es la misma, byte a byte, que la de `tools/gx_flash.py install`.

## En cada sistema

| | Cómo habla con el bootloader | Permiso | Estado |
|---|---|---|---|
| Linux | USB directo (libusb) | Una regla de udev, una vez; la pone el instalador (pide la contraseña) | Probado en un Tank-G y un Tank-B |
| Windows (x64) | el controlador de discos (`SCSI_PASS_THROUGH_DIRECT`) | Administrador en cada instalación | **Sin ejecutar nunca** |
| macOS (Apple silicon e Intel) | USB directo (libusb) | Contraseña en cada instalación | **Sin ejecutar nunca** |

**Probado en los dos pedales** (23 dic 2026, desde Linux, con `tankg_fx` ya puesto): el Tank-G desde el código y el Tank-B con el AppImage, de 11 a 14 s
cada pasada; presets, capturas y ajustes idénticos byte a byte. Falta en un pedal real: instalar desde el firmware de fábrica, volver a fábrica, y
el paso del permiso en un Linux que no lo tenga.

Los paquetes no llevan firma de desarrollador. En Windows, SmartScreen: «Más información», «Ejecutar de todas formas». En macOS: Ajustes del
Sistema, Privacidad y seguridad, «Abrir igualmente».

La parte que escribe en el pedal (`flash/helper.js`) corre en un proceso aparte, el único con permisos de administrador. No abre archivos: recibe
la imagen de la ventana y rechaza cualquier dirección fuera de la zona permitida.

## Crear los paquetes

Todos salen desde Linux, con Node 22. No llevan nada de M-VAVE: `cfg_tool.bin` es del SDK de JieLi (Apache-2.0) y se saca de una copia de fábrica
(o de `build/sdk`, ver `tools/gx_pkg.py sdk-files`), comprobando su SHA-256.

```
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx
BOARD=tankb JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx
cd installer
npm ci
BACKUP=copia_de_fabrica.bin node prepare.js        # reúne los firmwares en assets/
npm test                                           # con un pedal simulado
node dist.js linux win                             # -> dist/
node test/packaged.test.js dist/linux-unpacked/tank-fx-installer      # el paquete arranca su ayudante (sin pedal en el bootloader)
RCODESIGN=/ruta/a/rcodesign node dist.js mac       # la firma ad hoc que pide Apple silicon
```

**Cada versión nueva del firmware necesita rehacer el instalador**, porque lo lleva dentro.
