#include "surface.h"

struct surface_slot surface_majel_slot(void) {
    struct surface_slot slot = {0, SURFACE_TOP, SURFACE_FB_W, SURFACE_BOTTOM - SURFACE_TOP};
    return slot;
}

static unsigned exchange_rb(unsigned rgb) {
    return ((rgb & 255u) << 16) | (rgb & 0xff00u) | ((rgb >> 16) & 255u);
}

unsigned surface_word(const struct surface_panel *panel, unsigned rgb) {
    unsigned value = rgb & 0xffffffu;
    int reported = panel->red_offset == 16 && panel->green_offset == 8 && panel->blue_offset == 0;
    if (panel->swap_rb) value = exchange_rb(value);
    if (reported) value = exchange_rb(value);
    return 0xff000000u | value;
}

int surface_fit(const struct surface_slot *slot, struct surface_place *out) {
    int scale, sx, sy;
    if (!slot || !out || slot->w < 1 || slot->h < 1) return -1;
    sx = slot->w / SURFACE_SRC_W;
    sy = slot->h / SURFACE_SRC_H;
    scale = sx < sy ? sx : sy;
    if (scale < 1) return -1;
    out->scale = scale;
    out->w = SURFACE_SRC_W * scale;
    out->h = SURFACE_SRC_H * scale;
    out->margin_x = slot->w - out->w;
    out->margin_y = slot->h - out->h;
    out->x = slot->x + out->margin_x / 2;
    out->y = slot->y + out->margin_y / 2;
    return 0;
}

int surface_map(const struct surface_place *place, int x, int y, int *sx, int *sy) {
    if (!place || place->scale < 1) return 0;
    if (x < place->x || y < place->y || x >= place->x + place->w || y >= place->y + place->h) return 0;
    if (sx) *sx = (x - place->x) / place->scale;
    if (sy) *sy = (y - place->y) / place->scale;
    return 1;
}

int surface_where(const struct surface_place *place, int x, int y) {
    if (y >= 0 && y < SURFACE_TOP && x >= SURFACE_HOME_X0 && x <= SURFACE_HOME_X1) return SURFACE_WHERE_HOME;
    if (y >= 0 && y < SURFACE_TOP && x >= 0 && x < SURFACE_FB_W) return SURFACE_WHERE_HEADER;
    if (y >= SURFACE_BOTTOM && y < SURFACE_FB_H && x >= 0 && x < SURFACE_FB_W) return SURFACE_WHERE_FOOTER;
    if (surface_map(place, x, y, 0, 0)) return SURFACE_WHERE_PICTURE;
    return SURFACE_WHERE_MARGIN;
}

static int inside_panel(const struct surface_panel *panel, int x, int y, int w, int h) {
    if (w < 1 || h < 1 || x < 0 || y < 0) return 0;
    if (x > panel->width - w || y > panel->height - h) return 0;
    return 1;
}

static int rect_ready(const struct surface_image *image, const struct surface_rect *rect) {
    long last;
    if (!image || !image->rgb || !rect) return 0;
    if (rect->w < 1 || rect->h < 1 || rect->x < 0 || rect->y < 0) return 0;
    if (rect->x > SURFACE_SRC_W - rect->w || rect->y > SURFACE_SRC_H - rect->h) return 0;
    if (image->stride < SURFACE_SRC_W * 3) return 0;
    last = (long)(rect->y + rect->h - 1) * image->stride + (long)(rect->x + rect->w) * 3;
    return image->length >= last;
}

int surface_blit(const struct surface_panel *panel, const struct surface_slot *slot,
                 const struct surface_image *image, const struct surface_rect *dirty,
                 long *src_bytes, long *dst_bytes) {
    struct surface_place place;
    struct surface_rect full = {0, 0, SURFACE_SRC_W, SURFACE_SRC_H};
    const struct surface_rect *rect = dirty ? dirty : &full;
    int row, col;
    if (src_bytes) *src_bytes = 0;
    if (dst_bytes) *dst_bytes = 0;
    if (!panel || !panel->mem || !slot || !image) return -1;
    if (((uintptr_t)panel->mem & 3u) || (panel->stride & 3) || panel->stride < panel->width * 4) return -1;
    if (!inside_panel(panel, slot->x, slot->y, slot->w, slot->h)) return -1;
    if (surface_fit(slot, &place)) return -1;
    if (!inside_panel(panel, place.x, place.y, place.w, place.h)) return -1;
    if (!rect_ready(image, rect)) return -1;
    for (row = 0; row < rect->h; row++) {
        const unsigned char *src = image->rgb + (long)(rect->y + row) * image->stride + rect->x * 3;
        int dy = place.y + (rect->y + row) * place.scale;
        for (col = 0; col < rect->w; col++) {
            unsigned rgb = ((unsigned)src[0] << 16) | ((unsigned)src[1] << 8) | src[2];
            unsigned word = surface_word(panel, rgb);
            int dx = place.x + (rect->x + col) * place.scale;
            int sy, sx;
            src += 3;
            for (sy = 0; sy < place.scale; sy++) {
                uint32_t *dst = (uint32_t *)(panel->mem + (long)(dy + sy) * panel->stride + (long)dx * 4);
                for (sx = 0; sx < place.scale; sx++) dst[sx] = word;
            }
        }
    }
    if (src_bytes) *src_bytes = (long)rect->w * rect->h * 3;
    if (dst_bytes) *dst_bytes = (long)rect->w * place.scale * rect->h * place.scale * 4;
    return 0;
}

int surface_contact_held(const struct surface_contact *contact) {
    return contact && contact->state == 1;
}

void surface_contact_drop(struct surface_contact *contact, int finger_still_down) {
    if (!contact) return;
    contact->state = finger_still_down ? 2 : 0;
}

void surface_contact_event(struct surface_contact *contact, const struct surface_place *place,
                           int action, int x, int y, struct surface_event *out) {
    int sx = 0, sy = 0, inside;
    if (!out) return;
    out->kind = SURFACE_EV_NONE;
    out->where = place ? surface_where(place, x, y) : SURFACE_WHERE_MARGIN;
    out->x = 0;
    out->y = 0;
    if (!contact || !place) return;
    inside = surface_map(place, x, y, &sx, &sy);
    if (action == SURFACE_DOWN) {
        /* Gehalten oder unterdrückt: kein zweites down, Zustand bleibt. */
        if (contact->state != 0) return;
        if (!inside) {
            contact->state = 2;
            return;
        }
        contact->state = 1;
        contact->x = sx;
        contact->y = sy;
        out->kind = SURFACE_EV_DOWN;
        out->x = sx;
        out->y = sy;
        return;
    }
    if (action == SURFACE_MOVE) {
        if (contact->state != 1) return;
        if (!inside) {
            contact->state = 2;
            return;
        }
        contact->x = sx;
        contact->y = sy;
        out->kind = SURFACE_EV_MOVE;
        out->x = sx;
        out->y = sy;
        return;
    }
    if (action == SURFACE_UP) {
        if (contact->state == 1 && inside) {
            out->kind = SURFACE_EV_UP;
            out->x = sx;
            out->y = sy;
        }
        contact->state = 0;
    }
}
