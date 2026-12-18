#include "theme_palette.h"
#include "fable.h"
#include <string.h>

// Anthropic-inspired dark palette, AMOLED-friendly (true black bg).
#define DEFAULTS                                                             \
    0x000000,   /* bg */                                                     \
    0x1f1f1e,   /* panel */                                                  \
    0xfaf9f5,   /* text */                                                   \
    0xb0aea5,   /* dim */                                                    \
    0xd97757,   /* accent: brand terra-cotta */                              \
    0x788c5d,   /* green */                                                  \
    0xd97757,   /* amber */                                                  \
    0xc0392b,   /* red */                                                    \
    0x2a2a28,   /* bar bg */                                                 \
    0xd97757,   /* clawd: his orange */                                      \
    0x141413    /* eye */

const uint32_t THEME_DEFAULTS[TH_COUNT] = { DEFAULTS };
static uint32_t palette[TH_COUNT] = { DEFAULTS };

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool theme_parse_hex(const char* s, uint32_t out[TH_COUNT]) {
    if (!s || strlen(s) != THEME_HEX_LEN) return false;
    uint32_t p[TH_COUNT];
    for (int i = 0; i < TH_COUNT; i++) {
        uint32_t v = 0;
        for (int j = 0; j < 6; j++) {
            const int d = hex_digit(s[i * 6 + j]);
            if (d < 0) return false;
            v = (v << 4) | (uint32_t)d;
        }
        p[i] = v;
    }
    memcpy(out, p, sizeof(p));
    return true;
}

void theme_format_hex(const uint32_t in[TH_COUNT], char out[THEME_HEX_LEN + 1]) {
    static const char digits[] = "0123456789abcdef";
    for (int i = 0; i < TH_COUNT; i++)
        for (int j = 0; j < 6; j++)
            out[i * 6 + j] = digits[(in[i] >> (20 - 4 * j)) & 0xf];
    out[THEME_HEX_LEN] = '\0';
}

uint32_t theme_hex(ThemeColor c) { return c < TH_COUNT ? palette[c] : 0; }

bool theme_palette_set(const uint32_t p[TH_COUNT]) {
    if (memcmp(palette, p, sizeof(palette)) == 0) return false;
    memcpy(palette, p, sizeof(palette));
    return true;
}

static uint32_t fable = FABLE_COLOR_DEFAULT;

bool theme_parse_rgb(const char* s, uint32_t* out) {
    if (!s || strlen(s) != 6) return false;
    uint32_t v = 0;
    for (int j = 0; j < 6; j++) {
        const int d = hex_digit(s[j]);
        if (d < 0) return false;
        v = (v << 4) | (uint32_t)d;
    }
    *out = v;
    return true;
}

uint32_t theme_fable_hex(void) { return fable; }

bool theme_fable_set(uint32_t rgb) {
    rgb &= 0xffffff;
    if (rgb == fable) return false;
    fable = rgb;
    return true;
}

static bool     face_custom = false;
static uint32_t face_fill = 0, face_eye = 0;

bool theme_parse_face(const char* s, bool* custom, uint32_t* fill, uint32_t* eye) {
    if (!s) return false;
    if (strcmp(s, "t") == 0) {
        *custom = false;
        return true;
    }
    if (strlen(s) != 12) return false;
    char a[7], b[7];
    memcpy(a, s, 6); a[6] = '\0';
    memcpy(b, s + 6, 6); b[6] = '\0';
    uint32_t f, e;
    if (!theme_parse_rgb(a, &f) || !theme_parse_rgb(b, &e)) return false;
    *custom = true;
    *fill = f;
    *eye = e;
    return true;
}

bool theme_face_set(bool custom, uint32_t fill, uint32_t eye) {
    fill &= 0xffffff;
    eye &= 0xffffff;
    if (!custom) { fill = 0; eye = 0; }
    if (custom == face_custom && fill == face_fill && eye == face_eye) return false;
    face_custom = custom;
    face_fill = fill;
    face_eye = eye;
    return true;
}

bool theme_face_custom(void) { return face_custom; }
uint32_t theme_face_fill_hex(void) { return face_custom ? face_fill : palette[TH_CLAWD]; }
uint32_t theme_face_eye_hex(void) { return face_custom ? face_eye : palette[TH_EYE]; }

uint16_t theme_rgb565(uint32_t rgb) {
    return (uint16_t)(((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x07e0) | ((rgb >> 3) & 0x001f));
}

// The shade is the body with each RGB565 channel scaled by the art's own
// ratio (red 23/27, green 26/29, blue 9/10), rounded.
static uint16_t scale(uint16_t v, uint16_t num, uint16_t den) { return (uint16_t)((v * num + den / 2) / den); }

uint16_t theme_clawd_art(uint16_t art565, uint32_t clawd) {
    const uint16_t body = theme_rgb565(clawd);
    if (art565 == CLAWD_ART_BODY) return body;
    if (art565 != CLAWD_ART_SHADE) return art565;
    const uint16_t r = body >> 11, g = (body >> 5) & 0x3f, b = body & 0x1f;
    return (uint16_t)((scale(r, 23, 27) << 11) | (scale(g, 26, 29) << 5) | scale(b, 9, 10));
}
