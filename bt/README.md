# Bluetooth LE

`ble/` es la pila BLE MIDI de Henri David ([Optimist](https://github.com/w0ts/optimist), `GPL-3.0-only OR MPL-2.0`, usada
aquí bajo MPL-2.0), copiada de `bt/ble` de [fm1-base](https://github.com/charlesvestal/fm1-base)
(`f5a9d4f`). Un solo cambio (`ble_att.c`): la
característica MIDI anuncia también la escritura con respuesta, que la pila ya atendía y que el editor usa para no perder
datos. Falta lo que este firmware no usa (el papel de central, los diagnósticos). `ble_rf_tables.h` es nuestro: solo
da a felucca-bsp las tablas de arranque de la radio con el nombre que busca.

El manejo de la radio está en `bsp/chip/fm1_ble.h`, `fm1_ble_rf.h` y `fm1_rf_cal.h` (felucca-bsp). La unión con el
firmware es `runtime/gx_ble.c`. No se enlaza ninguna librería cerrada de JieLi.
