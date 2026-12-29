/* M18-G. Abbildung der 360×480-RGB-Fläche auf den Inhaltsbereich und zurück.
   Der Aufrufer besitzt die Puffer. Keine Zuteilung, kein Warten, kein Gerät. */
#ifndef M18G_SURFACE_H
#define M18G_SURFACE_H
#include <stdint.h>

enum {
    SURFACE_SRC_W = 360,
    SURFACE_SRC_H = 480,
    SURFACE_FB_W = 1440,
    SURFACE_FB_H = 2560,
    SURFACE_STRIDE = 5760,
    SURFACE_TOP = 256,       /* TOP_RAIL und WS_TOP */
    SURFACE_BOTTOM = 2176,   /* AUDIO_Y und WS_BOTTOM, erste Zeile der Fußzeile */
    SURFACE_HOME_X0 = 350,
    SURFACE_HOME_X1 = 1060   /* einschließlich, wie shell_tap */
};

enum {
    SURFACE_WHERE_MARGIN = 0,
    SURFACE_WHERE_HEADER,
    SURFACE_WHERE_HOME,
    SURFACE_WHERE_FOOTER,
    SURFACE_WHERE_PICTURE
};

enum { SURFACE_DOWN = 1, SURFACE_MOVE = 2, SURFACE_UP = 3 };

enum { SURFACE_EV_NONE = 0, SURFACE_EV_DOWN = 1, SURFACE_EV_MOVE = 2, SURFACE_EV_UP = 3 };

/* Freier Bereich in Bildpunkten, halboffen. */
struct surface_slot {
    int x, y, w, h;
};

/* Ganzzahliges Vielfaches, im Slot zentriert. Der Rest bleibt Rand. */
struct surface_place {
    int scale, x, y, w, h;
    int margin_x, margin_y;
};

/* Sichtbarer Framebuffer. mem ist der sichtbare Ursprung.
   Die Offsets folgen fb_var_screeninfo: rot var[8], grün var[11], blau var[14].
   swap_rb ist der Diagnose-Schalter aus console.h. */
struct surface_panel {
    unsigned char *mem;
    int width, height, stride;
    int red_offset, green_offset, blue_offset, swap_rb;
};

/* RGB, eine Zeile hat stride Bytes, davon die ersten width*3 je Bildpunkt.
   length ist die Anzahl lesbarer Bytes. */
struct surface_image {
    const unsigned char *rgb;
    int stride, length;
};

struct surface_rect {
    int x, y, w, h;
};

struct surface_contact {
    int state, x, y;
};

struct surface_event {
    int kind, where, x, y;
};

struct surface_slot surface_majel_slot(void);
int surface_fit(const struct surface_slot *slot, struct surface_place *out);
unsigned surface_word(const struct surface_panel *panel, unsigned rgb);
int surface_where(const struct surface_place *place, int x, int y);
int surface_map(const struct surface_place *place, int x, int y, int *sx, int *sy);

/* Kopiert das Bild oder dirty. Bei Fehler bleibt mem unverändert.
   src_bytes und dst_bytes zählen die gelesenen RGB-Bytes und die
   geschriebenen Framebuffer-Bytes. Das ist eine Bytezahl, keine Messung. */
int surface_blit(const struct surface_panel *panel, const struct surface_slot *slot,
                 const struct surface_image *image, const struct surface_rect *dirty,
                 long *src_bytes, long *dst_bytes);

/* Ein Finger. Druck außerhalb, Verlassen, Home und Wechsel erzeugen kein
   Ereignis und halten den Kontakt nicht. Solange der Zustand nicht frei ist,
   meldet ein weiteres DOWN nichts und ändert den Zustand nicht: nach
   drop(1), nach Verlassen, nach einem Druck außerhalb und bei einem zweiten
   DOWN eines gehaltenen Kontakts. Der gehaltene Kontakt bleibt gehalten.
   Erst UP gibt den nächsten echten Druck frei. Loslassen auf der Fläche
   meldet up am Bildpunkt.
   Koordinaten in surface_event sind Quellpixel, gültig bei kind != NONE.
   where beschreibt den Anzeigepunkt auch dann. */
void surface_contact_event(struct surface_contact *contact, const struct surface_place *place,
                           int action, int x, int y, struct surface_event *out);
/* Home und Wechsel. finger_still_down hält weitere Ereignisse zurück, bis up kommt.
   0 gibt sofort frei, weil der Finger schon oben ist. */
void surface_contact_drop(struct surface_contact *contact, int finger_still_down);
int surface_contact_held(const struct surface_contact *contact);
#endif
