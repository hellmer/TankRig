# Editor de la cadena de efectos

`tools/editor/index.html` es una página web que habla con el firmware `tankg_fx` por USB MIDI (Web MIDI). Sirve para:
ver y cambiar el orden de la cadena (arrastrando o con las flechas), encender y apagar cada bloque, mover sus
parámetros y el volumen general o el mute. Lo que haces en el pedal (pedales A–D, knob 1, knob 10) aparece en la
página al momento. La idea de una página de control en el navegador es la de UltraRig; el código es propio (la licencia
de UltraRig no permite reutilizar el suyo).

Los cambios no se guardan todavía en el pedal: al apagarlo vuelve a los valores de fábrica del firmware.

## Abrirlo

Web MIDI solo funciona en Chrome, Chromium o Edge, y desde `localhost` o https. En la raíz del repo:

```
python3 -m http.server 8000 --bind 127.0.0.1 -d tools/editor
```

y abre <http://localhost:8000/> en Chrome o Chromium. Pulsa **Conectar** y acepta el permiso de MIDI.

## Protocolo

NRPN en el canal MIDI 16 (status `0xBF`), en los dos sentidos:

| CC | Valor |
|---|---|
| 99 | bloque |
| 98 | parámetro |
| 6 | valor, 7 bits altos |
| 38 | valor, 7 bits bajos: aplica el cambio |
| 119 | `1` (al pedal): pide el estado entero. `2` (del pedal): fin del estado |
| 118 | (del pedal) versión del protocolo, ahora `1`, antes del estado |

El pedal envía con el mismo formato cada parámetro que cambia (pedales, knobs o un valor que rechaza, para que la
página muestre el que vale).

| Bloque | Parámetros (0..1023 salvo que se diga) |
|---|---|
| 0 general | 0 volumen; 1, 2, 3 el bloque en la posición 1, 2, 3 de la cadena (1 overdrive, 2 delay, 3 reverb); 4 mute (0/1) |
| 1 overdrive | 0 on (0/1); 1 drive; 2 tono (600 Hz–8 kHz); 3 nivel |
| 2 delay | 0 on; 1 tiempo (40 ms–1,2 s); 2 repeticiones; 3 mezcla; 4 tono de las repeticiones (800 Hz–12 kHz) |
| 3 reverb | 0 on; 1 decay (0,3–12 s); 2 tono (1,5–12 kHz); 3 mezcla; 4 predelay (0–120 ms); 5 tamaño (9 pasos) |

Poner un bloque en una posición lo intercambia con el que estaba en ella: la cadena siempre tiene los tres.
