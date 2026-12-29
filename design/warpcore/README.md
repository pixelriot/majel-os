# Warpcore-Startbild

Eigenständiger Renderer für das Startbild. `boot/lab_boot.h` bindet ihn ein.

## Schnittstelle

Übersetze `warpcore.c` genau einmal mit, freestanding, und rufe nur `warpcore_draw` auf. Der Renderer prüft nichts auf dem Gerät, öffnet keine Datei, startet keinen Thread und legt keinen Bildpuffer an. Gleiche Argumente ergeben dieselbe Folge von Rechtecken.

```c
#include "warpcore.h"

struct warp_fb { uint32_t *px; int stride_px; };

static void warp_rect(void *user, int x, int y, int w, int h, uint32_t rgb) {
    struct warp_fb *fb = user;
    uint32_t color = pixel(rgb); /* boot/console.h: Alpha und Panel-Tausch */
    for (int row = y; row < y + h; row++) {
        uint32_t *dst = fb->px + (size_t)row * fb->stride_px + x;
        for (int col = 0; col < w; col++) dst[col] = color;
    }
}

/* Sobald der Framebuffer beschreibbar ist und keine PIN-Tastatur liegt: */
warpcore_canvas splash = {
    .width = 1440,
    .height = 2560,
    .user = &fb,
    .rect = warp_rect
};
warpcore_draw(&splash, elapsed_ms, ready ? WARP_ONLINE : WARP_POWERING);
```

Liegt der Aufruf in derselben Übersetzungseinheit wie `rect()` und `pixel()`, darf der Callback stattdessen `rect(x, y, w, h, pixel(rgb))` verwenden. `rgb` ist logisches `0x00RRGGBB` mit Rot in Bit 16..23. `pixel()` macht daraus die Panel-Farbe. Ein zweites Vertauschen wäre falsch.

| Eingabe | Bedeutung |
| --- | --- |
| `width`, `height` | Zeichenfläche in Pixeln. Das Gerät ist 1440 × 2560. Werte von 1 bis 8192 werden beschnitten und auf das 180 × 320-Raster gelegt. Darunter füllt der Renderer nur Schwarz. Darüber kehrt er zurück, ohne zu zeichnen. |
| `rect` | Ersetzt ein Rechteck. Keine Mischung, kein Lesen. `x` und `y` sind oben links, `y` wächst nach unten. Jedes Rechteck liegt bereits in der Fläche. |
| `elapsed_ms` | Millisekunden seit dem ersten Splash-Frame, vorzeichenlos und monoton. `uint64_t`, damit auch ein langer Start nicht abschneidet. |
| `phase` | `WARP_ONLINE` (1) oder etwas anderes. Nur der Wert 1 ist Bereitschaft. |

`WARP_POWERING` und jeder andere Wert zeichnen den exakten Text `POWERING UP WARPCORE`. Zwei Impulse laufen an einem senkrechten Kern gegeneinander zur Mitte. Wenn sie sich treffen, leuchtet die Mitte auf. Danach wird der Kern wieder dunkel und die Schleife beginnt von vorn. Eine Umdrehung dauert `WARP_PERIOD_MS` (2400). Bild bei `t` und bei `t + n * 2400` ist gleich, auch für große `n`.

`WARP_ONLINE` zeichnet den exakten Text `WARPCORE ONLINE` und die leuchtende Mitte. Das Bild hängt nicht von `elapsed_ms` ab. Bei Millisekunde 0 ist es bereits vollständig. Es gibt hier keine Wartezeit und keinen empfohlenen Mindestwert.

Der Aufrufer entscheidet, wann die Bereitschaft wirklich gilt, und setzt die Phase erst dann auf `WARP_ONLINE`. Ein abgeschlossener Animationszyklus ist keine Bereitschaft. Ein kurzer Start darf mitten in der Reise nach ONLINE wechseln. Ein langer Start bleibt auf POWERING und läuft einfach mehrere Zyklen. Der Renderer hält den Aufruf nicht an.

PIN, Recovery, WLAN, Modell und Fehler zeichnet der Aufrufer selbst. Dieser Renderer kennt sie nicht. Solange die PIN-Tastatur oder eine andere vorrangige Ansicht sichtbar ist, `warpcore_draw` nicht aufrufen: das erste Rechteck jedes Frames ist die volle Fläche in Schwarz und würde die Tastatur überdecken. Eingaben liest der Renderer nicht.

Weitere Zustände nicht in den Renderer legen und keinen Prozentwert ergänzen. Die Farbe `0xFFAF63` kommt im POWERING-Bild nur in den Glyphen von `POWERING UP WARPCORE` vor. `0xFFD18A` kommt im ONLINE-Bild nur in den Glyphen von `WARPCORE ONLINE` vor.

Schrift: die 5 × 7-Bits aus `boot/console.h` für die Buchstaben A, C, E, G, I, L, N, O, P, R, U und W, skaliert auf das grobe Raster. Bernstein `0xFFAF63` ist `amber()` aus `boot/lab_shell.h`. `0xFFD18A` ist der Kollektor aus `boot/ship.h`.

Einbindung: eigene Übersetzungseinheit, oder die Datei genau einmal aus dem Unity-Build aufnehmen. `warpcore.c` trägt einen Include-Schutz für den zweiten Fall. Nicht zusätzlich noch einmal linken. Host-Vorschau und Tests liegen daneben und gehören nicht in das Geräte-Binary.

## Bildvertrag

Auf 1440 × 2560 ist eine Zelle 8 × 8 Pixel. Das Raster ist 180 × 320 Zellen und füllt das Panel. Die Konstanten stehen in `warpcore.h`.

- Gehäuse, Zellen `x=78 y=52 w=24 h=216`. Bohrung `x=82 y=56 w=16 h=208`.
- Kappen: die oberen und unteren 4 Gehäusezellen.
- Treffpunkt: Oberkante der Zelle `y=160`, auf dem Panel die Pixelzeile 1280. Die Impulse berühren diese Linie und die Mitte wird dort hell.
- Textzeile: Zelle `y=286`. Der Ursprung in Zellen ist `(180 - Zeichen * 6) / 2`. POWERING hat 20 Zeichen und beginnt bei Zelle `x=30`. ONLINE hat 15 Zeichen und beginnt bei Zelle `x=45`.

Standbilder, Phase und Zeit:

| Datei | Phase | Millisekunden | Inhalt |
| --- | --- | --- | --- |
| `out/begin.ppm` | POWERING | 0 | Impulse an den Enden, Mitte dunkel |
| `out/approach.ppm` | POWERING | 1260 | Impulse auf dem Weg, Mitte noch dunkel |
| `out/meet.ppm` | POWERING | 1860 | Impulse an der Mitte, Mitte hell |
| `out/online.ppm` | ONLINE | 0 | Bereitschaft, Mitte hell, keine Impulse |
| `out/powering.gif` | POWERING | 0, 120, … 2280 | ein Zyklus, 20 Bilder, Endlosschleife |

## Prüfen

Aus dem Projektstamm:

```sh
bash design/warpcore/check.sh
```

Das Skript übersetzt den Renderer freestanding für den Host und, falls `clang` das Ziel kennt, für `aarch64-linux-gnu`. Es erwartet kein undefiniertes Symbol und als einziges globales Symbol `warpcore_draw`. Danach laufen die Hosttests zweimal, die Vorschau zweimal, und die Prüfsummen der Bilder müssen übereinstimmen. Ausgaben liegen nur unter `design/warpcore/out/`.

Hosttest und Vorschau:

```sh
cc -std=c11 -Wall -Wextra -Werror -O2 -o design/warpcore/out/test \
    design/warpcore/test.c design/warpcore/warpcore.c
cc -std=c11 -Wall -Wextra -Werror -O2 -o design/warpcore/out/preview \
    design/warpcore/preview.c design/warpcore/warpcore.c
```

Die Grenzen 1440 × 2560 prüft der Hosttest: volle Fläche, Ecken, kein Rechteck außerhalb, jedes Rechteck ein Vielfaches von 8. Zusätzlich kleinere, größere und vertauschte Flächen auf Überlauf.
