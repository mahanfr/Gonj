#include "../gonj_ipc.h"
#include "../lib/proto/term.h"
#include <stdint.h>

// Terminal server: owns the framebuffer and the keyboard queue.
// Handles: 0 framebuffer (MMIO capability), 1 receive side of the terminal endpoint.
// arg = width | height << 16 | pitch (in pixels) << 32.
// The font (PSF1, 8x16) is linked in from assets/cp850-8x16.psf, see the Makefile.
#define H_FB 0
#define H_EP 1

extern const uint8_t _binary_cp850_8x16_psf_start[];

#define CELL_W 8
#define CELL_H 16
#define MARGIN_X 8
#define MARGIN_Y 16
#define FG 0xFF00FFD2u
#define BG 0xFF0A0047u
#define KEY_QUEUE 64

static volatile uint32_t* g_fb;
static uint32_t g_width, g_height, g_pitch;
static uint32_t g_x = MARGIN_X, g_y = MARGIN_Y;
static const uint8_t* g_glyphs;
static uint32_t g_charsize;

static uint32_t g_keys[KEY_QUEUE];
static uint32_t g_keyHead, g_keyTail;

static void fill_screen(uint32_t color) {
    for (uint32_t y = 0; y < g_height; y++) {
        volatile uint32_t* row = g_fb + (uint64_t) y * g_pitch;
        for (uint32_t x = 0; x < g_width; x++) row[x] = color;
    }
}

static void clear_screen(void) { fill_screen(BG); g_x = MARGIN_X; g_y = MARGIN_Y; }

static void new_line(void) {
    g_x = MARGIN_X;
    g_y += CELL_H;
    if (g_y > g_height - CELL_H) clear_screen();
}

static void put_char(uint8_t c) {
    const uint8_t* glyph = g_glyphs + (uint32_t) c * g_charsize;
    for (uint32_t row = 0; row < CELL_H; row++) {
        volatile uint32_t* line = g_fb + (uint64_t)(g_y + row) * g_pitch + g_x;
        uint8_t bits = glyph[row];
        for (uint32_t col = 0; col < CELL_W; col++)
            if (bits & (0x80u >> col)) line[col] = FG;
    }
    g_x += CELL_W;
    if (g_x > g_width) { g_x = MARGIN_X; g_y += CELL_H; }
    if (g_y > g_height - CELL_H) clear_screen();
}

static void erase_char(void) {
    if (g_x <= MARGIN_X) return;
    g_x -= CELL_W;
    for (uint32_t row = 0; row < CELL_H; row++) {
        volatile uint32_t* line = g_fb + (uint64_t)(g_y + row) * g_pitch + g_x;
        for (uint32_t col = 0; col < CELL_W; col++) line[col] = BG;
    }
}

static void put_byte(uint8_t b) {
    switch (b) {
    case '\n': new_line(); break;
    case '\b': erase_char(); break;
    case '\t': g_x += CELL_W * 4; if (g_x > g_width) new_line(); break;
    case '\r': break;
    case '\f': clear_screen(); break;
    default:   put_char(b >= 0x20 && b < 0x7F ? b : '?'); break;
    }
}

static void reply(int handle, gonj_msg* r, int64_t status, uint64_t value) {
    r->handle = HANDLE_NONE;
    r->data[0] = (uint64_t) status;
    r->data[1] = value;
    gonj_reply(handle, r);
}

int gonj_main(uint64_t arg) {
    g_width = (uint32_t)(arg & 0xFFFF);
    g_height = (uint32_t)((arg >> 16) & 0xFFFF);
    g_pitch = (uint32_t)(arg >> 32);
    if (!g_width || !g_height || g_pitch < g_width) { gonj_log("term: bad framebuffer description"); return 1; }

    const uint8_t* font = _binary_cp850_8x16_psf_start;
    if (font[0] != 0x36 || font[1] != 0x04) { gonj_log("term: font is not PSF1"); return 1; }
    g_charsize = font[3];
    if (g_charsize != CELL_H) { gonj_log("term: font is not 8x16"); return 1; }
    g_glyphs = font + 4;

    g_fb = gonj_mmio_map(H_FB, 0, (uint64_t) g_pitch * g_height * 4);
    if (!g_fb) { gonj_log("term: cannot map the framebuffer"); return 1; }
    clear_screen();
    gonj_log("term: ready");

    uint8_t* buf = NULL;
    uint64_t bufSize = 0;
    int pendingReader = -1;             // reply handle of a READKEY waiting for a key

    for (;;) {
        gonj_msg m;
        if (gonj_recv(H_EP, &m) < 0) return 1;
        if (m.label == MSG_NOTIFY) continue;
        int rh = m.reply == HANDLE_NONE ? -1 : (int) m.reply;
        gonj_msg r = {0};
        r.label = m.label;

        switch (m.label) {
        case TERM_KEY:
            if (g_keyHead - g_keyTail < KEY_QUEUE) g_keys[g_keyHead++ % KEY_QUEUE] = (uint32_t) m.data[0];
            if (pendingReader >= 0 && g_keyHead != g_keyTail) {
                uint32_t k = g_keys[g_keyTail++ % KEY_QUEUE];
                reply(pendingReader, &r, TERM_OK, KEY_VALID | k);
                pendingReader = -1;
            }
            if (rh >= 0) reply(rh, &r, TERM_OK, 0);
            break;

        case TERM_SETBUF: {
            int64_t st = TERM_E_ARG;
            if (m.handle != HANDLE_NONE) {
                uint8_t* mem = gonj_shm_map((int) m.handle);
                if (mem) {
                    if (buf) gonj_shm_unmap(buf);
                    buf = mem;
                    bufSize = m.data[0];
                    st = TERM_OK;
                }
                gonj_close((int) m.handle);
            }
            if (rh >= 0) reply(rh, &r, st, 0);
            break;
        }
        case TERM_WRITE: {
            int64_t st = TERM_E_ARG;
            if (buf && m.data[0] <= bufSize) {
                for (uint64_t i = 0; i < m.data[0]; i++) put_byte(buf[i]);
                st = TERM_OK;
            }
            if (rh >= 0) reply(rh, &r, st, 0);
            break;
        }
        case TERM_READKEY:
            if (rh < 0) break;
            if (g_keyHead != g_keyTail) {
                uint32_t k = g_keys[g_keyTail++ % KEY_QUEUE];
                reply(rh, &r, TERM_OK, KEY_VALID | k);
            } else if (pendingReader < 0) {
                pendingReader = rh;     // answered when a key arrives
            } else {
                reply(rh, &r, TERM_E_BUSY, 0);
            }
            break;

        case TERM_INFO:
            if (rh >= 0) reply(rh, &r, TERM_OK, ((uint64_t)(g_width / CELL_W - 1) << 16) | (g_height / CELL_H - 3));
            break;

        default:
            if (m.handle != HANDLE_NONE) gonj_close((int) m.handle);
            if (rh >= 0) reply(rh, &r, TERM_E_ARG, 0);
        }
    }
}
