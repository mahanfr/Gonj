#include "../gonj_ipc.h"
#include "../lib/proto/term.h"
#include "../lib/proto/io.h"
#include <stdint.h>
#include <stdbool.h>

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
#define FG 0xFFEFEFEFu
#define BG 0xFF181818u
#define KEY_QUEUE 64

static volatile uint32_t* g_fb;
static uint32_t g_width, g_height, g_pitch;
static uint32_t g_x = MARGIN_X, g_y = MARGIN_Y;
static const uint8_t* g_glyphs;
static uint32_t g_charsize;

static uint32_t g_keys[KEY_QUEUE];
static uint32_t g_keyHead, g_keyTail;

static char     g_line[256];
static uint32_t g_lineLen, g_linePos, g_want;
static bool     g_lineDone;
static int      g_lineReader = -1;

// endpoint handle, -1 = nobody listening
static int      g_intr = -1;
static uint64_t g_intrBits;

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

static void interrupt(void) {
    // drop type-ahead
    g_keyHead = g_keyTail = 0;
    g_lineLen = g_linePos = 0;
    g_lineDone = false;
    put_byte('^'); put_byte('C'); put_byte('\n');
    // first, so the shell can kill
    gonj_notify(g_intr, g_intrBits);
    // don't leave a reader behind
    if (g_lineReader >= 0) {
        gonj_msg r = { .label = IO_READ };
        reply(g_lineReader, &r, IO_INTERRUPTED, 0);
        g_lineReader = -1;
    }
}

static void send_line(void) {
    gonj_msg r = { .label = IO_READ, .handle = HANDLE_NONE };
    uint32_t n = g_lineLen - g_linePos;
    if (n > g_want) n = g_want;
    memcpy(&r.data[1], g_line + g_linePos, n);
    r.data[0] = n;
    gonj_reply(g_lineReader, &r);
    g_lineReader = -1;
    g_linePos += n;
    if (g_linePos == g_lineLen) { g_lineLen = g_linePos = 0; g_lineDone = false; }
}

static void line_key(uint32_t k) {
    char c = (char)(k >> 8);
    if (k & KEYMOD_CTRL) {
        if ((c == 'z' || c == 'Z') && g_lineLen == 0) send_line();
        return;
    }
    if (c == '\b') { if (g_lineLen) { g_lineLen--; erase_char(); } return; }
    if (c == '\n') { g_line[g_lineLen++] = '\n'; new_line(); g_lineDone = true; send_line(); return; }
    if (c >= 0x20 && c < 0x7F && g_lineLen < sizeof(g_line) - 1) { g_line[g_lineLen++] = c; put_char((uint8_t) c); }
}

static void feed_line(void) {
    while (g_lineReader >= 0 && g_keyHead != g_keyTail) line_key(g_keys[g_keyTail++ % KEY_QUEUE]);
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
    int pendingReader = -1;

    for (;;) {
        gonj_msg m;
        if (gonj_recv(H_EP, &m) < 0) return 1;
        if (m.label == MSG_NOTIFY) continue;
        int rh = m.reply == HANDLE_NONE ? -1 : (int) m.reply;
        gonj_msg r = {0};
        r.label = m.label;

        switch (m.label) {
        case TERM_KEY:
            if (g_intr >= 0 && pendingReader < 0 && (m.data[0] & KEYMOD_CTRL) &&
                ((m.data[0] >> 8) & 0xFF) == 'c') {
                interrupt();
                if (rh >= 0) reply(rh, &r, TERM_OK, 0);
                break;
            }
            if (g_keyHead - g_keyTail < KEY_QUEUE) g_keys[g_keyHead++ % KEY_QUEUE] = (uint32_t) m.data[0];
            if (g_lineReader >= 0) feed_line();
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
                pendingReader = rh;
            } else {
                reply(rh, &r, TERM_E_BUSY, 0);
            }
            break;

        case TERM_INFO:
            if (rh >= 0) reply(rh, &r, TERM_OK, ((uint64_t)(g_width / CELL_W - 1) << 16) | (g_height / CELL_H - 3));
            break;

        case TERM_SETINTR:
            if (g_intr >= 0) gonj_close(g_intr);
            g_intr = m.handle == HANDLE_NONE ? -1 : (int) m.handle;
            g_intrBits = m.data[0];
            if (rh >= 0) reply(rh, &r, TERM_OK, 0);
            break;

        case IO_WRITE: {
            uint64_t n = m.data[0] < IO_CHUNK ? m.data[0] : IO_CHUNK;
            const uint8_t* bytes = (const uint8_t*) &m.data[1];
            for (uint64_t i = 0; i < n; i++) put_byte(bytes[i]);
            if (rh >= 0) reply(rh, &r, (int64_t) n, 0);
            break;
        }
        case IO_READ:
            if (rh < 0) break;
            if (g_lineReader >= 0 || m.data[0] == 0) { reply(rh, &r, -1, 0); break; }
            g_lineReader = rh;
            g_want = m.data[0] < IO_CHUNK ? (uint32_t) m.data[0] : IO_CHUNK;
            if (g_lineDone) send_line();
            else feed_line();
            break;

        default:
            if (m.handle != HANDLE_NONE) gonj_close((int) m.handle);
            if (rh >= 0) reply(rh, &r, TERM_E_ARG, 0);
        }
    }
}
