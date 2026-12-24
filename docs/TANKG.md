# M-VAVE Tank-G v2: notas

## Lo comprobado (2026-12-20, en una unidad con firmware de fábrica 099)

| | |
|---|---|
| Chip | JieLi AC791N (WL82). Clave de chip `0x980F`, flash `0x856014` (Puya P25Q80H, 1 MiB): los mismos que el Galaxia y el FM-1 |
| USB, firmware de fábrica | Puerto MIDI `TANK-Gv2 MIDI 1` |
| Bootloader | El soft key del Galaxia (`F0 22 24 35 7D F7`, `tools/gx_softkey.py --port /dev/snd/midiCxD0`) reinicia el Tank-G en el bootloader de la ROM: USB `4c4a:8057`, que `lsusb` llama `WL80UBOOT1.00` |
| Backup | `tools/gx_flash.py backup` funciona sin cambios y da el mismo fichero, byte a byte, que el backup del instalador de UltraRig |

## Mapa de la flash de fábrica (`tools/jl_package.py check`)

| Zona | Dirección | Tamaño | Nota |
|---|---|---|---|
| Cabecera de arranque | `0x00000` | `0x4000` | Nunca se escribe |
| `app.bin` | `0x04120` | `0x75E7C` | Firmware de M-VAVE |
| `cfg_tool.bin` | detrás de `app.bin` | `0x17F` | Se reutiliza en cada instalación (sale del backup) |
| `VM` | `0x7B000` | `0x42000` | Datos del firmware de fábrica |
| `BTIF` | `0xBD000` | `0x1000` | |
| `OTP` | `0xBE000` | `0x1000` | **Datos únicos de la unidad: no escribir nunca** |
| `USR` | `0xBF000` | `0x40000` | Datos del firmware de fábrica (presets, IRs...) |

Es distinto del Galaxia, cuya zona de usuario empieza en `0x7C000` y no tiene `OTP`. Lo que esto implica:

- `gx_flash.py install` escribe solo `0x4000..0x7BFFF` (hasta `0x5BFFF` si encuentra pantallas de `tankg_fx` detrás,
  para conservarlas), así que no toca `OTP`. Pisa los primeros 4 KiB de `VM`, que solo usa el firmware de fábrica.
- `gx_flash.py restore` reescribe `0x4000..0xFEFFF` con tu propio backup, `OTP` incluida, con sus mismos bytes.
- El runtime de GalaxiaSDK guarda ajustes en `0xF0000..0xF1FFF` y prepara actualizaciones MIDI en
  `0xE0000..0xE4FFF`, dentro de `USR`. La sonda los desactiva (`GX_SETTINGS 0`, `GX_MIDI_UPDATE 0`) y no escribe
  nada en la flash. Cuando el firmware propio necesite guardar presets habrá que elegir una zona propia, lejos
  de `OTP`.

## Controles, según el firmware de fábrica (sin verificar aún en la unidad)

Leído en el `app.bin` de fábrica 099 (descifrado con `jl_package.py`, desensamblado con el `objdump` de JieLi):

| Qué | Pines | Dónde lo hace el firmware de fábrica |
|---|---|---|
| 15 knobs | Dos multiplexores 8:1 con selección compartida en `PC6`, `PC7` y `PC8` (bits 0, 1, 2). Posiciones 0–7 por el canal 3 del ADC (`PB1`), y 8–15 por el canal 8 | La interrupción del ADC de `adc_mux16`, `0x0200DD12` |
| 4 footswitches | `PH6`, `PH7`, `PA10` y `PH9` (bits 0–3 de su mapa de teclas); polaridad por confirmar | Escaneo de teclas, `0x0200D72E` |

Encaja con la primera prueba de la sonda (2026-12-20): con la selección al aire, solo se movía un knob en el canal 3,
y no salían eventos de los footswitches porque la sonda no vigilaba el puerto H.

## Mapa de controles verificado con la sonda v2 (2026-12-20)

**Knobs**, de izquierda a derecha y de arriba abajo, con su posición en los multiplexores (todos recorren 0..~1020):

| Knob | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Posición | 0 | 4 | 2 | 1 | 6 | 5 | 3 | 7 | 8 | 12 | 10 | 14 | 9 | 13 | 11 |

Las posiciones 0–7 van por el canal 3 del ADC y las 8–15 por el canal 8. La posición 15 no tiene knob.

**Footswitches** (pisado = 0):

| Pedal | Pin | Nota |
|---|---|---|
| A | `PA10` (canal 2 del ADC) | Sin pull-up queda al aire: en reposo lee ~420 en el ADC y vuelve despacio al soltar. El firmware de fábrica lo lee como digital, así que necesita pull-up. Pin deducido del firmware; el canal 2 = `PA10` falta confirmarlo |
| B | `PH9` | Deducido por el orden; falta probarlo solo |
| C | `PH7` | También baja `PH8` |
| D | `PH6` | También baja `PH4` |

Los canales 0, 12 y 13 del ADC flotan: no son controles.

## Audio, según el firmware de fábrica (sin oírlo aún)

El enlace de audio del firmware de fábrica 099 (`0x02010F40..0x0201104A`) sigue paso a paso la secuencia del Galaxia:
ALNK0 en el grupo del puerto A, `PA4` MCLK, `PA5` SCLK, `PA6` LRCK, `PA7` salida al conversor y `PA8` entrada
desde él, a 24 bits y 44 118 Hz (MCLK 11,2896 MHz). No hay reset del conversor (el `PA9` del Galaxia). Justo antes
pone `PC0` y `PC10` a 0, y un segundo después su bucle principal pone `PC0` a 1. **`PC0` es el mute de la salida**
(comprobado el 20 dic 2026: con `PC0` a 0 no suena nada). Antes del audio también deja `PA0..PA3` como salidas (con 29
pulsos en `PA2`) y `PC1`, `PC5` a 1; su función aún no se conoce. `boards/tankg` reproduce todo eso y quita el mute
0,5 s después de arrancar el audio (`gx_mute_out()` lo vuelve a poner).

Numeración de pines del firmware de fábrica (útil para seguir leyéndolo): `PA0..15` = 0..15, `PB` = 16..31,
`PC` = 32..47; `gpio_direction_output(pin, valor)` está en `0x02007FF0`.

## Preparación en Linux (una vez)

Los comandos valen para bash y para fish. `4c4a`: firmware de fábrica y bootloader (JieLi); `1209`: firmware propio.

```
sudo pacman -S --needed python-yaml python-crcmod alsa-utils picocom
printf '%s\n' 'SUBSYSTEMS=="usb", ATTRS{idVendor}=="4c4a", TAG+="uaccess"' \
    'SUBSYSTEMS=="usb", ATTRS{idVendor}=="1209", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/70-tankg.rules
sudo udevadm control --reload-rules; sudo udevadm trigger
sudo modprobe sg
```

## Fase 1a: la sonda de pines

`examples/tankg_probe` (placa `boards/tankg_probe`) no arranca el audio. La única salida que maneja es la
selección de los multiplexores (`PC6`–`PC8`). Vigila las entradas de los puertos A, B, C y H: les pone un pull-up
débil, salvo en el puerto H y en `PA10`, que deja como estaban, y avisa cuando cambian. Lee los 16 canales del
ADC y las 16 posiciones de los multiplexores (`KNOB nn`).

### Instalar

```
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_probe
python3 tools/gx_softkey.py --port /dev/snd/midiC1D0           # el número de `amidi -l`
python3 tools/gx_flash.py install build/tankg_probe/tankg_probe.bin ~/Descargas/backup_20261217_115324/flash_full_1MiB.bin
```

El pedal vuelve como `Tank-G Probe` (USB `1209:0007`), con MIDI, audio USB y un puerto serie.

### Usar

```
picocom /dev/ttyACM0
```

- Pulsa cada footswitch, uno a uno y despacio: sale una línea `PIN PC05 1->0` al pisar y `0->1` al soltar.
- Gira cada knob de un extremo al otro: salen líneas `KNOB 06 512` (posición del multiplexor) o `ADC 06 512`.
- Enchufa y desenchufa cada jack.
- Comandos (con Enter): `g` registros de los puertos tal como los dejó el bootloader, `k` todos los canales
  del ADC, `dig` / `ana` pines del ADC como digitales o analógicos, `q` línea de estado periódica. `h` ayuda.
- Para salir de picocom: Ctrl+A y luego Ctrl+X.

Copia toda la salida, con una nota de qué tocaste en cada momento, y sobre todo la de `g`.

### Volver al firmware de fábrica

```
python3 tools/gx_softkey.py                    # con la sonda instalada se encuentra sola (o 'u' en la consola)
python3 tools/gx_flash.py restore ~/Descargas/backup_20261217_115324/flash_full_1MiB.bin
```

Si algo sale mal: un firmware que no llega a arrancar dos veces seguidas entra solo en el bootloader, y
`restore` funciona desde ahí. Último recurso: el dongle RP2040 de
[FM-1 Transporter](https://github.com/kurogedelic/FM-1-transporter).

## Fase 1c: passthrough

`examples/tankg_passthrough` (placa `boards/tankg`): la entrada va a la salida. Knob 1 (arriba a la izquierda) =
volumen (a tope, ganancia 1); footswitch A = mute. **Empieza con el amplificador o los auriculares bajos.**

```
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_passthrough
python3 tools/gx_softkey.py
python3 tools/gx_flash.py install build/tankg_passthrough/tankg_passthrough.bin ~/Descargas/backup_20261217_115324/flash_full_1MiB.bin
picocom /dev/ttyACM0
```

La línea de estado muestra `peak_in` y `peak_out` (0..8388607): si al tocar sube `peak_in` pero no suena nada, el
problema está en la salida; si `peak_in` no se mueve, en la entrada.

**Suena** (20 dic 2026). La consola acepta además `o c0 1` (pin como salida, a 1 o 0), `i c0` (pin como entrada) y
`s` (estado de los puertos A, B, C y H), para probar pines sin volver a instalar.


## Fase 2: efectos (`examples/tankg_fx`)

Overdrive, delay, reverb, un amplificador NAM A2 Lite y un pitch shifter, en el orden que quieras, y después el
volumen general. La reverb es la de `examples/reverb` de GalaxiaSDK; lo demás es nuevo (`fx_chain.c`, `fx_nam.c`,
`fx_pitch.c`). La cadena y los parámetros se
editan desde el navegador: ver [EDITOR.md](EDITOR.md).

| Control | Función |
|---|---|
| Knob 1 | Volumen general (a tope: ganancia 1) |
| Knobs 2–15 | Nada |
| Pedal A, B, C | Overdrive, delay y reverb on / off (al apagar el delay, las repeticiones se apagan solas) |
| Pedal D | Mute |
| NAM, pitch | Desde el editor |

La línea de estado de la consola muestra `load_avg_pm` y `load_peak_pm` (carga de CPU en milésimas): con NAM encendido
hay que vigilar que el pico quede por debajo de 1000.

Un knob manda sobre su parámetro cuando lo giras; hasta entonces vale lo que pongas en el editor.

```
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx
python3 tools/gx_softkey.py
python3 tools/gx_flash.py install build/tankg_fx/tankg_fx.bin ~/Descargas/backup_20261217_115324/flash_full_1MiB.bin
```

Antes de instalar, pulsa «Desconectar» en el editor (o ciérralo): mientras está conectado tiene ocupado el MIDI del pedal
y `gx_softkey.py` no puede mandar la soft key (ahora lo dice y sale). `gx_flash.py` necesita el módulo `sg` de Linux
(`sudo modprobe sg`; para que se cargue siempre: `echo sg | sudo tee /etc/modules-load.d/sg.conf`).

### Bluetooth

`tankg_fx` arranca la radio antes que el audio y empieza a anunciarse en la primera vuelta del bucle principal
(`runtime/gx_ble.c`). Prioridades: audio 3, Bluetooth 4, tick y USB 5. En la línea de estado:

| Campo | Qué es |
|---|---|
| `ble` | 0 apagado, 1 anunciándose, 2 conectado, 3 conectado y el editor escucha, 9 la radio no arrancó |
| `ble_start_us` | lo que tardó en arrancar la radio |
| `ble_cal` | calibración de la radio: 0 bien |
| `ble_uid` | 1: la dirección sale del número único de la flash |
| `ble_mtu`, `ble_iv` | con conexión: tamaño de paquete e intervalo (× 1,25 ms) |
| `ble_lost` | mensajes perdidos por llegar con el anillo lleno: debe ser 0 |
| `vdc14_boot`, `sysvdd_boot` | niveles de tensión al empezar el firmware (en este pedal, 7 y 15 también tras cortar la corriente) |
| `supply_ok` | 1: las tensiones están como las pone la fábrica (7 y 15); si es 0, la radio no arranca |
| `isr_stack_free` | bytes de la pila de interrupciones que nunca se han usado |
| `main_stack_free` | lo mismo en la del bucle principal, de 3840 (`tools/stack_use.py`: usa 1136 como mucho) |

`b` + Intro apaga o enciende el Bluetooth hasta el próximo arranque (para comparar ruido y carga). Si la radio falla al
arrancar, el pedal se reinicia y arranca sin Bluetooth hasta que se corte la alimentación o se instale otra versión.

**Alimentación.** El primer intento en el pedal (22 dic 2026) falló en la calibración de la radio, con el contador de
programa corrompido. fm1-base documenta el mismo fallo en un FM-1, con las tensiones que deja allí el gestor de arranque (VDC14
1,40 V, SYSVDD 1,26 V). `gx_supply` pone las del firmware de fábrica 099 de este pedal
(desensamblado, `0x200ec7c`–`0x200ed66`): DC-DC encendido y LDO de 1,3 V apagado, `P3_ANA_CON6` nivel 7 (1,60 V), `P3_ANA_CON9`
nivel 15 (1,38 V), `ANA_CON7` 0xA5, `ANA_CON8` 0x96, `WLDO12_AUTO` 0xC0. Con esto
arranca, pero la causa no está demostrada: este pedal ya trae 7 y 15 al empezar, también tras 13 s sin corriente, así que lo que
cambia respecto al primer intento es el DC-DC y sus ajustes, o el fallo no salía siempre.

**Medido** (22 dic 2026, una unidad, NAM con dos núcleos; milésimas de carga media / pico): Bluetooth apagado 600 / 665, anunciándose
601 / 672, conectado 602 / 720. Sin bloques tarde nuevos en 10 minutos, 6 de 6 reinicios en caliente con la radio en marcha, 6 de 6 conexiones
desde un PC (MTU 247, 30 ms), el estado entero en 0,27 s, `ble_lost` 0, `isr_stack_free` 5656 como mínimo. Sin diferencia clara en el ruido digital
de entrada. Tras cortar la corriente también arranca, y con un
dispositivo Bluetooth externo conectado: 612 / 698, sin bloques tarde nuevos. Falta medir el ruido en la salida analógica.

## Flash de tankg_fx: presets, capturas NAM y pantallas

`examples/tankg_fx` guarda en tres zonas:

- 0x5C000..0x7BFFF, las pantallas: es el final de la zona de la aplicación, y `runtime/app.ld` impide que el firmware
  llegue hasta ahí. `gx_flash.py install` la conserva si encuentra pantallas; una versión anterior del script las borra.
- 0x81000..0x82FFF y 0x86000..0xB5FFF, los presets, las capturas y los ajustes: el firmware de fábrica las deja en
  blanco y `gx_flash.py install` no llega a ellas. La OTP está en 0xBE000.

El código no borra ni escribe fuera de esos rangos (lo comprueban `fx_store.c` y la función en RAM de `main.c`).
`gx_flash.py restore` con el backup de fábrica los deja como estaban, y con eso se pierden presets, capturas y pantallas.

| Zona | Contenido |
|---|---|
| 0x5C000 + k·0x4000 (k 0..7) | pantalla k, en cuatro sectores: una página de cabecera (`TGI1`, CRC-32 de los bytes 8..35 y las muestras; 8: cuántas muestras; 12: la suma de sus valores absolutos entre 4096, hacia arriba; 16: ganancia en float; 20: nombre) y hasta 4096 muestras de 24 bits a 44.118 Hz. La cabecera se escribe la última |
| 0x86000 + k·0x2000 (k 0..15) | captura k: cabecera de 32 B (`TGN1`, CRC-32 de los pesos, 48 kHz, entrada, salida, nombre) y 1871 pesos, en dos sectores |
| 0xA6000 | registro: entradas de 8 B, la última dice qué preset cargar al encender |
| 0xA7000 + p·0x1000 (p 0..14) | preset p: 936 B en cuatro páginas (`TGPE`, CRC-32, nombre, captura, las 8 posiciones de la cadena, la pantalla + 1 (0: ninguna), 6 parámetros de cada uno de los bloques 1..5 y 9..16 (en el 9, los caminos en paralelo; borrado en los presets anteriores a ellos; en el sitio del 12, el 22, y en el del 13, el 23), las 12 acciones de los pedales, los 6 de los bloques 17, 18 y 21 y, en la segunda página, los 6 del 20 y los 12 del ecualizador (19): hasta aquí, 304 B, la escena 1. Byte 304: cuántas escenas (1..4). Desde el 308, las escenas 2, 3 y 4, de 190 B: los 95 valores de 16 bits de `fx_scene.h`; las que no hay, borradas). Se siguen leyendo, con una escena y los bloques que no tienen apagados, `TGP3` (220 B), `TGP4` (244 B), `TGP5` (280 B, con el ecualizador de tres bandas) y `TGP6` (304 B), y con sus escenas `TGP7` (686 B, escenas de 126, sin el compresor) y `TGP8` (722 B, escenas de 138, sin el Tube Screamer) y `TGP9` (752 B, escenas de 148, sin los cortes). Un firmware anterior al Tube Screamer no lee un `TGP9`, ni uno anterior a los cortes un `TGPA` o `TGPB`: ve el hueco vacío. Al final, desde el byte 878, los trece parámetros de los cortes fijos y el brillo del antirresonancias (6..18) de la escena 1; en las demás escenas van detrás de todo lo otro. Un `TGP9` (752 B) no los tiene: entra sin cortes. Un `TGPA` (824 B, escenas de 166) tiene un solo ancho para los cuatro, que pasa a cada uno, y no tiene brillo. Desde el byte 904, qué hace cada knob del 2 al 15 (14 valores de 16 bits: `bloque << 5 \| parámetro`, 0 nada). Desde el 932, los dos límites del rango de la saturación en la escena 1. Un `TGPD` (920 B) no los tiene, y entra sin límites: sus escenas son de 186, los cortes van en el 866 y los knobs en el 892. Un `TGPC` (884 B) no tiene la saturación, que entra apagada: sus escenas son de 174, los cortes van en el 830 y los knobs en el 856. Un `TGPB` (856 B), igual, acaba en los knobs: entra con ellos sin función. Un firmware anterior a los knobs no lee un `TGPC`, ni uno anterior a la saturación un `TGPD`, ni uno anterior a su rango un `TGPE` |
| 0x81000, 0x82000 | configuración de los pedales: registros de 64 B (`TGC1`, secuencia, CRC-32) en un sector; al llenarse se borra el otro y sigue allí. En los bytes 40..55 de cada registro, los ajustes de las luces (`lt_pack`), con el CRC-32 de 40..59 en 60: un firmware anterior no los mira, y sus registros (0xFF ahí) son las luces de siempre |

Los últimos 256 B de cada sector se quedan sin escribir. Borrados y escrituras van en pasos de 200 µs justo después de
cada bloque de audio, suspendiendo la flash entre medias (75h/7Ah); la consola enseña `st_steps` y `st_max_us` (el
paso más largo con interrupciones cerradas). Un preset tarda un instante; una captura, uno o dos segundos.
