# M-VAVE Tank-B v2: notas

`tankg_fx` arranca y funciona en un Tank-B v2 (23 dic 2026). Lo de aquí sale de comparar las copias de fábrica de un Tank-B v2 (firmware 100) y un Tank-G v2
(099), leyendo su código (2026-12-23). El Tank-B v1 tiene otro audio, según el autor de UltraRig: esto no es para él.

## Lo que es igual que en el Tank-G v2

Mismos pines y constantes que en [TANKG.md](TANKG.md) para los 15 knobs (multiplexores en `PC6`–`PC8`, canales 3 y 8 del ADC), los
cuatro pedales, el audio (`PA4`–`PA8`), el mute (`PC0`), la pantalla, los LED de los knobs, los aros (`PC10`) y la alimentación.
También la clave de chip (`0x980F`), la flash (`0x856014`) y la cabecera de arranque (`0x0000`–`0x3FFF`), byte a byte. Por eso
`boards/tankb` es la placa del Tank-G con otro nombre.

| Rutina en el firmware de fábrica | Tank-B 100 | Tank-G 099 |
|---|---|---|
| Multiplexor y ADC | `0x200E52A` | `0x200DD12` |
| Pedales | `0x200DF46` | `0x200D72E` |
| Audio | `0x201175C` | `0x2010F40` |
| Alimentación | `0x200F47C` | `0x200EC7C` |

## Lo que cambia

- La serigrafía, qué hace cada knob en el firmware de fábrica y los colores de fábrica de los aros (A verde, B morado, C rojo, D azul).
  `tankg_fx` pone los aros del color de lo que hace cada pedal, así que no le afecta.
- `app.bin` de fábrica acaba en `0x7E4BB` y `VM` empieza en `0x7F000`. `OTP` está también en `0xBE000`, pero en blanco.
- Hay datos de fábrica en `0x87000`–`0x8916A`, donde `tankg_fx` guarda las capturas NAM 1 y 2: guardar una ahí los borra. Vuelven al
  restaurar la copia de fábrica.

Por comprobar en el pedal: el orden de knobs y pedales en el panel, el color de cada LED de knob, y el nivel de entrada y salida.

Comprobado en un pedal (2026-12-23): de fábrica es el USB `3654:7756`, `TANK-Bv2`; la soft key lo lleva al bootloader y `gx_flash.py backup`
funciona. Con UltraRig puesto (`3654:5155`) la soft key no hace nada: antes hay que volver a fábrica con el instalador de UltraRig.
La regla de udev de [TANKG.md](TANKG.md) necesita también el fabricante `3654`:

```
echo 'SUBSYSTEMS=="usb", ATTRS{idVendor}=="3654", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/70-ultrarig.rules
sudo udevadm control --reload-rules
```

## Instalar

Con **su propia copia de fábrica**, no la del Tank-G. `gx_flash.py` se niega si la zona `OTP` del pedal no es la de la copia, pero no
distingue entre dos pedales que la tengan en blanco. Deja conectado solo el Tank-B.

```
python3 tools/gx_softkey.py                                # desde el firmware de fábrica
python3 tools/gx_flash.py backup ~/Descargas/tankb_fabrica.bin
BOARD=tankb JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx
python3 tools/gx_softkey.py
python3 tools/gx_flash.py install build/tankg_fx-tankb/tankg_fx-tankb.bin ~/Descargas/tankb_fabrica.bin
```

Volver a fábrica: `python3 tools/gx_softkey.py` y `python3 tools/gx_flash.py restore ~/Descargas/tankb_fabrica.bin`.
