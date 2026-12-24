# Bluetooth LE

`ble/` is Henri David's BLE MIDI stack ([Optimist](https://github.com/w0ts/optimist), `GPL-3.0-only OR MPL-2.0`, used here under the
MPL-2.0), copied from `bt/ble` of [fm1-base](https://github.com/charlesvestal/fm1-base) (`f5a9d4f`). One change (`ble_att.c`): the
MIDI characteristic also announces writes with a response, which the stack already handled and the editor uses so as not to lose
data. What this firmware does not use (the central role, the diagnostics) is left out. `ble_rf_tables.h` is ours: it only gives
felucca-bsp the radio's start-up tables under the name it looks for.

The radio is driven by `bsp/chip/fm1_ble.h`, `fm1_ble_rf.h` and `fm1_rf_cal.h` (felucca-bsp). `runtime/gx_ble.c` joins it to the
firmware. No closed JieLi library is linked.
