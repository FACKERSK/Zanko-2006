// ZANKŌ 2006 (残光, "Afterglow") — PS1-style survival horror sandbox
// C99 + raylib 5.5
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "aero.h"
#include "modzip.h"
#include "silent.h"
#include "panel3d.h"
#include <time.h>
#include <ctype.h>
#include <stdarg.h>

#define NB 12   // street grid of the fixed town (concept map 5b, zk_design.h)
#define BLOCK 34.0f
#define ROADW 10.0f
#define PITCH (BLOCK + ROADW)
#define CITY (NB * PITCH + ROADW)
#define SIDEH 0.22f   // the town ground: pavements, building floors
#define ROADY (SIDEH - 0.15f)   // the streets and roads: a kerb below the town (0.9.7)
#define GH 3.35f
#define MAX_SOLID 240000
#define MAX_OPEN 20000
#define MAX_VEND 500
#define MAX_LIGHT 6000
#define MAX_SIGN 2000
#define MAX_LAMP 900
#define MAX_ITEM 2600
#define MAX_CR 160
#define MAX_PART 1100
#define MAX_BUILD 220
#define MAX_CRATE 140
#define MAX_ASH 220
#define GCELL 8.0f
#define GN 152   // broadphase grid: 8 m cells from -460 m, covering the whole map

enum { T_ASPHALT, T_SIDEWALK, T_CONCRETE, T_FACADE, T_FACADE2, T_TILEWALL, T_BLOCKWALL, T_SHUTTER, T_ROOF, T_GLASS,
       T_PLASTER, T_TATAMI, T_WOOD, T_FLESH, T_CLOTH, T_METAL, T_VEND, T_SIGN, T_SIGNH, T_PLAIN, T_RUST, T_ECO, T_HEDGE, T_PAPER, T_GRASS, T_SKIN, T_BRICK, T_GORE, T_CHITIN,
       T_XTILE, T_XSTUCCO, T_XSIDING, T_XPANEL, T_XCORR, T_XBOARDS, T_COUNT };   // (0.9.4) outside walls: glazed tile, sprayed mortar, lap siding, cast concrete panels, corrugated sheet, charred cedar boards
static const char *texNames[T_COUNT] = {"asphalt.png", "sidewalk.png", "concrete.png", "facade_a.png", "facade_b.png", "tilewall.png",
    "blockwall.png", "shutter.png", "roof.png", "glass.png", "plaster.png", "tatami.png", "wood.png", "flesh_v2.png", "cloth_v2.png",
    "metal.png", "vending.png", "sign_v.png", "sign_h.png", "plain.png", "rust.png", "ecoglass.png", "hedge.png", "ofuda.png", "grass.png", "skin.png", "brick.png", "gore.png", "chitin.png",
    "ext_tile.png", "ext_stucco.png", "ext_siding.png", "ext_panel.png", "ext_corrugated.png", "ext_boards.png"};   // _v2: the 0.9.0 detailed creature textures replace the old cached ones
static float texSU[T_COUNT] = {4, 1.5f, 3, 3, 3, 1.5f, 0.8f, 2, 4, 1.5f, 2, 0.9f, 2, 1, 1, 1, 1, 1, 1, 1, 1, 3, 2, 1, 3, 1, 1.4f, 1, 1, 1.6f, 2.4f, 2.0f, 1.8f, 1.2f, 1.6f};
static float texSV[T_COUNT] = {4, 1.5f, 3, 3.2f, 3.2f, 1.5f, 0.4f, 2, 4, 1.5f, 2, 1.8f, 2, 1, 1, 1, 1, 1, 1, 1, 1, 3.2f, 2, 1, 3, 1, 0.7f, 1, 1, 1.6f, 2.4f, 2.0f, 1.8f, 2.4f, 3.2f};

#include "zk_items.h"
#include "zk_jp.h"
#include "zk_settings.h"

enum { ST_MENU, ST_PLAY, ST_PAUSE, ST_SETTINGS, ST_CONTROLS, ST_DEAD, ST_WIN, ST_LORE, ST_TRAITS, ST_MP, ST_SAVES };

// ============================================================ utils
static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static unsigned char cb(float v) { return (unsigned char)clampf(v, 0, 255); }
static Color rgb(float r, float g, float b) { return (Color){cb(r), cb(g), cb(b), 255}; }
static unsigned int rs = 1;
static unsigned int rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static float fr(float a, float b) { return a + (b - a) * ((rnd() & 0xFFFFFF) / 16777215.0f); }
static int ri(int n) { return (int)(rnd() % (unsigned)n); }
static float hash2(int x, int y, int s) {
    unsigned int h = (unsigned int)x * 374761393u + (unsigned int)y * 668265263u + (unsigned int)s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16;
    return (float)(h & 0xFFFFFF) / 16777215.0f;
}
static float vnoise(float x, float y, int s) {
    int xi = (int)floorf(x), yi = (int)floorf(y); float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = hash2(xi, yi, s), b = hash2(xi + 1, yi, s), c = hash2(xi, yi + 1, s), d = hash2(xi + 1, yi + 1, s);
    return Lerp(Lerp(a, b, fx), Lerp(c, d, fx), fy);
}
static float pnoise(float x, float y, int px, int py, int s) {   // value noise that repeats every px, py cells: a texture made with it tiles without a seam
    int xi = (int)floorf(x), yi = (int)floorf(y); float fx = x - xi, fy = y - yi; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    int x0 = ((xi % px) + px) % px, x1 = (x0 + 1) % px, y0 = ((yi % py) + py) % py, y1 = (y0 + 1) % py;
    return Lerp(Lerp(hash2(x0, y0, s), hash2(x1, y0, s), fx), Lerp(hash2(x0, y1, s), hash2(x1, y1, s), fx), fy);
}
static float wrapA(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }

// ============================================================ textures
static Texture2D tex[T_COUNT];
static Image genImage(int k) {
    int W = 32, H = 32;
    if (k == T_FACADE || k == T_FACADE2) { W = 64; H = 64; }
    if (k == T_VEND) { W = 32; H = 64; }
    if (k == T_SIGN) { W = 32; H = 96; }
    if (k == T_SIGNH) { W = 96; H = 32; }
    if (k == T_BLOCKWALL) { W = 32; H = 16; }
    if (k == T_TATAMI) { W = 32; H = 64; }
    if (k == T_ECO) { W = 64; H = 64; }
    if (k == T_PAPER) { W = 16; H = 48; }
    if (k == T_FLESH || k == T_CLOTH || k == T_GORE || k == T_CHITIN) { W = 64; H = 64; }   // creature skins: more detail
    if (k >= T_XTILE && k <= T_XBOARDS) { W = 64; H = 64; }
    Image img = GenImageColor(W, H, BLACK);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float n = hash2(x, y, k * 131 + 3), m = vnoise(x * 0.2f, y * 0.2f, k * 7 + 1), m2 = vnoise(x * 0.07f, y * 0.07f, k * 5 + 11);
        Color c = WHITE;
        switch (k) {
        case T_ASPHALT: { float v = 36 + 18 * m + 14 * n; if (n > 0.97f) v += 35; if (fabsf(vnoise(x * 0.15f, y * 0.15f, 99) - 0.5f) < 0.02f) v *= 0.5f; c = rgb(v, v, v * 1.05f); } break;
        case T_SIDEWALK: { bool g = (x % 16 == 0) || (y % 16 == 0); float v = (g ? 70 : 118) + 25 * m + 10 * n; c = rgb(v, v * 0.98f, v * 0.95f); } break;
        case T_CONCRETE: { float v = 105 + 30 * m + 12 * n - 35 * m2 * (y / 32.0f); c = rgb(v, v, v * 0.97f); } break;
        case T_FACADE: case T_FACADE2: {
            float base = (k == T_FACADE) ? 150 : 112; float v = base + 20 * m + 8 * n;
            c = (k == T_FACADE) ? rgb(v, v * 0.93f, v * 0.82f) : rgb(v * 0.95f, v, v * 1.02f);
            bool win = x >= 12 && x < 52 && y >= 10 && y < 40;
            bool frame = x >= 10 && x < 54 && y >= 8 && y < 42 && !win;
            if (frame) c = rgb(58, 60, 64);
            if (win) { float g = 18 + 10 * n; if (x == 31 || x == 32) g = 55; if (y < 14) g += 10; c = rgb(g, g + 4, g + 12); }
            if (k == T_FACADE2 && y >= 44 && y < 54) c = (y == 44 || y == 53 || x % 6 == 0) ? rgb(150, 150, 150) : rgb(70, 72, 75);
            if (!win && !frame && y > 41 && x >= 12 && x < 52 && vnoise(x * 0.6f, 0, k) > 0.6f) c = rgb(v * 0.6f, v * 0.6f, v * 0.55f);
        } break;
        case T_XTILE: {   // small glazed wall tiles in running bond (20 x 10 cm), each a slightly different shade; grey grout; rain streaks down the face
            int row = y / 4, off = (row % 2) * 4, tx = ((x + off) % 64) / 8; bool g = (y % 4 == 0) || ((x + off) % 8 == 0);
            float tone = 0.86f + 0.14f * hash2(tx, row, 601), bl = pnoise(x / 16.0f, y / 16.0f, 4, 4, 602), stk = pnoise(x / 3.0f, y / 40.0f, 21, 2, 603);
            float v = (g ? 128 : 232 * tone) - 26 * bl - (stk > 0.72f ? 30 * (stk - 0.72f) / 0.28f : 0) + 5 * n; if (!g && y % 4 == 1) v += 8;   // a glint along each tile's top edge
            if (!g && hash2(tx, row, 604) > 0.965f) v *= 0.62f;   // a chipped or replaced tile
            c = rgb(v, v * 0.985f, v * 0.955f); } break;
        case T_XSTUCCO: {   // sprayed mortar: a fine pebbly grain, soot streaks running down, a hairline crack
            float bl = pnoise(x / 12.0f, y / 12.0f, 5, 5, 611), bl2 = pnoise(x / 32.0f, y / 32.0f, 2, 2, 612), stk = pnoise(x / 2.5f, y / 48.0f, 26, 2, 613), gr = hash2(x, y, 614);
            float v = 214 - 22 * bl - 18 * bl2 + (gr > 0.78f ? 14 : gr < 0.2f ? -20 : 0) - (stk > 0.66f ? 46 * (stk - 0.66f) / 0.34f : 0);
            float cr = fabsf(pnoise(x / 9.0f, y / 20.0f, 7, 3, 615) - 0.5f); if (cr < 0.012f) v -= 55;
            c = rgb(v, v * 0.975f, v * 0.93f); } break;
        case T_XSIDING: {   // lap siding: 25 cm boards, a shadow under each lap, a faint grain, butt joints staggered row to row
            int row = y / 8, ry = y % 8; float gr = pnoise(x / 10.0f, row * 3.0f + ry / 9.0f, 6, 24, 621), bl = pnoise(x / 20.0f, y / 20.0f, 3, 3, 622);
            float v = 218 - 14 * gr - 14 * bl + 4 * n; if (ry == 7) v = 96; else if (ry == 6) v -= 34; else if (ry == 0) v += 14;
            int jx = (int)(hash2(row, 0, 623) * 64); if (x == jx && ry < 7) v -= 60;
            if (ry == 2 && (x + row * 5) % 16 == 3) v -= 45;   // nail heads
            c = rgb(v, v * 0.99f, v * 0.965f); } break;
        case T_XPANEL: {   // cast concrete: formwork panels 1.8 x 0.9 m, the row of tie holes across each, grey water stains under the joints
            int py2 = y % 32; float bl = pnoise(x / 14.0f, y / 14.0f, 5, 5, 631), bl2 = pnoise(x / 32.0f, y / 32.0f, 2, 2, 632), stk = pnoise(x / 3.0f, y / 32.0f, 21, 2, 633);
            float v = 196 - 26 * bl - 16 * bl2 + 7 * n - (stk > 0.7f ? 34 * (stk - 0.7f) / 0.3f * (1 - py2 / 40.0f) : 0);
            if (x == 0 || py2 == 0) v = 112; else if (x == 1 || py2 == 1) v += 14;
            { int hx = x % 16, hy = py2 % 16; if ((hx == 8 || hx == 9) && (hy == 8 || hy == 9)) v = 84; else if (hx >= 7 && hx <= 10 && hy >= 7 && hy <= 10) v -= 16; else if ((hx == 8 || hx == 9) && hy > 9 && hy < 15) v -= 9; }
            c = rgb(v, v * 0.995f, v * 0.975f); } break;
        case T_XCORR: {   // corrugated sheet: ribs every 7.5 cm, sheets lapped every 2.4 m, rust creeping from the laps and the scratches
            static const float rib[4] = {1.0f, 0.86f, 0.6f, 0.78f}; float v = 226 * rib[x % 4] + 5 * n;
            float ru = pnoise(x / 10.0f, y / 10.0f, 6, 6, 641) + (y < 6 ? (6 - y) * 0.05f : 0) + (y > 58 ? (y - 58) * 0.05f : 0);
            c = rgb(v * 0.97f, v, v * 1.02f); if (y == 0) c = rgb(70, 72, 76);
            if (ru > 0.68f) { float k2 = clampf((ru - 0.68f) / 0.14f, 0, 1) * (0.75f + 0.25f * rib[x % 4]); c = rgb(Lerp(c.r, 168 * rib[x % 4], k2), Lerp(c.g, 92 * rib[x % 4], k2), Lerp(c.b, 52 * rib[x % 4], k2)); } } break;
        case T_XBOARDS: {   // charred cedar boards, upright, 20 cm wide: a dark gap between them, long grain, knots, weathered grey toward the foot
            int bd = x / 8, bx2 = x % 8; float gr = pnoise(bd * 5.0f + bx2 / 3.0f, y / 14.0f, 40, 4, 651), tone = 0.8f + 0.2f * hash2(bd, 0, 652);
            float v = (112 + 46 * gr) * tone + 6 * n; if (bx2 == 0) v = 34; else if (bx2 == 1) v *= 0.8f; else if (bx2 == 7) v *= 1.1f;
            { int ky = (int)(hash2(bd, 1, 653) * 64), kx = 3 + (int)(hash2(bd, 2, 654) * 3), dy = ((y - ky) % 64 + 64) % 64; if (dy < 3 && abs(bx2 - kx) < 2 && bx2 > 0) v *= 0.55f; }
            c = rgb(v * 0.98f, v * 0.86f, v * 0.74f); } break;
        case T_BRICK: {   // old red brick in stretcher bond, dark mortar, soot and damp toward the bottom
            int row = y / 4, off = (row % 2) * 4; bool g = (y % 4 == 0) || ((x + off) % 8 == 0);
            float tone = hash2((x + off) / 8, row, 13) * 0.35f + 0.82f, damp = (float)y / 32 * 0.25f;
            c = g ? rgb(58 + 10 * n, 52 + 8 * n, 46 + 6 * n) : rgb((146 + 18 * n) * tone * (1 - damp), (68 + 10 * n) * tone * (1 - damp), (50 + 8 * n) * tone * (1 - damp));
            if (!g && m2 > 0.7f) c = rgb(70 * tone, 44 * tone, 36 * tone); } break;
        case T_TILEWALL: { bool g = (x % 8 == 0) || (y % 8 == 0); float v = (g ? 90 : 172) + 15 * n - 30 * m2; c = rgb(v * 0.95f, v * 0.97f, v); } break;
        case T_BLOCKWALL: { int row = y / 8; int off = (row % 2) * 8; bool g = (y % 8 == 0) || ((x + off) % 16 == 0); float v = (g ? 70 : 122) + 25 * m + 10 * n; if (m2 > 0.6f) v *= 0.75f; c = rgb(v, v, v * 0.95f); } break;
        case T_SHUTTER: { float v = (y % 4 == 0) ? 60 : (y % 4 == 1 ? 150 : 115); v += 10 * n; c = rgb(v, v * 1.02f, v * 1.05f); if (vnoise(x * 0.3f, y * 0.05f, 4) > 0.68f) c = rgb(110, 60, 35); } break;
        case T_ROOF: { float v = 68 + 20 * m + 8 * n; if (m2 > 0.62f) v = 35; c = rgb(v, v, v); } break;
        case T_GLASS: { float v = 25 + 15 * m; float hl = ((x + y) % 24 < 3) ? 40 : 0; c = rgb(v + hl, v + 10 + hl, v + 25 + hl); } break;
        case T_PLASTER: { float v = 170 + 20 * m + 8 * n - 40 * m2; c = rgb(v, v * 0.96f, v * 0.88f); } break;
        case T_TATAMI: { bool border = (x < 3 || x >= 29); float v = (y % 2 == 0) ? 150 : 130; v += 10 * n; c = border ? rgb(25, 45, 30) : rgb(v * 0.85f, v * 0.9f, v * 0.5f); } break;
        case T_WOOD: { int pl = x / 8; bool g = (x % 8 == 0); float v = (g ? 40 : 90) + 25 * vnoise(pl * 3.0f, y * 0.1f, 2) + 10 * n; c = rgb(v * 1.1f, v * 0.8f, v * 0.55f); } break;
        case T_FLESH: {   // grey-pink dead skin: mottling, blue veins, purple bruises, wet open wounds with dark rims, a stitched seam
            float mm = vnoise(x * 0.11f, y * 0.11f, 21), fine = vnoise(x * 0.45f, y * 0.45f, 22), v = 0.72f + 0.2f * mm + 0.08f * fine;
            c = rgb(172 * v, 146 * v, 138 * v);
            float vein = fabsf(vnoise(x * 0.09f + 3, y * 0.06f, 23) - 0.5f); if (vein < 0.018f) c = rgb(95 * v, 100 * v, 128 * v); else if (vein < 0.03f) c = rgb(130 * v, 120 * v, 140 * v);
            float br = vnoise(x * 0.07f, y * 0.07f, 24); if (br > 0.66f) { float k2 = clampf((br - 0.66f) / 0.12f, 0, 1); c = rgb(Lerp(172 * v, 105, k2), Lerp(146 * v, 70, k2), Lerp(138 * v, 110, k2)); }
            float wd = vnoise(x * 0.12f + 9, y * 0.12f + 4, 25);
            if (wd > 0.74f) { c = rgb(120 + 40 * fine, 22, 24); if (n > 0.9f) c = rgb(235, 160, 160); }   // raw, glistening
            else if (wd > 0.7f) c = rgb(58, 22, 22);                                                       // its dark rim
            if (x >= 40 && x <= 42 && y > 6 && y < 58) c = rgb(110 * v, 60 * v, 60 * v);                // a seam
            if (x >= 37 && x <= 45 && y % 7 == 0 && y > 6 && y < 58) c = rgb(40, 30, 30);                 // its stitches
            if (n > 0.985f) c = rgb(40, 15, 15); } break;
        case T_CLOTH: {   // woven fabric: warp and weft threads, grime, a torn hole, old blood
            bool warp = (x % 2 == 0) != (y % 2 == 0); float v = (warp ? 0.72f : 0.62f) + 0.18f * m + 0.08f * n;
            c = rgb(175 * v, 165 * v, 142 * v);
            if (y % 16 < 2) c = rgb(95 * v, 86 * v, 70 * v);                                               // a seam band
            float st = vnoise(x * 0.08f, y * 0.08f, 31); if (st > 0.62f) c = rgb(150 * v * 0.7f, 135 * v * 0.7f, 110 * v * 0.7f);   // grime
            float bl = vnoise(x * 0.1f + 5, y * 0.1f, 32); if (bl > 0.7f) c = rgb(110 * v, 28 * v, 24 * v);   // blood soaked in
            float tr = vnoise(x * 0.15f, y * 0.15f + 7, 33); if (tr > 0.8f) c = rgb(25, 18, 16); else if (tr > 0.77f) c = rgb(200 * v, 190 * v, 165 * v);   // a tear, frayed edge
        } break;
        case T_GORE: {   // exposed muscle: red fibres running one way, pale fascia, fat, wet highlights
            float fib = 0.5f + 0.5f * sinf(x * 1.3f + vnoise(x * 0.1f, y * 0.1f, 41) * 6); float v = 0.6f + 0.3f * fib + 0.1f * n;
            c = rgb(150 * v, 30 * v, 32 * v);
            if (vnoise(x * 0.08f, y * 0.08f, 42) > 0.68f) c = rgb(215, 200 * (0.8f + 0.2f * n), 170);       // fascia / fat
            if (n > 0.93f) c = rgb(240, 150, 150); } break;
        case T_CHITIN: {   // insect plate: dark glossy segments, pale sutures, a sheen
            int seg = y / 10; bool sut = y % 10 == 0 || (x + seg * 7) % 21 == 0; float sh = 0.5f + 0.5f * sinf((x + y) * 0.25f);
            float v = 0.55f + 0.25f * m + 0.2f * sh;
            c = sut ? rgb(150, 140, 110) : rgb(48 * v, 40 * v, 32 * v);
            if (!sut && sh > 0.9f) c = rgb(110, 100, 90); } break;
        case T_METAL: { float v = 190 + 15 * m + 6 * n; if (m2 > 0.7f) v -= 60; c = rgb(v, v, v); } break;
        case T_VEND: {
            c = rgb(225, 228, 232);
            if (y >= 4 && y < 40) {
                int row = (y - 4) / 12, col = x / 5, ly = (y - 4) % 12;
                if (x >= 1 && x < 31 && ly >= 2 && ly < 10 && (x % 5) != 0) {
                    Color cs[5] = {{200, 40, 40, 255}, {40, 120, 210, 255}, {240, 200, 40, 255}, {40, 170, 90, 255}, {235, 120, 30, 255}};
                    c = cs[(int)(hash2(col, row, 77) * 5) % 5];
                    if (ly < 4) c = rgb(240, 240, 240);
                } else if (ly >= 10) c = rgb(150, 150, 160);
            }
            if (y >= 44 && y < 50) c = rgb(60, 60, 70);
            if (y >= 52 && y < 60 && x >= 6 && x < 26) c = rgb(20, 20, 25);
        } break;
        case T_SIGN: case T_SIGNH: { float v = 80 + 15 * n; c = rgb(v, v, v); if (x < 2 || y < 2 || x >= W - 2 || y >= H - 2) c = rgb(210, 210, 210); } break;
        case T_RUST: { float v = 0.6f + 0.4f * m; c = (m2 > 0.5f) ? rgb(120 * v, 60 * v, 30 * v) : rgb(90 * v, 80 * v, 70 * v); } break;
        case T_ECO: {   // aero curtain-wall glass: teal panes, white mullions, sky reflection gradient, grime
            bool mull = (x % 32 < 2) || (y % 32 < 2) || (y % 32 == 16);
            float refl = 1.0f - (y % 32) / 40.0f;
            c = mull ? rgb(200 + 20 * n, 215 + 20 * n, 215 + 20 * n) : rgb(40 + 60 * refl + 15 * m, 120 + 70 * refl + 15 * m, 130 + 80 * refl + 15 * m);
            if (!mull && ((x + y) % 40 < 3)) c = rgb(180, 240, 240);
            if (!mull && m2 > 0.62f) c = rgb(30 + 20 * n, 50 + 20 * n, 45 + 20 * n);   // soot / cracks
            if (!mull && hash2(x / 32, y / 32, 51) > 0.8f) c = rgb(15, 20, 22);       // shattered pane
        } break;
        case T_HEDGE: { float v = 0.45f + 0.35f * m + 0.2f * n; c = rgb(55 * v, 110 * v, 60 * v); if (m2 > 0.65f) c = rgb(90 * v, 80 * v, 50 * v); } break;
        case T_PAPER: { float v = 225 + 20 * n; c = rgb(v, v * 0.96f, v * 0.85f); if (x < 1 || x > 14) c = rgb(200, 40, 30); } break;
        case T_SKIN: { float v = 0.9f + 0.07f * m + 0.03f * n; c = rgb(235 * v, 205 * v, 185 * v); if (y % 9 == 0 && m2 > 0.5f) c = rgb(215 * v, 180 * v, 162 * v); } break;   // clean skin for the hands (flesh.png is the creatures' torn skin)
        case T_GRASS: {   // Aero hillside grass: saturated green with lighter blades
            float v = 0.75f + 0.2f * m + 0.1f * n; c = rgb(80 * v, 175 * v, 70 * v);
            if (hash2(x, y / 3, 61) > 0.82f) c = rgb(150 * v, 225 * v, 110 * v);
            if (hash2(x / 2, y, 62) > 0.93f) c = rgb(45, 120, 50);
        } break;
        default: { float v = 222 + 20 * n; c = rgb(v, v, v); } break;
        }
        ImageDrawPixel(&img, x, y, c);
    }
    if (k == T_PAPER) {   // ofuda brush strokes
        for (int g = 0; g < 4; g++) { ImageDrawRectangle(&img, 5 + ri(3), 4 + g * 10, 2, 7 + ri(3), (Color){20, 20, 20, 255}); ImageDrawRectangle(&img, 3 + ri(4), 6 + g * 10, 6 + ri(3), 2, (Color){20, 20, 20, 255}); }
        ImageDrawRectangle(&img, 4, 38, 8, 6, (Color){200, 30, 30, 255});
    }
    if (k == T_SIGN || k == T_SIGNH) {   // pseudo-kanji glyph strokes
        int cells = 4;
        for (int g = 0; g < cells; g++) {
            int ox = (k == T_SIGN) ? 5 : 5 + g * 22, oy = (k == T_SIGN) ? 5 + g * 22 : 5, S = 20;
            for (int s = 0; s < 3 + ri(3); s++) {
                int t = ri(4);
                if (t == 0) ImageDrawRectangle(&img, ox + ri(6), oy + 2 + ri(S - 4), 8 + ri(12), 2, WHITE);
                else if (t == 1) ImageDrawRectangle(&img, ox + 2 + ri(S - 4), oy + ri(6), 2, 8 + ri(12), WHITE);
                else if (t == 2) { int bx = ox + 2 + ri(6), by = oy + 2 + ri(6), bw = 6 + ri(8), bh = 6 + ri(8);
                    ImageDrawRectangleLines(&img, (Rectangle){(float)bx, (float)by, (float)bw, (float)bh}, 2, WHITE); }
                else { for (int d = 0; d < 8; d++) ImageDrawRectangle(&img, ox + 4 + d, oy + 4 + d + ri(2), 2, 2, WHITE); }
            }
        }
    }
    return img;
}
// ============================================================ mods (Mods/*.zip and Mods/<folder>/)
#define MAX_MODS 32
static char modDir[MAX_MODS][600], modName[MAX_MODS][64]; static int nMods;
static bool noMods = false;
static unsigned int gSeedArg = 0;
static void loadMods(void) {   // enabled mods from Data/mods.ini (Mod Manager), top = highest priority
    ensureDir("Mods"); ensureDir("Mods/.cache");
    nMods = 0;
    if (noMods) { TraceLog(LOG_INFO, "MODS: disabled by --nomods"); return; }
    static ModEntry ml[MZ_MAX];
    char modsAbs[700], iniAbs[700]; snprintf(modsAbs, sizeof modsAbs, "%s", P("Mods")); snprintf(iniAbs, sizeof iniAbs, "%s", P("Data/mods.ini"));
    int n = modsScan(modsAbs, iniAbs, ml, MZ_MAX, false);
    for (int i = 0; i < n && nMods < MAX_MODS; i++) {
        ModEntry *m = &ml[i];
        if (!m->enabled || !m->valid) continue;
        if (m->isZip) {
            char out[700]; snprintf(out, sizeof out, "%s/%s", P("Mods/.cache"), GetFileNameWithoutExt(m->file));
            char stamp[760]; snprintf(stamp, sizeof stamp, "%s/.zipstamp", out);
            long mt = GetFileModTime(m->path); bool fresh = false;
            char *st = LoadFileText(stamp); if (st) { fresh = atol(st) == mt; UnloadFileText(st); }
            if (!fresh) {
                MakeDirectory(out);
                if (mzUnzipTo(m->path, out) < 0) { TraceLog(LOG_WARNING, "MODS: could not read %s", m->path); continue; }
                char b[32]; snprintf(b, sizeof b, "%ld", mt); SaveFileText(stamp, b);
            }
            // a zip may wrap everything in one top folder: use it when mod.ini sits there
            char wrap[800]; snprintf(wrap, sizeof wrap, "%s/%s/mod.ini", out, GetFileNameWithoutExt(m->file));
            char top[760]; snprintf(top, sizeof top, "%s/mod.ini", out);
            if (!FileExists(top) && FileExists(wrap)) snprintf(modDir[nMods], 600, "%s/%s", out, GetFileNameWithoutExt(m->file));
            else snprintf(modDir[nMods], 600, "%s", out);
        } else snprintf(modDir[nMods], 600, "%s", m->path);
        snprintf(modName[nMods], 64, "%s", m->name);
        TraceLog(LOG_INFO, "MODS: loaded '%s' (priority %d) from %s", modName[nMods], nMods + 1, modDir[nMods]);
        nMods++;
    }
}
static bool modFind(const char *rel, char *out, int outSize) {   // first mod providing <rel> wins
    for (int i = 0; i < nMods; i++) { snprintf(out, outSize, "%s/%s", modDir[i], rel); if (FileExists(out)) return true; }
    return false;
}
static void loadTextures(void) {
    ensureDir("Textures"); ensureDir("Mods");
    unsigned int keep = rs; rs = 777;
    for (int i = 0; i < T_COUNT; i++) {
        char rel[128], mp[800];
        snprintf(rel, sizeof rel, "Textures/%s", texNames[i]);
        if (modFind(rel, mp, sizeof mp)) tex[i] = LoadTexture(mp);
        else if (snprintf(rel, sizeof rel, "Mods/%s", texNames[i]), FileExists(P(rel))) { tex[i] = LoadTexture(P(rel)); }
        else {
            snprintf(rel, sizeof rel, "Textures/%s", texNames[i]);
            if (FileExists(P(rel))) tex[i] = LoadTexture(P(rel));
            else { Image im = genImage(i); ExportImage(im, P(rel)); tex[i] = LoadTextureFromImage(im); UnloadImage(im); }
        }
        SetTextureFilter(tex[i], TEXTURE_FILTER_POINT);
        SetTextureWrap(tex[i], TEXTURE_WRAP_REPEAT);
    }
    rs = keep;
}

// ============================================================ shader
static const char *VS =
GLSL_HEAD
"in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor;\n"
"uniform mat4 mvp; uniform mat4 matModel; uniform mat4 matNormal; uniform vec2 snapRes;\n"
"out vec2 fragTexCoord; out vec4 fragColor; out vec3 fragPos; out vec3 fragNormal;\n"
"void main(){ fragTexCoord=vertexTexCoord; fragColor=vertexColor;\n"
" fragPos=vec3(matModel*vec4(vertexPosition,1.0));\n"
" fragNormal=normalize(vec3(matNormal*vec4(vertexNormal,0.0)));\n"
" vec4 p=mvp*vec4(vertexPosition,1.0);\n"
" if(p.w>0.05){ vec2 s=snapRes*0.5; p.xy=floor(p.xy/p.w*s+0.5)/s*p.w; }\n"
" gl_Position=p; }\n";
static const char *FS =
GLSL_HEAD
"in vec2 fragTexCoord; in vec4 fragColor; in vec3 fragPos; in vec3 fragNormal;\n"
"uniform sampler2D texture0; uniform vec4 colDiffuse;\n"
"uniform vec3 viewPos; uniform vec3 flashDir; uniform float flashOn; uniform float muzzle;\n"
"uniform vec3 fogColor; uniform float fogDensity; uniform float emissive; uniform float ambient; uniform float desat; uniform float rage;\n"
"uniform vec3 lightPos[8]; uniform vec3 lightCol[8]; uniform float lightRange[8]; uniform float lightSpot[8]; uniform int numLights;\n"
"out vec4 finalColor;\n"
"const float bay[16]=float[16](0.,8.,2.,10.,12.,4.,14.,6.,3.,11.,1.,9.,15.,7.,13.,5.);\n"
"void main(){\n"
" vec4 tx=texture(texture0,fragTexCoord)*fragColor*colDiffuse;\n"
" if(tx.a<0.5) discard;\n"
" if(fragColor.a<0.6){ float k=clamp((0.6-fragColor.a)*11.0,0.0,1.0); tx.rgb=mix(tx.rgb,fragColor.rgb*colDiffuse.rgb,k); }\n"   // vertex alpha 0.51-0.6: the vertex colour replaces the texture (terrain sand and concrete)
" vec3 n=normalize(fragNormal);\n"
" vec3 toF=fragPos-viewPos; float dist=length(toF); vec3 dir=toF/max(dist,0.0001);\n"
" vec3 col;\n"
" if(emissive>0.5){ col=tx.rgb; } else {\n"
"  vec3 light=vec3(0.52,0.56,0.66)*ambient*(0.7+0.3*max(n.y,0.0));\n"
"  float cone=smoothstep(0.88,0.975,dot(dir,flashDir));\n"
"  light+=vec3(1.0,0.95,0.85)*flashOn*cone/(1.0+0.012*dist*dist)*max(dot(n,-dir),0.2)*2.4;\n"
"  light+=vec3(1.0,0.75,0.4)*muzzle*2.5/(1.0+0.08*dist*dist);\n"
"  for(int i=0;i<8;i++){ if(i>=numLights) break; vec3 L=lightPos[i]-fragPos; float d=length(L);\n"
"   float a=clamp(1.0-d/lightRange[i],0.0,1.0); a*=a;\n"
"   if(lightSpot[i]>0.0){ float c=L.y/max(d,0.001); a*=0.08+0.92*smoothstep(lightSpot[i],lightSpot[i]+0.3,c); }\n"   // street lamps light downward: a pool on the street, little on the walls above
"   light+=lightCol[i]*a*(0.3+0.7*max(dot(n,L/max(d,0.001)),0.0)); }\n"
"  col=tx.rgb*light; }\n"
" if(emissive<1.5){ float f=1.0-exp(-pow(dist*fogDensity,2.0)); col=mix(col,fogColor,clamp(f,0.0,1.0)); }\n"
" ivec2 q=ivec2(mod(gl_FragCoord.xy,4.0)); col+=(bay[q.y*4+q.x]/16.0-0.5)/24.0;\n"
" float gy=dot(col,vec3(0.299,0.587,0.114)); col=mix(col,vec3(gy),desat); col=mix(col,vec3(gy*1.3,gy*0.25,gy*0.2),rage*0.6);\n"
" col=floor(clamp(col,0.0,1.0)*31.0+0.5)/31.0;\n"
" finalColor=vec4(col,1.0); }\n";
static Shader sh;
static int locView, locFlashDir, locFlashOn, locMuzzle, locFog, locFogD, locEmis, locAmb, locLP, locLC, locLR, locLS, locNL, locSnap, locDesat, locRage;
static float curEmis = -1;
static void setEmis(float e) { if (e != curEmis) { SetShaderValue(sh, locEmis, &e, SHADER_UNIFORM_FLOAT); curEmis = e; } }

// ============================================================ static mesh builder
typedef struct { float *v, *t, *n; unsigned char *c; int cnt, cap; } MB;
// the static world in 64 m chunks (0.9.0 LOD): each chunk keeps one mesh per texture and its bounds; far chunks draw a block model instead
#define NCH 40   // (0.9.15: 32 m chunks: finer view and distance culling)
#define CH_SZ 32.0f
#define CH_X0 (-460.0f)
#define CH_Z0 (-200.0f)
// 0.9.15: each chunk keeps two layers per texture: [t] the main geometry, [t + T_COUNT] small detail (pieces under DETAIL_MAX), drawn only close by
#define TL (2 * T_COUNT)
#define DETAIL_MAX 0.8f
static MB mb[NCH * NCH][TL];
static Model stat[NCH * NCH][TL]; static bool statOk[NCH * NCH][TL];
static bool quadDetail;
static Vector3 chMn[NCH * NCH], chMx[NCH * NCH]; static bool chAny[NCH * NCH];
static Model chLod[NCH * NCH]; static bool chLodOk[NCH * NCH];
static float gFogD = 0;   // the fog density in use: sets how far full detail and the block models reach
static bool sphInView(Vector3 c, float r);   // (view culling, defined with boxInView)
static void toggleBorderless(void) {   // 0.9.23: raylib's borderless window is also made always-on-top, so Alt-Tab could not bring anything over it: that is undone
    ToggleBorderlessWindowed();
    if (IsWindowState(FLAG_WINDOW_TOPMOST)) ClearWindowState(FLAG_WINDOW_TOPMOST);
}
static float gFogSight = 1e9f;   // 0.9.8: how far the fog lets anything be seen (90% fogged), from the scene's fog without the player's fog setting: the creatures see no further than you
static int chunkOf(float x, float z) { int i = (int)floorf((x - CH_X0) / CH_SZ), j = (int)floorf((z - CH_Z0) / CH_SZ); i = i < 0 ? 0 : i >= NCH ? NCH - 1 : i; j = j < 0 ? 0 : j >= NCH ? NCH - 1 : j; return j * NCH + i; }
static void statSetTex(int t, Texture2D tx) { for (int c = 0; c < NCH * NCH; c++) for (int L = t; L < TL; L += T_COUNT) if (statOk[c][L]) stat[c][L].materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tx; }
static void mbPush(MB *b, Vector3 p, Vector2 uv, Vector3 n, Color c) {
    if (b->cnt >= b->cap) {
        b->cap = b->cap ? b->cap * 2 : 1024;
        b->v = realloc(b->v, b->cap * 12); b->t = realloc(b->t, b->cap * 8);
        b->n = realloc(b->n, b->cap * 12); b->c = realloc(b->c, b->cap * 4);
    }
    int i = b->cnt++;
    b->v[i * 3] = p.x; b->v[i * 3 + 1] = p.y; b->v[i * 3 + 2] = p.z;
    b->t[i * 2] = uv.x; b->t[i * 2 + 1] = uv.y;
    b->n[i * 3] = n.x; b->n[i * 3 + 1] = n.y; b->n[i * 3 + 2] = n.z;
    b->c[i * 4] = c.r; b->c[i * 4 + 1] = c.g; b->c[i * 4 + 2] = c.b; b->c[i * 4 + 3] = 255;
}
static Vector2 uvOf(int t, Vector3 p, Vector3 n) {
    float su = texSU[t], sv = texSV[t];
    if (fabsf(n.y) > 0.5f) return (Vector2){p.x / su, p.z / sv};
    if (fabsf(n.x) > 0.5f) return (Vector2){p.z / su, -p.y / sv};
    return (Vector2){p.x / su, -p.y / sv};
}
// ---- building frames: a building is generated in its own straight (local) coordinates, then turned to face its street.
// Frame 0 is the world. world = C + RotY(phi)(local - C) with RotY(phi): x' = x cos + z sin, z' = -x sin + z cos (raylib MatrixRotateY).
#define MAX_XF 16000
typedef struct { float cx, cz, c, s; } Xf;
static Xf xfs[MAX_XF] = {{0, 0, 1, 0}}; static int nXf = 1, curXf = 0;
static int newXf(float cx, float cz, float phi) { if (fabsf(phi) < 1e-4f || nXf >= MAX_XF) return 0; xfs[nXf] = (Xf){cx, cz, cosf(phi), sinf(phi)}; return nXf++; }
static Vector3 xfInv(int f, Vector3 p) { if (!f) return p; Xf *x = &xfs[f]; float dx = p.x - x->cx, dz = p.z - x->cz; return (Vector3){x->cx + dx * x->c - dz * x->s, p.y, x->cz + dx * x->s + dz * x->c}; }
static Vector3 xfP(int f, Vector3 p) { if (!f) return p; Xf *x = &xfs[f]; float dx = p.x - x->cx, dz = p.z - x->cz; return (Vector3){x->cx + dx * x->c + dz * x->s, p.y, x->cz - dx * x->s + dz * x->c}; }
static Vector3 xfI(int f, Vector3 p) { if (!f) return p; Xf *x = &xfs[f]; float dx = p.x - x->cx, dz = p.z - x->cz; return (Vector3){x->cx + dx * x->c - dz * x->s, p.y, x->cz + dx * x->s + dz * x->c}; }
static Vector3 xfD(int f, Vector3 d) { if (!f) return d; Xf *x = &xfs[f]; return (Vector3){d.x * x->c + d.z * x->s, d.y, -d.x * x->s + d.z * x->c}; }
static Vector3 xfDI(int f, Vector3 d) { if (!f) return d; Xf *x = &xfs[f]; return (Vector3){d.x * x->c - d.z * x->s, d.y, d.x * x->s + d.z * x->c}; }
static float xfYaw(int f) { return f ? atan2f(xfs[f].s, xfs[f].c) : 0; }
static Matrix xfM(int f) { if (!f) return MatrixIdentity(); Xf *x = &xfs[f]; return MatrixMultiply(MatrixMultiply(MatrixTranslate(-x->cx, 0, -x->cz), MatrixRotateY(atan2f(x->s, x->c))), MatrixTranslate(x->cx, 0, x->cz)); }
static void xfPush(int f) { rlDrawRenderBatchActive(); rlPushMatrix(); if (f) rlMultMatrixf(MatrixToFloat(xfM(f))); }
static void xfPop(void) { rlDrawRenderBatchActive(); rlPopMatrix(); }
static void xfBox(int f, Vector3 mn, Vector3 mx, Vector3 *wmn, Vector3 *wmx) {   // world AABB of a framed box
    if (!f) { *wmn = mn; *wmx = mx; return; }
    *wmn = (Vector3){1e9f, mn.y, 1e9f}; *wmx = (Vector3){-1e9f, mx.y, -1e9f};
    for (int k = 0; k < 4; k++) { Vector3 q = xfP(f, (Vector3){k & 1 ? mx.x : mn.x, 0, k & 2 ? mx.z : mn.z});
        wmn->x = fminf(wmn->x, q.x); wmn->z = fminf(wmn->z, q.z); wmx->x = fmaxf(wmx->x, q.x); wmx->z = fmaxf(wmx->z, q.z); }
}
static int wallAuditOn = -1, wallAuditN = 0; static Vector3 wallAuditP[24]; static int wallAuditT[24]; static float wallAuditW[24], wallAuditH[24]; static bool roadCentreAt(float x, float z);
// ground coverage while the world is built: which half-metre cells of the town have a drawn surface at street level, so ground you
// can stand on but that nothing was drawn over (a gap between lots, round a basement stair) gets paving afterwards
#define CV_X0 (-480.0f)
#define CV_Z0 (-250.0f)
#define CV_W 2300
#define CV_H 1560
static unsigned char *cover; static float ceilAt(Vector3 p, float r);
static void coverTri(Vector3 a, Vector3 b, Vector3 c) {
    float mnx = fminf(a.x, fminf(b.x, c.x)), mxx = fmaxf(a.x, fmaxf(b.x, c.x)), mnz = fminf(a.z, fminf(b.z, c.z)), mxz = fmaxf(a.z, fmaxf(b.z, c.z));
    int i0 = (int)floorf((mnx - CV_X0) * 2), i1 = (int)ceilf((mxx - CV_X0) * 2), j0 = (int)floorf((mnz - CV_Z0) * 2), j1 = (int)ceilf((mxz - CV_Z0) * 2);
    if (i1 < 0 || j1 < 0 || i0 >= CV_W || j0 >= CV_H) return;
    float d = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z); if (fabsf(d) < 1e-6f) return;
    for (int j = j0 < 0 ? 0 : j0; j <= j1 && j < CV_H; j++) for (int i = i0 < 0 ? 0 : i0; i <= i1 && i < CV_W; i++) {
        float x = CV_X0 + (i + 0.5f) * 0.5f, z = CV_Z0 + (j + 0.5f) * 0.5f;
        float l1 = ((b.z - c.z) * (x - c.x) + (c.x - b.x) * (z - c.z)) / d, l2 = ((c.z - a.z) * (x - c.x) + (a.x - c.x) * (z - c.z)) / d, l3 = 1 - l1 - l2;
        if (l1 < -0.02f || l2 < -0.02f || l3 < -0.02f) continue;
        float y = l1 * a.y + l2 * b.y + l3 * c.y; if (y > SIDEH - 0.25f && y < SIDEH + 0.45f) cover[j * CV_W + i] = 1; }
}
#define MAX_UPS 400000
static float (*upS)[4]; static int nUps = -1;   // audit (KIRI_UPAUDIT): sample points of upward faces big enough to stand on, to check there is ground under each
// 0.9.14: while the town's ground surfaces are laid (genLayoutWorld), a paving, road, kerb or lawn face drawn as a bare face becomes a
// slab quadSlab thick behind it (a flat one downward, an upright one backward), closed on all sides; the second winding of a pair is dropped
static float quadSlab; static bool quadInSlab; static float quadLastSig[2][4];
static void hexa(int t, const Vector3 *v, Color c); static bool hexaNoBottom;
static void quad(int t, Vector3 a, Vector3 b, Vector3 c, Vector3 d, Vector3 n, Color col) {
    if (quadSlab > 0 && !quadInSlab && (t == T_ASPHALT || t == T_CONCRETE || t == T_SIDEWALK || t == T_GRASS || t == T_TILEWALL)) {
        float sig[4] = {a.x + b.x + c.x + d.x, a.y + b.y + c.y + d.y, a.z + b.z + c.z + d.z, a.x * b.z + b.x * c.z + c.x * d.z + d.x * a.z + b.x * a.z + c.x * b.z + d.x * c.z + a.x * d.z};   // (the same four corners in any order)
        for (int k = 0; k < 2; k++) if (fabsf(sig[0] - quadLastSig[k][0]) < 1e-3f && fabsf(sig[1] - quadLastSig[k][1]) < 1e-3f && fabsf(sig[2] - quadLastSig[k][2]) < 1e-3f && fabsf(sig[3] - quadLastSig[k][3]) < 1e-2f) return;
        memcpy(quadLastSig[1], quadLastSig[0], sizeof sig); memcpy(quadLastSig[0], sig, sizeof sig);
        Vector3 off = fabsf(n.y) > 0.7f ? (Vector3){0, -quadSlab, 0} : Vector3Scale(Vector3Normalize((Vector3){n.x, 0, n.z}), -quadSlab);
        Vector3 v[8] = {a, b, c, d, Vector3Add(a, off), Vector3Add(b, off), Vector3Add(c, off), Vector3Add(d, off)};
        quadInSlab = true; hexaNoBottom = fabsf(n.y) > 0.7f; hexa(t, v, col); hexaNoBottom = false; quadInSlab = false; return; }
    Vector3 q[6] = {a, b, c, a, c, d};
    if (nUps < 0) { nUps = 0; if (getenv("KIRI_UPAUDIT")) upS = malloc(sizeof(float) * 4 * MAX_UPS); }
    if (upS && n.y > 0.7f && nUps < MAX_UPS - 5) { Vector3 ab = Vector3Subtract(b, a), ad = Vector3Subtract(d, a); float area = Vector3Length(Vector3CrossProduct(ab, ad));
        if (area > 0.8f && Vector3Length(ab) > 0.6f && Vector3Length(ad) > 0.6f) { Vector3 ctr = Vector3Scale(Vector3Add(Vector3Add(a, b), Vector3Add(c, d)), 0.25f);
            for (int k = 0; k < 5; k++) { Vector3 v = k == 0 ? ctr : Vector3Lerp(ctr, k == 1 ? a : k == 2 ? b : k == 3 ? c : d, 0.7f); Vector3 w = curXf ? xfP(curXf, v) : v;
                upS[nUps][0] = w.x; upS[nUps][1] = w.y; upS[nUps][2] = w.z; upS[nUps][3] = (float)t; nUps++; } } }
    if (wallAuditOn < 0) wallAuditOn = getenv("KIRI_SHOT") ? 1 : 0;
    if (wallAuditOn == 1 && fabsf(n.y) < 0.2f) {   // audit: an upright face standing on a road
        float y0 = fminf(fminf(a.y, b.y), fminf(c.y, d.y)), y1 = fmaxf(fmaxf(a.y, b.y), fmaxf(c.y, d.y));
        if (y1 - y0 > 0.35f && y0 < SIDEH + 0.6f && y1 > SIDEH + 0.3f) { Vector3 m = xfP(curXf, Vector3Scale(Vector3Add(Vector3Add(a, b), Vector3Add(c, d)), 0.25f));
            if (roadCentreAt(m.x, m.z)) { if (wallAuditN < 24) { wallAuditP[wallAuditN] = m; wallAuditT[wallAuditN] = t; wallAuditW[wallAuditN] = sqrtf((a.x - c.x) * (a.x - c.x) + (a.z - c.z) * (a.z - c.z)); wallAuditH[wallAuditN] = y1 - y0; } wallAuditN++; } } }
    Vector3 w[6]; for (int i = 0; i < 6; i++) w[i] = curXf ? xfP(curXf, q[i]) : q[i];
    { static float qx = 1e9f, qz, qr; static int qi = 0; if (!qi) { qi = 1; if (getenv("KIRI_QUADAT")) sscanf(getenv("KIRI_QUADAT"), "%f %f %f", &qx, &qz, &qr); }
      if (qx < 1e8f) { Vector3 m = Vector3Scale(Vector3Add(w[0], w[2]), 0.5f); if (fabsf(m.x - qx) < qr && fabsf(m.z - qz) < qr && m.y > ROADY + 0.035f && m.y < SIDEH + 0.4f && Vector3Distance(w[0], w[2]) > 0.8f) TraceLog(LOG_INFO, "QUADAT t %d at %.1f %.1f y %.2f..%.2f n %.1f %.1f %.1f len %.2f", t, m.x, m.z, fminf(w[0].y, w[2].y), fmaxf(w[0].y, w[2].y), n.x, n.y, n.z, Vector3Distance(w[0], w[2])); } }
    if (cover && n.y > 0.7f) { coverTri(w[0], w[1], w[2]); coverTri(w[3], w[4], w[5]); }
    int ch = chunkOf((w[0].x + w[2].x) * 0.5f, (w[0].z + w[2].z) * 0.5f);
    if (!chAny[ch]) { chAny[ch] = true; chMn[ch] = w[0]; chMx[ch] = w[0]; }
    for (int i = 0; i < 6; i++) { chMn[ch] = Vector3Min(chMn[ch], w[i]); chMx[ch] = Vector3Max(chMx[ch], w[i]); }
    bool two = t == T_ROOF && n.y > 0.05f && n.y < 0.995f;   // a pitched roof is seen from under its eaves too
    int L = t + (quadDetail ? T_COUNT : 0);
    if (curXf) { Vector3 wn = xfD(curXf, n); for (int i = 0; i < 6; i++) mbPush(&mb[ch][L], w[i], uvOf(t, q[i], n), wn, col);
        if (two) for (int i = 5; i >= 0; i--) mbPush(&mb[ch][L], w[i], uvOf(t, q[i], n), Vector3Negate(wn), (Color){(unsigned char)(col.r * 0.6f), (unsigned char)(col.g * 0.6f), (unsigned char)(col.b * 0.6f), col.a}); return; }   // texture follows the walls
    for (int i = 0; i < 6; i++) mbPush(&mb[ch][L], q[i], uvOf(t, q[i], n), n, col);
    if (two) for (int i = 5; i >= 0; i--) mbPush(&mb[ch][L], q[i], uvOf(t, q[i], n), Vector3Negate(n), (Color){(unsigned char)(col.r * 0.6f), (unsigned char)(col.g * 0.6f), (unsigned char)(col.b * 0.6f), col.a});
}
static void meshBox(int t, Vector3 mn, Vector3 mx, Color col, int mask) {
    // 0.9.13: nothing is paper: every drawn box is at least 1 cm through on each axis and closed on all six sides
    if (!mask) return;
    mask = 63;
    { const float MINT = 0.01f; if (mx.x - mn.x < MINT) { float c = (mn.x + mx.x) / 2; mn.x = c - MINT / 2; mx.x = c + MINT / 2; }
      if (mx.y - mn.y < MINT) { float c = (mn.y + mx.y) / 2; mn.y = c - MINT / 2; mx.y = c + MINT / 2; }
      if (mx.z - mn.z < MINT) { float c = (mn.z + mx.z) / 2; mn.z = c - MINT / 2; mx.z = c + MINT / 2; } }
    // every drawn box is given a hair of thickness beyond its true size: the smaller the box, the more (3 mm for a 10 cm piece,
    // under 1 mm for a wall), so where two faces share a plane the smaller piece (the trim, the rug, the sign) is always the one
    // in front and the depth buffer never has to choose between them (no flicker). Collision keeps the exact sizes.
    { float dm = fmaxf(mx.x - mn.x, fmaxf(mx.y - mn.y, mx.z - mn.z)); unsigned int h = (unsigned int)(mn.x * 73.1f) * 2654435761u ^ (unsigned int)(mn.z * 37.3f + mn.y * 11.0f) * 40503u;
      float e = 0.0006f + 0.003f / (1 + dm) + 0.0004f * (float)(h & 1023) / 1023.0f;
      mn = Vector3Subtract(mn, (Vector3){e, e, e}); mx = Vector3Add(mx, (Vector3){e, e, e}); }
    if ((mask & 16) && !(mask & 32) && mn.y > SIDEH + 0.2f && mask != 16) mask |= 32;   // anything off the ground can be seen from below: a lintel, a frame head, a shelf, an eave
    float x0 = mn.x, y0 = mn.y, z0 = mn.z, x1 = mx.x, y1 = mx.y, z1 = mx.z;
    bool keepIn = quadInSlab; quadInSlab = true;   // (a box's own faces are never thickened)
    bool keepD = quadDetail; if (fmaxf(fmaxf(x1 - x0, y1 - y0), z1 - z0) < DETAIL_MAX) quadDetail = true;   // 0.9.15: a small piece is close-up detail
    if (mask & 1) quad(t, (Vector3){x1, y0, z1}, (Vector3){x1, y0, z0}, (Vector3){x1, y1, z0}, (Vector3){x1, y1, z1}, (Vector3){1, 0, 0}, col);
    if (mask & 2) quad(t, (Vector3){x0, y0, z0}, (Vector3){x0, y0, z1}, (Vector3){x0, y1, z1}, (Vector3){x0, y1, z0}, (Vector3){-1, 0, 0}, col);
    if (mask & 4) quad(t, (Vector3){x0, y0, z1}, (Vector3){x1, y0, z1}, (Vector3){x1, y1, z1}, (Vector3){x0, y1, z1}, (Vector3){0, 0, 1}, col);
    if (mask & 8) quad(t, (Vector3){x1, y0, z0}, (Vector3){x0, y0, z0}, (Vector3){x0, y1, z0}, (Vector3){x1, y1, z0}, (Vector3){0, 0, -1}, col);
    if (mask & 16) quad(t, (Vector3){x0, y1, z1}, (Vector3){x1, y1, z1}, (Vector3){x1, y1, z0}, (Vector3){x0, y1, z0}, (Vector3){0, 1, 0}, col);
    if (mask & 32) quad(t, (Vector3){x0, y0, z0}, (Vector3){x1, y0, z0}, (Vector3){x1, y0, z1}, (Vector3){x0, y0, z1}, (Vector3){0, -1, 0}, col);
    quadInSlab = keepIn; quadDetail = keepD;
}
#define ALL 31
#define ALLB 63

// ============================================================ world data
typedef struct { Vector3 mn, mx; bool off; short f; } Solid;   // mn/mx in the frame f (0 = world)
static Solid sol[MAX_SOLID]; static int nSol;
static int *cellL[GN * GN]; static int cellN[GN * GN], cellCap[GN * GN];
static int qb[16384], qn; static unsigned int qs[MAX_SOLID], qstamp;
static int cellOf(float v) { int c = (int)floorf((v + 460) / GCELL); return c < 0 ? 0 : (c >= GN ? GN - 1 : c); }
static int addSolidF(Vector3 mn, Vector3 mx, int f) {
    if (nSol >= MAX_SOLID) return -1;
    int id = nSol++;
    sol[id] = (Solid){mn, mx, false, (short)f};
    Vector3 wmn, wmx; xfBox(f, mn, mx, &wmn, &wmx);
    for (int cx = cellOf(wmn.x); cx <= cellOf(wmx.x); cx++) for (int cz = cellOf(wmn.z); cz <= cellOf(wmx.z); cz++) {
        int c = cz * GN + cx;
        if (cellN[c] >= cellCap[c]) { cellCap[c] = cellCap[c] ? cellCap[c] * 2 : 32; cellL[c] = realloc(cellL[c], cellCap[c] * sizeof(int)); }
        cellL[c][cellN[c]++] = id;
    }
    return id;
}
static int addSolid(Vector3 mn, Vector3 mx) { return addSolidF(mn, mx, curXf); }
static Vector3 solL(const Solid *s, Vector3 p) { return s->f ? xfI(s->f, p) : p; }   // a world point in the solid's own frame
static void query(float x0, float z0, float x1, float z1) {
    qstamp++; qn = 0;
    for (int cx = cellOf(x0); cx <= cellOf(x1); cx++) for (int cz = cellOf(z0); cz <= cellOf(z1); cz++) {
        int c = cz * GN + cx;
        for (int k = 0; k < cellN[c]; k++) {
            int id = cellL[c][k];
            if (qs[id] != qstamp) { qs[id] = qstamp; if (!sol[id].off && qn < 16384) qb[qn++] = id; }
        }
    }
}
static FILE *furnDump;   // (KIRI_PLANDUMP: every piece set down while a room is being furnished)
static void furnDumpBox(const char *tag, int k, Vector3 mn, Vector3 mx, float yaw);
static int box(int t, Vector3 mn, Vector3 mx, Color c, bool solid, int mask) {
    if (furnDump && mx.y - mn.y > 0.05f) furnDumpBox("F", t, mn, mx, 0);
    { static float bx = 1e9f, bz, br; static int bi = 0; if (!bi) { bi = 1; if (getenv("KIRI_BOXAT")) sscanf(getenv("KIRI_BOXAT"), "%f %f %f", &bx, &bz, &br); }
      if (bx < 1e8f) { Vector3 w = xfP(curXf, Vector3Scale(Vector3Add(mn, mx), 0.5f)); if (fabsf(w.x - bx) < br && fabsf(w.z - bz) < br && mn.y < SIDEH + 0.4f && mx.y > ROADY) TraceLog(LOG_INFO, "BOXAT t %d at %.1f %.1f y %.2f..%.2f size %.2f x %.2f solid %d mask %d", t, w.x, w.z, mn.y, mx.y, mx.x - mn.x, mx.z - mn.z, solid, mask); } }
    meshBox(t, mn, mx, c, mask);
    return solid ? addSolid(mn, mx) : -1;
}
#define V3(a, b, c) ((Vector3){(a), (b), (c)})

enum { OP_WINDOW, OP_DOOR };
typedef struct { Vector3 mn, mx; int type, axis, sid, bsid, state; float hp, side, fy; short f; bool locked; float swing; } Open;   // mn/mx in frame f; doors: locked ones must be forced, swing 0 shut .. 1 open
typedef struct { Vector3 mn, mx; int sid; float hp; bool alive; int seed; short f; } Debris;   // junk piles (chairs, tables) blocking stairs and doorways
#define MAX_DEB 1400
static Debris debs[MAX_DEB]; static int nDeb;
typedef struct { Vector3 bot, top; } Stair;   // walkable stair runs (creature navigation between floors)
#define MAX_STAIR 2400
static Stair stairs[MAX_STAIR]; static int nStair;   // window: 0 intact 1 broken 2 barricaded; door: 0 open 1 locked 2 barricaded
static Open ops[MAX_OPEN]; static int nOps;
typedef struct { Vector3 mn, mx; int face, sid, light; float hp; bool broken; Color body; short f; } Vend;
static Vend vends[MAX_VEND]; static int nVend;
typedef struct { Vector3 pos, col; float range, cur, seed; int mode; } Light;   // mode 0 steady 1 flicker 2 off
static Light lights[MAX_LIGHT]; static int nLight;
typedef struct { Vector3 mn, mx; Color tint; int light, tex, text, face; bool plate; short f; } Sign;   // text: index into the sign atlas; face 0 -z 1 +x 2 +z 3 -x
static Sign signs[MAX_SIGN]; static int nSign;
typedef struct { Vector3 pos, dir; int light, kind; } Lamp;   // pos: the end of the arm, where the head starts; dir: along the arm, away from the pole; kind 0 small LED on a utility pole, 1 tall cobra-head lamp
static Lamp lamps[MAX_LAMP]; static int nLamp;
typedef struct { Vector3 pos; float s, hp; int sid; bool alive; } Crate;
static Crate crates[MAX_CRATE]; static int nCrate;
typedef struct { Vector3 mn, mx; int sid, kind; float hp, maxhp; bool alive, open; int axis, cont; float fuel; int light; } Build;   // fuel: generator seconds left; light: a lamp's
static Build builds[MAX_BUILD]; static int nBuild;
// a built piece turned off the world axes keeps its box unrotated in mn/mx and its yaw in axis as 1000 + degrees
static float buildYaw(const Build *b) { return b->axis >= 1000 ? (b->axis - 1000) * DEG2RAD : 0; }
static Vector3 buildC(const Build *b) { return V3((b->mn.x + b->mx.x) / 2, b->mn.y, (b->mn.z + b->mx.z) / 2); }
static int baseShrine = -1;   // the player's kamidana: wards only work within BASE_R of it
typedef struct { Vector3 pos; int type, amount; bool on; } Item;
static Item items[MAX_ITEM]; static int nItem;
typedef struct { Vector3 pos; float yaw, hp, maxhp, spd, t, atkCd, wind, hurt, deadT, stuckT, lastD, groanT, twT, sideT; float tw[6]; int type, state; Vector3 tgt; bool on; float revealT; bool phantom;
    Vector3 kb, lastKnown; float stun, losT, seeT, scream, losCheck, lunge, flinch; int var; bool hanging, seen; float calm, chaseT, dashT; } Cr;
enum { CS_WANDER, CS_CHASE, CS_DEAD };
static Cr crs[MAX_CR]; static int nCr;
// ---- gore (0.9.7): severed parts, wounds, death falls. Kept beside crs[] (not in it) so saves stay as they were; all cosmetic.
enum { GB_HEAD = 1, GB_ARM0 = 2, GB_ARM1 = 4, GB_LEG0 = 8, GB_LEG1 = 16 };
typedef struct { float a, h, s; } Wound;   // a: angle round the body (local), h: height, s: size
typedef struct { int lost, pend; float severT[5]; Wound w[8]; int nw; int dStyle; float dSide; float twK; } Gore;
static Gore gore[MAX_CR], goreNone;
static Gore *goreOf(const Cr *c) { long i = c - crs; return i >= 0 && i < MAX_CR ? &gore[i] : &goreNone; }
static struct { int weapon; bool head, gun; } goreCtx = {-1, false, false};   // set by the hit code just before impactFX
#define MAX_GIB 40
typedef struct { int a; Matrix R; Vector3 pos, vel, axis; float ang, angV, life; Color tint; bool rest; } Gib;
static Gib gibs[MAX_GIB]; static int gibI; static Vector3 gCrVel;
static int goreBitIdx(int b) { return b == GB_HEAD ? 0 : b == GB_ARM0 ? 1 : b == GB_ARM1 ? 2 : b == GB_LEG0 ? 3 : 4; }
static void goreSever(int ci, int bit) { Gore *g = &gore[ci]; if (g->lost & bit) return; g->lost |= bit; g->pend |= bit; g->severT[goreBitIdx(bit)] = 0.0001f; }
typedef struct { Vector3 pos, vel; float life, size, floor; int t; Color tint; } Part;
#define MAX_SPLAT 120
typedef struct { Vector3 p; float r, life; } Splat;
static Splat splats[MAX_SPLAT]; static int splatI;
static Part parts[MAX_PART];
static Vector3 ash[MAX_ASH];
static Vector3 phonePos, stationCenter;
#define MAX_WARD 64
#define MAX_SCREEN 180
typedef struct { Vector3 pos; float r, life; int kind; bool on; } Ward;   // kind 0 salt circle, 1 shimenawa, 2 shrine
static Ward wards[MAX_WARD]; static int nWard;
#define MAX_WBED 4096
static Vector3 wBedMn[MAX_WBED], wBedMx[MAX_WBED]; static int nWBed;   // 0.9.13: the beds and futons the town was built with (world boxes): you can sleep in them
#define MAX_FIRE 24
#define MAX_TV 700
typedef struct { Vector3 pos; float life; int light; bool on; } Fire;
static Fire fires[MAX_FIRE]; static int nFire;
typedef struct { Vector3 pos; float ang; } TV;
static TV tvs[MAX_TV]; static int nTV;
typedef struct { Vector3 c; float w, h, ang; int light; bool kiosk; } Screen;
static Screen screens[MAX_SCREEN]; static int nScreen;
static void addWard(Vector3 p, float r, float life, int kind) {
    int slot = -1;
    for (int i = 0; i < nWard; i++) if (!wards[i].on) { slot = i; break; }
    if (slot < 0) { if (nWard >= MAX_WARD) return; slot = nWard++; }
    wards[slot] = (Ward){p, r, life, kind, true};
}

typedef struct {
    Vector3 pos; float vy; bool ground;
    float yaw, pitch, tyaw, tpitch;
    float hp, stam, food, water, batt; bool flash, exhausted;
    Slot hands, back, wear[4], sl[6 + 18]; int quick[6]; int weapon; int mag;   // weapon: 0 melee/fists, 1 revolver (derived from hands)
    int wounds; float bleedAcc, painT, regenT; float sk[6];               // bleeding wounds, skill XP
    bool invOpen; int openC; float searchT; int searchC; int dragFrom; Slot drag;
    float swingDur, swingHitAt, hitStopT, punch, roll, hitFlash; int swingKind;
    float swingT, swingCd; bool hitDone; float reloadT, shootCd, kick, muzzle;
    float climbT, climbDur; Vector3 climbFrom, climbTo; int climbKind;
    float bob, stepAcc, hurtT, shake;
    bool build; int buildKind;
    int kills; float time;
    float sanity, warmth, rest, boredom, peaceT, lowT, corrupt, involT, watchT; int stage, watchKind; bool sleeping, turned, roof, nearFire;
    float tod; int day;                                   // time of day in hours (0-24), day counter
    float sick, infect, woundT, vomitT, fracT; int fracture;   // food poisoning 0-100, wound infection 0-100, fracture 0 none 1 broken 2 splinted
    int trS, trW; bool mapOpen; float saveT;              // chosen strength / weakness trait
    bool blocking; float blockT, blockK, landK, eyeK, swayX, swayY, sprintK, readFlip;   // guard, animation springs
    float wet, sprayT, umbK; int magP, magS; bool umbOpen;   // soaked by rain 0-100, extinguisher spray, umbrella open; pistol / shotgun rounds loaded
} Player;
static Player pl;
static Camera3D cam;
static int state = ST_MENU, settingsBack = ST_MENU;
static bool gameActive = false;
static float evacT = -1; static bool evacOn = false;
static char msg[128]; static float msgT;
static char prompt[96];
static unsigned int worldSeed;
static float gLockShare = 0.25f, gBasementK = 1.0f, gBodyK = 1.0f, gRainK = 1.0f;   // town rules a map mod can change (Mod Maker, Map tab): share of shut doors locked, basements, bodies, rain

// ============================================================ audio
#define SR 22050
static Sound sJingle;
static Sound sImpact, sSplat, sBone, sStinger, sBreath, sScream, sScare[3], sBreathNear;   // sScare: jump-scare stabs (0.9.7)
static Sound sStep, sSwing, sHit, sClang, sGlass, sShot, sClick, sHurt, sScreech, sGroan[2], sStatic, sDrone, sHeart, sPick, sWood, sPlace, sPhone, sReload, sTick;
static Sound sCock, sCylOpen, sCylClose, sEject, sShell, sLoader, sSpin, sBlade, sJump, sLand, sEat, sDrink, sPill, sBandage, sCloth, sPaper, sRummage, sSigh, sTV, sTape;
static Sound groanPool[8];
static Sound sPistol, sShotgun, sRain, sGen, sCrack, sFireW, sSpray, sUmb, sThrow, sCrV[8];   // 0.9.1: guns, weather, generator, throwables, creature voices (types 10-17)
static bool audioOk = false;
static Sound mkS(float *b, int n) {
    short *d = MemAlloc(n * 2);
    for (int i = 0; i < n; i++) d[i] = (short)(clampf(b[i], -1, 1) * 30000);
    Wave w = {(unsigned int)n, SR, 16, 1, d};
    Sound s = LoadSoundFromWave(w);
    UnloadWave(w);
    return s;
}
static bool sfxExport = false;   // KIRI_EXPORTSFX: write every generated effect to Data/Sfx as a WAV the first time it is made
static Sound mkSN(const char *nm, float *b, int n) {   // an effect is read from Data/Sfx/<nm>.wav when that file is there (edit or replace it to change the sound); otherwise it is synthesised
    char rel[96]; snprintf(rel, sizeof rel, "Data/Sfx/%s.wav", nm);
    if (FileExists(P(rel))) { Sound s = LoadSound(P(rel)); if (s.frameCount > 0) return s; }
    short *d = MemAlloc(n * 2);
    for (int i = 0; i < n; i++) d[i] = (short)(clampf(b[i], -1, 1) * 30000);
    Wave w = {(unsigned int)n, SR, 16, 1, d};
    if (sfxExport) { if (!DirectoryExists(P("Data/Sfx"))) MakeDirectory(P("Data/Sfx")); ExportWave(w, P(rel)); }
    Sound s = LoadSoundFromWave(w);
    UnloadWave(w);
    return s;
}
static Sound mkSNi(const char *base, int i, float *b, int n) { char nm[64]; snprintf(nm, sizeof nm, "%s%d", base, i); return mkSN(nm, b, n); }
static float nz(void) { return fr(-1, 1); }
static void genSounds(void) {
    sfxExport = getenv("KIRI_EXPORTSFX") != NULL;
    if (!IsAudioDeviceReady() && !sfxExport) return;
    int N = SR * 6; float *b = MemAlloc(N * sizeof(float)); float lp, lp2; int n;
#define T ((float)i / SR)
    n = SR / 8; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.08f; b[i] = lp * 3.0f * expf(-T * 40); } sStep = mkSN("sStep", b, n);
    n = SR / 4; lp = 0; for (int i = 0; i < n; i++) { float f = 0.05f + 0.25f * sinf(T / 0.25f * PI); lp += (nz() - lp) * f; b[i] = lp * 0.9f * sinf(T / 0.25f * PI); } sSwing = mkSN("sSwing", b, n);
    n = SR / 4; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.1f; b[i] = (lp * 2.0f + sinf(T * 2 * PI * 70) * 0.8f) * expf(-T * 18); } sHit = mkSN("sHit", b, n);
    n = SR / 2; for (int i = 0; i < n; i++) b[i] = (sinf(T * 2 * PI * 820) * 0.4f + sinf(T * 2 * PI * 1370) * 0.3f + sinf(T * 2 * PI * 2210) * 0.2f + nz() * 0.3f * expf(-T * 60)) * expf(-T * 9); sClang = mkSN("sClang", b, n);
    n = SR * 7 / 10; lp = 0; for (int i = 0; i < n; i++) { float hp = nz(); lp += (hp - lp) * 0.3f; float tink = 0; for (int k = 0; k < 6; k++) tink += sinf(T * 2 * PI * (2500 + k * 731)) * expf(-(T - k * 0.07f) * 25) * (T > k * 0.07f); b[i] = (hp - lp) * 1.4f * expf(-T * 10) + tink * 0.12f; } sGlass = mkSN("sGlass", b, n);
    n = SR * 7 / 10; lp = 0; lp2 = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.35f; lp2 += (lp - lp2) * 0.05f; b[i] = (lp * 1.8f * expf(-T * 22) + lp2 * 4 * expf(-T * 6) + sinf(T * 2 * PI * 60) * expf(-T * 12)); } sShot = mkSN("sShot", b, n);
    n = SR / 20; for (int i = 0; i < n; i++) b[i] = nz() * expf(-T * 120) * 0.8f; sClick = mkSN("sClick", b, n);
    n = SR / 14; for (int i = 0; i < n; i++) b[i] = (sinf(T * 2 * PI * 2900) * 0.55f + sinf(T * 2 * PI * 4300) * 0.25f + nz() * 0.15f) * expf(-T * 70); sTick = mkSN("sTick", b, n);
    n = SR * 4 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.15f; b[i] = (lp * 1.5f + sinf(T * 2 * PI * (220 - T * 200)) * 0.6f) * expf(-T * 8); } sHurt = mkSN("sHurt", b, n);
    n = SR * 9 / 10; lp = 0; for (int i = 0; i < n; i++) { float f = 900 + 500 * sinf(T * 23) + 300 * nz(); float s = sinf(T * 2 * PI * f * (1 + 0.3f * sinf(T * 51))); lp += (nz() - lp) * 0.4f; b[i] = (s * 0.5f + lp * 0.6f) * sinf(fminf(T / 0.9f, 1) * PI) * 0.9f; } sScreech = mkSN("sScreech", b, n);
    for (int g = 0; g < 2; g++) { n = SR * 3 / 2; lp = 0; float ph = 0; for (int i = 0; i < n; i++) { float f = (g ? 55 : 75) + 18 * sinf(T * (g ? 4.3f : 6.1f)) + 8 * nz(); ph += f / SR; float saw = 2 * (ph - floorf(ph)) - 1; lp += (saw + nz() * 0.6f - lp) * 0.06f; b[i] = lp * 2.2f * sinf(T / 1.5f * PI) * (0.7f + 0.3f * sinf(T * 31)); } sGroan[g] = mkSNi("sGroan", g, b, n); }
    n = SR * 2; lp = 0; for (int i = 0; i < n; i++) { float x = nz(); lp += (x - lp) * 0.5f; float crackle = (hash2(i / 40, 0, 3) > 0.92f) ? nz() : 0; b[i] = ((x - lp) * 0.6f + crackle * 0.5f) * (0.8f + 0.2f * sinf(T * 2 * PI * 50)); } sStatic = mkSN("sStatic", b, n);
    n = SR * 6; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.01f; float hum = sinf(T * 2 * PI * 31) * 0.22f + sinf(T * 2 * PI * 46.5f) * 0.06f; /* a deep room tone: no beating, no buzz */ float env = fminf(fminf(T, 6 - T) / 0.4f, 1); b[i] = (hum * (0.6f + 0.4f * sinf(T * 1.05f)) + lp * 3) * env * 0.7f; } sDrone = mkSN("sDrone", b, n);
    n = SR * 7 / 10; for (int i = 0; i < n; i++) { float a = expf(-T * 30) * sinf(T * 2 * PI * 48); float t2 = T - 0.2f; float c = t2 > 0 ? expf(-t2 * 30) * sinf(t2 * 2 * PI * 44) : 0; b[i] = (a + c * 0.8f) * 1.2f; } sHeart = mkSN("sHeart", b, n);
    n = SR / 7; for (int i = 0; i < n; i++) { float f = T < 0.06f ? 880 : 1320; b[i] = (sinf(T * 2 * PI * f) > 0 ? 0.25f : -0.25f) * expf(-T * 12); } sPick = mkSN("sPick", b, n);
    n = SR * 4 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.25f; float crack = (hash2(i / 200, 1, 9) > 0.7f) ? nz() : 0; b[i] = (lp * 1.5f + crack * 0.7f + sinf(T * 2 * PI * 140) * 0.5f) * expf(-T * 12); } sWood = mkSN("sWood", b, n);
    n = SR * 6 / 10; for (int i = 0; i < n; i++) { float tt = fmodf(T, 0.2f); b[i] = (sinf(tt * 2 * PI * 320) * 0.6f + nz() * 0.4f) * expf(-tt * 40); } sPlace = mkSN("sPlace", b, n);
    n = SR * 2; for (int i = 0; i < n; i++) { float on = fmodf(T, 1.0f) < 0.6f && fmodf(T * 20, 1) < 0.5f; b[i] = on * (sinf(T * 2 * PI * 1300) * 0.3f + sinf(T * 2 * PI * 1700) * 0.3f); } sPhone = mkSN("sPhone", b, n);
    n = SR * 8 / 10; for (int i = 0; i < n; i++) { float tt = T < 0.4f ? T : T - 0.4f; b[i] = nz() * expf(-tt * 70) * 0.7f + sinf(tt * 2 * PI * 1900) * expf(-tt * 50) * 0.3f; } sReload = mkSN("sReload", b, n);
    n = SR / 14; for (int i = 0; i < n; i++) b[i] = sinf(T * 2 * PI * (1200 + T * 6000)) * 0.25f * expf(-T * 30); aBlip = mkSN("aBlip", b, n); aBlipOk = true; aMakeErr();
    // impact: low body thud with a dropping pitch, a crunch, and a short noise burst
    n = SR * 45 / 100; lp = 0; { float ph = 0; for (int i = 0; i < n; i++) { float f = 95 * expf(-T * 9) + 38; ph += f / SR; lp += (nz() - lp) * 0.18f;
        float crunch = (hash2(i / 90, 7, 3) > 0.55f ? nz() : 0) * expf(-T * 22);
        float sub = sinf(T * 2 * PI * (48 + 30 * expf(-T * 14))) * expf(-T * 5) * 1.3f;
        b[i] = (sinf(ph * 2 * PI) * 1.2f * expf(-T * 7) + lp * 2.6f * expf(-T * 24) + crunch * 0.9f + sub); } } sImpact = mkSN("sImpact", b, n);
    n = SR * 35 / 100; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.35f; float am = 0.5f + 0.5f * sinf(T * 2 * PI * (60 + 140 * T)); b[i] = lp * 1.6f * am * expf(-T * 11); } sSplat = mkSN("sSplat", b, n);
    n = SR * 4 / 10; lp = 0; for (int i = 0; i < n; i++) { float snap = T < 0.012f ? nz() * 1.2f : 0; lp += (nz() - lp) * 0.12f; b[i] = snap + sinf(T * 2 * PI * 70) * expf(-T * 14) * 0.9f + lp * 1.4f * expf(-T * 18) + (hash2(i / 60, 9, 1) > 0.7f ? nz() * 0.5f * expf(-T * 10) : 0); } sBone = mkSN("sBone", b, n);
    n = SR * 18 / 10; { float p1 = 0, p2 = 0, p3 = 0; lp = 0; for (int i = 0; i < n; i++) { float rise = 1 + T * 0.35f; p1 += 233 * rise / SR; p2 += 247 * rise / SR; p3 += 349 * rise / SR;
        float saw = (2 * (p1 - floorf(p1)) - 1) + (2 * (p2 - floorf(p2)) - 1) * 0.8f + (2 * (p3 - floorf(p3)) - 1) * 0.6f; lp += (saw * 0.4f + nz() * 0.5f - lp) * 0.2f;
        b[i] = lp * fminf(T * 8, 1) * expf(-fmaxf(T - 0.9f, 0) * 3) * 1.3f; } } sStinger = mkSN("sStinger", b, n);
    for (int v = 0; v < 3; v++) {   // jump scares: a slam of low brass and screeching strings, all at once, ringing out
        n = SR * 26 / 10; static const float cl[3][5] = {{55, 58.3f, 82.4f, 1661, 1760}, {49, 51.9f, 73.4f, 1480, 1568}, {61.7f, 65.4f, 92.5f, 1865, 1976}};
        float ph[5] = {0}; lp = 0; float lp2 = 0, rv[2205] = {0};
        for (int i = 0; i < n; i++) { float a = 0; for (int k = 0; k < 5; k++) { float vib = k >= 3 ? 1 + 0.012f * sinf(T * 2 * PI * (6.5f + k)) : 1; ph[k] += cl[v][k] * vib / SR; float saw = 2 * (ph[k] - floorf(ph[k])) - 1; a += saw * (k < 3 ? 0.55f : 0.32f); }
            lp += (a - lp) * 0.32f; lp2 += (nz() - lp2) * 0.5f;
            float hit = (T < 0.09f ? nz() * (1 - T / 0.09f) * 1.4f : 0) + sinf(T * 2 * PI * (42 + 60 * expf(-T * 18))) * expf(-T * 3.5f) * 1.5f;
            float env = fminf(T * 160, 1) * (T < 0.45f ? 1 : expf(-(T - 0.45f) * 2.2f));
            float x = lp * env * 1.1f + hit + lp2 * 0.25f * expf(-T * 6);
            float r = rv[i % 2205]; rv[i % 2205] = x * 0.5f + r * 0.55f; b[i] = tanhf((x + r * 0.6f) * 1.2f); }
        sScare[v] = mkSNi("sScare", v, b, n); }
    n = SR * 3; lp = 0; for (int i = 0; i < n; i++) { float cyc = fmodf(T, 1.5f); float env = cyc < 0.7f ? sinf(cyc / 0.7f * PI) : sinf((cyc - 0.7f) / 0.8f * PI) * 0.6f; float rasp = 0.6f + 0.4f * sinf(T * 2 * PI * 38) * sinf(T * 2 * PI * 3); lp += (nz() - lp) * 0.09f; b[i] = lp * 3.4f * env * env * rasp; } sBreathNear = mkSN("sBreathNear", b, n);   // breathing, wet and close: something right behind you
    n = SR * 2; lp = 0; for (int i = 0; i < n; i++) { float cyc = fmodf(T, 1.0f); float env = cyc < 0.45f ? sinf(cyc / 0.45f * PI) : sinf((cyc - 0.45f) / 0.55f * PI) * 0.7f; lp += (nz() - lp) * 0.06f; b[i] = lp * 3.0f * env; } sBreath = mkSN("sBreath", b, n);
    n = SR * 16 / 10; { float ph = 0; lp = 0; for (int i = 0; i < n; i++) { float f = 520 + 300 * sinf(T * 37) + 180 * nz(); ph += f / SR; float sq = sinf(ph * 2 * PI) > 0 ? 1 : -1; lp += (sq * 0.6f + nz() * 0.6f - lp) * 0.45f; b[i] = lp * sinf(fminf(T / 1.6f, 1) * PI) * 0.95f; } } sScream = mkSN("sScream", b, n);
    {   // public-broadcast jingle: cheerful arpeggio on a worn tape (wow/flutter + bitcrush)
        float notes[8] = {523.25f, 659.25f, 783.99f, 1046.5f, 987.77f, 783.99f, 659.25f, 783.99f};
        n = SR * 3; float ph = 0, ph2 = 0;
        for (int i = 0; i < n; i++) {
            int k = (int)(T / 0.3f); if (k > 7) k = 7;
            float tn = T - k * 0.3f, wob = 1 + 0.012f * sinf(T * 2 * PI * 0.8f) + 0.004f * sinf(T * 2 * PI * 7);
            ph += notes[k] * wob / SR; ph2 += notes[k] * 0.5f * wob / SR;
            float tone = sinf(ph * 2 * PI) * 0.5f + (sinf(ph2 * 2 * PI) > 0 ? 0.12f : -0.12f) + sinf(ph * 4 * PI) * 0.1f;
            float env = expf(-tn * 3.5f) * (k == 7 ? expf(-tn * 1.5f) : 1);
            float v = tone * env * 0.6f + nz() * 0.02f;
            b[i] = floorf(v * 24) / 24;
        }
        sJingle = mkSN("sJingle", b, n);
    }
    // ---- revolver mechanics: small, bright metal clicks with a short ring
#define RING(f, k) (sinf(T * 2 * PI * (f)) * expf(-T * (k)))
    n = SR * 18 / 100; for (int i = 0; i < n; i++) { float t2 = T - 0.07f; b[i] = nz() * expf(-T * 260) * 0.8f + RING(3100, 60) * 0.25f + (t2 > 0 ? nz() * expf(-t2 * 300) * 0.9f + sinf(t2 * 2 * PI * 2400) * expf(-t2 * 70) * 0.3f : 0); } sCock = mkSN("sCock", b, n);   // hammer: two-stage ratchet
    n = SR * 22 / 100; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.5f; b[i] = (nz() - lp) * 0.5f * sinf(fminf(T / 0.12f, 1) * PI) + (T > 0.12f ? nz() * expf(-(T - 0.12f) * 200) * 0.7f : 0) + RING(1750, 30) * 0.12f; } sCylOpen = mkSN("sCylOpen", b, n);   // crane slides out, stops with a tick
    n = SR * 25 / 100; for (int i = 0; i < n; i++) b[i] = nz() * expf(-T * 160) * 1.0f + RING(1250, 26) * 0.35f + RING(2630, 40) * 0.2f + sinf(T * 2 * PI * 180) * expf(-T * 40) * 0.4f; sCylClose = mkSN("sCylClose", b, n);   // snapped shut
    n = SR * 35 / 100; for (int i = 0; i < n; i++) { float v = sinf(T * 2 * PI * 140) * expf(-T * 50) * 0.5f; for (int k = 0; k < 6; k++) { float tk = T - 0.03f - k * 0.022f; if (tk > 0) v += sinf(tk * 2 * PI * (3900 + k * 420)) * expf(-tk * 55) * 0.16f; } b[i] = v; } sEject = mkSN("sEject", b, n);   // rod punched, empties rattle out
    n = SR * 6 / 10; for (int i = 0; i < n; i++) { float v = 0; const float bt[4] = {0, 0.16f, 0.27f, 0.34f}; for (int k = 0; k < 4; k++) { float tk = T - bt[k]; if (tk > 0) v += (sinf(tk * 2 * PI * 5200) * 0.6f + sinf(tk * 2 * PI * 7300) * 0.4f) * expf(-tk * 45) * (0.5f - k * 0.1f); } b[i] = v; } sShell = mkSN("sShell", b, n);   // brass bouncing on the ground
    n = SR * 3 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.3f; b[i] = lp * 0.6f * (T < 0.12f ? T / 0.12f : expf(-(T - 0.12f) * 40)) + (T > 0.13f ? (nz() * expf(-(T - 0.13f) * 220) * 0.8f + sinf((T - 0.13f) * 2 * PI * 900) * expf(-(T - 0.13f) * 40) * 0.3f) : 0); } sLoader = mkSN("sLoader", b, n);   // rounds slide into the chambers
    n = SR * 9 / 10; for (int i = 0; i < n; i++) { float rate = 26 * expf(-T * 2.2f) + 3, ph = (26 / 2.2f) * (1 - expf(-T * 2.2f)) + 3 * T; float c = fmodf(ph, 1.0f); (void)rate; b[i] = (c < 0.08f ? nz() * 0.55f * expf(-c * 60) : 0) * expf(-T * 1.6f) + RING(2200, 3) * 0.04f; } sSpin = mkSN("sSpin", b, n);   // ratchet clicks slowing down
    n = SR * 7 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.6f; b[i] = (nz() - lp) * 0.35f * sinf(fminf(T / 0.25f, 1) * PI) + (RING(3300, 5) * 0.18f + RING(4870, 7) * 0.1f + RING(6400, 9) * 0.06f) * fminf(T * 30, 1); } sBlade = mkSN("sBlade", b, n);   // steel sliding, ringing
    // ---- body
    n = SR * 2 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.12f; b[i] = lp * 2.2f * sinf(fminf(T / 0.2f, 1) * PI); } sJump = mkSN("sJump", b, n);
    n = SR * 3 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.1f; b[i] = (lp * 3.0f + sinf(T * 2 * PI * (70 - T * 60)) * 0.9f) * expf(-T * 16); } sLand = mkSN("sLand", b, n);
    n = SR * 9 / 10; lp = 0; for (int i = 0; i < n; i++) { float c = fmodf(T, 0.3f); lp += (nz() - lp) * 0.45f; float cr = hash2(i / 50, 4, 2) > 0.6f ? nz() : 0; b[i] = (lp * 0.6f + cr * 0.7f) * expf(-c * 14) * (c < 0.18f); } sEat = mkSN("sEat", b, n);   // three bites
    n = SR * 9 / 10; for (int i = 0; i < n; i++) { float c = fmodf(T, 0.3f); float f = 260 + 500 * c; b[i] = sinf(c * 2 * PI * f) * expf(-c * 16) * 0.7f * (c < 0.2f); } sDrink = mkSN("sDrink", b, n);   // three gulps
    n = SR * 5 / 10; for (int i = 0; i < n; i++) { float v = 0; for (int k = 0; k < 7; k++) { float tk = T - k * 0.035f - (k > 3 ? 0.08f : 0); if (tk > 0) v += sinf(tk * 2 * PI * (2600 + k * 530)) * expf(-tk * 80) * 0.18f; } float tg = T - 0.38f; b[i] = v + (tg > 0 ? sinf(tg * 2 * PI * 300) * expf(-tg * 30) * 0.5f : 0); } sPill = mkSN("sPill", b, n);   // pills rattle, a swallow
    n = SR * 7 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.7f; float cr = hash2(i / 25, 6, 1) > 0.5f ? 1 : 0.3f; b[i] = (nz() - lp) * 0.6f * cr * sinf(fminf(T / 0.7f, 1) * PI); } sBandage = mkSN("sBandage", b, n);   // cloth tearing, wrapping
    n = SR * 25 / 100; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.2f; b[i] = lp * 1.8f * sinf(fminf(T / 0.25f, 1) * PI) * (0.7f + 0.3f * sinf(T * 90)); } sCloth = mkSN("sCloth", b, n);   // bag / jacket rustle
    n = SR * 3 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.75f; b[i] = (nz() - lp) * 0.7f * sinf(fminf(T / 0.3f, 1) * PI) * (hash2(i / 300, 2, 8) > 0.3f ? 1 : 0.4f); } sPaper = mkSN("sPaper", b, n);   // paper unfolding, a page turning
    n = SR * 45 / 100; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.35f; float k = hash2(i / 400, 5, 5); b[i] = (lp * 1.2f + (k > 0.75f ? nz() * 0.4f : 0)) * sinf(fminf(T / 0.45f, 1) * PI) * (0.5f + 0.5f * sinf(T * 37)); } sRummage = mkSN("sRummage", b, n);   // hands through drawers
    n = SR * 12 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.05f; b[i] = lp * 2.6f * sinf(fminf(T / 1.2f, 1) * PI) * (T < 0.3f ? T / 0.3f : 1); } sSigh = mkSN("sSigh", b, n);
    n = SR * 4; lp = 0; for (int i = 0; i < n; i++) { float x = nz(); lp += (x - lp) * 0.5f; b[i] = ((x - lp) * 0.3f + sinf(T * 2 * PI * 15734 * 0.25f) * 0.03f + sinf(T * 2 * PI * 60) * 0.06f) * fminf(fminf(T, 4 - T) * 8, 1); } sTV = mkSN("sTV", b, n);   // CRT hiss and hum
    n = SR * 8 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.2f; float cl = T < 0.02f ? nz() : 0; b[i] = cl * 0.8f + (sinf(T * 2 * PI * (90 + 40 * fminf(T * 3, 1))) * 0.3f + lp * 0.3f) * fminf(T * 4, 1) * expf(-fmaxf(T - 0.5f, 0) * 8); } sTape = mkSN("sTape", b, n);   // cassette in, motor spins up
    // ---- 0.9.1: pistol, shotgun, rain, generator, throwables, extinguisher, umbrella
    n = SR * 45 / 100; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.45f; b[i] = lp * 1.6f * expf(-T * 30) + nz() * 0.5f * expf(-T * 90) + sinf(T * 2 * PI * 90) * 0.6f * expf(-T * 20); } sPistol = mkSN("sPistol", b, n);
    n = SR * 12 / 10; lp = 0; lp2 = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.3f; lp2 += (lp - lp2) * 0.04f; b[i] = lp * 2.0f * expf(-T * 14) + lp2 * 6 * expf(-T * 3.5f) + sinf(T * 2 * PI * (50 - T * 20)) * 1.2f * expf(-T * 6); } sShotgun = mkSN("sShotgun", b, n);
    n = SR * 4; lp = 0; lp2 = 0; for (int i = 0; i < n; i++) { float x = nz(); lp += (x - lp) * 0.22f; lp2 += (lp - lp2) * 0.5f; float drop = 0; float c = fmodf(T * 37.0f + hash2(i / 900, 3, 3) * 0.5f, 1); if (c < 0.02f) drop = nz() * 0.6f;
        float edge = fminf(fminf(T, 4 - T) / 0.05f, 1); b[i] = ((lp - lp2) * 1.1f + lp2 * 0.25f + drop) * edge * 0.8f; } sRain = mkSN("sRain", b, n);
    n = SR * 2; lp = 0; for (int i = 0; i < n; i++) { float ph = fmodf(T * 24, 1); float chug = expf(-ph * 6); lp += (nz() - lp) * 0.08f; float edge = fminf(fminf(T, 2 - T) / 0.03f, 1);
        b[i] = (sinf(T * 2 * PI * 48) * 0.4f * (0.5f + chug) + lp * 1.6f * chug + sinf(T * 2 * PI * 96) * 0.12f) * edge; } sGen = mkSN("sGen", b, n);
    n = SR * 3; for (int i = 0; i < n; i++) { float v = 0; float slot = floorf(T * 14); float tt = T * 14 - slot; if (hash2((int)slot, 9, 2) > 0.25f) v = nz() * expf(-tt * 9) * (0.6f + 0.4f * hash2((int)slot, 4, 4)); b[i] = v * 1.1f; } sCrack = mkSN("sCrack", b, n);
    n = SR * 11 / 10; lp = 0; for (int i = 0; i < n; i++) { float tink = 0; for (int k = 0; k < 4; k++) tink += sinf(T * 2 * PI * (3100 + k * 917)) * expf(-T * 30) * 0.15f; lp += (nz() - lp) * (0.05f + 0.3f * fminf(T * 3, 1)); b[i] = tink + lp * 2.2f * fminf(T * 6, 1) * expf(-fmaxf(T - 0.3f, 0) * 3); } sFireW = mkSN("sFireW", b, n);
    n = SR; lp = 0; for (int i = 0; i < n; i++) { float x = nz(); lp += (x - lp) * 0.6f; float edge = fminf(fminf(T, 1 - T) / 0.04f, 1); b[i] = (x - lp) * 0.9f * edge; } sSpray = mkSN("sSpray", b, n);
    n = SR * 3 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.4f; b[i] = lp * 1.2f * (T < 0.18f ? T / 0.18f : expf(-(T - 0.18f) * 40)) + (T > 0.18f ? nz() * expf(-(T - 0.18f) * 90) * 0.7f : 0); } sUmb = mkSN("sUmb", b, n);
    n = SR * 3 / 10; lp = 0; for (int i = 0; i < n; i++) { float f = 0.05f + 0.35f * sinf(T / 0.3f * PI); lp += (nz() - lp) * f; b[i] = lp * 0.8f * sinf(T / 0.3f * PI); } sThrow = mkSN("sThrow", b, n);
    // ---- creature voices, one per new type
    {   float ph = 0, ph2 = 0;
        // 10 kuchisake: a breathy whisper rising into a giggle
        n = SR * 16 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.3f; float gig = T > 0.7f ? 0.5f + 0.5f * sinf(T * 2 * PI * 7) : 0; ph += (300 + 140 * gig + 30 * sinf(T * 9)) / SR;
            b[i] = (lp * 0.9f * (1 - gig * 0.5f) + sinf(ph * 2 * PI) * 0.35f * gig * (0.6f + 0.4f * nz())) * sinf(fminf(T / 1.6f, 1) * PI); } sCrV[0] = mkSNi("sCrV", 0, b, n);
        // 11 crawler: dry knuckle clicks and a scrape
        n = SR * 12 / 10; lp = 0; for (int i = 0; i < n; i++) { float c = fmodf(T * 11 + 0.3f * sinf(T * 5), 1); lp += (nz() - lp) * 0.2f; b[i] = nz() * expf(-c * 60) * 0.8f + lp * 0.5f * (0.5f + 0.5f * sinf(T * 3)); } sCrV[1] = mkSNi("sCrV", 1, b, n);
        // 12 bloated: wet gurgling bubbles
        n = SR * 15 / 10; ph = 0; lp = 0; for (int i = 0; i < n; i++) { float bub = fmodf(T * 6.5f + hash2((int)(T * 6.5f), 2, 7), 1); ph += (70 + 220 * bub * expf(-bub * 4)) / SR; lp += (nz() - lp) * 0.04f;
            b[i] = (sinf(ph * 2 * PI) * expf(-bub * 5) * 0.8f + lp * 2.2f) * sinf(fminf(T / 1.5f, 1) * PI); } sCrV[2] = mkSNi("sCrV", 2, b, n);
        // 13 tsuchigumo: fast chitter over a hiss
        n = SR * 13 / 10; lp = 0; for (int i = 0; i < n; i++) { float c = fmodf(T * 34, 1); lp += (nz() - lp) * 0.7f; b[i] = (sinf(T * 2 * PI * (2600 + 400 * sinf(T * 13))) * expf(-c * 25) * 0.5f + (nz() - lp) * 0.35f) * sinf(fminf(T / 1.3f, 1) * PI); } sCrV[3] = mkSNi("sCrV", 3, b, n);
        // 14 nurse: a hummed lullaby, detuned, under static
        n = SR * 2; ph = ph2 = 0; for (int i = 0; i < n; i++) { const float nt[4] = {392, 349.2f, 329.6f, 293.7f}; int k = (int)(T / 0.5f) & 3; ph += nt[k] * (1 + 0.01f * sinf(T * 5)) / SR; ph2 += nt[k] * 1.012f / SR;
            b[i] = (sinf(ph * 2 * PI) * 0.35f + sinf(ph2 * 2 * PI) * 0.25f + nz() * 0.08f) * (0.6f + 0.4f * sinf(T * 2 * PI * 2)) * sinf(fminf(T / 2, 1) * PI); } sCrV[4] = mkSNi("sCrV", 4, b, n);
        // 15 riot: a growl through a visor and a dead radio's squelch
        n = SR * 14 / 10; ph = 0; lp = 0; for (int i = 0; i < n; i++) { ph += (85 + 15 * nz()) / SR; float sq = 2 * (ph - floorf(ph)) - 1; lp += (sq - lp) * 0.15f; float squelch = (T < 0.08f || (T > 1.2f && T < 1.3f)) ? nz() * 0.6f : 0;
            b[i] = (lp * 1.1f + squelch) * sinf(fminf(T / 1.4f, 1) * PI); } sCrV[5] = mkSNi("sCrV", 5, b, n);
        // 16 gaki: a thin, starving whine
        n = SR * 17 / 10; ph = 0; for (int i = 0; i < n; i++) { ph += (620 - 180 * T / 1.7f + 25 * sinf(T * 31)) / SR; b[i] = (sinf(ph * 2 * PI) * 0.4f + sinf(ph * 4 * PI) * 0.15f + nz() * 0.06f) * sinf(fminf(T / 1.7f, 1) * PI); } sCrV[6] = mkSNi("sCrV", 6, b, n);
        // 17 burned: a hoarse rasp with crackling skin
        n = SR * 15 / 10; lp = 0; for (int i = 0; i < n; i++) { lp += (nz() - lp) * 0.25f; float cr = hash2(i / 30, 8, 8) > 0.9f ? nz() * 0.8f : 0; float br = 0.5f + 0.5f * sinf(T * 2 * PI * 0.9f);
            b[i] = (lp * 1.4f * br + cr) * sinf(fminf(T / 1.5f, 1) * PI); } sCrV[7] = mkSNi("sCrV", 7, b, n);
        // the low-pass "lp" smoothing used above already keeps these from clicking at the edges
    }
#undef RING
#undef T
    MemFree(b);
    for (int i = 0; i < 8; i++) groanPool[i] = LoadSoundAlias(sGroan[i & 1]);
    SetSoundVolume(sStatic, 0); SetSoundVolume(sDrone, 0.35f);
    audioOk = true;
}
static void play(Sound s, float vol) { if (!audioOk) return; SetSoundVolume(s, vol * gs.sfx); SetSoundPitch(s, fr(0.92f, 1.08f)); PlaySound(s); }
static void playAt(Sound s, Vector3 p, float range, float vol) {
    float d = Vector3Distance(p, pl.pos);
    if (d > range) return;
    play(s, vol * powf(1 - d / range, 1.4f));
}

// ============================================================ generation helpers
static int addLight(Vector3 p, Vector3 col, float range, int mode) {
    if (nLight >= MAX_LIGHT) return -1;
    lights[nLight] = (Light){xfP(curXf, p), col, range, 1, fr(0, 100), mode};
    return nLight++;
}
#include "zk_cont.h"
static int addLight(Vector3 p, Vector3 col, float range, int mode);
static void addScreen(Vector3 c, float w, float h, float ang, bool kiosk) {
    if (nScreen >= MAX_SCREEN) return;
    Vector3 out = V3(sinf(ang), 0, cosf(ang));
    int li = fr(0, 1) < 0.15f ? -1 : addLight(Vector3Add(c, Vector3Scale(out, 1.5f)), V3(0.35f, 0.85f, 0.9f), kiosk ? 5 : 11, ri(3) == 0 ? 1 : 0);
    screens[nScreen++] = (Screen){xfP(curXf, c), w, h, ang + xfYaw(curXf), li, kiosk};
}
static int randomLoot(int kind) {   // kind 0 house 1 apartment 2 shop 3 konbini
    float r = fr(0, 1);
    if (kind == 3) return r < 0.32f ? IT_FOOD : r < 0.64f ? IT_DRINK : r < 0.72f ? IT_BATTERY : r < 0.78f ? IT_SALT : r < 0.84f ? IT_BANDAGE : r < 0.92f ? IT_RAMEN : IT_MANGA;
    if (kind == 2) return r < 0.3f ? IT_FOOD : r < 0.55f ? IT_DRINK : r < 0.72f ? IT_BATTERY : r < 0.92f ? IT_PLANKS : IT_SALT;
    if (kind == 7) return r < 0.45f ? IT_OFUDA : r < 0.75f ? IT_SALT : r < 0.9f ? IT_ROPE : IT_FOOD;
    return r < 0.20f ? IT_FOOD : r < 0.36f ? IT_DRINK : r < 0.48f ? IT_BANDAGE : r < 0.57f ? IT_BATTERY : r < 0.70f ? IT_PLANKS : r < 0.76f ? IT_OFUDA : r < 0.80f ? IT_SALT : r < 0.88f ? IT_MANGA : r < 0.93f ? IT_VHS : IT_RAMEN;
}
static int lootAmount(int t) { return t == IT_PLANKS ? 2 + ri(3) : t == IT_AMMO ? 2 + ri(2) : t == IT_OFUDA ? 1 + ri(2) : 1; }
static Rectangle subRes[4]; static int nSubRes;   // 0.9.8: the subway stair mouths, kept clear of everything placed later
static bool pointFree(float x, float z, float r, float yTop) {   // (x, z) in the current building frame while generating
    Vector3 W = xfP(curXf, (Vector3){x, 0, z});
    for (int i = 0; i < nSubRes; i++) if (yTop > SIDEH - 0.5f && W.x + r > subRes[i].x && W.x - r < subRes[i].x + subRes[i].width && W.z + r > subRes[i].y && W.z - r < subRes[i].y + subRes[i].height) return false;
    query(W.x - r * 1.5f, W.z - r * 1.5f, W.x + r * 1.5f, W.z + r * 1.5f);
    for (int k = 0; k < qn; k++) {
        Solid *s = &sol[qb[k]];
        if (s->mx.y <= yTop) continue;
        if (s->mn.y >= yTop + 1.8f) continue;   // ceilings / overhangs don't block floor space
        Vector3 L = solL(s, W);
        if (L.x + r > s->mn.x && L.x - r < s->mx.x && L.z + r > s->mn.z && L.z - r < s->mx.z) return false;
    }
    return true;
}

// wall piece on a side of rectangle r
static Rectangle curB; static float curT = 0.3f; static float curFY = SIDEH;
static Vector3 sideMn(int s, float u0, float u1, float y0, float y1, Vector3 *mx, float thinC) {
    Rectangle r = curB; float t = curT; Vector3 mn;
    float a0, a1;
    if (thinC > 0) {   // thin centered piece (glass / door panel)
        if (s == 0) { a0 = r.y + t / 2 - thinC; a1 = r.y + t / 2 + thinC; }
        else if (s == 2) { a0 = r.y + r.height - t / 2 - thinC; a1 = r.y + r.height - t / 2 + thinC; }
        else if (s == 1) { a0 = r.x + r.width - t / 2 - thinC; a1 = r.x + r.width - t / 2 + thinC; }
        else { a0 = r.x + t / 2 - thinC; a1 = r.x + t / 2 + thinC; }
    } else {
        if (s == 0) { a0 = r.y; a1 = r.y + t; }
        else if (s == 2) { a0 = r.y + r.height - t; a1 = r.y + r.height; }
        else if (s == 1) { a0 = r.x + r.width - t; a1 = r.x + r.width; }
        else { a0 = r.x; a1 = r.x + t; }
    }
    if (s == 0 || s == 2) { mn = V3(u0, y0, a0); *mx = V3(u1, y1, a1); }
    else { mn = V3(a0, y0, u0); *mx = V3(a1, y1, u1); }
    return mn;
}
static void wallPiece(int s, float u0, float u1, float y0, float y1, int t, Color c) {
    if (u1 - u0 < 0.01f || y1 - y0 < 0.01f) return;
    Vector3 mx, mn = sideMn(s, u0, u1, y0, y1, &mx, 0);
    if (t >= T_XTILE && t <= T_XBOARDS) { static const int inner[4] = {4, 2, 8, 1};   // an outside finish stays outside: the room side of the wall is painted plaster
        box(t, mn, mx, c, true, ALL & ~inner[s & 3]); box(T_PLASTER, mn, mx, (Color){236, 232, 222, 255}, false, inner[s & 3]); return; }
    box(t, mn, mx, c, true, ALL);
}
static unsigned char opInner[MAX_OPEN];   // 0.9.8: a door leaf in an inner doorway
static void addOpening(int s, float u0, float u1, float y0, float y1, int type, int stt) {
    if (nOps >= MAX_OPEN) return; opInner[nOps] = 0;
    Open *o = &ops[nOps];
    Vector3 mx, mn;
    if (type == OP_WINDOW) mn = sideMn(s, u0, u1, y0, y1, &mx, 0.04f);
    else mn = sideMn(s, u0, u1, y0, y1, &mx, 0);
    o->mn = mn; o->mx = mx; o->type = type; o->axis = (s == 0 || s == 2) ? 1 : 0;
    o->side = (s == 0 || s == 3) ? -1.0f : 1.0f;
    o->state = stt; o->bsid = -1; o->hp = 0; o->sid = -1; o->fy = curFY; o->f = (short)curXf;
    if (type == OP_WINDOW) { o->sid = addSolid(mn, mx); }
    else {   // a door: always a hinged leaf; shut ones block, a quarter of those are locked
        Vector3 dmx, dmn = sideMn(s, u0, u1, y0, y1, &dmx, 0.06f);
        o->mn = dmn; o->mx = dmx; o->sid = addSolid(dmn, dmx); o->hp = 4;
        { int r4 = stt == 1 ? ri(4) : 1; o->locked = stt == 1 && (gLockShare == 0.25f ? r4 == 0 : hash2((int)(o->mn.x * 9), (int)(o->mn.z * 9), 61) < gLockShare); } o->swing = stt == 1 ? 0 : 1; if (stt != 1) sol[o->sid].off = true;
    }
    nOps++;
}

// kinds: 0 house 1 apartment 2 shop 3 konbini 4 koban 5 station 6 eco-tower
static void interiorLoot(Rectangle r, int kind, int count) {
    for (int i = 0; i < count; i++) {
        for (int tries = 0; tries < 12; tries++) {
            float x = fr(r.x + 0.9f, r.x + r.width - 0.9f), z = fr(r.y + 0.9f, r.y + r.height - 0.9f);
            if (!pointFree(x, z, 0.2f, SIDEH + 0.05f)) continue;
            int t = randomLoot(kind);
            addItem(V3(x, SIDEH, z), t, lootAmount(t));
            break;
        }
    }
}
#include "zk_design.h"
static int mapGen = 0;   // bumped whenever the map tables change (Mod Maker): caches built from them start over
#include "zk_world.h"
#include "zk_map.h"
static void shrine(Rectangle lot) {   // roadside hokora with torii and shimenawa; permanent spirit ward
    float cx = lot.x + lot.width / 2, cz = lot.y + lot.height / 2;
    Color red = rgb(190, 50, 35);
    box(T_PLAIN, V3(cx - 1.6f, SIDEH, cz + 1.5f), V3(cx - 1.35f, SIDEH + 3.0f, cz + 1.75f), red, true, ALL);
    box(T_PLAIN, V3(cx + 1.35f, SIDEH, cz + 1.5f), V3(cx + 1.6f, SIDEH + 3.0f, cz + 1.75f), red, true, ALL);
    box(T_PLAIN, V3(cx - 2.1f, SIDEH + 3.0f, cz + 1.45f), V3(cx + 2.1f, SIDEH + 3.25f, cz + 1.8f), rgb(40, 30, 30), false, ALLB);
    box(T_PLAIN, V3(cx - 1.8f, SIDEH + 2.5f, cz + 1.55f), V3(cx + 1.8f, SIDEH + 2.68f, cz + 1.7f), red, false, ALLB);
    box(T_CLOTH, V3(cx - 1.35f, SIDEH + 2.25f, cz + 1.56f), V3(cx + 1.35f, SIDEH + 2.42f, cz + 1.69f), rgb(220, 200, 140), false, ALLB);
    for (int k = -1; k <= 1; k++) box(T_PAPER, V3(cx + k * 0.6f - 0.08f, SIDEH + 1.9f, cz + 1.6f), V3(cx + k * 0.6f + 0.08f, SIDEH + 2.25f, cz + 1.64f), WHITE, false, ALLB);
    box(T_WOOD, V3(cx - 0.7f, SIDEH, cz - 1.3f), V3(cx + 0.7f, SIDEH + 1.4f, cz - 0.2f), rgb(160, 120, 90), true, ALL);
    box(T_ROOF, V3(cx - 0.95f, SIDEH + 1.4f, cz - 1.5f), V3(cx + 0.95f, SIDEH + 1.6f, cz), rgb(120, 110, 100), true, ALL);
    box(T_CONCRETE, V3(cx - 2.2f, SIDEH, cz - 0.9f), V3(cx - 1.8f, SIDEH + 1.2f, cz - 0.5f), WHITE, true, ALL);
    box(T_CONCRETE, V3(cx + 1.8f, SIDEH, cz - 0.9f), V3(cx + 2.2f, SIDEH + 1.2f, cz - 0.5f), WHITE, true, ALL);
    addLight(V3(cx, SIDEH + 1.0f, cz), V3(1.0f, 0.55f, 0.25f), 7, 1);
    addItem(V3(cx - 0.3f, SIDEH, cz), IT_OFUDA, 2);
    if (fr(0, 1) < 0.7f) addItem(V3(cx + 0.4f, SIDEH, cz + 0.3f), IT_SALT, 1);
    if (fr(0, 1) < 0.6f) addItem(V3(cx, SIDEH, cz + 0.8f), IT_ROPE, 1);
    addWard(V3(cx, SIDEH, cz), 5.0f, 0, 2);
}
static void kiosk(float x, float z, float ang) {
    if (!pointFree(x, z, 0.6f, SIDEH + 0.05f)) return;
    box(T_PLAIN, V3(x - 0.35f, SIDEH, z - 0.35f), V3(x + 0.35f, SIDEH + 1.9f, z + 0.35f), rgb(225, 238, 240), true, ALL);
    box(T_GLASS, V3(x - 0.42f, SIDEH + 1.9f, z - 0.42f), V3(x + 0.42f, SIDEH + 2.05f, z + 0.42f), rgb(120, 220, 210), false, ALLB);
    Vector3 out = V3(sinf(ang), 0, cosf(ang));
    addScreen(Vector3Add(V3(x, SIDEH + 1.35f, z), Vector3Scale(out, 0.37f)), 0.55f, 0.42f, ang, true);
}
static void blockWall(Vector3 a, Vector3 b, float h) {   // axis-aligned segment on ground with random gaps
    bool ax = fabsf(b.x - a.x) > fabsf(b.z - a.z);
    float len = ax ? b.x - a.x : b.z - a.z;
    float u = 0;
    while (u < len) {
        float seg = fminf(fr(3, 8), len - u);
        if (fr(0, 1) < 0.8f) {
            if (ax) box(T_BLOCKWALL, V3(a.x + u, SIDEH, a.z - 0.1f), V3(a.x + u + seg, SIDEH + h, a.z + 0.1f), WHITE, true, ALL);
            else box(T_BLOCKWALL, V3(a.x - 0.1f, SIDEH, a.z + u), V3(a.x + 0.1f, SIDEH + h, a.z + u + seg), WHITE, true, ALL);
        }
        u += seg + fr(1.2f, 2.5f);
    }
}
static void addCrate(Vector3 p) {
    if (nCrate >= MAX_CRATE || inHole(p.x, p.z)) return;
    float s = fr(0.7f, 1.0f);
    Crate *c = &crates[nCrate++];
    c->pos = xfP(curXf, p); c->s = s; c->hp = 3; c->alive = true;
    c->sid = addSolid(V3(p.x - s / 2, p.y, p.z - s / 2), V3(p.x + s / 2, p.y + s, p.z + s / 2));
}
static float gPropY;
static void vending(float x, float z, int face) {
    if (nVend >= MAX_VEND || inHole(x, z) || inHole(x + 1, z) || inHole(x - 1, z)) return;
    Vend *v = &vends[nVend];
    float w = 1.0f, d = 0.8f; Vector3 mn, mx;
    if (face == 0 || face == 2) { mn = V3(x - w / 2, (SIDEH + gPropY), z - d / 2); mx = V3(x + w / 2, (SIDEH + gPropY) + 1.85f, z + d / 2); }
    else { mn = V3(x - d / 2, (SIDEH + gPropY), z - w / 2); mx = V3(x + d / 2, (SIDEH + gPropY) + 1.85f, z + w / 2); }
    if (!pointFree(x, z, 0.6f, (SIDEH + gPropY) + 0.05f)) return;
    v->mn = mn; v->mx = mx; v->face = face; v->hp = 3; v->broken = false; v->f = (short)curXf;
    Color bodies[4] = {{230, 230, 235, 255}, {200, 40, 40, 255}, {40, 90, 190, 255}, {235, 235, 120, 255}};
    v->body = bodies[ri(4)];
    v->sid = addSolid(mn, mx);
    Vector3 out = face == 0 ? V3(0, 0, -1) : face == 2 ? V3(0, 0, 1) : face == 1 ? V3(1, 0, 0) : V3(-1, 0, 0);
    v->light = addLight(Vector3Add(V3(x, (SIDEH + gPropY) + 1.2f, z), Vector3Scale(out, 0.9f)), V3(0.75f, 0.85f, 1.0f), 6.5f, fr(0, 1) < 0.15f ? 1 : 0);
    nVend++;
}
#define MAX_CAR 64
typedef struct { Vector3 pos; float yaw; int kind; Color paint; } Car;
static Car cars[MAX_CAR]; static int nCar;
static void car(float x, float z, bool alongZ) {
    int kind = ri(2); float L = kind ? 4.4f : 3.4f, W = 1.7f;
    Color cs[6] = {{235, 235, 235, 255}, {190, 190, 195, 255}, {60, 60, 66, 255}, {150, 40, 40, 255}, {70, 90, 140, 255}, {210, 200, 170, 255}};
    Color c = cs[ri(6)];
    float hx = alongZ ? W / 2 : L / 2, hz = alongZ ? L / 2 : W / 2;
    if (!pointFree(x, z, fmaxf(hx, hz), 0.05f)) return;
    addSolid(V3(x - hx, 0.0f, z - hz), V3(x + hx, 0.95f, z + hz));
    float cx0 = alongZ ? x - hx + 0.08f : x - hx * 0.55f, cx1 = alongZ ? x + hx - 0.08f : x + hx * 0.35f;
    float cz0 = alongZ ? z - hz * 0.55f : z - hz + 0.08f, cz1 = alongZ ? z + hz * 0.35f : z + hz - 0.08f;
    addSolid(V3(cx0, 0.95f, cz0), V3(cx1, 1.5f, cz1));
    if (nCar < MAX_CAR) cars[nCar++] = (Car){xfP(curXf, V3(x, 0, z)), (alongZ ? (ri(2) ? 0 : PI) : (ri(2) ? PI / 2 : -PI / 2)) + xfYaw(curXf), kind, c};   // stored in the world
    if (fr(0, 1) < 0.35f) addItem(V3(x + (alongZ ? hx + 0.5f : 0), 0.0f, z + (alongZ ? 0 : hz + 0.5f)), randomLoot(1), 1);
}

static void genPoles(float x0, float z0) {
    for (int s = 0; s < 4; s++) {
        bool ax = (s == 0 || s == 2);
        float fixedC = s == 0 ? z0 + 0.45f : s == 2 ? z0 + BLOCK - 0.45f : s == 1 ? x0 + BLOCK - 0.45f : x0 + 0.45f;
        float start = (ax ? x0 : z0) + 1.0f + fr(0, 2);
        float prev = -1;
        for (float u = start; u < (ax ? x0 : z0) + BLOCK - 1.0f; u += fr(11, 13)) {
            float px = ax ? u : fixedC, pz = ax ? fixedC : u;
            if (inHole(px, pz) || inHole(px + 0.8f, pz) || inHole(px - 0.8f, pz)) { prev = -1; continue; }
            box(T_CONCRETE, V3(px - 0.14f, SIDEH, pz - 0.14f), V3(px + 0.14f, 8.6f, pz + 0.14f), rgb(150, 150, 140), true, ALL);
            box(T_CONCRETE, ax ? V3(px - 0.7f, 7.7f, pz - 0.06f) : V3(px - 0.06f, 7.7f, pz - 0.7f), ax ? V3(px + 0.7f, 7.82f, pz + 0.06f) : V3(px + 0.06f, 7.82f, pz + 0.7f), rgb(120, 120, 115), false, ALLB);
            if (fr(0, 1) < 0.3f) box(T_METAL, V3(px - 0.35f, 6.0f, pz - 0.35f), V3(px + 0.35f, 6.9f, pz + 0.35f), rgb(120, 125, 120), false, ALLB);
            if (prev >= 0) {
                for (int w = 0; w < 3; w++) {
                    float y = 7.4f + w * 0.35f - 0.25f, off = (w - 1) * 0.5f;
                    if (ax) box(T_PLAIN, V3(prev, y, pz + off - 0.02f), V3(u, y + 0.035f, pz + off + 0.02f), rgb(25, 25, 25), false, ALLB);
                    else box(T_PLAIN, V3(px + off - 0.02f, y, prev), V3(px + off + 0.02f, y + 0.035f, u), rgb(25, 25, 25), false, ALLB);
                }
            }
            if (fr(0, 1) < 0.5f && nLamp < MAX_LAMP) {   // street lamp arm toward road
                Vector3 outd = s == 0 ? V3(0, 0, -1) : s == 2 ? V3(0, 0, 1) : s == 1 ? V3(1, 0, 0) : V3(-1, 0, 0);
                Vector3 head = Vector3Add(V3(px, 6.2f, pz), Vector3Scale(outd, 1.3f));
                Vector3 a = V3(px, 6.25f, pz);
                Vector3 mn = Vector3Min(a, head), mx = Vector3Max(a, head);
                box(T_CONCRETE, V3(mn.x - 0.05f, 6.25f, mn.z - 0.05f), V3(mx.x + 0.05f, 6.35f, mx.z + 0.05f), rgb(120, 120, 115), false, ALLB);
                float r = fr(0, 1);
                int li = addLight(V3(head.x, 5.9f, head.z), V3(1.0f, 0.62f, 0.28f), 12, r < 0.4f ? 0 : r < 0.7f ? 1 : 2);
                lamps[nLamp++] = (Lamp){V3(head.x, 6.12f, head.z), outd, li, 0};
            }
            prev = u;
        }
    }
}
static void genBlock(float x0, float z0, int bi, int bj) {
    float L = x0 + 2.4f, R = x0 + BLOCK - 2.4f, Tz = z0 + 2.4f, B = z0 + BLOCK - 2.4f;
    int layout = ri(3);
    bool koban = (bi == kobanB[0] && bj == kobanB[1]), konbini = false;
    for (int k = 0; k < 5; k++) if (bi == konbiniB[k][0] && bj == konbiniB[k][1]) konbini = true;
    Rectangle lots[4]; int nl = 0;
    float mxs = (L + R) / 2, mzs = (Tz + B) / 2;
    if (!koban && !konbini && ri(10) < 6) {   // a Japanese town block: a ring of narrow houses and shops of mixed widths, each facing its street,
        // back yards, laundry poles and a shared alley in the middle; corners go to the wider side
        for (int s = 0; s < 4; s++) {
            float a0 = (s == 0 || s == 2) ? L : Tz, a1 = (s == 0 || s == 2) ? R : B, u = a0 + (s & 1 ? 9.0f : 0), uEnd = a1 - (s & 1 ? 9.0f : 0);
            while (u < uEnd - 4.5f) {
                float w = fminf(fr(5.0f, 9.0f), uEnd - u), d = fr(7.0f, 9.5f), set = fr(0, 0.9f);
                if (uEnd - (u + w) < 4.5f) w = uEnd - u;   // no sliver at the end of a row
                Rectangle r;
                if (s == 0) r = (Rectangle){u, Tz + set, w - 0.6f, d};
                else if (s == 2) r = (Rectangle){u, B - set - d, w - 0.6f, d};
                else if (s == 1) r = (Rectangle){R - set - d, u, d, w - 0.6f};
                else r = (Rectangle){L + set, u, d, w - 0.6f};
                float rr = fr(0, 1); int kind = rr < 0.42f ? 0 : rr < 0.75f ? 2 : 1, floors = kind == 1 ? 2 + ri(3) : 1 + ri(2);
                if (kind == 0 && fr(0, 1) < 0.07f) shrine(r); else if (fr(0, 1) < 0.08f) { /* an empty lot: a parked car or a garden */ }
                else building(r, kind, floors, s);
                u += w;
            }
        }
        for (int k2 = 0; k2 < 3; k2++) { float x = fr(L + 9.5f, R - 9.5f), z = fr(Tz + 9.5f, B - 9.5f);   // yards: laundry poles, potted plants
            if (!pointFree(x, z, 0.8f, SIDEH + 0.05f)) continue;
            if (k2 == 0) { box(T_METAL, V3(x - 1.2f, SIDEH, z - 0.03f), V3(x - 1.14f, SIDEH + 1.8f, z + 0.03f), rgb(150, 150, 150), true, ALL); box(T_METAL, V3(x + 1.14f, SIDEH, z - 0.03f), V3(x + 1.2f, SIDEH + 1.8f, z + 0.03f), rgb(150, 150, 150), true, ALL);
                box(T_METAL, V3(x - 1.2f, SIDEH + 1.75f, z - 0.02f), V3(x + 1.2f, SIDEH + 1.8f, z + 0.02f), rgb(170, 170, 170), false, ALLB); box(T_CLOTH, V3(x - 0.8f, SIDEH + 1.0f, z - 0.01f), V3(x + 0.3f, SIDEH + 1.75f, z + 0.01f), rgb(220, 215, 200), false, ALLB); }
            else box(T_HEDGE, V3(x - 0.4f, SIDEH, z - 0.4f), V3(x + 0.4f, SIDEH + 0.9f, z + 0.4f), rgb(70, 120, 70), true, ALL); }
        layout = -1;
    }
    if (layout == -1) {}
    else if (layout == 0) lots[nl++] = (Rectangle){L, Tz, R - L, B - Tz};
    else if (layout == 1) {
        if (ri(2)) { lots[nl++] = (Rectangle){L, Tz, mxs - 1 - L, B - Tz}; lots[nl++] = (Rectangle){mxs + 1, Tz, R - mxs - 1, B - Tz}; blockWall(V3(mxs, 0, Tz + 1), V3(mxs, 0, B - 1), 1.8f); }
        else { lots[nl++] = (Rectangle){L, Tz, R - L, mzs - 1 - Tz}; lots[nl++] = (Rectangle){L, mzs + 1, R - L, B - mzs - 1}; blockWall(V3(L + 1, 0, mzs), V3(R - 1, 0, mzs), 1.8f); }
    } else {
        lots[nl++] = (Rectangle){L, Tz, mxs - 1 - L, mzs - 1 - Tz}; lots[nl++] = (Rectangle){mxs + 1, Tz, R - mxs - 1, mzs - 1 - Tz};
        lots[nl++] = (Rectangle){L, mzs + 1, mxs - 1 - L, B - mzs - 1}; lots[nl++] = (Rectangle){mxs + 1, mzs + 1, R - mxs - 1, B - mzs - 1};
        blockWall(V3(mxs, 0, Tz + 1), V3(mxs, 0, B - 1), 1.8f); blockWall(V3(L + 1, 0, mzs), V3(R - 1, 0, mzs), 1.8f);
    }
    for (int i = 0; i < nl; i++) {
        Rectangle lot = lots[i];
        float dl = lot.x - x0, dr = x0 + BLOCK - (lot.x + lot.width), dt = lot.y - z0, db = z0 + BLOCK - (lot.y + lot.height);
        int street = 0; float best = dt;
        if (dr < best) { best = dr; street = 1; } if (db < best) { best = db; street = 2; } if (dl < best) { best = dl; street = 3; }
        int kind; int floors;
        if (koban && i == 0) {
            Rectangle k = {lot.x + 0.5f, lot.y + 0.5f, 4.2f, 4.2f};
            if (street == 1) k.x = lot.x + lot.width - 4.7f; if (street == 2) k.y = lot.y + lot.height - 4.7f;
            building(k, 4, 1, street);
            continue;
        }
        if (konbini && i == 0) { kind = 3; floors = 1; }
        else { float r = fr(0, 1); kind = (lot.width * lot.height > 300) ? (r < 0.5f ? 6 : r < 0.85f ? 1 : 2) : (r < 0.4f ? 0 : r < 0.7f ? 2 : 1); floors = kind == 6 ? 7 + ri(5) : kind == 1 ? 3 + ri(4) : kind == 2 ? 1 + ri(2) : 1 + ri(2); }
        if (kind == 0 && fr(0, 1) < 0.18f) { shrine(lot); continue; }
        float ins = kind == 0 ? 1.4f : 0.6f;
        Rectangle br = {lot.x + ins + fr(0, 0.6f), lot.y + ins + fr(0, 0.6f), 0, 0};
        br.width = lot.x + lot.width - ins - br.x - fr(0, 0.6f); br.height = lot.y + lot.height - ins - br.y - fr(0, 0.6f);
        if (br.width < 4 || br.height < 4) continue;
        building(br, kind, floors, street);
        if (kind == 0) {   // house garden wall with gate gap toward street
            float gx = br.x + br.width / 2, gz = br.y + br.height / 2;
            for (int s = 0; s < 4; s++) {
                Vector3 a, b;
                if (s == 0) { a = V3(lot.x, 0, lot.y); b = V3(lot.x + lot.width, 0, lot.y); }
                else if (s == 2) { a = V3(lot.x, 0, lot.y + lot.height); b = V3(lot.x + lot.width, 0, lot.y + lot.height); }
                else if (s == 1) { a = V3(lot.x + lot.width, 0, lot.y); b = V3(lot.x + lot.width, 0, lot.y + lot.height); }
                else { a = V3(lot.x, 0, lot.y); b = V3(lot.x, 0, lot.y + lot.height); }
                if (s == street) {
                    if (s == 0 || s == 2) { blockWall(a, V3(gx - 1.2f, 0, a.z), 1.5f); blockWall(V3(gx + 1.2f, 0, a.z), b, 1.5f); }
                    else { blockWall(a, V3(a.x, 0, gz - 1.2f), 1.5f); blockWall(V3(a.x, 0, gz + 1.2f), b, 1.5f); }
                } else blockWall(a, b, 1.5f);
            }
        }
    }
    // vending machines + crates along the block edge
    int nv = 1 + ri(3);
    for (int k = 0; k < nv; k++) {
        int s = ri(4); float u = fr(4, BLOCK - 4);
        if (s == 0) vending(x0 + u, z0 + 1.6f, 0); else if (s == 2) vending(x0 + u, z0 + BLOCK - 1.6f, 2);
        else if (s == 1) vending(x0 + BLOCK - 1.6f, z0 + u, 1); else vending(x0 + 1.6f, z0 + u, 3);
    }
    for (int k = 0; k < 3; k++) {
        float x = fr(x0 + 1.2f, x0 + BLOCK - 1.2f), z = fr(z0 + 1.2f, z0 + BLOCK - 1.2f);
        if (pointFree(x, z, 0.7f, SIDEH + 0.05f)) addCrate(V3(x, SIDEH, z));
    }
    if (fr(0, 1) < 0.55f) { int c = ri(4); float kx = c & 1 ? x0 + BLOCK - 1.3f : x0 + 1.3f, kz = c & 2 ? z0 + BLOCK - 1.3f : z0 + 1.3f;
        float ang = atan2f((c & 1 ? 1.0f : -1.0f), (c & 2 ? 1.0f : -1.0f)); kiosk(kx, kz, ang); }
}
static void genPark(float x0, float z0) {
    // clean-water park: pond with rim, dead fountain, aero info pylon
    float px0 = x0 + 8, px1 = x0 + BLOCK - 8, pz0 = z0 + 6, pz1 = z0 + 15;
    box(T_CONCRETE, V3(px0 - 0.4f, SIDEH, pz0 - 0.4f), V3(px1 + 0.4f, SIDEH + 0.45f, pz0), rgb(225, 235, 235), true, ALL);
    box(T_CONCRETE, V3(px0 - 0.4f, SIDEH, pz1), V3(px1 + 0.4f, SIDEH + 0.45f, pz1 + 0.4f), rgb(225, 235, 235), true, ALL);
    box(T_CONCRETE, V3(px0 - 0.4f, SIDEH, pz0), V3(px0, SIDEH + 0.45f, pz1), rgb(225, 235, 235), true, ALL);
    box(T_CONCRETE, V3(px1, SIDEH, pz0), V3(px1 + 0.4f, SIDEH + 0.45f, pz1), rgb(225, 235, 235), true, ALL);
    box(T_GLASS, V3(px0, SIDEH + 0.05f, pz0), V3(px1, SIDEH + 0.18f, pz1), rgb(70, 150, 140), false, 16);
    float fx = (px0 + px1) / 2, fz = (pz0 + pz1) / 2;
    box(T_CONCRETE, V3(fx - 1.2f, SIDEH, fz - 1.2f), V3(fx + 1.2f, SIDEH + 0.7f, fz + 1.2f), rgb(220, 230, 230), true, ALL);
    box(T_CONCRETE, V3(fx - 0.25f, SIDEH + 0.7f, fz - 0.25f), V3(fx + 0.25f, SIDEH + 2.2f, fz + 0.25f), rgb(220, 230, 230), true, ALL);
    box(T_GLASS, V3(fx - 0.7f, SIDEH + 2.2f, fz - 0.7f), V3(fx + 0.7f, SIDEH + 2.35f, fz + 0.7f), rgb(120, 220, 210), false, ALLB);
    box(T_PLAIN, V3(x0 + 4, SIDEH, z0 + 20), V3(x0 + 4.6f, SIDEH + 3.2f, z0 + 20.6f), rgb(230, 240, 242), true, ALL);
    addScreen(V3(x0 + 4.3f, SIDEH + 3.9f, z0 + 20.3f), 2.4f, 1.4f, PI, false);
    box(T_PLAIN, V3(x0 + 4.25f, SIDEH + 3.2f, z0 + 20.2f), V3(x0 + 4.35f, SIDEH + 4.6f, z0 + 20.4f), rgb(200, 210, 210), false, ALL);
    for (int k = 0; k < 18; k++) {
        float x = fr(x0 + 3, x0 + BLOCK - 3), z = fr(z0 + 3, z0 + BLOCK - 3);
        if (!pointFree(x, z, 1.5f, SIDEH + 0.05f)) continue;
        float h = fr(2.5f, 4.0f);
        box(T_WOOD, V3(x - 0.18f, SIDEH, z - 0.18f), V3(x + 0.18f, SIDEH + h, z + 0.18f), rgb(110, 90, 80), true, ALL);
        for (int f = 0; f < 3; f++) { float s = fr(1.4f, 2.4f), ox = fr(-0.8f, 0.8f), oz = fr(-0.8f, 0.8f), oy = h - 0.4f + f * 0.6f;
            box(T_CLOTH, V3(x + ox - s / 2, SIDEH + oy, z + oz - s / 2), V3(x + ox + s / 2, SIDEH + oy + s * 0.6f, z + oz + s / 2), rgb(70, 60, 75), false, ALLB); }
    }
    for (int k = 0; k < 5; k++) { float x = fr(x0 + 4, x0 + BLOCK - 6), z = fr(z0 + 4, z0 + BLOCK - 4);
        if (!pointFree(x, z, 1.2f, SIDEH + 0.05f)) continue;
        box(T_WOOD, V3(x, SIDEH + 0.4f, z), V3(x + 1.8f, SIDEH + 0.5f, z + 0.5f), WHITE, true, ALL);
        box(T_METAL, V3(x + 0.1f, SIDEH, z + 0.1f), V3(x + 0.2f, SIDEH + 0.4f, z + 0.4f), rgb(80, 80, 80), true, ALL);
        box(T_METAL, V3(x + 1.6f, SIDEH, z + 0.1f), V3(x + 1.7f, SIDEH + 0.4f, z + 0.4f), rgb(80, 80, 80), true, ALL);
        if (fr(0, 1) < 0.5f) addItem(V3(x + 0.9f, SIDEH + 0.5f, z + 0.25f), randomLoot(0), 1); }
    float sx = x0 + BLOCK / 2, sz = z0 + BLOCK / 2;   // swing frame
    box(T_RUST, V3(sx - 2, SIDEH, sz - 0.1f), V3(sx - 1.85f, SIDEH + 2.4f, sz + 0.1f), WHITE, true, ALL);
    box(T_RUST, V3(sx + 1.85f, SIDEH, sz - 0.1f), V3(sx + 2, SIDEH + 2.4f, sz + 0.1f), WHITE, true, ALL);
    box(T_RUST, V3(sx - 2, SIDEH + 2.3f, sz - 0.08f), V3(sx + 2, SIDEH + 2.45f, sz + 0.08f), WHITE, false, ALLB);
    for (int k = 0; k < 4; k++) addCrate(V3(fr(x0 + 3, x0 + BLOCK - 3), SIDEH, fr(z0 + 3, z0 + BLOCK - 3)));
    addLight(V3(sx, 5, sz), V3(0.9f, 0.85f, 0.7f), 10, 1);
}
static void genStation(float x0, float z0) {
    // station building
    building((Rectangle){x0 + 3, z0 + 3, 12, 9}, 5, 2, 0);
    // platform + tracks
    float pz0 = z0 + 17, pz1 = z0 + 22;
    box(T_CONCRETE, V3(x0 + 2, SIDEH, pz0), V3(x0 + 32, 1.05f, pz1), rgb(170, 170, 170), true, ALL);
    box(T_PLAIN, V3(x0 + 2, 1.05f, pz1 - 0.7f), V3(x0 + 32, 1.07f, pz1 - 0.4f), rgb(230, 200, 40), false, 16);
    for (int k = 0; k < 2; k++) box(T_CONCRETE, V3(x0 + 2 - 1.0f * (k + 1), SIDEH, pz0), V3(x0 + 2 - 1.0f * k, SIDEH + 0.32f * (2 - k), pz1), rgb(160, 160, 160), true, ALL);
    for (float x = x0 + 4; x < x0 + 32; x += 6) {
        box(T_METAL, V3(x, 1.05f, pz0 + 2.3f), V3(x + 0.2f, 4.2f, pz0 + 2.5f), rgb(90, 95, 100), true, ALL);
    }
    box(T_METAL, V3(x0 + 2, 4.2f, pz0 - 0.3f), V3(x0 + 32, 4.4f, pz1 + 0.3f), rgb(110, 115, 120), true, ALLB);
    for (int k = 0; k < 4; k++) addLight(V3(x0 + 6 + k * 7, 3.9f, (pz0 + pz1) / 2), V3(0.85f, 0.9f, 1.0f), 9, k == 1 ? 1 : (k == 3 ? 2 : 0));
    for (float x = x0; x < x0 + BLOCK; x += 0.8f) box(T_WOOD, V3(x, SIDEH, pz1 + 2.0f), V3(x + 0.3f, SIDEH + 0.12f, pz1 + 5.0f), rgb(90, 80, 70), false, ALL);
    box(T_RUST, V3(x0, SIDEH + 0.12f, pz1 + 2.6f), V3(x0 + BLOCK, SIDEH + 0.25f, pz1 + 2.7f), WHITE, false, ALL);
    box(T_RUST, V3(x0, SIDEH + 0.12f, pz1 + 4.3f), V3(x0 + BLOCK, SIDEH + 0.25f, pz1 + 4.4f), WHITE, false, ALL);
    phonePos = V3(x0 + 18, 1.05f, pz0 + 0.8f);
    box(T_METAL, V3(phonePos.x - 0.25f, 1.05f, phonePos.z - 0.15f), V3(phonePos.x + 0.25f, 2.35f, phonePos.z + 0.15f), rgb(40, 140, 80), true, ALL);
    addScreen(V3(x0 + 9, 3.2f, pz0 + 0.3f), 3.2f, 1.6f, PI, false);
    stationCenter = V3(x0 + BLOCK / 2, 1, z0 + BLOCK / 2);
    for (int k = 0; k < 6; k++) addCrate(V3(fr(x0 + 16, x0 + 31), SIDEH, fr(z0 + 3, z0 + 15)));
}

static unsigned int worldGenCount = 0;   // bumped each time a world is built (the map rebuilds its mesh)
static void freeWorld(void) {
    worldGenCount++;
    for (int c = 0; c < NCH * NCH; c++) { for (int t = 0; t < TL; t++) {
        if (statOk[c][t]) { UnloadModel(stat[c][t]); statOk[c][t] = false; }
        free(mb[c][t].v); free(mb[c][t].t); free(mb[c][t].n); free(mb[c][t].c);
        memset(&mb[c][t], 0, sizeof(MB)); }
        if (chLodOk[c]) { UnloadModel(chLod[c]); chLodOk[c] = false; } chAny[c] = false; }
    for (int c = 0; c < GN * GN; c++) cellN[c] = 0;
    nSol = nOps = nVend = nLight = nSign = nLamp = nCrate = nBuild = nItem = nCr = nWard = nScreen = nFire = nTV = nCar = 0; nWBed = 0;
    nCont = nDeb = nStair = nHole = 0; nPit = 0; nSubRes = 0; nDoorLate = 0; baseShrine = -1; nMapFoot = 0; nWs = 0; nXf = 1; curXf = 0;
    memset(parts, 0, sizeof parts);
}
static Model mbModel(MB *b, int t) {
    Mesh m = {0}; m.vertexCount = b->cnt; m.triangleCount = b->cnt / 3;
    m.vertices = b->v; m.texcoords = b->t; m.normals = b->n; m.colors = b->c;
    UploadMesh(&m, false); Model md = LoadModelFromMesh(m); md.materials[0].shader = sh; md.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex[t];
    memset(b, 0, sizeof(MB)); return md;   // ownership moved to the model
}
static void lodBlock(MB *b, Vector3 P[8], Color top, Color side) {   // a building as one box (corners: bit 0 x, bit 1 y, bit 2 z)
    static const int F[5][4] = {{2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    for (int f = 0; f < 5; f++) { Vector3 a = P[F[f][0]], bb = P[F[f][1]], c = P[F[f][2]], d = P[F[f][3]]; Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(bb, a), Vector3Subtract(d, a)));
        Color cc = f == 0 ? top : aMul(side, 0.8f + 0.2f * fabsf(n.x)); Vector3 q[6] = {a, bb, c, a, c, d};
        for (int i = 0; i < 6; i++) mbPush(b, q[i], (Vector2){0.5f, 0.5f}, n, cc);
        for (int i = 5; i >= 0; i--) mbPush(b, q[i], (Vector2){0.5f, 0.5f}, Vector3Negate(n), cc); }
}
static void finalizeMeshes(void) {
    int nm = 0;
    long tv = 0, tvd = 0; for (int c = 0; c < NCH * NCH; c++) for (int t = 0; t < TL; t++) { if (t < T_COUNT) tv += mb[c][t].cnt; else tvd += mb[c][t].cnt; }
    for (int c = 0; c < NCH * NCH; c++) for (int t = 0; t < TL; t++) { if (mb[c][t].cnt == 0) continue; stat[c][t] = mbModel(&mb[c][t], t % T_COUNT); statOk[c][t] = true; nm++; }
    static MB lod[NCH * NCH]; memset(lod, 0, sizeof lod);   // far LOD: every building footprint as one block
    for (int i = 0; i < nMapFoot; i++) { Rectangle r = mapFoot[i]; float y0 = mapFootY[i], y1 = y0 + mapFootH[i] + 0.6f; Vector3 P[8];
        for (int k = 0; k < 8; k++) P[k] = xfP(mapFootF[i], V3((k & 1) ? r.x + r.width : r.x, (k & 2) ? y1 : y0, (k & 4) ? r.y + r.height : r.y));
        int ch = chunkOf((P[0].x + P[7].x) / 2, (P[0].z + P[7].z) / 2); if (!chAny[ch]) { chAny[ch] = true; chMn[ch] = P[0]; chMx[ch] = P[0]; }
        for (int k = 0; k < 8; k++) { chMn[ch] = Vector3Min(chMn[ch], P[k]); chMx[ch] = Vector3Max(chMx[ch], P[k]); }
        int hsh = (int)(r.x * 7 + r.y * 13) & 3; Color wc = (Color[]){{196, 192, 184, 255}, {176, 172, 166, 255}, {206, 200, 186, 255}, {160, 162, 166, 255}}[hsh];
        lodBlock(&lod[ch], P, rgb(90, 90, 92), wc); }
    for (int c = 0; c < NCH * NCH; c++) if (lod[c].cnt) { chLod[c] = mbModel(&lod[c], T_PLAIN); chLodOk[c] = true; }
    TraceLog(LOG_INFO, "WORLD: %d chunk meshes, %ld vertices + %ld in close-up detail", nm, tv, tvd);
}
#include "zk_layout.h"
#include "zk_objs.h"
static bool onRoad(float x, float z) { return fmodf(x, PITCH) < ROADW || fmodf(z, PITCH) < ROADW; }
static void spawnCreatureT(Vector3 nearP, float minD, float maxD, bool alerted, int forceType);
static void spawnCreature(Vector3 nearP, float minD, float maxD, bool alerted) { spawnCreatureT(nearP, minD, maxD, alerted, -1); }
static void spawnCreatureT(Vector3 nearP, float minD, float maxD, bool alerted, int forceType) {
    int slot = -1;
    for (int i = 0; i < nCr; i++) if (!crs[i].on) { slot = i; break; }
    if (slot < 0) { if (nCr >= MAX_CR) return; slot = nCr++; }
    for (int tries = 0; tries < 40; tries++) {
        float x, z;
        if (maxD > 0) { float a = fr(0, 2 * PI), d = fr(minD, maxD); x = nearP.x + cosf(a) * d; z = nearP.z + sinf(a) * d; }
        else { x = fr(2, CITY - 2); z = fr(2, CITY - 2); if (Vector3Distance(V3(x, 0, z), pl.pos) < minD) continue; }
        if (x < -WEST + 6 || z < -WILD + 6 || x > CITY + WILD - 6 || z > CITY + WILD - 6) continue;   // anywhere in the world on town ground (the district too)
        if (forceType != 4 && (!pointFree(x, z, 0.5f, 0.2f) || !cityLand(x, z))) continue;
        if (forceType == 4) { bool warded = false; for (int w = 0; w < nWard; w++) if (wards[w].on && Vector3Distance(V3(x, 0, z), V3(wards[w].pos.x, 0, wards[w].pos.z)) < wards[w].r + 6) warded = true; if (warded) continue; }
        Cr *c = &crs[slot]; memset(c, 0, sizeof *c);
        float r = fr(0, 1);
        if (forceType >= 0) c->type = forceType;
        else if (inDistrict(x, z)) c->type = r < 0.2f ? 15 : r < 0.34f ? 14 : r < 0.46f ? 13 : r < 0.58f ? 10 : r < 0.7f ? 16 : r < 0.8f ? 17 : r < 0.9f ? 1 : 0;   // the high-rise district has its own
        else c->type = r < 0.24f ? 0 : r < 0.36f ? 1 : r < 0.47f ? 2 : r < 0.56f ? 3 : r < 0.65f ? 6 : r < 0.73f ? 7 : r < 0.79f ? 10 : r < 0.85f ? 12 : r < 0.9f ? 16 : r < 0.95f ? 17 : r < 0.98f ? 13 : 0;
        crStats(c);
        c->pos = V3(x, SIDEH, z); c->yaw = fr(-PI, PI); c->on = true;
        c->state = alerted ? CS_CHASE : CS_WANDER; c->tgt = c->pos; c->groanT = fr(2, 10); c->t = fr(0, 100); c->lastKnown = c->pos;
        if (forceType < 0 && (c->type == 3 || c->type == 16)) { Vector3 p = c->pos; int ty = c->type; for (int k2 = 0; k2 < 1 + ri(2); k2++) spawnAt(Vector3Add(p, V3(fr(-2, 2), 0, fr(-2, 2))), ty, alerted); }   // dogs and gaki come in packs
        return;
    }
}
static int streetOfKind(int k, float minW) {   // shot tests: the longest street of a kind (0 street, 1 avenue, 2 stairs, 3 bridge)
    int best = 0, bn = -1; for (int i = 0; i < nStreet; i++) if (stKind[i] == k && stW10[i] / 10.0f >= minW && ST_N(i) > bn) { bn = ST_N(i); best = i; } return best; }
static Vector3 seaSidePt(int i, float d) {   // shot tests: a point d metres off the coast road, on the side towards the sea
    Vector2 nn = pnorm(coastP, nCoast, i); Vector3 a = V3(coastP[i].x + nn.x * d, 0, coastP[i].z + nn.y * d), b = V3(coastP[i].x - nn.x * d, 0, coastP[i].z - nn.y * d);
    return terrainH(a.x, a.z) < terrainH(b.x, b.z) ? a : b; }
static Vector3 opCenter(Open *o); static Vector3 opNormal(Open *o);
static bool roadCentreAt(float x, float z) {   // inside the driven part of a street or the coast road (1 m in from the edges)
    if (nCoast > 1 && pathDist(coastP, nCoast, x, z, NULL) < 2.7f) return true;
    for (int s2 = 0; s2 < nStreet; s2++) { float w = stW10[s2] / 10.0f; if (w < 3) continue; if (pathDist(ST_P(s2), ST_N(s2), x, z, NULL) < w / 2 - 1.0f) return true; }
    return false; }
static bool lineOfSight(Vector3 a, Vector3 b); static float groundAt(Vector3 p, float r, float step);
static bool reachClear(Vector3 a, Vector3 b, float stop);   // (zk_creat.h)
static float gPanic;   // 0.9.14: 0..100
static void worldPrint(const char *tag) {   // 0.9.12: what the world answers when asked (a built world and a baked one must match)
    if (!getenv("KIRI_FPRINT")) return; {   // 0.9.12: what the world answers when asked (a built world and a baked one must match)
                unsigned int h[10] = {0}; const char *nm[10] = {"groundAt", "baseGround", "cityLand", "mainRoad", "river", "sea", "pit", "roadRast", "bore/touge/coast", "los"};
                #define FH_(k_, v_) do { float f_ = (v_); unsigned int u_; memcpy(&u_, &f_, 4); h[k_] = (h[k_] ^ u_) * 16777619u; } while (0)
                for (float z = -440; z < 740; z += 2.7f) for (float x = -440; x < 740; x += 2.7f) {
                    FH_(0, groundAt(V3(x, 60, z), 0.3f, 0)); FH_(1, baseGroundY(x, z, 60)); FH_(2, cityLand(x, z)); FH_(3, mainRoadAt(x, z, 0.2f)); FH_(4, inRiverRaw(x, z)); FH_(5, seaDepth(x, z)); FH_(6, inPit(x, z) + 2 * inHole(x, z)); FH_(7, roadRastAt(x, z));
                    FH_(8, inBore(x, z, 0) * 7 + (touge_d(x, z) < 40) * 3 + (coast_d(x, z) < 30)); }
                for (int k = 0; k < 4000; k++) { float x = -300 + (k * 37 % 900), z = -300 + (k * 53 % 900); FH_(9, lineOfSight(V3(x, 1.6f, z), V3(x + 13, 1.2f, z + 7))); }
                #undef FH_
                for (int k = 0; k < 10; k++) TraceLog(LOG_INFO, "FPRINT %s %s %08x", tag, nm[k], h[k]); }
}
// ============================================================ the baked world (0.9.12)
// The town is built once, like a compiled map: the generator's output (geometry, collision, doors, furniture, lights, stairs, ...)
// is written to Data/world.bake and every later start loads it instead of building again. It belongs to one map, one set of
// placed objects and one game version (the key); anything else builds and bakes anew. KIRI_NOBAKE=1 always builds.
#define BAKE_VER 5   // 5: street lamps keep their arm direction
static unsigned int bakeKey(void) { unsigned int h = mapHash() ^ (BAKE_VER * 0x9E3779B9u); for (const char *c = GAME_VERSION; *c; c++) { h ^= (unsigned char)*c; h *= 16777619u; } return h; }
typedef struct { unsigned char *p; size_t n, cap; } BkBuf;
static void bkPut(BkBuf *b, const void *d, size_t n) { if (b->n + n > b->cap) { b->cap = (b->n + n) * 2 + 65536; b->p = realloc(b->p, b->cap); } memcpy(b->p + b->n, d, n); b->n += n; }
#define BKW(v_) bkPut(&B, &(v_), sizeof(v_))
#define BKA(a_, n_) do { int n__ = (n_); BKW(n__); bkPut(&B, (a_), (size_t)n__ * sizeof((a_)[0])); } while (0)
typedef struct { const unsigned char *p; size_t n, at; bool bad; } BkRd;
static void bkGet(BkRd *r, void *d, size_t n) { if (r->bad || r->at + n > r->n) { r->bad = true; memset(d, 0, n); return; } memcpy(d, r->p + r->at, n); r->at += n; }
#define BKR(v_) bkGet(&R, &(v_), sizeof(v_))
#define BKRA(a_, cnt_, max_) do { int n__ = 0; BKR(n__); if (n__ < 0 || n__ > (max_)) { R.bad = true; break; } bkGet(&R, (a_), (size_t)n__ * sizeof((a_)[0])); (cnt_) = n__; } while (0)
static void bakeSave(void) {
    if (getenv("KIRI_NOBAKE") && !getenv("KIRI_BAKE")) return;
    BkBuf B = {0}; unsigned int key = bakeKey(), magic = 0x454B4142u; BKW(magic); BKW(key);
    for (int c = 0; c < NCH * NCH; c++) for (int t = 0; t < TL; t++) { MB *m = &mb[c][t]; BKW(m->cnt); if (m->cnt) { bkPut(&B, m->v, (size_t)m->cnt * 12); bkPut(&B, m->t, (size_t)m->cnt * 8); bkPut(&B, m->n, (size_t)m->cnt * 12); bkPut(&B, m->c, (size_t)m->cnt * 4); } }
    bkPut(&B, chMn, sizeof chMn); bkPut(&B, chMx, sizeof chMx); bkPut(&B, chAny, sizeof chAny);
    BKA(sol, nSol); bkPut(&B, cellN, sizeof cellN); for (int c = 0; c < GN * GN; c++) if (cellN[c]) bkPut(&B, cellL[c], (size_t)cellN[c] * sizeof(int));
    BKA(ops, nOps); BKA(vends, nVend); BKA(lights, nLight); BKA(signs, nSign); BKA(lamps, nLamp); BKA(crates, nCrate); BKA(items, nItem); BKA(wards, nWard); BKA(wBedMn, nWBed); bkPut(&B, wBedMx, sizeof(Vector3) * nWBed);
    BKA(screens, nScreen); BKA(fires, nFire); BKA(tvs, nTV); BKA(cars, nCar); BKA(conts, nCont); BKA(debs, nDeb); BKA(stairs, nStair); BKA(holes, nHole); BKA(pits, nPit);
    BKA(mapFoot, nMapFoot); bkPut(&B, mapFootH, sizeof(float) * nMapFoot); bkPut(&B, mapFootY, sizeof(float) * nMapFoot); bkPut(&B, mapFootF, sizeof(short) * nMapFoot);
    BKA(wsrc, nWs); BKA(xfs, nXf); BKA(bores, nBore); BKW(baseShrine); BKW(worldSolids); BKW(worldLights);
    BKA(subEnt, nSubEnt); BKA(subEx, nSubEx); BKW(SUB_Z); BKW(subX0); BKW(subX1);
    bkPut(&B, roadRast, sizeof(float) * RR_W * RR_H);
    bkPut(&B, hf, sizeof(float) * HF_N * HF_N); bkPut(&B, hfd, sizeof(float) * HF_N * HF_N);   // the ground heights as the build left them
    unsigned int end = 0x444E45u; BKW(end);
    // deflated in 16 MB pieces (the inflater's limit is 64 MB a call)
    BkBuf Z = {0}; const size_t PIECE = 16u << 20; int pieces = (int)((B.n + PIECE - 1) / PIECE); bkPut(&Z, &pieces, 4);
    for (int k = 0; k < pieces; k++) { size_t o = (size_t)k * PIECE; int rn = (int)(B.n - o < PIECE ? B.n - o : PIECE), zn = 0; unsigned char *z = CompressData(B.p + o, rn, &zn); if (!z) { free(B.p); free(Z.p); return; }
        bkPut(&Z, &rn, 4); bkPut(&Z, &zn, 4); bkPut(&Z, z, (size_t)zn); MemFree(z); }
    free(B.p);
    char path[800]; if (getenv("KIRI_BAKE") || !FileExists(P("Data/world.bake"))) snprintf(path, sizeof path, "%s", P("Data/world.bake")); else { ensureDir("Data/Userdata"); snprintf(path, sizeof path, "%s", P(TextFormat("Data/Userdata/world_%08x.bake", key))); }   // a mod's map or edited town: its own bake beside the shipped one
    bool ok = SaveFileData(path, Z.p, (int)Z.n);
    TraceLog(LOG_INFO, "BAKE saved%s (%d KB, raw %d KB, key %08x)", ok ? "" : " FAILED", (int)(Z.n / 1024), (int)(B.n / 1024), key); free(Z.p);
}
static bool bakeLoad(void) {
    if (getenv("KIRI_NOBAKE")) return false;
    char path[800]; snprintf(path, sizeof path, "%s", P(TextFormat("Data/Userdata/world_%08x.bake", bakeKey())));
    if (!FileExists(path)) snprintf(path, sizeof path, "%s", P("Data/world.bake"));
    if (!FileExists(path)) return false;
    int zn = 0; unsigned char *z = LoadFileData(path, &zn); if (!z) return false;
    unsigned char *raw = NULL; size_t n = 0; { int pieces = 0, at = 0; if (zn >= 4) memcpy(&pieces, z, 4); at = 4; bool bad = pieces <= 0 || pieces > 64;
        for (int k = 0; k < pieces && !bad; k++) { int rn = 0, pn = 0; if (at + 8 > zn) { bad = true; break; } memcpy(&rn, z + at, 4); memcpy(&pn, z + at + 4, 4); at += 8; if (pn <= 0 || at + pn > zn) { bad = true; break; }
            int got = 0; unsigned char *d = DecompressData(z + at, pn, &got); at += pn; if (!d || got != rn) { if (d) MemFree(d); bad = true; break; }
            raw = realloc(raw, n + (size_t)got); memcpy(raw + n, d, (size_t)got); n += (size_t)got; MemFree(d); }
        UnloadFileData(z); if (bad) { free(raw); TraceLog(LOG_WARNING, "BAKE unreadable: building"); return false; } }
    BkRd R = {raw, (size_t)n, 0, false}; unsigned int magic = 0, key = 0; BKR(magic); BKR(key);
    if (magic != 0x454B4142u || key != bakeKey()) { TraceLog(LOG_INFO, "BAKE out of date (key %08x, want %08x): building", key, bakeKey()); free(raw); return false; }
    for (int c = 0; c < NCH * NCH && !R.bad; c++) for (int t = 0; t < TL && !R.bad; t++) { MB *m = &mb[c][t]; int cnt = 0; BKR(cnt); if (cnt <= 0) continue;
        m->cap = cnt; m->cnt = cnt; m->v = malloc((size_t)cnt * 12); m->t = malloc((size_t)cnt * 8); m->n = malloc((size_t)cnt * 12); m->c = malloc((size_t)cnt * 4);
        bkGet(&R, m->v, (size_t)cnt * 12); bkGet(&R, m->t, (size_t)cnt * 8); bkGet(&R, m->n, (size_t)cnt * 12); bkGet(&R, m->c, (size_t)cnt * 4); }
    bkGet(&R, chMn, sizeof chMn); bkGet(&R, chMx, sizeof chMx); bkGet(&R, chAny, sizeof chAny);
    BKRA(sol, nSol, MAX_SOLID); bkGet(&R, cellN, sizeof cellN);
    for (int c = 0; c < GN * GN && !R.bad; c++) if (cellN[c]) { if (cellCap[c] < cellN[c]) { cellCap[c] = cellN[c]; cellL[c] = realloc(cellL[c], sizeof(int) * cellCap[c]); } bkGet(&R, cellL[c], (size_t)cellN[c] * sizeof(int)); }
    BKRA(ops, nOps, MAX_OPEN); BKRA(vends, nVend, MAX_VEND); BKRA(lights, nLight, MAX_LIGHT); BKRA(signs, nSign, MAX_SIGN); BKRA(lamps, nLamp, MAX_LAMP); BKRA(crates, nCrate, MAX_CRATE); BKRA(items, nItem, MAX_ITEM); BKRA(wards, nWard, MAX_WARD); BKRA(wBedMn, nWBed, MAX_WBED); bkGet(&R, wBedMx, sizeof(Vector3) * nWBed);
    BKRA(screens, nScreen, MAX_SCREEN); BKRA(fires, nFire, MAX_FIRE); BKRA(tvs, nTV, MAX_TV); BKRA(cars, nCar, MAX_CAR); BKRA(conts, nCont, MAX_CONT); BKRA(debs, nDeb, MAX_DEB); BKRA(stairs, nStair, MAX_STAIR); BKRA(holes, nHole, MAX_HOLE); BKRA(pits, nPit, MAX_PIT);
    BKRA(mapFoot, nMapFoot, MAX_MAPFOOT); bkGet(&R, mapFootH, sizeof(float) * nMapFoot); bkGet(&R, mapFootY, sizeof(float) * nMapFoot); bkGet(&R, mapFootF, sizeof(short) * nMapFoot);
    BKRA(wsrc, nWs, MAX_WS); BKRA(xfs, nXf, MAX_XF); BKRA(bores, nBore, MAX_BORE); BKR(baseShrine); BKR(worldSolids); BKR(worldLights);
    BKRA(subEnt, nSubEnt, 4); BKRA(subEx, nSubEx, 3); BKR(SUB_Z); BKR(subX0); BKR(subX1);
    if (!roadRast) roadRast = malloc(sizeof(float) * RR_W * RR_H);
    bkGet(&R, roadRast, sizeof(float) * RR_W * RR_H);
    bakeHeightfield(); bkGet(&R, hf, sizeof(float) * HF_N * HF_N); bkGet(&R, hfd, sizeof(float) * HF_N * HF_N);
    unsigned int end = 0; BKR(end);
    free(raw);
    if (R.bad || end != 0x444E45u) { TraceLog(LOG_WARNING, "BAKE unreadable: building"); return false; }
    TraceLog(LOG_INFO, "BAKE loaded: %d solids, %d containers, %d openings", nSol, nCont, nOps);
    return true;
}
// 0.9.14: a loading screen while the town is read in or built: what is being done, how far along, and a survival tip
static const char *loadTips[] = {"Boil river water before you drink it, or filter it through cloth and charcoal.", "A roof over your head and a lit room keep your mind together.",
    "Sleep in a bed: it rests you best, and you wake when something comes close.", "Cold drains you. Warm clothes, a fire, or a heated room keep you going.",
    "Creatures hear you run. Crouch and walk when you are close.", "A flashlight in one hand means one-handed swings. Put it away to hit harder.",
    "Searched places fill again some nights, far from where you are.", "Rotten food makes you sick. Cook meat, and eat what spoils first.",
    "Barricade a door and you can sleep behind it.", "Your mind goes over days, not minutes: keep fed, warm and under a roof."};
static void loadScreen(const char *what, float frac) {
    if (!IsWindowReady() || getenv("KIRI_NOLOADSCR")) return;
    static int tip = -1; if (tip < 0 || frac <= 0.01f) tip = GetRandomValue(0, (int)(sizeof loadTips / sizeof loadTips[0]) - 1);
    int w = GetScreenWidth(), h = GetScreenHeight(); float s = h / 720.0f;
    BeginDrawing(); ClearBackground((Color){8, 10, 12, 255});
    const char *tt = "A F T E R G L O W"; int fs = (int)(42 * s); DrawText(tt, (w - MeasureText(tt, fs)) / 2, (int)(h * 0.30f), fs, (Color){210, 205, 190, 255});
    int bw = (int)(w * 0.5f), bh = (int)(14 * s), bx = (w - bw) / 2, by = (int)(h * 0.55f);
    DrawRectangle(bx, by, bw, bh, (Color){30, 36, 38, 255}); DrawRectangle(bx, by, (int)(bw * clampf(frac, 0, 1)), bh, (Color){111, 214, 208, 255}); DrawRectangleLines(bx - 1, by - 1, bw + 2, bh + 2, (Color){80, 100, 100, 255});
    int f2 = (int)(18 * s); DrawText(what, bx, by - f2 - (int)(8 * s), f2, (Color){180, 176, 165, 255});
    const char *pc = TextFormat("%d%%", (int)(clampf(frac, 0, 1) * 100)); DrawText(pc, bx + bw - MeasureText(pc, f2), by - f2 - (int)(8 * s), f2, (Color){180, 176, 165, 255});
    int f3 = (int)(16 * s); const char *tp = loadTips[tip]; DrawText(tp, (w - MeasureText(tp, f3)) / 2, (int)(h * 0.70f), f3, (Color){140, 150, 150, 255});
    EndDrawing();
    if (getenv("KIRI_LOADSHOT") && frac > 0.55f && frac < 0.65f) TakeScreenshot("shot_loading.png");
}
// 0.9.15: only the faces that can be seen are kept. Two faces pressed together (the side of one box against the side of the next, a slab on a
// slab, a wall piece against a wall piece) hide each other: where a face lies in the same plane as an opposite-facing rectangle that covers it,
// it is never visible and is dropped from the chunk meshes (and so from the bake). Faces only partly covered stay.
typedef struct { int k0, k1, k2, k3; signed char sg; unsigned char layer; unsigned short chunk; int q; float u0, v0, u1, v1; bool rect; } HFace;
static int hfCmp(const void *A, const void *B) { const HFace *a = A, *b = B;
    if (a->k0 != b->k0) return a->k0 < b->k0 ? -1 : 1; if (a->k1 != b->k1) return a->k1 < b->k1 ? -1 : 1; if (a->k2 != b->k2) return a->k2 < b->k2 ? -1 : 1; if (a->k3 != b->k3) return a->k3 < b->k3 ? -1 : 1;
    if (a->sg != b->sg) return a->sg < b->sg ? -1 : 1; return a->u0 < b->u0 ? -1 : a->u0 > b->u0 ? 1 : 0; }
static void cullHidden(void) {
    double t0 = GetTime(); long nq = 0;
    for (int c = 0; c < NCH * NCH; c++) for (int t = 0; t < TL; t++) nq += mb[c][t].cnt / 6;
    HFace *F = malloc(sizeof(HFace) * (size_t)(nq ? nq : 1)); long nf = 0;
    for (int c = 0; c < NCH * NCH; c++) for (int t = 0; t < TL; t++) { MB *m = &mb[c][t]; if (m->cnt % 6) continue;
        for (int q = 0; q < m->cnt / 6; q++) { float *v = &m->v[q * 18];
            Vector3 a = {v[0], v[1], v[2]}, b = {v[3], v[4], v[5]}, cc = {v[6], v[7], v[8]}, d = {v[15], v[16], v[17]};
            Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(cc, a)); float L = Vector3Length(n); if (L < 1e-6f) continue; n = Vector3Scale(n, 1 / L);
            int sg = 1; if (fabsf(n.x) > 1e-4f ? n.x < 0 : fabsf(n.y) > 1e-4f ? n.y < 0 : n.z < 0) { sg = -1; n = Vector3Negate(n); }
            Vector3 ax = fabsf(n.y) < 0.9f ? (Vector3){0, 1, 0} : (Vector3){1, 0, 0}, U = Vector3Normalize(Vector3CrossProduct(n, ax)), V = Vector3CrossProduct(n, U);
            float dd = Vector3DotProduct(n, a), us[4], vs[4]; Vector3 P[4] = {a, b, cc, d};
            for (int k = 0; k < 4; k++) { us[k] = Vector3DotProduct(P[k], U); vs[k] = Vector3DotProduct(P[k], V); }
            HFace f = {(int)lroundf(n.x * 400), (int)lroundf(n.y * 400), (int)lroundf(n.z * 400), (int)lroundf(dd * 250), (signed char)sg, (unsigned char)t, (unsigned short)c, q,
                fminf(fminf(us[0], us[1]), fminf(us[2], us[3])), fminf(fminf(vs[0], vs[1]), fminf(vs[2], vs[3])), fmaxf(fmaxf(us[0], us[1]), fmaxf(us[2], us[3])), fmaxf(fmaxf(vs[0], vs[1]), fmaxf(vs[2], vs[3])), false};
            float area = L * 0.5f + Vector3Length(Vector3CrossProduct(Vector3Subtract(cc, a), Vector3Subtract(d, a))) * 0.5f, ba = (f.u1 - f.u0) * (f.v1 - f.v0);
            f.rect = ba > 1e-6f && fabsf(area - ba) < ba * 0.01f;   // an upright-to-its-plane rectangle: its bounds are its shape
            F[nf++] = f; } }
    qsort(F, (size_t)nf, sizeof(HFace), hfCmp);
    unsigned char *dead = calloc((size_t)nf, 1); long hidden = 0; const float E = 0.004f;
    for (long g0 = 0; g0 < nf;) { long g1 = g0; while (g1 < nf && F[g1].k0 == F[g0].k0 && F[g1].k1 == F[g0].k1 && F[g1].k2 == F[g0].k2 && F[g1].k3 == F[g0].k3) g1++;
        long m0 = g0; while (m0 < g1 && F[m0].sg < 0) m0++;   // [g0, m0): facing one way, [m0, g1): the other; each part sorted by u0
        for (int side = 0; side < 2; side++) { long a0 = side ? m0 : g0, a1 = side ? g1 : m0, b0 = side ? g0 : m0, b1 = side ? m0 : g1; if (a0 == a1 || b0 == b1) continue;
            float maxW = 0; for (long j = b0; j < b1; j++) if (F[j].rect) maxW = fmaxf(maxW, F[j].u1 - F[j].u0);
            for (long i = a0; i < a1; i++) { HFace *f = &F[i];
                long lo = b0, hi = b1; while (lo < hi) { long mid = (lo + hi) / 2; if (F[mid].u0 <= f->u0 + E) lo = mid + 1; else hi = mid; }   // the covers start at or left of f
                for (long j = lo - 1; j >= b0 && F[j].u0 >= f->u0 - maxW - E; j--) { HFace *g = &F[j];
                    if (g->rect && g->u0 <= f->u0 + E && g->u1 >= f->u1 - E && g->v0 <= f->v0 + E && g->v1 >= f->v1 - E) {
                        if (g->chunk == f->chunk && g->layer == f->layer && abs(g->q - f->q) == 1) continue;   // the back of a two-sided face (a sheet seen from both sides): keep both
                        dead[i] = 1; hidden++; break; } } } }
        g0 = g1; }
    // drop them (each chunk layer compacted in place)
    unsigned char **kill = calloc((size_t)NCH * NCH * TL, sizeof(unsigned char *));
    for (long i = 0; i < nf; i++) if (dead[i]) { size_t id = (size_t)F[i].chunk * TL + F[i].layer; if (!kill[id]) kill[id] = calloc((size_t)mb[F[i].chunk][F[i].layer].cnt / 6 + 1, 1); kill[id][F[i].q] = 1; }
    for (int c = 0; c < NCH * NCH; c++) for (int t = 0; t < TL; t++) { unsigned char *k = kill[(size_t)c * TL + t]; if (!k) continue; MB *m = &mb[c][t]; int o = 0;
        for (int q = 0; q < m->cnt / 6; q++) { if (k[q]) continue; if (o != q) { memmove(&m->v[o * 18], &m->v[q * 18], 72); memmove(&m->t[o * 12], &m->t[q * 12], 48); memmove(&m->n[o * 18], &m->n[q * 18], 72); memmove(&m->c[o * 24], &m->c[q * 24], 24); } o++; }
        m->cnt = o * 6; free(k); }
    free(kill); free(dead); free(F);
    TraceLog(LOG_INFO, "CULL %ld of %ld faces hidden against another face and dropped (%.1f s)", hidden, nf, GetTime() - t0);
    {   // the insides of buildings (rooms, stairs, furniture: anything wholly within a footprint, below its roof) go to the close-up layer too:
        // from further off they are walls away or behind dark windows in the fog
        const float G = 0.5f, X0 = CH_X0, Z0 = CH_Z0; int GW = (int)(NCH * CH_SZ / G); short *fp = calloc((size_t)GW * GW, sizeof(short));
        for (int f = 0; f < nMapFoot && f < 32000; f++) { Rectangle r = mapFoot[f]; float sh2 = 0.35f; if (r.width < 2 * sh2 + 0.2f || r.height < 2 * sh2 + 0.2f) continue;
            Vector3 c4[4] = {{r.x, 0, r.y}, {r.x + r.width, 0, r.y}, {r.x, 0, r.y + r.height}, {r.x + r.width, 0, r.y + r.height}}; float mnx = 1e9f, mxx = -1e9f, mnz = 1e9f, mxz = -1e9f;
            for (int k = 0; k < 4; k++) { Vector3 w4 = xfP(mapFootF[f], c4[k]); mnx = fminf(mnx, w4.x); mxx = fmaxf(mxx, w4.x); mnz = fminf(mnz, w4.z); mxz = fmaxf(mxz, w4.z); }
            for (int J = (int)((mnz - Z0) / G); J <= (int)((mxz - Z0) / G); J++) for (int I = (int)((mnx - X0) / G); I <= (int)((mxx - X0) / G); I++) { if (I < 0 || J < 0 || I >= GW || J >= GW) continue;
                Vector3 l = xfInv(mapFootF[f], (Vector3){X0 + (I + 0.5f) * G, 0, Z0 + (J + 0.5f) * G});
                if (l.x > r.x + sh2 && l.x < r.x + r.width - sh2 && l.z > r.y + sh2 && l.z < r.y + r.height - sh2) fp[(size_t)J * GW + I] = (short)(f + 1); } }
        long moved = 0;
        for (int c = 0; c < NCH * NCH; c++) for (int t = 0; t < T_COUNT; t++) { MB *m = &mb[c][t], *dm = &mb[c][t + T_COUNT]; if (!m->cnt || t == T_ROOF || t == T_GLASS) continue; int o = 0;
            for (int q = 0; q < m->cnt / 6; q++) { float *v = &m->v[q * 18]; float mnx = 1e9f, mxx = -1e9f, mnz = 1e9f, mxz = -1e9f, mxy = -1e9f;
                for (int k = 0; k < 6; k++) { mnx = fminf(mnx, v[k * 3]); mxx = fmaxf(mxx, v[k * 3]); mnz = fminf(mnz, v[k * 3 + 2]); mxz = fmaxf(mxz, v[k * 3 + 2]); mxy = fmaxf(mxy, v[k * 3 + 1]); }
                bool in = true; int fid = 0;
                for (int k = 0; k < 4 && in; k++) { float x = (k & 1) ? mxx : mnx, z = (k & 2) ? mxz : mnz; int I = (int)((x - X0) / G), J = (int)((z - Z0) / G); int id = (I < 0 || J < 0 || I >= GW || J >= GW) ? 0 : fp[(size_t)J * GW + I]; if (!id || (fid && id != fid)) in = false; fid = id; }
                if (in && mxy > mapFootY[fid - 1] + mapFootH[fid - 1] - 0.4f) in = false;   // (the roof and anything on it stays)
                if (in) { for (int k = 0; k < 6; k++) mbPush(dm, (Vector3){v[k * 3], v[k * 3 + 1], v[k * 3 + 2]}, (Vector2){m->t[q * 12 + k * 2], m->t[q * 12 + k * 2 + 1]}, (Vector3){m->n[q * 18 + k * 3], m->n[q * 18 + k * 3 + 1], m->n[q * 18 + k * 3 + 2]},
                        (Color){m->c[q * 24 + k * 4], m->c[q * 24 + k * 4 + 1], m->c[q * 24 + k * 4 + 2], m->c[q * 24 + k * 4 + 3]}); moved++; continue; }
                if (o != q) { memmove(&m->v[o * 18], &m->v[q * 18], 72); memmove(&m->t[o * 12], &m->t[q * 12], 48); memmove(&m->n[o * 18], &m->n[q * 18], 72); memmove(&m->c[o * 24], &m->c[q * 24], 24); } o++; }
            m->cnt = o * 6; }
        free(fp); TraceLog(LOG_INFO, "CULL %ld faces inside buildings drawn only close by", moved); }
}
static void genWorld(unsigned int seed) {
    double gwT0 = GetTime(); loadScreen("Laying out the town", 0.02f);
    freeWorld();
    if (roadRast) for (int i = 0; i < RR_W * RR_H; i++) roadRast[i] = -1e9f;   // a rebuilt world draws its roads again
    handDoorsCollect(); jpDoorsHand = 0;
    raRooms = raBad = 0; raList[0] = 0; jpDoorsAdded = jpRoomsShut = jpDoorsPruned = jpToiletPass = jpToiletCorner = jpToiletZero = 0; jpToiletOne[0] = jpToiletOne[1] = 0; memset(raHist, 0, sizeof raHist);
    free(cover); cover = calloc((size_t)CV_W * CV_H, 1);
    rs = 20031103u;   // 0.9.12: the town plan too comes out the same every time (it used whatever the generator was left at)
    { static bool warm = false; bool haveBake = !getenv("KIRI_NOBAKE") && !getenv("KIRI_BAKE") && (FileExists(P("Data/world.bake")) || FileExists(P(TextFormat("Data/Userdata/world_%08x.bake", bakeKey())))); if (!warm && !haveBake) { warm = true; hfReady = false; layoutInit(); bakeHeightfield(); rs = 20031103u; } }   // 0.9.12: the plan reads masks its own first pass leaves behind: a first pass makes every build the same
    hfReady = false; layoutInit(); TraceLog(LOG_INFO, "GENTIME layoutInit %.2f s rs %u", GetTime() - gwT0, rs); loadScreen("Loading the town", 0.3f);
    rs = 20031103u; worldSeed = seed;   // the town is fixed: same streets, buildings and rooms every run
    if (bakeLoad()) { free(cover); cover = NULL; loadScreen("Building the streets", 0.6f); finalizeMeshes(); loadScreen("Shaping the ground", 0.8f); genTerrain(); loadScreen("Waking up", 1.0f); rs = seed ? seed : 1; TraceLog(LOG_INFO, "GENTIME baked world %.2f s", GetTime() - gwT0); worldPrint("baked"); return; }   // 0.9.12: the baked world
    // subway stairwells cut holes into the ground; the city opens onto the wilds (no perimeter wall)
    nHole = 0;
    {   // road surface: tiles only where no sidewalk block covers it
        for (int i = 0; i <= NB; i++) for (int j = 0; j <= NB; j++) {
            if (nodeOn(i, j)) tileBox(T_ASPHALT, (Rectangle){i * PITCH, j * PITCH, ROADW, ROADW}, -0.5f, 0, WHITE, 16);
            if (segV(i, j)) tileBox(T_ASPHALT, (Rectangle){i * PITCH, ROADW + j * PITCH, ROADW, BLOCK}, -0.5f, 0, WHITE, 16);
            if (segH(i, j)) tileBox(T_ASPHALT, (Rectangle){ROADW + i * PITCH, j * PITCH, BLOCK, ROADW}, -0.5f, 0, WHITE, 16);
        }
    }
    // road markings
    for (int i = 0; i <= NB; i++) {
        float c = i * PITCH + ROADW / 2;
        for (int j = 0; j < NB; j++) {
            float s0 = ROADW + j * PITCH;
            for (float u = s0 + 1; u < s0 + BLOCK - 1; u += 3) {
                if (segV(i, j)) box(T_PLAIN, V3(c - 0.07f, 0, u), V3(c + 0.07f, 0.05f, u + 1.5f), rgb(190, 190, 180), false, 16);
                if (segH(j, i)) box(T_PLAIN, V3(u, 0, c - 0.07f), V3(u + 1.5f, 0.05f, c + 0.07f), rgb(190, 190, 180), false, 16);
            }
        }
        for (int j = 0; j <= NB; j++) {   // crosswalks next to intersection (i,j)
            float ix = i * PITCH, iz = j * PITCH;
            if (iz + ROADW + 3.5f < CITY && segV(i, j)) for (float u = ix + 0.6f; u < ix + ROADW - 0.4f; u += 1.0f) box(T_PLAIN, V3(u, 0, iz + ROADW + 0.5f), V3(u + 0.5f, 0.05f, iz + ROADW + 3.0f), rgb(200, 200, 190), false, 16);
            if (ix + ROADW + 3.5f < CITY && segH(i, j)) for (float u = iz + 0.6f; u < iz + ROADW - 0.4f; u += 1.0f) box(T_PLAIN, V3(ix + ROADW + 0.5f, 0, u), V3(ix + ROADW + 3.0f, 0.05f, u + 0.5f), rgb(200, 200, 190), false, 16);
        }
    }
    // blocks
    for (int bi = 0; bi < NB; bi++) for (int bj = 0; bj < NB; bj++) {
        float x0 = ROADW + bi * PITCH, z0 = ROADW + bj * PITCH;
        int bk = blockKindA[bi][bj];
        if (bk == BK_GONE) continue;
        if (bk == BK_PLAZA) { genPlaza(x0, z0, bi, bj); continue; }
        groundBox(T_SIDEWALK, (Rectangle){x0, z0, BLOCK, BLOCK}, 0, SIDEH, WHITE, true, 0);   // collision only
        nFoot = 0;
        genPoles(x0, z0);
        if (bk == BK_STATION) genStation(x0, z0);
        else if (bk == BK_PARK) genPark(x0, z0);
        else if (bk == BK_OLD) genOldTown(x0, z0, bi, bj);
        else if (bk == BK_MARKET) genMarket(x0, z0);
        else genBlock(x0, z0, bi, bj);
        for (int f = 0; f < nFoot && nMapFoot < MAX_MAPFOOT; f++) { mapFootH[nMapFoot] = footH[f]; mapFootY[nMapFoot] = 0; mapFootF[nMapFoot] = 0; mapFoot[nMapFoot++] = foots[f]; }
        {   // visible sidewalk: tiles, cut around subway holes and building floors
            Rectangle cut[MAX_FOOT + MAX_HOLE]; int nc = 0;
            for (int i = 0; i < nFoot; i++) cut[nc++] = foots[i];
            for (int i = 0; i < nHole; i++) cut[nc++] = holes[i];
            cutBox(T_SIDEWALK, (Rectangle){x0, z0, BLOCK, BLOCK}, 0, SIDEH, WHITE, ALL, cut, nc);
        }
    }
    bakeHeightfield();
    loadScreen("Building the town (first start: it is kept for next time)", 0.4f); genLayoutWorld(); TraceLog(LOG_INFO, "GENTIME after genLayoutWorld %.2f s rs %u nSol %d nCont %d", GetTime() - gwT0, rs, nSol, nCont);
    genObjs();   // placed objects (Mod Maker Build tab)
    // scarce extras: 2 axes, 1 katana, 3 ammo stashes
    int want[6] = {IT_AXE, IT_AXE, IT_KATANA, IT_AMMO, IT_AMMO, IT_AMMO};
    for (int w = 0; w < 6; w++) {
        for (int tries = 0; tries < 200; tries++) {
            int o = ri(nOps > 0 ? nOps : 1);
            if (nOps == 0) break;
            Open *op = &ops[o];
            Vector3 c = opCenter(op);
            Vector3 inward = Vector3Negate(opNormal(op));
            Vector3 p = Vector3Add(c, Vector3Scale(inward, 1.6f));
            if (Vector3Distance(p, V3(SPAWN_X, 0, SPAWN_Z)) < 60 && want[w] != IT_AMMO) continue;
            if (!pointFree(p.x, p.z, 0.25f, SIDEH + 0.05f)) continue;
            addItem(V3(p.x, SIDEH, p.z), want[w], want[w] == IT_AMMO ? 2 : 1);
            break;
        }
    }
    genWilds();
    genWater();
    worldSolids = nSol; worldLights = nLight;
    for (int i = 0; i < nDoorLate; i++) if (doorLate[i] >= 0) sol[doorLate[i]].off = false; nDoorLate = 0;   // 0.9.8: the shut inner doors
    if (getenv("KIRI_SWLOG")) { int n = 0; for (int i = 0; i < nOps && n < 400; i++) if (opInner[i] && ops[i].fy < 1) { n++; if (n % 40) continue; Vector3 c = xfP(ops[i].f, Vector3Scale(Vector3Add(ops[i].mn, ops[i].mx), 0.5f)), a = xfD(ops[i].f, ops[i].axis == 1 ? V3(0, 0, 1) : V3(1, 0, 0)); TraceLog(LOG_INFO, "INDOOR %.2f %.2f n %.2f %.2f st %d", c.x, c.z, a.x, a.z, ops[i].state); } }
    TraceLog(LOG_INFO, "WINFILL %d windows walled up where an inner wall meets them", jpWinFilled); jpWinFilled = 0;
    if (nHandDoor) TraceLog(LOG_INFO, "HANDDOORS %d doorway markers, %d doorways cut", nHandDoor, jpDoorsHand);
    TraceLog(LOG_INFO, "HOUSEDETAILS %d wall details left off (they reached into another building's lot)", bdSkipped); bdSkipped = 0;
    TraceLog(LOG_INFO, "GENTIME total %.2f s", GetTime() - gwT0); TraceLog(LOG_INFO, "WORLD: %d solids, %d containers, %d stairs, %d junk piles, %d openings, %d water sources, %d buildings, %d basements, %d lights, %d signs, %d frames", nSol, nCont, nStair, nDeb, nOps, nWs, nMapFoot, nPit, nLight, nSign, nXf);
    for (int i = 0; i < nPit && i < 3; i++) { Vector3 c = xfP(pits[i].f, V3(pits[i].r.x + pits[i].r.width / 2, 0, pits[i].r.y + pits[i].r.height / 2)); TraceLog(LOG_INFO, "PIT %d at %.1f %.1f", i, c.x, c.z); }
    #define GFRD(x_, z_) ({ float r_ = roadRastAt((x_), (z_)); r_ > ROADY - 0.05f && r_ < SIDEH - 0.06f; })
    #define gfRoadNear(x_, z_) (paveD(x_, z_) < 0.5f)   // (a drawn street there or at a corner of the cell: the clipped paving meets it)
    {   // town ground that has collision but nothing drawn on it: paving, laid in strips along x, a hair under the surfaces round it
        int filled = 0;
        for (int j = 0; j < CV_H; j++) for (int i = 0; i < CV_W;) {
            #define CVNEED(ii) ({ float x_ = CV_X0 + ((ii) + 0.5f) * 0.5f, z_ = CV_Z0 + (j + 0.5f) * 0.5f; !cover[j * CV_W + (ii)] && cityLand(x_, z_) && !gfRoadNear(x_, z_) && !inHole(x_, z_) && !inPit(x_, z_) && fabsf(baseGroundY(x_, z_, SIDEH + 1) - SIDEH) < 0.05f && ceilAt(V3(x_, SIDEH + 0.05f, z_), 0.01f) > SIDEH + 0.3f; })
            if (!CVNEED(i)) { i++; continue; } int i2 = i; while (i2 + 1 < CV_W && CVNEED(i2 + 1)) i2++;
            #undef CVNEED
            float x0 = CV_X0 + i * 0.5f, x1 = CV_X0 + (i2 + 1) * 0.5f, z0 = CV_Z0 + j * 0.5f, z1 = z0 + 0.5f, y = SIDEH - 0.012f;
            quad(T_SIDEWALK, V3(x0, y, z1), V3(x1, y, z1), V3(x1, y, z0), V3(x0, y, z0), V3(0, 1, 0), WHITE); filled += i2 - i + 1; i = i2 + 1; }
        TraceLog(LOG_INFO, "GROUNDFILL %d half-metre cells of bare town ground paved", filled);
        free(cover); cover = NULL; }
    if (!getenv("KIRI_NOCULL")) cullHidden();
    bakeSave();
    loadScreen("Building the streets", 0.75f); finalizeMeshes();
    loadScreen("Shaping the ground", 0.88f); genTerrain(); loadScreen("Waking up", 1.0f);
    worldPrint("built");
    rs = seed ? seed : 1;   // runs differ from here on: creatures, weather, events
}

// ============================================================ physics
static void resolve(Vector3 *p, float r, float h, float step) {
    query(p->x - r - 0.1f, p->z - r - 0.1f, p->x + r + 0.1f, p->z + r + 0.1f);
    for (int k = 0; k < qn; k++) {
        Solid *s = &sol[qb[k]];
        if (s->mx.y <= p->y + step) continue;
        if (s->mn.y >= p->y + h) continue;
        Vector3 L = solL(s, *p);   // push out in the solid's own frame, then back to the world
        float cx = clampf(L.x, s->mn.x, s->mx.x), cz = clampf(L.z, s->mn.z, s->mx.z);
        float dx = L.x - cx, dz = L.z - cz, d2 = dx * dx + dz * dz;
        if (d2 < r * r) {
            if (d2 > 1e-8f) { float d = sqrtf(d2); L.x += dx / d * (r - d); L.z += dz / d * (r - d); }
            else {
                float l = L.x - s->mn.x, rr = s->mx.x - L.x, t = L.z - s->mn.z, b = s->mx.z - L.z;
                float m = fminf(fminf(l, rr), fminf(t, b));
                if (m == l) L.x = s->mn.x - r; else if (m == rr) L.x = s->mx.x + r; else if (m == t) L.z = s->mn.z - r; else L.z = s->mx.z + r;
            }
            Vector3 Wp = s->f ? xfP(s->f, L) : L; p->x = Wp.x; p->z = Wp.z;
        }
    }
    if (p->y > -6 && hfReady && !cityLand(p->x, p->z) && !inBore(p->x, p->z, p->y) && seaDepth(p->x, p->z) > 0.05f) {   // the sea and the river push you back to shore
        for (int it = 0; it < 16 && seaDepth(p->x, p->z) > 0.05f; it++) {
            float gx = terrainH(p->x + 1, p->z) - terrainH(p->x - 1, p->z), gz = terrainH(p->x, p->z + 1) - terrainH(p->x, p->z - 1), L = sqrtf(gx * gx + gz * gz);
            if (L < 1e-4f) break; p->x += gx / L * 0.25f; p->z += gz / L * 0.25f; } }
    p->x = clampf(p->x, -WEST + 4, CITY + WILD - 4); p->z = clampf(p->z, -WILD + 4, CITY + WILD - 4);
}
static float groundAt(Vector3 p, float r, float step) {
    float b = baseGroundY(p.x, p.z, p.y);
    float g = p.y > b - 1.2f ? b : -1e9f; float rr = r * 0.7f;
    query(p.x - rr, p.z - rr, p.x + rr, p.z + rr);
    for (int k = 0; k < qn; k++) {
        Solid *s = &sol[qb[k]]; Vector3 L = solL(s, p);
        if (L.x > s->mn.x - rr && L.x < s->mx.x + rr && L.z > s->mn.z - rr && L.z < s->mx.z + rr)
            if (s->mx.y <= p.y + step && s->mx.y > g) g = s->mx.y;
    }
    return g;
}
static float ceilAt(Vector3 p, float r) {
    float c = 1e9f; float rr = r * 0.7f;
    query(p.x - rr, p.z - rr, p.x + rr, p.z + rr);
    for (int k = 0; k < qn; k++) {
        Solid *s = &sol[qb[k]]; Vector3 L = solL(s, p);
        if (L.x > s->mn.x - rr && L.x < s->mx.x + rr && L.z > s->mn.z - rr && L.z < s->mx.z + rr)
            if (s->mn.y >= p.y + 0.4f && s->mn.y < c) c = s->mn.y;
    }
    return c;
}
static bool findLedge(Vector3 p, Vector3 f, Vector3 *dest) {
    for (float d = 0.45f; d <= 1.05f; d += 0.2f) {
        float x = p.x + f.x * d, z = p.z + f.z * d; float best = -1; bool blocked = false;
        query(x - 0.05f, z - 0.05f, x + 0.05f, z + 0.05f);
        for (int k = 0; k < qn; k++) {
            Solid *s = &sol[qb[k]]; Vector3 L = solL(s, (Vector3){x, 0, z});
            if (L.x < s->mn.x || L.x > s->mx.x || L.z < s->mn.z || L.z > s->mx.z) continue;
            float dh = s->mx.y - p.y;
            if (dh > 0.45f && dh <= 2.45f) { if (s->mx.y > best) best = s->mx.y; }
            else if (dh > 2.45f && s->mn.y < p.y + 2.45f) blocked = true;
        }
        if (blocked) return false;
        if (best > 0) {
            bool ok = true;
            query(x - 0.28f, z - 0.28f, x + 0.28f, z + 0.28f);
            for (int k = 0; k < qn; k++) {
                Solid *s = &sol[qb[k]]; Vector3 L = solL(s, (Vector3){x, 0, z});
                if (L.x + 0.25f < s->mn.x || L.x - 0.25f > s->mx.x || L.z + 0.25f < s->mn.z || L.z - 0.25f > s->mx.z) continue;
                if (s->mn.y < best + 1.7f && s->mx.y > best + 0.02f) { ok = false; break; }
            }
            if (ok && (!lineOfSight(V3(p.x, best + 0.15f, p.z), V3(x, best + 0.15f, z)) || !lineOfSight(V3(p.x, best + 1.2f, p.z), V3(x, best + 1.2f, z)))) ok = false;   // 0.9.13: the way over the ledge is open (never through a wall)
            if (ok) { *dest = V3(x, best, z); return true; }
        }
    }
    return false;
}
static Vector3 opCenter(Open *o) { return xfP(o->f, Vector3Scale(Vector3Add(o->mn, o->mx), 0.5f)); }   // world
static Vector3 opNormal(Open *o) { return xfD(o->f, o->axis == 1 ? V3(0, 0, o->side) : V3(o->side, 0, 0)); }
static int facingOpening(Vector3 eyeP, Vector3 f, float maxD, int wantType, int wantState) {
    int best = -1; float bd = maxD;
    for (int i = 0; i < nOps; i++) {
        Open *o = &ops[i];
        if (wantType >= 0 && o->type != wantType) continue;
        if (wantState >= 0 && o->state != wantState) continue;
        Vector3 c = opCenter(o);
        Vector3 d = V3(c.x - eyeP.x, 0, c.z - eyeP.z);
        float dist = Vector3Length(d);
        if (dist > bd || dist < 0.01f) continue;
        if (o->type == OP_WINDOW ? (eyeP.y < o->mn.y - 1.7f || eyeP.y > o->mn.y + 0.3f) : (eyeP.y < o->mn.y - 0.7f || eyeP.y > o->mx.y - 0.6f)) continue;   // 0.9.11: on its floor (no doors through floors and ceilings)
        Vector3 fl = Vector3Normalize(V3(f.x, 0, f.z));
        if (Vector3DotProduct(Vector3Scale(d, 1.0f / dist), fl) < 0.55f) continue;
        if (!reachClear(V3(eyeP.x, eyeP.y + 1.2f, eyeP.z), c, 0)) continue;   // 0.9.13: not through a wall
        bd = dist; best = i;
    }
    return best;
}

// ============================================================ particles / messages
static void spawnParts(Vector3 p, int n, int t, Color tint, float spd, float size) {
    for (int k = 0; k < n; k++) for (int i = 0; i < MAX_PART; i++) if (parts[i].life <= 0) {
        parts[i] = (Part){p, V3(fr(-spd, spd), fr(0.5f, spd * 1.5f), fr(-spd, spd)), fr(0.6f, 1.4f), size * fr(0.6f, 1.3f), p.y - 2.0f, t, tint};
        break;
    }
}
static void keySubst(char *buf, size_t n);
static void say(const char *s) { snprintf(msg, sizeof msg, "%s", s); keySubst(msg, sizeof msg); msgT = 3.0f; }
static bool netNoiseFwd(Vector3 p, float r);   // zk_net.h: on a client, send the noise to the host instead
static void alertAll(Vector3 p, float radius) {
    // noise: they come to where the sound was, not to where you are
    if (netNoiseFwd(p, radius)) return;   // the creatures live on the host
    for (int i = 0; i < nCr; i++) if (crs[i].on && crs[i].type != 4 && crs[i].state == CS_WANDER && Vector3Distance(crs[i].pos, p) < radius) {   // spirits ignore noise
        crs[i].state = CS_CHASE; crs[i].lastKnown = Vector3Add(p, V3(fr(-1.5f, 1.5f), 0, fr(-1.5f, 1.5f))); crs[i].losT = 0; }
}
static void breakWindow(Open *o) {
    if (o->state != 0) return;
    o->state = 1; if (o->sid >= 0) sol[o->sid].off = true;
    spawnParts(opCenter(o), 14, T_GLASS, rgb(180, 200, 220), 2.5f, 0.07f);
    playAt(sGlass, opCenter(o), 40, 0.9f);
    alertAll(opCenter(o), 26);
}

// ============================================================ input indirection (scripted demo recorder)
typedef struct { bool on; unsigned char down[512], pressed[512]; bool lmb, lmbP; Vector2 md; float wheel; } VIn;
static VIn vin;
static bool KD(int k) { return vin.on ? vin.down[k] : IsKeyDown(k); }
static bool KP(int k) { return vin.on ? vin.pressed[k] : IsKeyPressed(k); }
static bool MD(void) { return vin.on ? vin.lmb : IsMouseButtonDown(MOUSE_BUTTON_LEFT); }
static bool MP(void) { return vin.on ? vin.lmbP : IsMouseButtonPressed(MOUSE_BUTTON_LEFT); }
static Vector2 padLookPx(void); static bool inputLocked;
static Vector2 MDel(void) { if (inputLocked) return (Vector2){0, 0}; if (vin.on) return vin.md; Vector2 m = GetMouseDelta(); if (gs.invertY) m.y = -m.y; return Vector2Add(m, padLookPx()); }
static float MWheel(void) { return vin.on ? vin.wheel : GetMouseWheelMove(); }
#include "zk_input.h"

// ============================================================ game reset
#include "zk_animdef.h"
static bool videoMode = false; static int mangaStep = 0; static bool mangaAll = true;   // reading: spreads turned so far; read to the end
#define MANGA_T 7.0f   // seconds of reading a manga: lift, open, three page turns, close
static void mangaRegen(int vol);
static int vmSwingN = -1; static bool vmSpray = false;   // viewmodel stills (KIRI_VM): which way a swing goes, the extinguisher spraying
#include "zk_inv.h"
enum { CH_GOD, CH_STAM, CH_NEEDS, CH_AMMO, CH_WEAR, CH_ONEHIT, CH_NOCLIP, CH_PEACE, CH_TIME, CH_LIGHT, CH_N };
static struct { bool avail, menu, on[CH_N]; int key; float speed, frozenTod; char mod[64]; } cht = {.speed = 1, .key = KEY_F8};   // cheat menu state (zk_cheat.h)
// ---- multiplayer state shared with the creature and player code (zk_net.h does the networking)
#define MP_MAX 8
enum { NM_OFF, NM_HOST, NM_CLIENT };
static int netMode = NM_OFF, mySlot = 0; static bool netPvp = false;
typedef struct { unsigned int ip; unsigned short port; } NetAddr;
typedef struct { bool on, alive, flash; Vector3 pos, shown; float yaw, pitch, hp, shownYaw; short held, wear[4]; char name[16]; NetAddr addr; double heard;
    unsigned char ev, evDone; bool evInit; float stepAcc; Vector3 stepLast;
    unsigned char an, act, evAnim; bool animInit; float ph, spd, swT, swDur, shotT, deadK, airK, sprK, blkK, slpK, clbK, aimK, flK, actT, breathT; int swV; Vector3 prevShown; } RPlayer;   // an: their movement flags, act: the gesture they are making (ANIM_*); the rest drives how they are drawn   // ev: their shot / swing counters (3 bits each), for sounds
static bool gRigTest = false;   // KIRI_RIGTEST: other players drawn without a session
static unsigned char netShotN = 0, netSwingN = 0;   // mine, sent in the state flags
static RPlayer rps[MP_MAX];   // every player in the session by slot (the host is slot 0); rps[mySlot] is unused (that is pl)
static void netPlayerDamage(int slot, float dmg, float bleed);   // creature or PvP damage to a remote player
static void netPlayerDamageS(int slot, float dmg, float bleed, float sick);
static void netCreatureHit(int idx, float dmg);                   // a client hit a creature: the host applies it
static void netCreatureStun(int idx, float s);                    // a client sprayed one: the host staggers it
// 0.9.1 (zk_extra.h)
static void throwHeld(Vector3 eye, Vector3 aim); static bool extraPrompt(Vector3 eye, Vector3 aim); static void bodyFromCreature(int i);
static void drawBodyCont(Cont *c); static void drawExtras(Vector3 eye, float t); static bool sprayOn; static float rainK; static float wetDry(void);
static void cheatsReset(void);
#include "zk_player.h"

// ============================================================ sanity
static void updateSanity(float dt, Vector3 aim) {
    Vector3 eye = Vector3Add(pl.pos, V3(0, 1.6f, 0));
    pl.roof = ceilAt(pl.pos, 0.3f) < pl.pos.y + 9;
    pl.nearFire = false;
    for (int i = 0; i < nFire; i++) if (fires[i].on) {
        fires[i].life -= dt;
        if (fires[i].life <= 0) { fires[i].on = false; if (fires[i].light >= 0) lights[fires[i].light].mode = 2; continue; }
        if (Vector3Distance(fires[i].pos, pl.pos) < 4.5f) pl.nearFire = true;
    }
    float target = pl.nearFire ? 95 : fminf(90, (pl.roof ? 55 : 22) + wearWarm() * (pl.roof ? 0.6f : 1.0f) * (1 - pl.wet / 150.0f)) - pl.wet * 0.3f;   // clothes keep you warm, most of all outdoors; wet ones much less
    pl.warmth += (target - pl.warmth) * dt * (pl.nearFire ? 0.04f : 0.008f);   // 0.9.8: slower both ways
    if (!pl.sleeping) pl.rest = fmaxf(0, pl.rest - dt * 100.0f / 2000.0f * trMul(7));   // 0.9.8: was 900
    if (!pl.sleeping && pl.watchT <= 0) pl.boredom = fminf(100, pl.boredom + dt * 100.0f / 300.0f);
    int visible = 0; float nearest = 1e9f;
    for (int i = 0; i < nCr; i++) {
        Cr *c = &crs[i]; if (!c->on || c->state == CS_DEAD) continue;
        Vector3 d = Vector3Subtract(crCenter(c), eye); float L = Vector3Length(d);
        if (L < nearest) nearest = L;
        if (L < 30 && Vector3DotProduct(Vector3Scale(d, 1 / L), aim) > 0.75f && (L < 12 || pl.flash) && L < gFogSight && lineOfSight(eye, crCenter(c))) visible++;   // (only what you can actually see wears on you)
    }
    pl.peaceT = nearest > 25 ? pl.peaceT + dt : 0;
    {   // 0.9.14: panic (heart racing): what you can see coming, and how close, drives it up fast; it ebbs slowly once you are clear
        float tgt = fminf(100, (float)visible * 22 + (nearest < 6 ? 35 : nearest < 12 ? 15 : 0)) * (pl.painT > 0 ? 0.6f : 1) * (pl.trS == 0 ? 1 : 1);
        if (pl.sleeping) tgt = 0;
        gPanic += (tgt - gPanic) * (tgt > gPanic ? 1.2f : 0.06f) * dt; gPanic = clampf(gPanic, 0, 100); }
    float g = 0, l = 0;
    if (pl.food > 60 && pl.water > 60) g += 0.25f;
    if (pl.peaceT > 20) g += 0.35f;
    if (pl.roof) g += 0.25f;
    if (pl.warmth > 60) g += 0.2f;
    if (pl.rest > 60) g += 0.15f;
    if (pl.sleeping) g += 0.6f;
    // (+ human connection: no other humans exist until multiplayer — reserved)
    if (pl.food < 25 || pl.water < 25) l += 0.5f;
    float la = fminf((float)visible, 4) * 0.35f;   // (0.9.14: what is acute wears faster than the slow grind below)
    if (!pl.roof) l += 0.12f;
    if (pl.warmth < 35) l += 0.4f;
    if (pl.rest < 25) l += 0.4f;
    if (pl.boredom > 70) l += 0.35f;
    { float wk = wildK(pl.pos); la += wk * 3.2f; if (wk > 0.3f) g *= 0.2f; }   // the hills eat your mind
    if (pl.pos.y < -40) l += 0.3f;
    if (pl.stage >= 2) g *= 0.5f;
    if (pl.sick > 30) l += 0.25f;
    if (pl.fracture == 1) l += 0.2f;
    if (dayK() < 0.2f && !pl.roof) l += 0.15f;   // the dark outside
    // 0.9.14: going mad takes days, not minutes: the steady grind (hunger, cold, the dark, no roof) an eightieth as fast as before, what you
    // see and the hills a tenth (a day is an hour of play: living rough with nothing going right takes some three days to break you)
    pl.sanity = clampf(pl.sanity + (g / 60.0f - (l / 80.0f + la / 10.0f) * trMul(8)) * dt, 0, 100);
    // permanent stages
    float thr = pl.stage == 0 ? 50 : pl.stage == 1 ? 30 : 12, need = pl.stage == 1 ? 900 : 600;   // (0.9.14: ten minutes or more down there before it sets in)
    if (pl.stage < 3) {
        if (pl.sanity < thr) pl.lowT += dt; else pl.lowT = fmaxf(0, pl.lowT - dt * 0.5f);
        if (pl.lowT > need) {
            pl.stage++; pl.lowT = 0;
            say(pl.stage == 1 ? "Sadness settles in. It will not leave." : pl.stage == 2 ? "Depression. Everything is heavier now." : "Insanity. Something else is steering you.");
            play(sHeart, 1.0f);
        }
    } else {
        pl.corrupt = fminf(100, pl.corrupt + dt * 100.0f / 600.0f * (pl.sanity < 12 ? 1.0f : 0.5f));
        if (pl.corrupt >= 100) pl.turned = true;
        // insane with a loaded revolver in hand: once a minute, a 1% chance the hand turns it on you
        static float turnRoll = 0; turnRoll += dt;
        if (turnRoll >= 60 && gs.disturb) { turnRoll = 0;
            bool god = cht.avail && cht.on[CH_GOD];
            if (pl.hands.t == IT_REVOLVER && pl.mag > 0 && !god && animId == ANIM_NONE && !pl.invOpen && !pl.mapOpen && !pl.sleeping && pl.watchT <= 0 && fr(0, 1) < 0.01f) {
                animPlay(ANIM_TURNGUN); pl.reloadT = 0; pl.blocking = false; say("Your hand is not yours."); } }
    }
}

// ============================================================ creatures
#include "zk_creat.h"
#include "zk_text.h"
#include "zk_surv.h"

// ============================================================ drawing
static Model cube[T_COUNT], cyl, scrQuad;
static RenderTexture2D scrRT;
static const char *bcast[] __attribute__((unused)) = {"A BRIGHT, GREEN FUTURE", "CLEAN WATER FOR|EVERY CITIZEN", "THANK YOU FOR|REMAINING CALM", "PLEASE STAY|INDOORS",
    "ECO-TOWER LIVING|2006", "THE MINISTRY|IS WITH YOU", "SMILE, NEIGHBOR!", "RELIEF IS|ON THE WAY", "BREATHE DEEPLY.|ALL IS WELL."};
static void updateBroadcast(float t) {
    const int W = 160, H = 96;
    BeginTextureMode(scrRT);
    float lost = hash2((int)(t / 2.5f), 1, 5);
    if (lost > 0.9f) {
        ClearBackground((Color){10, 14, 18, 255});
        for (int y = 0; y < H; y += 2) for (int x = 0; x < W; x += 4) { float v = hash2(x + (int)(t * 60), y, 2) * 120; DrawRectangle(x, y, 4, 2, (Color){(unsigned char)v, (unsigned char)v, (unsigned char)v, 255}); }
        if (jpOk) jpDrawFit(jpNoSignal, (Rectangle){0, H / 2 - 10, W, 20}, (Color){240, 240, 240, 255}, false); else DrawText("NO SIGNAL", W / 2 - MeasureText("NO SIGNAL", 10) / 2, H / 2 - 5, 10, (Color){240, 240, 240, 255});
        EndTextureMode(); return;
    }
    DrawRectangleGradientV(0, 0, W, H, (Color){70, 175, 225, 255}, (Color){150, 225, 210, 255});
    DrawCircleGradient(128, 18, 34, (Color){255, 255, 225, 230}, (Color){255, 255, 225, 0});
    DrawCircle(30, 130, 70, (Color){70, 180, 80, 255}); DrawCircle(135, 140, 80, (Color){55, 160, 70, 255});
    for (int k = 0; k < 6; k++) { float bx = fmodf(k * 31 + t * 6, W), by = H - fmodf(t * 10 + k * 17, H + 10);
        DrawCircleLines((int)bx, (int)by, 3 + k % 3, (Color){255, 255, 255, 150}); DrawPixel((int)bx - 1, (int)by - 1, WHITE); }
    int mi = (int)(t / 6) % JP_NBCAST;
    char line[2][96] = {"", ""}; const char *m = jpBcast[mi]; const char *bar = strchr(m, '|');
    if (bar) { snprintf(line[0], 96, "%.*s", (int)(bar - m), m); snprintf(line[1], 96, "%s", bar + 1); } else snprintf(line[0], 96, "%s", m);
    for (int l = 0; l < 2; l++) if (line[l][0]) { Rectangle lr = {6, (float)(bar ? 20 + l * 22 : 30), W - 12, 20};
        if (jpOk) { jpDrawFit(line[l], (Rectangle){lr.x + 1, lr.y + 1, lr.width, lr.height}, (Color){20, 70, 90, 255}, false); jpDrawFit(line[l], lr, WHITE, false); } }
    DrawRectangle(0, 80, W, 16, (Color){8, 50, 70, 230});
    if (jpOk) { Vector2 tm = MeasureTextEx(jpFont, jpTicker, 13, 1); float tx = W - fmodf(t * 28, tm.x + W); DrawTextEx(jpFont, jpTicker, (Vector2){tx, 81}, 13, 1, (Color){200, 250, 240, 255}); }
    DrawText("2006", 4, 3, 10, (Color){255, 255, 255, 200});
    float g = hash2((int)(t * 9), 0, 3);
    if (g > 0.8f) for (int k = 0; k < 5; k++) { int y = (int)(hash2(k, (int)(t * 9), 4) * H); int off = (int)((hash2(k, (int)(t * 9), 6) - 0.5f) * 30);
        DrawRectangle(off, y, W, 2 + k % 3, (Color){(unsigned char)(255 * hash2(k, 1, (int)(t * 9))), 40, 60, 160}); }
    EndTextureMode();
}
static Mesh genQuad(void) {
    Mesh m = {0};
    m.vertexCount = 4; m.triangleCount = 2;
    m.vertices = MemAlloc(12 * sizeof(float)); m.texcoords = MemAlloc(8 * sizeof(float)); m.normals = MemAlloc(12 * sizeof(float));
    m.indices = MemAlloc(6 * sizeof(unsigned short));
    float v[12] = {-0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0.5f, 0.5f, 0, -0.5f, 0.5f, 0}, tc[8] = {0, 0, 1, 0, 1, 1, 0, 1};
    unsigned short id[6] = {0, 1, 2, 0, 2, 3};
    memcpy(m.vertices, v, sizeof v); memcpy(m.texcoords, tc, sizeof tc); memcpy(m.indices, id, sizeof id);
    for (int i = 0; i < 4; i++) { m.normals[i * 3] = 0; m.normals[i * 3 + 1] = 0; m.normals[i * 3 + 2] = 1; }
    UploadMesh(&m, false);
    return m;
}
static void drawM(Model *m, Matrix M, Color tint) { m->transform = M; DrawModel(*m, V3(0, 0, 0), 1.0f, tint); }
static void drawBox(int t, Vector3 mn, Vector3 mx, Color tint) {
    Vector3 c = Vector3Scale(Vector3Add(mn, mx), 0.5f), s = Vector3Subtract(mx, mn);
    drawM(&cube[t], MatrixMultiply(MatrixScale(s.x, s.y, s.z), MatrixTranslate(c.x, c.y, c.z)), tint);
}
static Matrix frameM(Matrix parent, Vector3 pivot, float rx, float ry, float rz) {
    return MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixRotateZ(rz), MatrixRotateX(rx)), MatrixRotateY(ry)), MatrixTranslate(pivot.x, pivot.y, pivot.z)), parent);
}
// ---- OBJ assets: every prop / creature part / item / held weapon is an .obj + .mtl in Data/Models (mods can replace them).
// The default file is written from the box definition at the call site the first time it is needed, then loaded from disk.
typedef struct { int tex; Vector3 off, size; Color col; } ABox;
typedef struct { char id[64]; Model m; } Asset;
#define MAX_ASSET 320
static Asset assets[MAX_ASSET]; static int nAsset;
static int objVn = 0;
static void objQuad(FILE *f, int *vi, Vector3 a, Vector3 b, Vector3 c, Vector3 d, Vector3 n) {
    fprintf(f, "v %.4f %.4f %.4f\nv %.4f %.4f %.4f\nv %.4f %.4f %.4f\nv %.4f %.4f %.4f\n", a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z, d.x, d.y, d.z);
    fprintf(f, "vn %.1f %.1f %.1f\n", n.x, n.y, n.z);
    int vn = ++objVn;
    int k = *vi;
    fprintf(f, "f %d/1/%d %d/2/%d %d/3/%d %d/4/%d\n", k, vn, k + 1, vn, k + 2, vn, k + 3, vn);
    *vi += 4;
}
static int assetMat(const ABox *bx, int i) {
    for (int j = 0; j < i; j++) if (bx[j].tex == bx[i].tex && bx[j].col.r == bx[i].col.r && bx[j].col.g == bx[i].col.g && bx[j].col.b == bx[i].col.b && bx[j].col.a == bx[i].col.a) return j;
    return i;
}
static void writeAssetObj(const char *objPath, const char *id, const ABox *bx, int n) {
    char dir[900]; snprintf(dir, sizeof dir, "%s", GetDirectoryPath(objPath)); MakeDirectory(dir);
    char mtlPath[900]; snprintf(mtlPath, sizeof mtlPath, "%s/%s.mtl", dir, GetFileNameWithoutExt(objPath));
    int depth = 2; for (const char *c = id; *c; c++) if (*c == '/') depth++;   // Data/Models/<id> -> back to the game folder
    char up[64] = ""; for (int i = 0; i < depth; i++) strcat(up, "../");
    FILE *m = fopen(mtlPath, "w");
    if (m) {
        fprintf(m, "# Zanko 2006 material file for %s\n# map_Kd may point to any PNG; textures from Textures/ (or a mod's Textures/) are swapped in by name.\n", id);
        for (int i = 0; i < n; i++) if (assetMat(bx, i) == i)   // boxes with the same texture and colour share one material (raylib's obj loader stalls on many)
            fprintf(m, "\nnewmtl part%d\nKa 0 0 0\nKd %.3f %.3f %.3f\nKs 0 0 0\nd 1\nillum 1\nmap_Kd %sTextures/%s\n", i, bx[i].col.r / 255.0f, bx[i].col.g / 255.0f, bx[i].col.b / 255.0f, up, texNames[bx[i].tex]);
        fclose(m);
    }
    FILE *f = fopen(objPath, "w");
    if (!f) return;
    fprintf(f, "# Zanko 2006 asset: %s\n# Units: metres. +Y up, +Z forward (the way the creature/object faces). Origin = pivot used by the game.\n", id);
    fprintf(f, "# Remodel freely in Blender etc. (export: OBJ, Y up, -Z forward OFF, triangulate optional). Keep the pivot at the origin.\n");
    fprintf(f, "mtllib %s.mtl\no %s\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n", GetFileNameWithoutExt(objPath), GetFileNameWithoutExt(objPath));
    int vi = 1; objVn = 0;
    for (int i = 0; i < n; i++) {
        Vector3 mn = Vector3Subtract(bx[i].off, Vector3Scale(bx[i].size, 0.5f)), mx = Vector3Add(bx[i].off, Vector3Scale(bx[i].size, 0.5f));
        float x0 = mn.x, y0 = mn.y, z0 = mn.z, x1 = mx.x, y1 = mx.y, z1 = mx.z;
        fprintf(f, "g part%d\nusemtl part%d\n", i, assetMat(bx, i));
        objQuad(f, &vi, V3(x1, y0, z1), V3(x1, y0, z0), V3(x1, y1, z0), V3(x1, y1, z1), V3(1, 0, 0));
        objQuad(f, &vi, V3(x0, y0, z0), V3(x0, y0, z1), V3(x0, y1, z1), V3(x0, y1, z0), V3(-1, 0, 0));
        objQuad(f, &vi, V3(x0, y0, z1), V3(x1, y0, z1), V3(x1, y1, z1), V3(x0, y1, z1), V3(0, 0, 1));
        objQuad(f, &vi, V3(x1, y0, z0), V3(x0, y0, z0), V3(x0, y1, z0), V3(x1, y1, z0), V3(0, 0, -1));
        objQuad(f, &vi, V3(x0, y1, z1), V3(x1, y1, z1), V3(x1, y1, z0), V3(x0, y1, z0), V3(0, 1, 0));
        objQuad(f, &vi, V3(x0, y0, z0), V3(x1, y0, z0), V3(x1, y0, z1), V3(x0, y0, z1), V3(0, -1, 0));
    }
    fclose(f);
}
static void assetFixMaterials(Model *m, const char *objPath) {
    // raylib loads Kd + map_Kd; swap textures that name a game texture for the resolved (mod-aware) one
    char mtlPath[900]; snprintf(mtlPath, sizeof mtlPath, "%s/%s.mtl", GetDirectoryPath(objPath), GetFileNameWithoutExt(objPath));
    char *t = LoadFileText(mtlPath);
    int idx = -1;
    if (t) {
        char *line = t;
        while (line && *line) {
            char *nl = strchr(line, '\n'); if (nl) *nl = 0;
            while (*line == ' ' || *line == '\t') line++;
            if (!strncmp(line, "newmtl", 6)) idx++;
            else if (!strncmp(line, "Kd ", 3) && idx >= 0 && idx < m->materialCount) {   // raylib ignores Kd when map_Kd is set
                float r = 1, g = 1, bb = 1; sscanf(line + 3, "%f %f %f", &r, &g, &bb);
                m->materials[idx].maps[MATERIAL_MAP_DIFFUSE].color = (Color){cb(r * 255), cb(g * 255), cb(bb * 255), 255};
            }
            else if (!strncmp(line, "map_Kd", 6) && idx >= 0 && idx < m->materialCount) {
                char fn[300]; snprintf(fn, sizeof fn, "%s", GetFileName(line + 7));
                for (char *c = fn; *c; c++) if (*c == '\r' || *c == ' ') { *c = 0; break; }
                for (int k = 0; k < T_COUNT; k++) if (!strcmp(fn, texNames[k])) { m->materials[idx].maps[MATERIAL_MAP_DIFFUSE].texture = tex[k]; break; }
            }
            line = nl ? nl + 1 : NULL;
        }
        UnloadFileText(t);
    }
    for (int i = 0; i < m->materialCount; i++) {
        m->materials[i].shader = sh;
        if (m->materials[i].maps[MATERIAL_MAP_DIFFUSE].texture.id == rlGetTextureIdDefault()) m->materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = tex[T_PLAIN];
        SetTextureFilter(m->materials[i].maps[MATERIAL_MAP_DIFFUSE].texture, TEXTURE_FILTER_POINT);
        SetTextureWrap(m->materials[i].maps[MATERIAL_MAP_DIFFUSE].texture, TEXTURE_WRAP_REPEAT);
    }
}
static int assetGet(const char *id, const ABox *bx, int n) {
    for (int i = 0; i < nAsset; i++) if (!strcmp(assets[i].id, id)) return i;
    if (nAsset >= MAX_ASSET) return -1;
    char rel[200], path[900];
    snprintf(rel, sizeof rel, "Models/%s.obj", id);
    if (modFind(rel, path, sizeof path)) TraceLog(LOG_INFO, "ASSET: %s from mod (%s)", id, path);
    else {
        snprintf(rel, sizeof rel, "Data/Models/%s.obj", id);
        snprintf(path, sizeof path, "%s", P(rel));
        if (!FileExists(path)) writeAssetObj(path, id, bx, n);
    }
    Asset *a = &assets[nAsset];
    snprintf(a->id, sizeof a->id, "%s", id);
    a->m = LoadModel(path);
    if (a->m.meshCount == 0 || a->m.meshes[0].vertexCount == 0) { TraceLog(LOG_WARNING, "ASSET: failed to load %s", path); return -1; }
    assetFixMaterials(&a->m, path);
    return nAsset++;
}
static void assetDraw(int a, Matrix F, Color tint) { if (a >= 0) drawM(&assets[a].m, F, tint); }
static int assetGetObj(const char *id) {   // a mesh authored as Data/Models/<id>.obj, drawn with the atlas in Data/Models/player/atlas.png
    for (int i = 0; i < nAsset; i++) if (!strcmp(assets[i].id, id)) return i;
    if (nAsset >= MAX_ASSET) return -1;
    char rel[200], path[900];
    snprintf(rel, sizeof rel, "Data/Models/%s.obj", id); snprintf(path, sizeof path, "%s", P(rel));
    if (!FileExists(path)) { TraceLog(LOG_WARNING, "ASSET: missing %s", path); return -1; }
    Asset *a = &assets[nAsset];
    snprintf(a->id, sizeof a->id, "%s", id);
    a->m = LoadModel(path);
    if (a->m.meshCount == 0 || a->m.meshes[0].vertexCount == 0) { TraceLog(LOG_WARNING, "ASSET: failed to load %s", path); return -1; }
    Texture2D t = LoadTexture(P("Data/Models/player/atlas.png"));
    SetTextureFilter(t, TEXTURE_FILTER_POINT); SetTextureWrap(t, TEXTURE_WRAP_CLAMP);
    for (int i = 0; i < a->m.materialCount; i++) { a->m.materials[i].shader = sh; a->m.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = t; }
    return nAsset++;
}
#define AMESH(id, F, tint) do { static int _a = -2; if (_a == -2) _a = assetGetObj(id); if (gCrDraw >= 0 && goreSkip(id, _a, (F), (tint))) break; assetDraw(_a, (F), (tint)); } while (0)
static int gCrDraw = -1, gArmN, gLegN;   // the creature being drawn (gore), and its parts counted as they are drawn
static bool goreSkip(const char *id, int a, Matrix F, Color tint);
#define ADRAW(id, F, tint, ...) do { static int _a = -2; if (_a == -2) { ABox _b[] = {__VA_ARGS__}; _a = assetGet(id, _b, (int)(sizeof _b / sizeof _b[0])); } if (gCrDraw >= 0 && goreSkip(id, _a, (F), (tint))) break; assetDraw(_a, (F), (tint)); } while (0)
#define BX(t, ox, oy, oz, sx, sy, sz, c) {(t), {(ox), (oy), (oz)}, {(sx), (sy), (sz)}, c}
static void gibSpawn(int a, Matrix F, Color tint, Vector3 vel) {
    if (a < 0) return; Gib *g = &gibs[gibI]; gibI = (gibI + 1) % MAX_GIB;
    g->a = a; g->R = F; g->R.m12 = g->R.m13 = g->R.m14 = 0; g->pos = V3(F.m12, F.m13, F.m14); g->vel = vel; g->tint = tint; g->rest = false;
    g->axis = Vector3Normalize(V3(fr(-1, 1), fr(-0.3f, 0.3f), fr(-1, 1))); g->ang = 0; g->angV = fr(6, 14) * (ri(2) ? 1 : -1); g->life = 90;
}
static bool goreSkip(const char *id, int a, Matrix F, Color tint) {
    Gore *g = &gore[gCrDraw]; if (!g->lost) return false;
    const char *nm = strrchr(id, '/'); nm = nm ? nm + 1 : id;
    int bit = 0; bool main = false;
    if (!strcmp(nm, "head")) { bit = GB_HEAD; main = true; }
    else if (!strcmp(nm, "jaw") || !strcmp(nm, "tooth") || !strcmp(nm, "maw") || !strcmp(nm, "mouth") || !strcmp(nm, "mask") || !strcmp(nm, "face") || !strcmp(nm, "helmet") || !strcmp(nm, "eye_l") || !strcmp(nm, "eye_r")) bit = GB_HEAD;
    else if (!strcmp(nm, "arm") || !strcmp(nm, "limb_a") || !strcmp(nm, "limb_b") || !strcmp(nm, "limb") || !strcmp(nm, "shield_arm") || !strcmp(nm, "baton_arm")) { bit = gArmN++ ? GB_ARM1 : GB_ARM0; main = true; }
    else if (!strcmp(nm, "scissors") || !strcmp(nm, "scalpel")) bit = GB_ARM1;
    else if (!strcmp(nm, "leg") || !strcmp(nm, "leg_a") || !strcmp(nm, "leg_b")) { bit = gLegN++ ? GB_LEG1 : GB_LEG0; main = true; }
    if (!bit || !(g->lost & bit)) return false;
    if (main) {
        if (g->pend & bit) { g->pend &= ~bit; gibSpawn(a, F, tint, Vector3Add(gCrVel, V3(fr(-1.5f, 1.5f), fr(2.5f, 5.0f), fr(-1.5f, 1.5f)))); }
        ADRAW("gore/stump", F, WHITE, BX(T_GORE, 0, bit == GB_HEAD ? 0.03f : -0.03f, 0, 0.15f, 0.08f, 0.15f, ((Color){120, 14, 12, 255})), BX(T_GORE, 0, bit == GB_HEAD ? 0.08f : -0.08f, 0, 0.05f, 0.06f, 0.05f, ((Color){225, 215, 200, 255})));
        float st = g->severT[goreBitIdx(bit)]; Vector3 sp = V3(F.m12, F.m13, F.m14);   // the stump pumps blood for a few seconds
        if (st > 0 && st < 4.0f && fr(0, 1) < GetFrameTime() * (40 - st * 9)) for (int i = 0; i < MAX_PART; i++) if (parts[i].life <= 0) {
            Vector3 up = Vector3Normalize(V3(F.m4, F.m5, F.m6)); if (bit != GB_HEAD) up = Vector3Negate(up);
            parts[i] = (Part){sp, Vector3Add(Vector3Scale(up, fr(1.0f, 2.6f)), V3(fr(-0.6f, 0.6f), fr(0.3f, 1.2f), fr(-0.6f, 0.6f))), fr(0.5f, 1.1f), fr(0.025f, 0.06f), sp.y - 3, T_FLESH, rgb(fr(90, 150), 6, 6)}; break; } }
    return true;
}
static Matrix TRS(Vector3 p, float yaw, Vector3 sc) { return MatrixMultiply(MatrixMultiply(MatrixScale(sc.x, sc.y, sc.z), MatrixRotateY(yaw)), MatrixTranslate(p.x, p.y, p.z)); }
#define CFL {205, 190, 185, 255}
#define CDK {120, 100, 95, 255}
#define CWH {255, 255, 255, 255}
static float crLook(Cr *c) {   // heads turn to follow you: slowly while they wander, snapping when they hunt
    if (c->state == CS_DEAD) return 0;
    float d = Vector3Distance(c->pos, pl.pos); if (d > 26) return 0;
    float a = wrapA(atan2f(pl.pos.x - c->pos.x, pl.pos.z - c->pos.z) - c->yaw);
    float lim = c->state == CS_CHASE ? 0.9f : 1.5f;
    return clampf(a, -lim, lim) * (c->state == CS_CHASE ? 1.0f : 0.7f);
}
#include "zk_draw.h"
#include "zk_anim.h"
static void drawCreatureBody(Cr *c);
static float dt_twitch(float t) { return GetFrameTime() * (t < 1.0f ? 9.0f : 4.0f); }
static void drawCreature(Cr *c) {   // (gore: which parts are gone, wounds, the death fall)
    int ci = (int)(c - crs); if (ci < 0 || ci >= MAX_CR) { gCrDraw = -1; drawCreatureBody(c); return; } Gore *g = &gore[ci]; float dt = GetFrameTime();
    for (int k = 0; k < 5; k++) if (g->severT[k] > 0) g->severT[k] += dt;
    gCrDraw = ci; gArmN = gLegN = 0;
    drawCreatureBody(c);
    gCrDraw = -1;
}
static Matrix creatureBase(Cr *c, float sink) {   // the body's frame: standing, or falling the way the last blow sent it
    if (c->state != CS_DEAD) return MatrixMultiply(MatrixRotateY(c->yaw), MatrixTranslate(c->pos.x, c->pos.y - sink, c->pos.z));
    Gore *g = goreOf(c); float t = c->deadT, drop = 0;
    float f = t < 0.55f ? t / 0.55f : 1; f = f * f * (3 - 2 * f); float ang = f * PI * 0.5f;   // eased fall to the ground
    if (t > 0.55f && t < 0.9f) ang -= sinf((t - 0.55f) / 0.35f * PI) * 0.09f;   // a small bounce as it hits
    if (g->dStyle == 4) {   // the knees go first: it sinks, then pitches forward
        float k = clampf(t / 0.35f, 0, 1); drop = k * crHeight(c->type) * 0.32f; float f2 = clampf((t - 0.3f) / 0.5f, 0, 1); f2 = f2 * f2 * (3 - 2 * f2); ang = f2 * PI * 0.5f;
        if (t > 0.8f && t < 1.1f) ang -= sinf((t - 0.8f) / 0.3f * PI) * 0.08f; }
    Matrix R = g->dStyle == 0 ? MatrixRotateX(-ang) : g->dStyle == 1 || g->dStyle == 4 ? MatrixRotateX(ang) : MatrixRotateZ(-g->dSide * ang);
    if (t < 2.5f && fr(0, 1) < dt_twitch(t)) for (int k = 0; k < 6; k++) c->tw[k] += fr(-0.6f, 0.6f) * g->twK * (1 - t / 2.5f);   // death twitches
    return MatrixMultiply(MatrixMultiply(R, MatrixRotateY(c->yaw)), MatrixTranslate(c->pos.x, c->pos.y - sink - drop * (1 - fminf(ang / (PI * 0.5f), 1)), c->pos.z));
}
static void drawCreatureBody(Cr *c) {
    float fall = 0; (void)fall;
    float sink = c->state == CS_DEAD && c->deadT > 10 ? (c->deadT - 10) * 0.25f : 0;
    Matrix base = creatureBase(c, sink);
    {   Gore *g = goreOf(c); for (int k = 0; k < g->nw; k++) { Wound *w = &g->w[k]; float r = c->type == 3 ? 0.2f : 0.19f;   // the wounds: dark wet patches on the body where it was struck
            Matrix M = MatrixMultiply(MatrixMultiply(MatrixScale(w->s, w->s * 1.3f, 0.02f), MatrixMultiply(MatrixRotateY(w->a), MatrixTranslate(sinf(w->a) * r, w->h, cosf(w->a) * r))), base);
            ADRAW("gore/wound", M, WHITE, BX(T_GORE, 0, 0, 0, 1.0f, 1.0f, 1.0f, ((Color){95, 8, 8, 255}))); } }
    float a = c->t * (c->type == 2 ? 12 : 7);
    float *w = c->tw; bool alive = c->state != CS_DEAD;
    if (!alive) for (int k = 0; k < 6; k++) w[k] *= 0.9f;
    Color tn = c->hurt > 0.12f ? (Color){255, 255, 255, 255} : c->hurt > 0 ? (Color){255, 70, 60, 255} : (Color){172, 164, 162, 255};   // 0.9.8: greyer, darker skin and cloth
    if (c->flinch > 0.01f && c->state != CS_DEAD) base = MatrixMultiply(MatrixMultiply(MatrixRotateX(-c->flinch * 0.55f), MatrixRotateY(c->yaw)), MatrixTranslate(c->pos.x, c->pos.y - sink, c->pos.z));
    {   // 0.9.8: the people-shaped ones are drawn too tall and too thin, hunch forward when they run, and now and then skip a frame
        int ty = c->type; bool hum = ty == 0 || ty == 1 || ty == 5 || ty == 6 || ty == 9 || ty == 10 || ty == 14 || ty == 15 || ty == 16 || ty == 17;
        int ci = (int)(c - crs); static float glitchT[MAX_CR]; static Vector3 glitchO[MAX_CR];
        if (hum) base = MatrixMultiply(MatrixScale(0.86f, 1.1f, 0.86f), base);
        if (alive && c->state == CS_CHASE && ty != 7) base = MatrixMultiply(MatrixRotateX(0.2f + 0.05f * sinf(c->t * 9)), base);
        if (alive && ci >= 0 && ci < MAX_CR) { float dt = GetFrameTime();
            if (glitchT[ci] > 0) glitchT[ci] -= dt;
            else if (Vector3Distance(c->pos, pl.pos) < 16 && fr(0, 1) < dt * 0.25f) { glitchT[ci] = fr(0.06f, 0.16f); glitchO[ci] = V3(fr(-0.3f, 0.3f), 0, fr(-0.3f, 0.3f)); w[0] += fr(-1.2f, 1.2f); w[5] += fr(-0.8f, 0.8f); }
            if (glitchT[ci] > 0) base = MatrixMultiply(base, MatrixTranslate(glitchO[ci].x, 0, glitchO[ci].z)); }
    }
    float wind = c->wind > 0 ? 1 - c->wind / 0.38f : 0;
    if (c->type >= 5) { drawCreature2(c, base, tn, w, a, wind); return; }
    if (c->type == 0) {   // bound, faceless
        for (int s = -1; s <= 1; s += 2) { Matrix L = frameM(base, V3(0.11f * s, 0.85f, 0), sinf(a) * 0.45f * s + w[s > 0 ? 0 : 1] * 0.3f, 0, 0);
            ADRAW("creatures/bound/leg", L, tn, BX(T_FLESH, 0, -0.42f, 0, 0.15f, 0.85f, 0.15f, CFL)); }
        Matrix Tm = frameM(base, V3(0, 0.85f, 0), 0.18f + w[2] * 0.4f + wind * 0.5f, w[4] * 0.3f, w[3] * 0.3f);
        ADRAW("creatures/bound/torso", Tm, tn, BX(T_CLOTH, 0, 0.5f, 0, 0.5f, 1.0f, 0.34f, CWH), BX(T_PLAIN, 0, 0.3f, 0, 0.53f, 0.07f, 0.37f, ((Color){70, 50, 40, 255})), BX(T_PLAIN, 0, 0.7f, 0, 0.53f, 0.07f, 0.37f, ((Color){70, 50, 40, 255})));
        for (int s = -1; s <= 1; s += 2) { Matrix Am = frameM(Tm, V3(0.29f * s, 0.92f, 0), -0.15f - wind * 1.9f + sinf(a + s) * 0.2f + w[4] * 0.6f, 0, 0.1f * s + w[3] * 0.3f);   // arms that hang past the knees
            ADRAW("creatures/bound/arm", Am, tn, BX(T_FLESH, 0, -0.5f, 0, 0.08f, 1.0f, 0.08f, CFL), BX(T_FLESH, 0, -1.06f, 0.02f, 0.11f, 0.16f, 0.06f, ((Color){90, 50, 45, 255})),
                  BX(T_FLESH, -0.03f, -1.2f, 0.02f, 0.02f, 0.14f, 0.02f, ((Color){80, 45, 40, 255})), BX(T_FLESH, 0.03f, -1.21f, 0.02f, 0.02f, 0.15f, 0.02f, ((Color){80, 45, 40, 255}))); }
        Matrix Hm = MatrixMultiply(MatrixRotateY(crLook(c)), frameM(Tm, V3(0, 1.0f, 0), w[5] * 1.2f, w[0] * 1.5f, w[1] * 1.2f));
        ADRAW("creatures/bound/head", Hm, tn, BX(T_FLESH, 0, 0.17f, 0.02f, 0.27f, 0.34f, 0.27f, CFL), BX(T_CLOTH, 0, 0.22f, 0.02f, 0.3f, 0.12f, 0.3f, ((Color){150, 130, 110, 255})));
        {   float open = c->state == CS_CHASE ? 0.6f + fabsf(w[2]) * 0.6f + wind * 0.8f : 0.15f;   // the face splits open vertically
            Matrix Mo = frameM(Hm, V3(0, 0.1f, 0.14f), 0, 0, 0);
            ADRAW("creatures/bound/maw", MatrixMultiply(MatrixScale(1, 1, 1), Mo), WHITE, BX(T_PLAIN, 0, 0, 0, 0.05f + open * 0.07f, 0.2f, 0.02f, ((Color){30, 4, 4, 255})));
            if (open > 0.3f) for (int k2 = -2; k2 <= 2; k2++) { ADRAW("creatures/bound/tooth", frameM(Mo, V3(-0.03f - open * 0.03f, k2 * 0.035f, 0.012f), 0, 0, 0), WHITE, BX(T_PLAIN, 0.012f, 0, 0, 0.024f, 0.012f, 0.012f, ((Color){230, 225, 200, 255})));
                ADRAW("creatures/bound/tooth", frameM(Mo, V3(0.03f + open * 0.03f, k2 * 0.035f + 0.015f, 0.012f), 0, PI, 0), WHITE, BX(T_PLAIN, 0.012f, 0, 0, 0.024f, 0.012f, 0.012f, ((Color){230, 225, 200, 255}))); }
            if (alive) glowEyes(Hm, V3(-0.07f, 0.24f, 0.155f), V3(0.07f, 0.23f, 0.155f), c->state == CS_CHASE ? 1 : 0.6f, (Color){255, 230, 200, 255}); }
    } else if (c->type == 1) {   // tall long-neck
        for (int s = -1; s <= 1; s += 2) { Matrix L = frameM(base, V3(0.12f * s, 1.2f, 0), sinf(a * 0.7f) * 0.35f * s, 0, w[s > 0 ? 0 : 1] * 0.2f);
            ADRAW("creatures/longneck/leg", L, tn, BX(T_FLESH, 0, -0.6f, 0, 0.11f, 1.2f, 0.11f, CDK)); }
        Matrix Tm = frameM(base, V3(0, 1.2f, 0), 0.25f + wind * 0.4f, w[3] * 0.2f, w[2] * 0.2f);
        ADRAW("creatures/longneck/torso", Tm, tn, BX(T_FLESH, 0, 0.35f, 0, 0.36f, 0.7f, 0.22f, CDK));
        for (int s = -1; s <= 1; s += 2) { Matrix Am = frameM(Tm, V3(0.24f * s, 0.65f, 0), -0.2f + sinf(a * 0.5f + s) * 0.25f - wind * 1.6f, 0, 0.12f * s + w[4] * 0.3f);
            ADRAW("creatures/longneck/arm", Am, tn, BX(T_FLESH, 0, -0.6f, 0, 0.07f, 1.2f, 0.07f, CDK), BX(T_FLESH, 0, -1.25f, 0.02f, 0.13f, 0.2f, 0.09f, ((Color){80, 40, 40, 255}))); }
        Matrix Nm = frameM(Tm, V3(0, 0.7f, 0), 0.55f + w[5] * 0.6f, w[0] * 0.5f, w[1] * 0.5f);
        ADRAW("creatures/longneck/neck", Nm, tn, BX(T_FLESH, 0, 0.38f, 0, 0.08f, 0.76f, 0.08f, CFL));
        Matrix Hm = MatrixMultiply(MatrixRotateY(crLook(c) * 1.4f), frameM(Nm, V3(0, 0.76f, 0), w[2] * 2.0f, w[3] * 2.5f, w[4] * 2.0f));
        for (int k2 = -2; k2 <= 2; k2++) ADRAW("creatures/longneck/tooth", frameM(Hm, V3(k2 * 0.022f, 0.02f, 0.16f), 0, 0, 0), WHITE, BX(T_PLAIN, 0, 0, 0, 0.012f, 0.045f, 0.012f, ((Color){235, 230, 210, 255})));
        ADRAW("creatures/longneck/head", Hm, tn, BX(T_FLESH, 0, 0.12f, 0.03f, 0.2f, 0.3f, 0.24f, CFL), BX(T_PLAIN, 0, 0.04f, 0.15f, 0.12f, 0.1f, 0.02f, ((Color){20, 5, 5, 255})));
        if (alive) glowEyes(Hm, V3(-0.05f, 0.18f, 0.155f), V3(0.05f, 0.2f, 0.155f), 1, (Color){255, 60, 40, 255});
    } else if (c->type == 3) {   // mutated dog
        Matrix Rm = frameM(base, V3(0, 0.62f, 0), w[2] * 0.12f + sinf(a * 2) * 0.05f, 0, w[3] * 0.1f);
        ADRAW("creatures/dog/body", Rm, tn, BX(T_FLESH, 0, 0, 0, 0.34f, 0.32f, 1.0f, CDK), BX(T_FLESH, 0.12f, 0.18f, -0.15f, 0.22f, 0.2f, 0.3f, CFL), BX(T_FLESH, -0.1f, 0.14f, 0.2f, 0.16f, 0.16f, 0.2f, CFL));
        Matrix Hm = MatrixMultiply(MatrixRotateY(crLook(c) * 0.6f), frameM(Rm, V3(0, 0.1f, 0.5f), -0.2f + w[0] * 0.8f, w[1] * 0.8f, w[5] * 0.6f));
        ADRAW("creatures/dog/head", Hm, tn, BX(T_FLESH, 0, 0, 0.18f, 0.24f, 0.2f, 0.36f, CDK));
        if (alive) glowEyes(Hm, V3(-0.08f, 0.06f, 0.3f), V3(0.08f, 0.06f, 0.3f), 1, (Color){255, 200, 60, 255});
        Matrix J = frameM(Hm, V3(0, -0.08f, 0.05f), 0.35f + fabsf(w[4]) * 0.6f + wind * 0.6f, 0, 0);
        ADRAW("creatures/dog/jaw", J, tn, BX(T_FLESH, 0, -0.04f, 0.16f, 0.2f, 0.07f, 0.32f, ((Color){140, 40, 40, 255})));
        for (int k = 0; k < 4; k++) {
            float s = (k & 1) ? 1.0f : -1.0f, z = (k & 2) ? 0.38f : -0.38f;
            Matrix Lm = frameM(Rm, V3(0.14f * s, -0.1f, z), sinf(a * 1.4f + k * 1.9f) * 0.7f, 0, 0.05f * s);
            ADRAW("creatures/dog/leg", Lm, tn, BX(T_FLESH, 0, -0.28f, 0, 0.08f, 0.56f, 0.08f, CDK));
        }
        Matrix Tl = frameM(Rm, V3(0, 0.08f, -0.5f), -0.6f + w[2] * 0.6f, 0, 0);
        ADRAW("creatures/dog/tail", Tl, tn, BX(T_FLESH, 0, 0, -0.18f, 0.05f, 0.05f, 0.36f, CDK));
    } else if (c->type == 4) {   // yokai spirit
        if (c->state != CS_DEAD && hash2((int)(c->t * 14), (int)(c->pos.x), 8) > 0.86f) return;
        float fade = c->state == CS_DEAD ? 1 - c->deadT / 1.2f : 1;
        float bob = 0;   // update() already floats it clear of the floor
        Matrix Bm = MatrixMultiply(MatrixMultiply(MatrixScale(fade, 1, fade), MatrixRotateY(c->yaw)), MatrixTranslate(c->pos.x, c->pos.y + bob, c->pos.z));
        setEmis(1);
        for (int f = 0; f < 2; f++) {   // two hitodama: cold blue soul-flames circling it
            float ang = c->t * 1.3f + f * PI;
            Vector3 hp = V3(c->pos.x + cosf(ang) * 0.75f, c->pos.y + bob + 1.1f + sinf(c->t * 2.3f + f) * 0.2f, c->pos.z + sinf(ang) * 0.75f);
            DrawCube(hp, 0.13f, 0.13f, 0.13f, (Color){120, 200, 255, 255}); DrawCube(V3(hp.x, hp.y + 0.11f, hp.z), 0.07f, 0.12f, 0.07f, (Color){190, 235, 255, 255}); }
        Matrix Tm = frameM(Bm, V3(0, 0, 0), 0.08f + w[2] * 0.15f, 0, w[3] * 0.15f);
        ADRAW("creatures/spirit/body", Tm, WHITE, BX(T_CLOTH, 0, 0.75f, 0, 0.48f, 1.5f, 0.32f, ((Color){150, 195, 230, 255})), BX(T_CLOTH, 0, 0.08f, 0, 0.62f, 0.16f, 0.44f, ((Color){90, 150, 200, 255})));
        for (int s2 = -1; s2 <= 1; s2 += 2) { Matrix Am = frameM(Tm, V3(0.27f * s2, 1.4f, 0.02f), -0.15f + w[4] * 0.2f, 0, 0.06f * s2);
            ADRAW("creatures/spirit/arm", Am, WHITE, BX(T_CLOTH, 0, -0.4f, 0, 0.13f, 0.8f, 0.13f, ((Color){140, 185, 225, 255})), BX(T_FLESH, 0, -0.88f, 0, 0.08f, 0.16f, 0.06f, ((Color){175, 215, 240, 255}))); }
        Matrix Hm = frameM(Tm, V3(0, 1.5f, 0.02f), 0.35f + w[0] * 0.3f, w[1] * 0.4f, w[5] * 0.4f);
        ADRAW("creatures/spirit/face", Hm, WHITE, BX(T_FLESH, 0, 0.15f, 0, 0.24f, 0.3f, 0.24f, ((Color){205, 222, 232, 255})),   // pale face framed by long black hair
              BX(T_PLAIN, 0, 0.08f, -0.06f, 0.3f, 0.62f, 0.22f, ((Color){8, 8, 10, 255})), BX(T_PLAIN, -0.135f, -0.04f, 0.05f, 0.05f, 0.5f, 0.15f, ((Color){8, 8, 10, 255})), BX(T_PLAIN, 0.135f, -0.04f, 0.05f, 0.05f, 0.5f, 0.15f, ((Color){8, 8, 10, 255})),
              BX(T_PLAIN, 0, 0.285f, 0.09f, 0.27f, 0.05f, 0.08f, ((Color){8, 8, 10, 255})),
              BX(T_PLAIN, -0.055f, 0.185f, 0.121f, 0.055f, 0.03f, 0.01f, ((Color){4, 4, 6, 255})), BX(T_PLAIN, 0.055f, 0.185f, 0.121f, 0.055f, 0.03f, 0.01f, ((Color){4, 4, 6, 255})),
              BX(T_PLAIN, -0.055f, 0.185f, 0.127f, 0.016f, 0.016f, 0.004f, ((Color){230, 235, 240, 255})), BX(T_PLAIN, 0.055f, 0.185f, 0.127f, 0.016f, 0.016f, 0.004f, ((Color){230, 235, 240, 255})),
              BX(T_PLAIN, 0, 0.075f, 0.121f, 0.08f, 0.022f, 0.01f, ((Color){70, 20, 24, 255})), BX(T_FLESH, 0, 0.13f, 0.124f, 0.025f, 0.05f, 0.012f, ((Color){180, 200, 215, 255})));
        setEmis(0);
    } else {   // crawler
        Matrix Rm = frameM(base, V3(0, 0.45f, 0), w[2] * 0.15f, 0, w[3] * 0.2f);
        ADRAW("creatures/crawler/body", Rm, tn, BX(T_FLESH, 0, 0, 0, 0.42f, 0.24f, 0.9f, CFL), BX(T_CLOTH, 0, 0.05f, -0.1f, 0.44f, 0.2f, 0.4f, CWH));
        Matrix Hm = frameM(Rm, V3(0, 0.05f, 0.48f), w[0] * 1.3f, w[1] * 1.5f, w[5] * 1.2f);
        ADRAW("creatures/crawler/head", Hm, tn, BX(T_FLESH, 0, 0.02f, 0.1f, 0.24f, 0.22f, 0.26f, CFL), BX(T_PLAIN, 0, -0.05f, 0.235f, 0.16f, 0.06f, 0.01f, ((Color){30, 5, 5, 255})));
        if (alive) glowEyes(Hm, V3(-0.06f, 0.06f, 0.235f), V3(0.06f, 0.06f, 0.235f), 1, (Color){255, 240, 220, 255});
        for (int k = 0; k < 4; k++) {
            float s = (k & 1) ? 1.0f : -1.0f, z = (k & 2) ? 0.35f : -0.35f;
            Matrix Lm = frameM(Rm, V3(0.2f * s, -0.02f, z), sinf(a + k * 1.7f) * 0.6f, 0, 0.6f * s);
            ADRAW("creatures/crawler/limb", Lm, tn, BX(T_FLESH, 0, -0.3f, 0, 0.08f, 0.6f, 0.08f, CDK));
        }
    }
}
static void drawPlanks(Vector3 mn, Vector3 mx, int axis) {
    float h = mx.y - mn.y;
    int n = (int)(h / 0.35f); if (n < 2) n = 2;
    for (int k = 0; k < n; k++) {
        float y = mn.y + (k + 0.5f) * h / n;
        Vector3 a = mn, b = mx; a.y = y - 0.1f; b.y = y + 0.1f;
        if (axis == 1) { a.x -= 0.15f; b.x += 0.15f; } else { a.z -= 0.15f; b.z += 0.15f; }
        Vector3 c = Vector3Scale(Vector3Add(a, b), 0.5f), sz = Vector3Subtract(b, a);
        float yaw = (sz.x >= sz.z) ? 0 : PI / 2, len = fmaxf(sz.x, sz.z), th = fminf(sz.x, sz.z);
        ADRAW("props/barricade_plank", TRS(c, yaw + (k % 2 ? 0.04f : -0.04f), V3(len, sz.y / 0.2f, fmaxf(th, 0.05f) / 0.06f)), ((Color){230, 210, 190, 255}), BX(T_WOOD, 0, 0, 0, 1.0f, 0.2f, 0.06f, CWH));
    }
}
// street lamps: a photocell switches each on at dusk and off at dawn (each at a slightly different moment); three kinds of lamp
// (white LED, orange sodium, old greenish mercury); they light downward
static unsigned char lampOf[MAX_LIGHT];   // 1 + lamp kind for a street lamp's light, 0 for others (rebuilt each frame: cheap)
static int lampKind(int i) { float h = hash2(i, 77, 5); return h < 0.45f ? 0 : h < 0.8f ? 1 : 2; }
static Vector3 lampColor(int kind) { return kind == 0 ? V3(0.92f, 0.96f, 1.05f) : kind == 1 ? V3(1.05f, 0.6f, 0.24f) : V3(0.78f, 0.98f, 0.86f); }
static float lampOnK(int i) { float th = 0.22f + 0.16f * hash2(i, 91, 3), dk = dayK(); return clampf((th - dk) / 0.05f, 0, 1); }
static void setupLights(Vector3 eye, float t) {
    int idx[8]; float dd[8]; int n = 0;
    memset(lampOf, 0, sizeof lampOf);
    for (int i = 0; i < nLamp; i++) if (lamps[i].light >= 0 && lamps[i].light < MAX_LIGHT) lampOf[lamps[i].light] = (unsigned char)(1 + lampKind(i));
    static float lampOnT[MAX_LAMP]; static bool lampInit = false; if (!lampInit) { lampInit = true; for (int i = 0; i < MAX_LAMP; i++) lampOnT[i] = 1; }
    for (int i = 0; i < nLamp; i++) { float k = lampOnK(i); lampOnT[i] += (k - lampOnT[i]) * clampf(GetFrameTime() * (k > lampOnT[i] ? 0.6f : 3), 0, 1); }   // they warm up slowly, go out quickly
    for (int i = 0; i < nLight; i++) {
        Light *L = &lights[i];
        if (L->mode == 2) { L->cur = 0; continue; }
        if (L->mode == 1) { float f = sinf(t * 23 + L->seed) + sinf(t * 7.3f + L->seed * 2) + (hash2((int)(t * 12), (int)L->seed, 4) > 0.8f ? -2 : 0); L->cur = f > -0.5f ? 1 : 0.15f; }
        else L->cur = 1;
        float d = Vector3DistanceSqr(L->pos, eye);
        if (d > 50 * 50 || L->cur < 0.2f) continue;
        if (lampOf[i]) d *= 0.45f;   // street lamps light the most ground: they win a place among the eight first
        if (n < 8) { idx[n] = i; dd[n] = d; n++; }
        else { int w = 0; for (int k = 1; k < 8; k++) if (dd[k] > dd[w]) w = k; if (d < dd[w]) { idx[w] = i; dd[w] = d; } }
    }
    for (int i = 0; i < nLamp; i++) { int li = lamps[i].light; if (li >= 0 && li < nLight) lights[li].cur *= lampOnT[i]; }
    int m = 0; for (int k = 0; k < n; k++) if (lights[idx[k]].cur >= 0.05f) { idx[m] = idx[k]; m++; } n = m;   // (the lamps switched off by daylight)
    Vector3 lp[8], lc[8]; float lr[8], ls[8];
    for (int k = 0; k < n; k++) { Light *L = &lights[idx[k]]; int lk = lampOf[idx[k]]; lp[k] = L->pos; lc[k] = Vector3Scale(lk ? lampColor(lk - 1) : L->col, L->cur * (lk ? 2.4f : 1.3f)); lr[k] = lk ? L->range * 1.75f : L->range; ls[k] = lk ? 0.5f : 0; }
    SetShaderValueV(sh, locLP, lp, SHADER_UNIFORM_VEC3, n > 0 ? n : 1);
    SetShaderValueV(sh, locLC, lc, SHADER_UNIFORM_VEC3, n > 0 ? n : 1);
    SetShaderValueV(sh, locLR, lr, SHADER_UNIFORM_FLOAT, n > 0 ? n : 1);
    SetShaderValueV(sh, locLS, ls, SHADER_UNIFORM_FLOAT, n > 0 ? n : 1);
    SetShaderValue(sh, locNL, &n, SHADER_UNIFORM_INT);
}
// ============================================================ 0.9.17: lamp glow, light shafts under the lamps, sun rays
static Texture2D glowTex; static bool glowOk;
static void fxQuad(Vector3 c, Vector3 r, Vector3 u, float sz, Color col) {   // a camera-facing square
    Vector3 a = Vector3Add(c, Vector3Scale(Vector3Add(r, u), -sz)), b = Vector3Add(c, Vector3Scale(Vector3Subtract(r, u), sz)), d = Vector3Add(c, Vector3Scale(Vector3Add(r, u), sz)), e = Vector3Add(c, Vector3Scale(Vector3Subtract(u, r), sz));
    rlSetTexture(glowTex.id); rlBegin(RL_QUADS); rlColor4ub(col.r, col.g, col.b, col.a); rlNormal3f(0, 0, 1);
    rlTexCoord2f(0, 1); rlVertex3f(a.x, a.y, a.z); rlTexCoord2f(1, 1); rlVertex3f(b.x, b.y, b.z); rlTexCoord2f(1, 0); rlVertex3f(d.x, d.y, d.z); rlTexCoord2f(0, 0); rlVertex3f(e.x, e.y, e.z);
    rlEnd(); rlSetTexture(0);
}
static void fxCone(Vector3 top, float h, float r0, float r1, Vector3 col, float a0) {   // a hollow cone of light, bright at the lamp and gone at the ground
    const int N = 14; rlBegin(RL_TRIANGLES);
    for (int k = 0; k < N; k++) { float t0 = k * 2 * PI / N, t1 = (k + 1) * 2 * PI / N;
        Vector3 p0 = V3(top.x + cosf(t0) * r0, top.y, top.z + sinf(t0) * r0), p1 = V3(top.x + cosf(t1) * r0, top.y, top.z + sinf(t1) * r0),
                q0 = V3(top.x + cosf(t0) * r1, top.y - h, top.z + sinf(t0) * r1), q1 = V3(top.x + cosf(t1) * r1, top.y - h, top.z + sinf(t1) * r1);
        unsigned char R = cb(col.x * 255 * a0), G = cb(col.y * 255 * a0), B = cb(col.z * 255 * a0);
        rlColor4ub(R, G, B, 255); rlVertex3f(p0.x, p0.y, p0.z); rlColor4ub(0, 0, 0, 255); rlVertex3f(q0.x, q0.y, q0.z); rlVertex3f(q1.x, q1.y, q1.z);
        rlColor4ub(R, G, B, 255); rlVertex3f(p0.x, p0.y, p0.z); rlColor4ub(0, 0, 0, 255); rlVertex3f(q1.x, q1.y, q1.z); rlColor4ub(R, G, B, 255); rlVertex3f(p1.x, p1.y, p1.z); }
    rlEnd();
}
static void drawLampFx(Vector3 eye) {
    if (!glowOk) { Image im = GenImageGradientRadial(64, 64, 0.0f, WHITE, BLANK); glowTex = LoadTextureFromImage(im); UnloadImage(im); SetTextureFilter(glowTex, TEXTURE_FILTER_BILINEAR); glowOk = true; }
    if (eye.y < -40) return;   // (the subway)
    rlDrawRenderBatchActive();
    Matrix V = rlGetMatrixModelview(); Vector3 r = V3(V.m0, V.m4, V.m8), u = V3(V.m1, V.m5, V.m9);
    float fd = gFogD > 1e-4f ? gFogD : 0.002f, haze = 0.55f + 0.9f * rainK + clampf((fd - 0.02f) * 12, 0, 0.6f);   // light shows in the air more in rain and thick fog
    rlDisableDepthMask(); rlDisableBackfaceCulling(); BeginBlendMode(BLEND_ADDITIVE);
    for (int i = 0; i < nLamp; i++) {
        Lamp *l = &lamps[i]; int li = l->light; if (li < 0 || li >= nLight) continue;
        float on = lights[li].cur; if (lights[li].mode == 2 || on < 0.5f) continue;
        float d = Vector3Distance(l->pos, eye); if (d > fminf(160, gs.viewDist) || !sphInView(Vector3Add(l->pos, V3(0, -3, 0)), 4.5f)) continue;
        float fog = expf(-powf(d * fd * 0.55f, 2.0f)); if (fog < 0.02f) continue;   // a lamp shows through fog further than the street under it
        Vector3 c = lampColor(lampKind(i)), d0 = Vector3LengthSqr(l->dir) > 0.5f ? l->dir : V3(1, 0, 0), lens = Vector3Add(V3(l->pos.x, l->pos.y + (l->kind ? -0.03f : -0.06f), l->pos.z), Vector3Scale(d0, l->kind ? 0.37f : 0.2f));
        Vector3 toE = Vector3Normalize(Vector3Subtract(eye, lens)); float below = clampf(-toE.y * 1.4f + 0.25f, 0.15f, 1);   // the lens faces down: brightest seen from under it
        float g = fog * below * on;
        fxQuad(lens, r, u, l->kind ? 0.6f : 0.42f, (Color){cb(c.x * 255 * g), cb(c.y * 255 * g), cb(c.z * 255 * g), 255});
        fxQuad(lens, r, u, 2.2f + d * 0.02f, (Color){cb(c.x * 120 * g * haze * 0.5f), cb(c.y * 120 * g * haze * 0.5f), cb(c.z * 120 * g * haze * 0.5f), 255});
        if (d < 70) { float near = clampf((d - 1.5f) / 4, 0, 1), k = 0.05f * haze * fog * on * near;
            float h = lens.y - SIDEH, w = l->kind ? 1.25f : 1.0f;
            fxCone(lens, h, 0.18f * w, 0.43f * h * w, c, k);
            fxCone(lens, h, 0.12f * w, 0.23f * h * w, c, k * 0.9f); }
    }
    rlDrawRenderBatchActive(); EndBlendMode(); rlEnableBackfaceCulling(); rlEnableDepthMask();
}
// sun rays: the scene's own depth tells which pixels are open sky; light from the sun (or the moon) is smeared from those pixels
// toward the viewer along lines through the sun, so it streams between buildings, poles and trees
static const char *GR_FS =
GLSL_HEAD
"in vec2 fragTexCoord; in vec4 fragColor;\n"
"uniform sampler2D texture0; uniform sampler2D depthTex; uniform vec2 sunUV; uniform float rayK; uniform vec3 sunCol; uniform float aspect; uniform vec3 skyCol;\n"
"out vec4 finalColor;\n"
"float sky(vec2 p){ if(p.x<0.0||p.y<0.0||p.x>1.0||p.y>1.0) return 0.0; if(texture(depthTex,p).r<0.9999995) return 0.0; vec3 c=texture(texture0,p).rgb; return (abs(c.r-skyCol.r)+abs(c.g-skyCol.g)+abs(c.b-skyCol.b))<0.06?1.0:0.0; }\n"   // 0.9.20: open sky only: nothing drawn there (cleared depth) and the sky colour showing (walls never pass, whatever a GPU does with depth)
"void main(){ vec3 col=texture(texture0,fragTexCoord).rgb;\n"
" if(rayK>0.001){ vec2 dl=sunUV-fragTexCoord; float L=length(vec2(dl.x*aspect,dl.y));\n"
"  float j=fract(sin(dot(gl_FragCoord.xy,vec2(12.9898,78.233)))*43758.5453);\n"
"  float reach=1.0-smoothstep(0.12,0.7,L); float rays=0.0;\n"   // shafts only around the sun, not across the whole screen
"  if(reach>0.0){ vec2 st=dl/32.0; vec2 p=fragTexCoord+st*j; float w=1.0,acc=0.0,sw=0.0;\n"
"   for(int i=0;i<32;i++){ acc+=sky(p)*w; sw+=w; w*=0.97; p+=st; }\n"
"   rays=acc/sw*reach*reach*0.5; }\n"
"  float glow=sky(fragTexCoord)*(exp(-L*9.0)*0.7+exp(-L*3.5)*0.1);\n"
"  float open=sky(fragTexCoord); rays*=0.3+0.7*open;\n"   // a wall, tree or hill in front takes most of the shaft: only the air in front of it is lit
"  vec3 add=sunCol*rayK*(rays+glow); col+=add;\n"
"  if(add.r+add.g+add.b>0.004){ col+=(j-0.5)/31.0; col=floor(clamp(col,0.0,1.0)*31.0+0.5)/31.0; } }\n"   // (dithered only where light was added)   // dithered, so the falloff does not band into rings
" finalColor=vec4(col,1.0); }\n";
static Shader grSh; static bool grOk; static int grLocSun, grLocK, grLocCol, grLocAsp, grLocDepth, grLocSky;
static RenderTexture2D loadRTDepth(int w, int h) {   // a render target whose depth can be read back (raylib's own keeps depth in a renderbuffer)
    RenderTexture2D t = {0}; t.id = rlLoadFramebuffer(); if (!t.id) return t;
    rlEnableFramebuffer(t.id);
    t.texture.id = rlLoadTexture(NULL, w, h, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1); t.texture.width = w; t.texture.height = h; t.texture.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8; t.texture.mipmaps = 1;
    t.depth.id = rlLoadTextureDepth(w, h, false); t.depth.width = w; t.depth.height = h; t.depth.format = 19; t.depth.mipmaps = 1;
    rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    rlFramebufferAttach(t.id, t.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
    if (!rlFramebufferComplete(t.id)) { rlDisableFramebuffer(); rlUnloadFramebuffer(t.id); return (RenderTexture2D){0}; }
    rlDisableFramebuffer(); return t;
}
static Vector3 sunDirAt(float tod, float *strength, Vector3 *col) {   // the sun by day (east at dawn, south at noon, west at dusk), the moon by night
    float a = (tod - 6) / 12 * PI; bool moon = tod < 5.5f || tod > 18.5f;
    if (moon) a = (tod < 12 ? tod + 24 - 18 : tod - 18) / 12 * PI;
    Vector3 d = Vector3Normalize(V3(-cosf(a), 0.08f + sinf(a) * 0.75f, 0.35f + sinf(a) * 0.4f));   // east is -x, south +z
    float low = 1 - clampf(d.y * 1.6f, 0, 1);   // low sun: long golden shafts
    if (moon) { *strength = 0.22f * clampf(d.y * 4, 0, 1); *col = V3(0.55f, 0.65f, 0.85f); }
    else { *strength = (0.55f + 0.45f * low) * clampf(d.y * 5, 0, 1); *col = Vector3Lerp(V3(1.0f, 0.93f, 0.8f), V3(1.0f, 0.62f, 0.3f), low * low); }
    return d;
}
static void drawRemotePlayers(float dt);
// 0.9.15: view culling: a box is drawn only if some of it is inside the camera's view (the four side planes of the view, a little wider)
static Vector3 vcEye, vcN[4]; static bool vcOn;
static void viewCullSetup(void) {
    vcOn = cam.projection == CAMERA_PERSPECTIVE && !getenv("KIRI_NOVCULL"); if (!vcOn) return;
    Vector3 f = Vector3Normalize(Vector3Subtract(cam.target, cam.position)), r = Vector3Normalize(Vector3CrossProduct(f, cam.up)), u = Vector3CrossProduct(r, f);
    float tv = tanf(cam.fovy * DEG2RAD / 2) * 1.15f, asp = (float)GetScreenWidth() / fmaxf(1, (float)GetScreenHeight()), th = tv * asp * 1.1f;
    vcEye = cam.position; vcN[0] = Vector3Add(r, Vector3Scale(f, th)); vcN[1] = Vector3Add(Vector3Negate(r), Vector3Scale(f, th)); vcN[2] = Vector3Add(Vector3Negate(u), Vector3Scale(f, tv)); vcN[3] = Vector3Add(u, Vector3Scale(f, tv));
}
static int gOldDraw = -1;   // KIRI_OLDDRAW: the 0.9.21 drawing (no object view culling, no view distance), for comparisons
static bool sphInView(Vector3 c, float r) {   // 0.9.22: a thing r metres across at c: in front of the camera and inside the view (otherwise not drawn; it stays loaded and simulated)
    if (gOldDraw < 0) gOldDraw = getenv("KIRI_OLDDRAW") != NULL; if (!vcOn || gOldDraw) return true;
    Vector3 d = Vector3Subtract(c, vcEye); if (Vector3LengthSqr(d) < (r + 1) * (r + 1)) return true;
    for (int p = 0; p < 4; p++) if (Vector3DotProduct(d, vcN[p]) < -r) return false;
    return true;
}
static bool boxInView(Vector3 mn, Vector3 mx) {
    if (!vcOn) return true;
    if (vcEye.x >= mn.x - 1 && vcEye.x <= mx.x + 1 && vcEye.y >= mn.y - 1 && vcEye.y <= mx.y + 1 && vcEye.z >= mn.z - 1 && vcEye.z <= mx.z + 1) return true;
    for (int p = 0; p < 4; p++) { bool any = false;
        for (int k = 0; k < 8 && !any; k++) { Vector3 c = {(k & 1) ? mx.x : mn.x, (k & 2) ? mx.y : mn.y, (k & 4) ? mx.z : mn.z}; if (Vector3DotProduct(Vector3Subtract(c, vcEye), vcN[p]) > 0) any = true; }
        if (!any) return false; }
    return true;
}
static int perfSkip = -1; static long perfCnt[4];
static void drawWorld(Vector3 eye, float t) {
    viewCullSetup(); if (perfSkip < 0) perfSkip = getenv("KIRI_PERFSKIP") ? atoi(getenv("KIRI_PERFSKIP")) : 0;
    curEmis = -1; setEmis(0);
    if (terrainOk && !(perfSkip & 1)) {   // 0.9.14: the ground by tile: what is short of the fog's far edge and not behind you
        float fd = gFogD > 1e-4f ? gFogD : 0, far = fd > 0 ? clampf(3.2f / fd, 160, 5000) : 1e9f; if (!getenv("KIRI_OLDDRAW")) far = fminf(far, gs.viewDist + 40);
        Vector3 fw = Vector3Normalize(Vector3Subtract(cam.target, cam.position)); fw.y = 0; bool bc = fd > 0 && Vector3Length(fw) > 0.25f; if (bc) fw = Vector3Normalize(fw);
        for (int k = 0; k < nTerT; k++) {
            float dx = fmaxf(fmaxf(terTMn[k].x - eye.x, eye.x - terTMx[k].x), 0), dz = fmaxf(fmaxf(terTMn[k].z - eye.z, eye.z - terTMx[k].z), 0), d = sqrtf(dx * dx + dz * dz);
            if (d > far) continue;
            if (bc && d > 30) { bool ahead = false; for (int c = 0; c < 4 && !ahead; c++) { float cx = (c & 1) ? terTMx[k].x : terTMn[k].x, cz = (c & 2) ? terTMx[k].z : terTMn[k].z; if ((cx - eye.x) * fw.x + (cz - eye.z) * fw.z > -16) ahead = true; } if (!ahead) continue; }
            if (!boxInView(terTMn[k], terTMx[k])) continue;
            terTiles[k].transform = MatrixIdentity(); DrawModel(terTiles[k], V3(0, 0, 0), 1, WHITE); } }
    {   // the static world by chunk: full detail near, a block model in the fog, nothing beyond it or behind you
        float fd = gFogD > 1e-4f ? gFogD : 0, lodN = fd > 0 ? clampf(1.35f / fd, 70, 3000) : 1e9f, lodF = fd > 0 ? clampf(2.5f / fd, 110, 4000) : 1e9f; if (!getenv("KIRI_OLDDRAW")) { lodF = fminf(lodF, gs.viewDist); lodN = fminf(lodN, gs.viewDist); }
        Vector3 fw = Vector3Normalize(Vector3Subtract(cam.target, cam.position)); fw.y = 0; bool behindCull = fd > 0 && Vector3Length(fw) > 0.25f; if (behindCull) fw = Vector3Normalize(fw);
        for (int c = 0; c < NCH * NCH; c++) { if (!chAny[c] || (perfSkip & 2)) continue;
            float dx = fmaxf(fmaxf(chMn[c].x - eye.x, eye.x - chMx[c].x), 0), dz = fmaxf(fmaxf(chMn[c].z - eye.z, eye.z - chMx[c].z), 0), d = sqrtf(dx * dx + dz * dz);
            if (d > lodF) continue;
            if (behindCull && d > 24) { bool ahead = false; for (int k = 0; k < 4 && !ahead; k++) { float cx = (k & 1) ? chMx[c].x : chMn[c].x, cz = (k & 2) ? chMx[c].z : chMn[c].z; if ((cx - eye.x) * fw.x + (cz - eye.z) * fw.z > -12) ahead = true; } if (!ahead) continue; }
            if (!boxInView(chMn[c], chMx[c])) { if (getenv("KIRI_PERF")) perfCnt[0]++; continue; }   // 0.9.15: outside the view
        if (getenv("KIRI_PERF")) { perfCnt[1]++; if (d <= clampf(lodN * 0.45f, 40, 120)) perfCnt[2]++; if (d > lodN) perfCnt[3]++; }
            if (d <= lodN) { for (int i = 0; i < T_COUNT; i++) if (statOk[c][i]) { stat[c][i].transform = MatrixIdentity(); DrawModel(stat[c][i], V3(0, 0, 0), 1, WHITE); }
                float detR = clampf(lodN * 0.45f, 40, 120);   // the small pieces only close by (they are a few pixels across further off, and lost in the fog)
                if (d <= detR) for (int i = T_COUNT; i < TL; i++) if (statOk[c][i]) { stat[c][i].transform = MatrixIdentity(); DrawModel(stat[c][i], V3(0, 0, 0), 1, WHITE); } }
            else if (chLodOk[c]) { chLod[c].transform = MatrixIdentity(); DrawModel(chLod[c], V3(0, 0, 0), 1, WHITE); } } }
    float R2 = 62 * 62;
    for (int i = 0; i < nOps; i++) {
        Open *o = &ops[i];
        if (Vector3DistanceSqr(opCenter(o), eye) > R2 || !sphInView(xfP(o->f, opCenter(o)), 2.5f)) continue;
        if (o->f) xfPush(o->f);
        if (o->type == OP_WINDOW && o->state == 0) drawBox(T_GLASS, o->mn, o->mx, rgb(150, 165, 185));
        else if (o->state == 2) drawPlanks(o->mn, o->mx, o->axis);
        else if (o->type == OP_DOOR) {   // the leaf, turned on its hinge
            float want = o->state == 0 ? 1.0f : 0.0f; o->swing += (want - o->swing) * fminf(1, GetFrameTime() * 7);
            bool ax = o->axis == 1; Vector3 h = ax ? V3(o->mn.x, 0, (o->mn.z + o->mx.z) / 2) : V3((o->mn.x + o->mx.x) / 2, 0, o->mn.z);
            rlDrawRenderBatchActive(); rlPushMatrix(); rlTranslatef(h.x, 0, h.z); rlRotatef(o->swing * 82.0f * (o->side > 0 ? -1 : 1) * (ax ? 1 : -1), 0, 1, 0);
            drawBox(T_WOOD, Vector3Subtract(o->mn, h), Vector3Subtract(o->mx, h), o->locked ? rgb(150, 120, 100) : rgb(170, 140, 120));
            float L = ax ? o->mx.x - o->mn.x : o->mx.z - o->mn.z, ky = o->mn.y + 1.0f;   // the handle
            Vector3 k0 = ax ? V3(L - 0.15f, ky, -0.1f) : V3(-0.1f, ky, L - 0.15f), k1 = ax ? V3(L - 0.08f, ky + 0.06f, 0.1f) : V3(0.1f, ky + 0.06f, L - 0.08f);
            drawBox(T_METAL, k0, k1, rgb(200, 190, 150)); rlDrawRenderBatchActive(); rlPopMatrix(); }
        if (o->f) xfPop();
    }
    for (int i = 0; i < nCrate; i++) if (crates[i].alive && Vector3DistanceSqr(crates[i].pos, eye) < R2 && sphInView(crates[i].pos, crates[i].s + 0.5f)) {
        Crate *k = &crates[i]; ADRAW("props/crate", TRS(k->pos, 0, V3(k->s, k->s, k->s)), WHITE, BX(T_WOOD, 0, 0.5f, 0, 1, 1, 1, ((Color){200, 170, 130, 255}))); }
    for (int i = 0; i < nBuild; i++) if (builds[i].alive && Vector3DistanceSqr(builds[i].mn, eye) < R2 && boxInView(builds[i].mn, builds[i].mx)) {
        float yw = buildYaw(&builds[i]); if (yw == 0) { drawBuildPiece(&builds[i]); continue; }
        Vector3 c = buildC(&builds[i]); rlDrawRenderBatchActive(); rlPushMatrix(); rlTranslatef(c.x, 0, c.z); rlRotatef(yw * RAD2DEG, 0, 1, 0); rlTranslatef(-c.x, 0, -c.z);
        drawBuildPiece(&builds[i]); rlDrawRenderBatchActive(); rlPopMatrix(); }
    drawWater(eye, t);
    for (int i = 0; i < nCont; i++) if (conts[i].on && Vector3DistanceSqr(conts[i].pos, eye) < 46 * 46 && sphInView(conts[i].pos, 1.8f)) drawCont(&conts[i], t);
    for (int i = 0; i < nDeb; i++) if (debs[i].alive && Vector3DistanceSqr(xfP(debs[i].f, debs[i].mn), eye) < R2 && sphInView(xfP(debs[i].f, debs[i].mn), 3)) { if (debs[i].f) xfPush(debs[i].f); drawDebris(&debs[i]); if (debs[i].f) xfPop(); }
    for (int i = 0; i < nCar; i++) {
        Car *k = &cars[i]; if (Vector3DistanceSqr(k->pos, eye) > R2 * 1.3f || !sphInView(k->pos, 3)) continue;
        Matrix M = TRS(k->pos, k->yaw, V3(1, 1, 1)); setEmis(0);
        if (k->kind == 0) {
            ADRAW("vehicles/kei_car/paint", M, k->paint, BX(T_METAL, 0, 0.62f, 0, 1.7f, 0.65f, 3.4f, CWH), BX(T_METAL, 0, 1.475f, -0.17f, 1.54f, 0.05f, 1.53f, CWH));
            ADRAW("vehicles/kei_car/details", M, WHITE, BX(T_GLASS, 0, 1.2f, -0.17f, 1.54f, 0.5f, 1.53f, ((Color){150, 160, 170, 255})), BX(T_RUST, 0, 0.15f, 0, 1.7f, 0.3f, 3.4f, ((Color){60, 55, 50, 255})),
                  BX(T_RUST, -0.82f, 0.28f, 1.1f, 0.16f, 0.55f, 0.6f, ((Color){60, 60, 60, 255})), BX(T_RUST, 0.82f, 0.28f, 1.1f, 0.16f, 0.55f, 0.6f, ((Color){60, 60, 60, 255})),
                  BX(T_RUST, -0.82f, 0.28f, -1.1f, 0.16f, 0.55f, 0.6f, ((Color){60, 60, 60, 255})), BX(T_RUST, 0.82f, 0.28f, -1.1f, 0.16f, 0.55f, 0.6f, ((Color){60, 60, 60, 255})));
        } else {
            ADRAW("vehicles/sedan/paint", M, k->paint, BX(T_METAL, 0, 0.62f, 0, 1.7f, 0.65f, 4.4f, CWH), BX(T_METAL, 0, 1.475f, -0.22f, 1.54f, 0.05f, 1.98f, CWH));
            ADRAW("vehicles/sedan/details", M, WHITE, BX(T_GLASS, 0, 1.2f, -0.22f, 1.54f, 0.5f, 1.98f, ((Color){150, 160, 170, 255})), BX(T_RUST, 0, 0.15f, 0, 1.7f, 0.3f, 4.4f, ((Color){60, 55, 50, 255})),
                  BX(T_RUST, -0.82f, 0.28f, 1.45f, 0.16f, 0.55f, 0.65f, ((Color){60, 60, 60, 255})), BX(T_RUST, 0.82f, 0.28f, 1.45f, 0.16f, 0.55f, 0.65f, ((Color){60, 60, 60, 255})),
                  BX(T_RUST, -0.82f, 0.28f, -1.45f, 0.16f, 0.55f, 0.65f, ((Color){60, 60, 60, 255})), BX(T_RUST, 0.82f, 0.28f, -1.45f, 0.16f, 0.55f, 0.65f, ((Color){60, 60, 60, 255})));
        }
    }
    for (int i = 0; i < nVend; i++) {
        Vend *v = &vends[i]; if (Vector3DistanceSqr(xfP(v->f, v->mn), eye) > R2 || !sphInView(xfP(v->f, v->mn), 2.5f)) continue;
        if (v->f) xfPush(v->f);
        Vector3 vc = V3((v->mn.x + v->mx.x) / 2, v->mn.y, (v->mn.z + v->mx.z) / 2);
        float vy = v->face == 0 ? PI : v->face == 2 ? 0 : v->face == 1 ? PI / 2 : -PI / 2;
        Matrix VM = TRS(vc, vy, V3(1, 1, 1));
        setEmis(0); ADRAW("props/vending_machine", VM, v->body, BX(T_PLAIN, 0, 0.925f, 0, 1.0f, 1.85f, 0.8f, CWH), BX(T_PLAIN, 0, 1.9f, 0.05f, 1.02f, 0.1f, 0.85f, ((Color){200, 200, 205, 255})));
        float on = v->broken ? 0 : (v->light >= 0 ? lights[v->light].cur : 1);
        setEmis(on > 0.5f ? 1 : 0);
        ADRAW("props/vending_panel", VM, on > 0.5f ? WHITE : rgb(90, 90, 100), BX(T_VEND, 0, 1.0f, 0.41f, 0.9f, 1.7f, 0.03f, CWH));
        if (v->f) xfPop();
    }
    for (int i = 0; i < nSign; i++) {
        Sign *s = &signs[i]; if (Vector3DistanceSqr(xfP(s->f, s->mn), eye) > 80 * 80 || !sphInView(xfP(s->f, s->mn), 4)) continue;
        float on = s->light >= 0 ? lights[s->light].cur : 0;
        if (s->f) xfPush(s->f);
        if (s->plate) { setEmis(0); drawBox(T_PLAIN, s->mn, s->mx, s->tint); drawSignText(s, s->text == SGN_SEAL ? rgb(200, 30, 25) : rgb(235, 235, 230)); if (s->f) xfPop(); continue; }
        if (on > 0.5f) { setEmis(1); drawBox(T_PLAIN, s->mn, s->mx, (Color){(unsigned char)(s->tint.r * 0.35f), (unsigned char)(s->tint.g * 0.35f), (unsigned char)(s->tint.b * 0.35f), 255}); drawSignText(s, s->tint); }
        else { setEmis(0); drawBox(T_PLAIN, s->mn, s->mx, (Color){(unsigned char)(s->tint.r / 6), (unsigned char)(s->tint.g / 6), (unsigned char)(s->tint.b / 6), 255}); drawSignText(s, (Color){(unsigned char)(s->tint.r / 2), (unsigned char)(s->tint.g / 2), (unsigned char)(s->tint.b / 2), 255}); }
        setEmis(0); if (s->f) xfPop();
    }
    for (int i = 0; i < nLamp; i++) {
        Lamp *l = &lamps[i]; if (Vector3DistanceSqr(l->pos, eye) > 90 * 90 || !sphInView(l->pos, 2)) continue;
        float on = lights[l->light].cur; bool lit = lights[l->light].mode != 2 && on > 0.5f;
        // the bracket and head, turned along the arm and tipped up a little; the lens underneath glows the colour of its kind when lit
        Vector3 d = Vector3LengthSqr(l->dir) > 0.5f ? l->dir : V3(1, 0, 0); float yw = atan2f(d.x, d.z);
        Matrix M = TRS(l->pos, yw, V3(1, 1, 1)), Mh = MatrixMultiply(MatrixRotateX(-0.1f), M);
        Vector3 cl = lampColor(lampKind(i)); Color lc = lit ? (Color){cb(150 + 105 * cl.x), cb(150 + 105 * cl.y), cb(150 + 105 * cl.z), 255} : rgb(78, 80, 82);
        setEmis(0);
        if (l->kind == 0) {
            ADRAW("props/lamp_led_arm", M, WHITE, BX(T_METAL, 0, 0, -0.55f, 0.05f, 0.05f, 1.12f, ((Color){120, 122, 120, 255})), BX(T_METAL, 0, -0.28f, -0.78f, 0.035f, 0.035f, 0.6f, ((Color){120, 122, 120, 255})),
                  BX(T_METAL, 0, -0.18f, -1.08f, 0.1f, 0.48f, 0.1f, ((Color){110, 112, 110, 255})));
            ADRAW("props/lamp_led_head", Mh, WHITE, BX(T_METAL, 0, 0.015f, 0.2f, 0.2f, 0.07f, 0.46f, ((Color){176, 178, 176, 255})), BX(T_METAL, 0, 0.06f, 0.17f, 0.15f, 0.025f, 0.34f, ((Color){150, 152, 150, 255})));
            setEmis(lit ? 1 : 0); ADRAW("props/lamp_led_lens", Mh, lc, BX(T_PLAIN, 0, -0.025f, 0.2f, 0.16f, 0.02f, 0.38f, WHITE));
        } else {
            ADRAW("props/lamp_cobra_head", Mh, WHITE, BX(T_METAL, 0, 0.1f, 0.32f, 0.34f, 0.16f, 0.74f, ((Color){150, 152, 155, 255})), BX(T_METAL, 0, 0.2f, 0.27f, 0.26f, 0.06f, 0.52f, ((Color){136, 138, 141, 255})),
                  BX(T_METAL, 0, 0.1f, -0.02f, 0.14f, 0.12f, 0.1f, ((Color){130, 132, 135, 255})));
            setEmis(lit ? 1 : 0); ADRAW("props/lamp_cobra_lens", Mh, lc, BX(T_PLAIN, 0, 0.012f, 0.37f, 0.28f, 0.02f, 0.58f, WHITE));
        }
        setEmis(0);
    }
    // salt circles
    setEmis(1);
    for (int w = 0; w < nWard; w++) if (wards[w].on && wards[w].kind == 0 && Vector3DistanceSqr(wards[w].pos, eye) < 90 * 90 && sphInView(wards[w].pos, wards[w].r + 1)) {
        Ward *wd = &wards[w]; float a = clampf(wd->life / 20, 0.3f, 1);
        for (int k = 0; k < 28; k++) { float an = k * 2 * PI / 28; Vector3 q = V3(wd->pos.x + cosf(an) * wd->r, wd->pos.y + 0.02f, wd->pos.z + sinf(an) * wd->r);
            drawBox(T_PLAIN, V3(q.x - 0.12f, q.y, q.z - 0.12f), V3(q.x + 0.12f, q.y + 0.03f, q.z + 0.12f), rgb(200 * a + 30, 200 * a + 30, 200 * a + 30)); }
    }
    setEmis(0);
    // public-information screens + kiosks (shared broadcast feed)
    for (int i = 0; i < nScreen; i++) {
        Screen *sc = &screens[i]; if (Vector3DistanceSqr(sc->c, eye) > 85 * 85 || !sphInView(sc->c, 5)) continue;
        float on = sc->light >= 0 ? lights[sc->light].cur : 0.0f;
        bool dead = sc->light < 0;
        setEmis(dead ? 0 : 1);
        Matrix M = MatrixMultiply(MatrixMultiply(MatrixScale(sc->w, sc->h, 1), MatrixRotateY(sc->ang)), MatrixTranslate(sc->c.x, sc->c.y, sc->c.z));
        drawM(&scrQuad, M, dead ? rgb(25, 30, 32) : (on > 0.5f ? WHITE : rgb(120, 140, 150)));
        setEmis(0);
        Vector3 back = Vector3Subtract(sc->c, Vector3Scale(V3(sinf(sc->ang), 0, cosf(sc->ang)), 0.08f));
        Matrix F = MatrixMultiply(MatrixMultiply(MatrixScale(sc->w + 0.25f, sc->h + 0.25f, 0.12f), MatrixRotateY(sc->ang)), MatrixTranslate(back.x, back.y, back.z));
        drawM(&cube[T_PLAIN], F, rgb(215, 228, 232));
    }
    for (int i = 0; i < nTV; i++) { TV *tv = &tvs[i]; if (Vector3DistanceSqr(tv->pos, eye) > 40 * 40 || !sphInView(tv->pos, 1)) continue;
        setEmis(0); ADRAW("props/crt_tv", TRS(V3(tv->pos.x - sinf(tv->ang) * 0.26f, tv->pos.y - 0.3f, tv->pos.z - cosf(tv->ang) * 0.26f), tv->ang, V3(1, 1, 1)), WHITE, BX(T_PLAIN, 0, 0.3f, 0, 0.8f, 0.6f, 0.5f, ((Color){60, 58, 55, 255})), BX(T_PLAIN, 0.3f, 0.12f, 0.252f, 0.08f, 0.06f, 0.01f, ((Color){150, 150, 150, 255})));
        setEmis(1); drawM(&scrQuad, MatrixMultiply(MatrixMultiply(MatrixScale(0.62f, 0.44f, 1), MatrixRotateY(tv->ang)), MatrixTranslate(tv->pos.x, tv->pos.y, tv->pos.z)), rgb(200, 210, 210)); }
    for (int i = 0; i < nFire; i++) if (fires[i].on && Vector3DistanceSqr(fires[i].pos, eye) < 120 * 120 && sphInView(fires[i].pos, 2)) {
        Fire *f = &fires[i]; Vector3 c = f->pos;
        setEmis(0);
        ADRAW("props/campfire", TRS(c, 0, V3(1, 1, 1)), WHITE, BX(T_WOOD, 0, 0.07f, 0, 0.9f, 0.14f, 0.16f, ((Color){120, 80, 60, 255})), BX(T_WOOD, 0, 0.07f, 0, 0.16f, 0.14f, 0.9f, ((Color){120, 80, 60, 255})),
              BX(T_CONCRETE, 0.5f, 0.06f, 0.3f, 0.18f, 0.12f, 0.18f, CWH), BX(T_CONCRETE, -0.45f, 0.06f, -0.35f, 0.18f, 0.12f, 0.18f, CWH), BX(T_CONCRETE, -0.3f, 0.06f, 0.48f, 0.18f, 0.12f, 0.18f, CWH));
        setEmis(1);
        for (int k = 0; k < 4; k++) { float h = 0.25f + 0.25f * fabsf(sinf(t * (7 + k) + k)), w2 = 0.36f - k * 0.06f, ox = sinf(t * 5 + k * 2) * 0.06f;
            ADRAW("props/campfire_flame", TRS(V3(c.x + ox, c.y + 0.12f + k * 0.08f, c.z), t * 2 + k, V3(w2, h, w2)), k < 2 ? rgb(255, 150, 40) : rgb(255, 230, 120), BX(T_PLAIN, 0, 0.5f, 0, 1, 1, 1, CWH)); }
    }
    setEmis(0);
    setEmis(0);
    for (int i = 0; i < nCr; i++) if (crs[i].on && Vector3DistanceSqr(crs[i].pos, eye) < 70 * 70 && sphInView(crs[i].pos, 3)) {
        Cr *c = &crs[i];
        if (state == ST_PLAY && pl.stage == 3 && !c->phantom && c->state != CS_DEAD && c->revealT <= 0) {   // insanity: real monsters unseen until they strike
            if (pl.corrupt > 30 || hash2((int)(t * 6), i, 21) > 0.5f) continue;
        }
        drawCreature(c);
    }
    for (int i = 0; i < MAX_GIB; i++) { Gib *g = &gibs[i]; if (g->life <= 0 || Vector3DistanceSqr(g->pos, eye) > 70 * 70 || !sphInView(g->pos, 1)) continue; Matrix M = MatrixMultiply(MatrixMultiply(g->R, MatrixRotate(g->axis, g->ang)), MatrixTranslate(g->pos.x, g->pos.y, g->pos.z)); assetDraw(g->a, M, g->tint); }
    drawRemotePlayers(GetFrameTime());
    drawExtras(eye, t);
    for (int i = 0; i < MAX_PART; i++) if (parts[i].life > 0 && Vector3DistanceSqr(parts[i].pos, eye) < 80 * 80 && sphInView(parts[i].pos, 0.5f)) { Part *p = &parts[i]; float s = p->size;
        drawBox(p->t, V3(p->pos.x - s, p->pos.y - s, p->pos.z - s), V3(p->pos.x + s, p->pos.y + s, p->pos.z + s), p->tint); }
    setEmis(1);
    for (int i = 0; i < MAX_ASH; i++) { Vector3 a = ash[i]; drawBox(T_PLAIN, V3(a.x - 0.025f, a.y - 0.025f, a.z - 0.025f), V3(a.x + 0.025f, a.y + 0.025f, a.z + 0.025f), rgb(150, 150, 150)); }
    setEmis(0);
}
// make sure every .obj asset exists on disk (and is loaded) before play
static void prewarmAssets(void) {
    RenderTexture2D d = LoadRenderTexture(8, 8);
    Camera3D c3 = {{0, 2, -5}, {0, 1, 0}, {0, 1, 0}, 60, CAMERA_PERSPECTIVE};
    BeginTextureMode(d); BeginMode3D(c3);
    Cr c = {0}; c.on = true; c.state = CS_DEAD;
    for (int t = 0; t < 10; t++) { c.type = t; drawCreature(&c); }
    c.state = CS_WANDER; for (int t = 0; t < 10; t++) { c.type = t; drawCreature(&c); }
    for (int t = 0; t < IT_N; t++) drawItemType(t, MatrixIdentity());
    Player keep = pl;
    pl.build = true; drawViewmodel(V3(0, 1, 0), V3(0, 0, 1)); pl.build = false;
    pl.hands.t = IT_REVOLVER; pl.muzzle = 1; drawViewmodel(V3(0, 1, 0), V3(0, 0, 1));
    int melee[] = {-1, IT_PIPE, IT_AXE, IT_KATANA, IT_BAT, IT_CROWBAR, IT_KNIFE, IT_SLEDGE, IT_HAMMER};
    for (int m = 0; m < 9; m++) { pl.hands.t = (short)melee[m]; drawViewmodel(V3(0, 1, 0), V3(0, 0, 1)); }
    pl = keep;
    drawPlanks(V3(0, 0, 0), V3(1, 1, 0.1f), 1);
    crates[0] = (Crate){V3(0, 0, 0), 1, 1, -1, true}; nCrate = 1;
    for (int k2 = 0; k2 < BK_N; k2++) { Build b = {0}; b.mn = V3(0, 0, 0); b.mx = V3(2, 2.2f, 0.2f); b.kind = k2; b.hp = b.maxhp = 1; b.alive = true; drawBuildPiece(&b); }
    for (int k2 = 0; k2 < CK_N; k2++) { Cont ct = {0}; ct.kind = k2; ct.on = true; slotsClear(ct.s, CSLOTS); drawCont(&ct, 0); }
    { Debris db = {V3(0, 0, 0), V3(1.2f, 1.1f, 1.2f), -1, 1, true, 0}; drawDebris(&db); }
    vends[0] = (Vend){V3(0, 0, 0), V3(1, 1.85f, 0.8f), 2, -1, -1, 3, false, WHITE}; nVend = 1;
    fires[0] = (Fire){V3(0, 0, 0), 10, -1, true}; nFire = 1;
    tvs[0] = (TV){V3(0, 0.8f, 0), 0}; nTV = 1;
    cars[0] = (Car){V3(0, 0, 0), 0, 0, WHITE}; cars[1] = (Car){V3(0, 0, 0), 0, 1, WHITE}; nCar = 2;
    drawWorld(V3(0, 1, -2), 0);
    nCrate = nBuild = nVend = nFire = nTV = nCar = 0;
    EndMode3D(); EndTextureMode();
    UnloadRenderTexture(d);
}
static void updateFX(float dt, Vector3 eye) {
    for (int i = 0; i < MAX_GIB; i++) { Gib *g = &gibs[i]; if (g->life <= 0) continue; g->life -= dt;   // severed parts: fly, tumble, land, leak
        if (!g->rest) { g->vel.y -= 9.8f * dt; g->pos = Vector3Add(g->pos, Vector3Scale(g->vel, dt)); g->ang += g->angV * dt;
            float gy = groundAt(V3(g->pos.x, g->pos.y + 0.4f, g->pos.z), 0.05f, 3.0f) + 0.06f;
            if (g->pos.y < gy) { g->pos.y = gy; if (fabsf(g->vel.y) > 1.6f) { g->vel.y *= -0.3f; g->vel.x *= 0.5f; g->vel.z *= 0.5f; g->angV *= 0.5f; addSplat(V3(g->pos.x, gy - 0.04f, g->pos.z), fr(0.3f, 0.55f)); play(sSplat, 0.35f); }
                else { g->rest = true; g->ang = roundf(g->ang / (PI * 0.5f)) * PI * 0.5f; addSplat(V3(g->pos.x, gy - 0.04f, g->pos.z), fr(0.35f, 0.6f)); } } }
        if (g->life < 4) g->pos.y -= dt * 0.08f; }
    for (int i = 0; i < MAX_PART; i++) if (parts[i].life > 0) {
        Part *p = &parts[i]; p->life -= dt; p->vel.y -= 9.8f * dt; p->pos = Vector3Add(p->pos, Vector3Scale(p->vel, dt));
        { float fl = p->t == T_FLESH ? p->floor : 0.02f; if (p->pos.y < fl) { p->pos.y = fl; p->vel = Vector3Scale(p->vel, 0.3f); if (p->t == T_FLESH && p->size > 0.05f && fr(0, 1) < 0.3f) addSplat(V3(p->pos.x, fl + 0.001f, p->pos.z), p->size * 3); } }
    }
    static bool init = false;
    for (int i = 0; i < MAX_ASH; i++) {
        Vector3 *a = &ash[i];
        if (!init || a->y < eye.y - 3 || fabsf(a->x - eye.x) > 14 || fabsf(a->z - eye.z) > 14) *a = V3(eye.x + fr(-14, 14), eye.y + fr(init ? 6 : -3, 9), eye.z + fr(-14, 14));
        a->y -= dt * 0.55f; a->x += sinf((float)GetTime() * 0.7f + i) * dt * 0.3f;
    }
    init = true;
}

// ============================================================ UI
static float sw, shh;
#include "zk_ui.h"
#include "zk_cheat.h"
#include "zk_extra.h"
#include "zk_net.h"
#ifdef ZK_MODMAKER
#include "zk_editor.h"
#endif
static int menuPanel(const char *title, const char **labels, int n, bool *enabled) {
    Rectangle lg = p3Panel(0, -16, 16.5f, 560, 140, false);
    aLogo(lg.width / 2, 22 * aU, 62, "A F T E R G L O W");
    p3End(0);
    float step = n > 5 ? 52 : 62, bh = n > 5 ? 40 : 46;
    Rectangle p = p3Panel(1, -16, n > 5 ? -4.5f : -2, 380, 66 + n * step, true);
    aWindow(p, title);
    int res = -1;
    for (int i = 0; i < n; i++) {
        Rectangle r = {p.x + 40 * aU, p.y + (56 + i * step) * aU, 300 * aU, bh * aU};
        if (aButton(r, labels[i], enabled ? enabled[i] : true)) res = i;
    }
    p3End(1);
    return res;
}
static void profilePanel(void) {
    float s;
    Rectangle p = p3Panel(2, 19, 1, 360, 330, true); s = aU;
    aWindow(p, "Seiry\xC5\xAB - Profile");
    char b[96];
    snprintf(b, sizeof b, "%s", prof.name); aText(b, p.x + 24 * s, p.y + 54 * s, 20, (Color){236, 230, 216, 255}, true);
    const char *lab[5] = {"Kills", "Deaths", "Runs", "Best survival", "Playtime"};
    char val[5][32];
    snprintf(val[0], 32, "%d", prof.kills); snprintf(val[1], 32, "%d", prof.deaths); snprintf(val[2], 32, "%d", prof.sessions);
    snprintf(val[3], 32, "%02d:%02d", (int)prof.best / 60, (int)prof.best % 60); snprintf(val[4], 32, "%.1f h", prof.playtime / 3600.0f);
    for (int i = 0; i < 5; i++) { aText(lab[i], p.x + 24 * s, p.y + (94 + i * 26) * s, 15, C_BONE2, false); Vector2 m = aMeasure(val[i], 15, false); aText(val[i], p.x + p.width - 28 * s - m.x, p.y + (94 + i * 26) * s, 15, C_CYAN, false); }
    if (gameActive) { const char *st = pl.stage == 0 ? "Sanity: clear" : pl.stage == 1 ? "Sanity: Sadness" : pl.stage == 2 ? "Sanity: Depression" : "Sanity: Insanity"; aText(st, p.x + 24 * s, p.y + 228 * s, 13, C_TALLOW, false); }
    aText("Character: Nanashi no Gonbei", p.x + 24 * s, p.y + 250 * s, 13, (Color){150, 146, 136, 230}, false);
    char mb2[200] = "Mods: none";
    if (noMods) snprintf(mb2, sizeof mb2, "Mods: off (--nomods)");
    else if (nMods > 0) { snprintf(mb2, sizeof mb2, "Mods (%d): ", nMods); for (int i = 0; i < nMods && i < 3; i++) { strncat(mb2, modName[i], 30); if (i < nMods - 1 && i < 2) strcat(mb2, ", "); } }
    aText(mb2, p.x + 24 * s, p.y + 274 * s, 13, C_BONE2, false);
    aText("v" GAME_VERSION, p.x + 24 * s, p.y + 296 * s, 12, (Color){150, 146, 136, 200}, false);
    p3End(2);
}
static int setTab = 0;
static void applyVideo(void) {   // frame cap and vsync take effect immediately
#if !defined(PLATFORM_WEB)
    if (cfg.vsync) SetWindowState(FLAG_VSYNC_HINT); else ClearWindowState(FLAG_VSYNC_HINT);
    SetTargetFPS(gs.fpsCap);
#endif
}
// a "<  value  >" row: clicking either arrow (or the value) steps through the options
static int setChoice(float x, float y, float w, const char *label, const char **opts, int n, int cur) {
    float s = aU; aText(label, x, y + 7 * s, 15, (Color){206, 200, 186, 255}, false);
    float bw = 30 * s, vw = 150 * s, bx = x + w - (2 * bw + vw + 8 * s);
    if (aButton((Rectangle){bx, y, bw, 28 * s}, "<", true)) cur = (cur + n - 1) % n;
    if (aButton((Rectangle){bx + bw + 4 * s, y, vw, 28 * s}, opts[cur], true)) cur = (cur + 1) % n;
    if (aButton((Rectangle){bx + bw + vw + 8 * s, y, bw, 28 * s}, ">", true)) cur = (cur + 1) % n;
    return cur;
}
static int setToggle(float x, float y, float w, const char *label, int v) { static const char *oo[2] = {"Off", "On"}; return setChoice(x, y, w, label, oo, 2, v ? 1 : 0); }
static void settingsPanel(void) {   // tabs as in most PC games: video, audio, gameplay, controls, accessibility
    Rectangle p = p3Panel(3, 0, 0, 900, 640, true); float s = aU;
    if (aWindow(p, "Settings")) { cfgSave(); gsSave(); state = settingsBack; }
    const char *tabs[5] = {"Video", "Audio", "Gameplay", "Controls", "Accessibility"};
    float tw = (p.width - 80 * s) / 5;
    for (int i = 0; i < 5; i++) {
        Rectangle r = {p.x + 40 * s + i * tw, p.y + 52 * s, tw - 6 * s, 34 * s};
        if (aButton(r, tabs[i], true)) setTab = i;
        if (i == setTab) DrawRectangle((int)(r.x + 10 * s), (int)(r.y + r.height + 3 * s), (int)(r.width - 20 * s), (int)fmaxf(2, 3 * s), C_CYAN);
    }
    float x0 = p.x + 40 * s, x1 = p.x + p.width / 2 + 20 * s, cw = p.width / 2 - 60 * s, y = p.y + 130 * s, yR = y;
    const float SL = 58, CH = 42;
#define SLIDE(X, LBL, V, MN, MX, FMT) do { V = aSlider((Rectangle){X, (X == x0 ? y : yR) + 22 * s, cw, 10 * s}, LBL, V, MN, MX, FMT); if (X == x0) y += SL * s; else yR += SL * s; } while (0)
#define CHOICE(X, LBL, OPTS, N, V) do { V = setChoice(X, X == x0 ? y : yR, cw, LBL, OPTS, N, V); if (X == x0) y += CH * s; else yR += CH * s; } while (0)
#define TOG(X, LBL, V) do { V = setToggle(X, X == x0 ? y : yR, cw, LBL, V); if (X == x0) y += CH * s; else yR += CH * s; } while (0)
    if (setTab == 0) {
        int fs = cfg.fullscreen; TOG(x0, "Fullscreen (borderless)", fs);
        if (fs != cfg.fullscreen) { cfg.fullscreen = fs; toggleBorderless(); }
        int vs = cfg.vsync; TOG(x0, "VSync", vs); if (vs != cfg.vsync) { cfg.vsync = vs; applyVideo(); }
        static const char *fl[8] = {"30", "60", "90", "120", "144", "165", "240", "Unlimited"};
        int fi = 4; for (int i = 0; i < 8; i++) if (fpsChoices[i] == gs.fpsCap) fi = i;
        int fi2 = fi; CHOICE(x0, "Frame rate limit", fl, 8, fi2); if (fi2 != fi) { gs.fpsCap = fpsChoices[fi2]; applyVideo(); }
        static const char *up[2] = {"Sharp pixels", "Smooth"}; CHOICE(x0, "Upscaling", up, 2, gs.smooth);
        TOG(x0, "PS1 vertex wobble", gs.wobble);
        TOG(x0, "Show FPS", gs.showFps);
        SLIDE(x0, "HUD size", gs.hudScale, 0.6f, 1.6f, "%.2f");
        float rh = (float)cfg.renderH; SLIDE(x1, "Render resolution (PS1 = 240)", rh, 180, 480, "%.0fp"); cfg.renderH = ((int)rh / 30) * 30;
        SLIDE(x1, "Brightness", gs.bright, 0.5f, 1.8f, "%.2f");
        SLIDE(x1, "Fog", gs.fog, 0.3f, 1.6f, "%.2f");
        SLIDE(x0, "Sun rays", gs.godrays, 0, 1.5f, "%.2f");
        SLIDE(x0, "View distance", gs.viewDist, 120, 2000, "%.0f m");
        SLIDE(x1, "Field of view", cfg.fov, 55, 95, "%.0f");
    } else if (setTab == 1) {
        SLIDE(x0, "Master volume", cfg.volume, 0, 1, "%.2f"); SetMasterVolume(cfg.volume);
        SLIDE(x0, "Music", cfg.music, 0, 1, "%.2f");
        SLIDE(x0, "Effects", gs.sfx, 0, 1, "%.2f");
        SLIDE(x1, "Ambience (static, drone, broadcasts)", gs.amb, 0, 1, "%.2f");
        SLIDE(x1, "Interface", gs.ui, 0, 1, "%.2f");
        TOG(x1, "Mute when unfocused", gs.muteUnfocus);
    } else if (setTab == 2) {
        SLIDE(x0, "View bob", gs.bob, 0, 1.5f, "%.2f");
        SLIDE(x0, "Weapon sway", gs.sway, 0, 1.5f, "%.2f");
        SLIDE(x0, "Camera shake", gs.shake, 0, 1.5f, "%.2f");
        SLIDE(x0, "Aim lag (lower = heavier)", cfg.aimLag, 2, 16, "%.1f");
        static const char *hm[2] = {"Hold", "Toggle"};
        CHOICE(x1, "Sprint", hm, 2, gs.sprintTgl);
        CHOICE(x1, "Sneak", hm, 2, gs.sneakTgl);
        CHOICE(x1, "Crosshair", crossStyleNames, 4, gs.crossStyle);
        CHOICE(x1, "Crosshair colour", crossColNames, 5, gs.crossCol);
        TOG(x1, "Hit markers", gs.hitMarks);
        TOG(x1, "Tutorial hints", gs.hints);
        TOG(x1, "Insanity events", gs.disturb);
        TOG(x0, "Auto-reload when empty", gs.autoReload);
        TOG(x0, "Centred weapon", gs.centered);
        TOG(x0, "Pause when unfocused", gs.pauseUnfocus);
    } else if (setTab == 3) {
        cfg.sens = aSlider((Rectangle){x0, y + 22 * s, cw, 10 * s}, "Mouse sensitivity", cfg.sens * 1000, 0.5f, 6, "%.1f") / 1000; y += SL * s;
        TOG(x0, "Invert mouse Y", gs.invertY);
        SLIDE(x1, "Gamepad look speed", padLookSens, 0.2f, 3, "%.1f");
        { int iv = padInvertY; TOG(x1, "Invert gamepad Y", iv); padInvertY = iv; }
        if (aButton((Rectangle){x0, y + 10 * s, cw, 40 * s}, "Key bindings...", true)) { cfgSave(); gsSave(); keysSave(); state = ST_CONTROLS; }
    } else {
        TOG(x0, "Reduce flashing", gs.reduceFlash);
        SLIDE(x0, "Damage overlay", gs.dmgOverlay, 0, 1, "%.2f");
        SLIDE(x1, "Insanity colour filter", gs.insanityFx, 0, 1, "%.2f");
        { int sh = gs.shake > 0.01f; int sh2 = sh; TOG(x1, "Screen shake", sh2); if (sh2 != sh) gs.shake = sh2 ? 1 : 0; }
    }
#undef SLIDE
#undef CHOICE
#undef TOG
    if (aButton((Rectangle){p.x + p.width / 2 - 110 * s, p.y + p.height - 60 * s, 220 * s, 42 * s}, "Save & Back", true)) { cfgSave(); gsSave(); keysSave(); SetMasterVolume(cfg.volume); state = settingsBack; }
    p3End(3);
}
static int uiFrame = 0;
static void controlsPanel(void) {   // every action: two keyboard / mouse slots and one gamepad slot, click one then press the new input
    Rectangle p = p3Panel(3, 0, 0, 1060, 640, true); float s = aU;
    if (aWindow(p, "Controls")) { capA = -1; keysSave(); state = settingsBack; }
    bindCapture(uiFrame);
    float colW = 500 * s, rh = 28 * s, y0 = p.y + 84 * s;
    aText("Action", p.x + 30 * s, p.y + 56 * s, 13, C_BONE2, true); aText("Key", p.x + 238 * s, p.y + 56 * s, 13, C_BONE2, true); aText("Alt", p.x + 326 * s, p.y + 56 * s, 13, C_BONE2, true); aText("Gamepad", p.x + 414 * s, p.y + 56 * s, 13, C_BONE2, true);
    aText("Action", p.x + 30 * s + colW, p.y + 56 * s, 13, C_BONE2, true); aText("Key", p.x + 238 * s + colW, p.y + 56 * s, 13, C_BONE2, true); aText("Alt", p.x + 326 * s + colW, p.y + 56 * s, 13, C_BONE2, true); aText("Gamepad", p.x + 414 * s + colW, p.y + 56 * s, 13, C_BONE2, true);
    int perCol = (A_N + 1) / 2;
    for (int a = 0; a < A_N; a++) {
        float x = p.x + 30 * s + (a >= perCol ? colW : 0), y = y0 + (a % perCol) * rh;
        aText(actName[a], x, y + 6 * s, 13, C_BONE, false);
        for (int sl = 0; sl < 3; sl++) {
            Rectangle r = {x + (208 + sl * 88) * s, y, 82 * s, 25 * s};
            bool cap = capA == a && capS == sl;
            const char *lab = cap ? "press..." : sl < 2 ? keyName(bindK[a][sl]) : (a <= A_RIGHT ? "L stick" : padName(bindP[a]));
            if (aButton(r, lab, !(sl == 2 && a <= A_RIGHT)) && capA < 0) { capA = a; capS = sl; capFrame = uiFrame; }
        }
    }
    float y = y0 + perCol * rh + 10 * s, x = p.x + 30 * s;
    aText("Fixed:  mouse / right stick look   Esc / Start pause   B back in menus   F11 fullscreen", x, y, 13, C_BONE2, false); y += 30 * s;
    padLookSens = aSlider((Rectangle){x, y + 16 * s, 300 * s, 10 * s}, "Gamepad look speed", padLookSens, 0.2f, 3, "%.1f");
    bool inv = aToggle(x + 380 * s, y + 4 * s, "Invert gamepad Y", padInvertY); if (inv != padInvertY) { padInvertY = inv; keysSave(); }
    y += 44 * s;
    aText(capA >= 0 ? "Press a key, mouse button or gamepad button.  Esc cancels, Backspace clears." : padId >= 0 ? TextFormat("Gamepad: %s", GetGamepadName(padId)) : "No gamepad connected.", x, y, 13, capA >= 0 ? C_CYAN : C_BONE2, false);
    if (aButton((Rectangle){p.x + p.width / 2 - 230 * s, p.y + p.height - 56 * s, 200 * s, 38 * s}, "Reset to defaults", capA < 0)) { keysDefaults(); keysSave(); }
    if (aButton((Rectangle){p.x + p.width / 2 + 30 * s, p.y + p.height - 56 * s, 200 * s, 38 * s}, "Back", capA < 0)) { keysSave(); state = settingsBack; }
    p3End(3);
}

static void lorePanel(void) {
    Rectangle p = p3Panel(3, 0, 0, 680, 600, true);
    if (aWindow(p, "Afterglow  -  Japan, 2006")) state = ST_MENU;
    const char *t[] = {
        "Before the disaster, Japan followed a Frutiger Aero ideal: glass eco-towers,",
        "clean-water parks, cheerful public-information screens, and a government",
        "promise of a \"bright, green future.\"", "",
        "Fearing Japan was helping the United States gain control of the seas near",
        "China and North Korea, Russia detonated a nuclear device over Japan.", "",
        "All of Japan is sealed off from the outside world. US bases, including those",
        "in Okinawa, are under the strictest lockdown. No rescue arrives.", "",
        "The fallout mutated wildlife, humans and spirits. Every mutated being",
        "hungers for human blood. The yokai, who waited centuries to reclaim Japan,",
        "have begun to attack.", "",
        "Mutants fall when the body is destroyed. Spirits answer only to the old ways:",
        "ofuda, shimenawa and salt.", "",
        "Few humans remain. No factions have formed. You are Nanashi no Gonbei.",
        "There is no story but the one you make."};
    for (int i = 0; i < 19; i++) aText(t[i], p.x + 40 * aU, p.y + (62 + i * 24) * aU, 16, i >= 17 ? C_CYAN : C_BONE, false);
    if (aButton((Rectangle){p.width / 2 - 100 * aU, p.y + p.height - 60 * aU, 200 * aU, 42 * aU}, "Back", true)) state = ST_MENU;
    p3End(3);
}

// ============================================================ scripted demo recorder (KIRI_VIDEO=<dir>)
static const char *vidDir = NULL;
static int vPhase = 0, vT = 0, vWin = -1, vCr = -1, vSp = -1, vItem = -1; static Vector3 vOut, vIn;
static void vAim(Vector3 target, float rate) {
    Vector3 eye = Vector3Add(pl.pos, V3(0, 1.6f, 0)), d = Vector3Subtract(target, eye);
    float yaw = atan2f(d.x, d.z), pitch = atan2f(d.y, sqrtf(d.x * d.x + d.z * d.z));
    vin.md.x = -wrapA(yaw - pl.tyaw) / cfg.sens * rate; vin.md.y = -(pitch - pl.tpitch) / cfg.sens * rate;
}
static void vPress(int k) { vin.pressed[k] = 1; }
static void vSetupScene(void) {
    // choose a ground-floor window with clear space outside and inside
    for (int i = 0; i < nOps; i++) {
        Open *o = &ops[i]; if (o->type != OP_WINDOW || o->state != 0 || o->mx.y > 3.0f) continue;
        Vector3 c = opCenter(o), n = opNormal(o);
        Vector3 out = Vector3Add(V3(c.x, 0, c.z), Vector3Scale(n, 7)), in = Vector3Subtract(V3(c.x, 0, c.z), Vector3Scale(n, 1.8f));
        if (Vector3Distance(out, V3(30, 0, 30)) > 140) continue;
        if (!pointFree(out.x, out.z, 1.2f, 0.2f) || !pointFree(in.x, in.z, 0.6f, SIDEH + 0.05f)) continue;
        Vector3 side = V3(n.z, 0, -n.x);
        Vector3 cpos = Vector3Add(out, Vector3Scale(side, 9));
        if (!pointFree(cpos.x, cpos.z, 0.6f, 0.2f)) continue;
        vWin = i; vOut = out; vIn = in; break;
    }
    TraceLog(LOG_INFO, "VIDEO: scene window %d of %d", vWin, nOps);
    if (vWin < 0) return;
    Open *o = &ops[vWin]; Vector3 c = opCenter(o), n = opNormal(o);
    for (int i = 0; i < nCr; i++) crs[i].on = false;
    pl.pos = V3(vOut.x, groundAt(V3(vOut.x, 1, vOut.z), 0.3f, 1), vOut.z);
    pl.tyaw = pl.yaw = atan2f(c.x - pl.pos.x, c.z - pl.pos.z) + 0.6f; pl.tpitch = pl.pitch = 0;
    invAdd(IT_PLANKS, 6); invAdd(IT_OFUDA, 1); invAdd(IT_RAMEN, 1); invAdd(IT_PIPE, 1); pl.sanity = 62;
    Vector3 side = V3(n.z, 0, -n.x);
    spawnCreatureT(pl.pos, 0.01f, 0.02f, false, 0); vCr = 0;
    crs[0].pos = Vector3Add(V3(vOut.x, 0, vOut.z), Vector3Scale(side, 10)); crs[0].pos.y = groundAt(crs[0].pos, 0.3f, 1);
    crs[0].state = CS_WANDER; crs[0].spd = 3.0f;
    addItem(V3(vIn.x - n.x * 0.6f + side.x * 0.8f, SIDEH, vIn.z - n.z * 0.6f + side.z * 0.8f), IT_MANGA, 1); vItem = nItem - 1;
}
static void videoScript(void) {
    memset(vin.down, 0, sizeof vin.down); memset(vin.pressed, 0, sizeof vin.pressed);
    vin.lmb = vin.lmbP = false; vin.md = (Vector2){0, 0}; vin.wheel = 0; vidPress = false;
    vT++;
    if (state != ST_PLAY) {   // main menu: move cursor to "New Game" and click
        float step = 52, bh = 40;
        Rectangle p = {sw * 0.27f - 190 * aU, shh * 0.27f, 380 * aU, 0};
        Vector2 target = {p.x + 190 * aU, p.y + (54 + 1 * step + bh / 2) * aU};
        Vector2 start = {sw * 0.75f, shh * 0.85f};
        float k = clampf((vT - 20) / 50.0f, 0, 1); k = k * k * (3 - 2 * k);
        vidMouse = Vector2Lerp(start, target, k);
        if (vT == 85) vidPress = true;
        return;
    }
    if (vWin < 0) return;
    Open *o = &ops[vWin]; Vector3 wc = opCenter(o);
    Cr *c = vCr >= 0 ? &crs[vCr] : NULL;
    switch (vPhase) {
    case 0:   // take in the street, then notice the creature
        vAim(Vector3Add(wc, V3(sinf(vT * 0.03f) * 4, 0.3f, 0)), 0.04f);
        if (vT > 70) { c->state = CS_CHASE; vPhase = 1; vT = 0; }
        break;
    case 1:   // turn to the creature, wait for it, swing until it drops
        vAim(crCenter(c), 0.12f);
        if (c->state != CS_DEAD && Vector3Distance(c->pos, pl.pos) < 2.4f && vT % 10 == 0) vin.lmb = true;
        if (c->state == CS_DEAD && vT > 20) { vPhase = 2; vT = 0; }
        if (vT > 400) { c->state = CS_DEAD; c->deadT = 0; }
        break;
    case 2:   // walk to the window and break the glass
        vAim(wc, 0.1f);
        if (vT > 40) {
            float d = Vector3Distance(V3(wc.x, 0, wc.z), V3(pl.pos.x, 0, pl.pos.z));
            if (d > 1.25f) vin.down[KEY_W] = 1;
            else if (o->state == 0) { if (vT % 18 == 0) vin.lmb = true; }
            else { vPhase = 3; vT = 0; }
        }
        break;
    case 3:   // vault through
        vAim(Vector3Add(wc, V3(0, -0.2f, 0)), 0.1f);
        if (vT == 25) vPress(KEY_SPACE);
        if (vT > 55) { vPhase = 4; vT = 0; }
        break;
    case 4:   // turn back, barricade the window
        vAim(wc, 0.09f);
        if (vT > 45 && vT < 60 && Vector3Distance(V3(wc.x, 0, wc.z), V3(pl.pos.x, 0, pl.pos.z)) > 1.5f) vin.down[KEY_W] = 1;
        if (vT == 70) vPress(KEY_G);
        if (vT > 110) { vPhase = 5; vT = 0; }
        break;
    case 5: {   // pick up the manga, read it
        Item *it = &items[vItem];
        if (it->on) {
            vAim(it->pos, 0.1f);
            if (vT > 30 && Vector3Distance(V3(it->pos.x, 0, it->pos.z), V3(pl.pos.x, 0, pl.pos.z)) > 1.2f) vin.down[KEY_W] = 1;
            if (vT > 30 && Vector3Distance(V3(it->pos.x, 0, it->pos.z), V3(pl.pos.x, 0, pl.pos.z)) < 1.6f && vT % 15 == 0) vPress(KEY_E);
        } else if (pl.watchT <= 0 && vT < 400) { vPress(KEY_NINE); vT = 400; }
        if (vT > 400 && pl.watchT <= 0) { vPhase = 6; vT = 0;
            Vector3 n = opNormal(o); spawnCreatureT(pl.pos, 0.01f, 0.02f, true, 4);
            for (int i = 0; i < nCr; i++) if (crs[i].on && crs[i].type == 4) { vSp = i; crs[i].pos = Vector3Add(V3(wc.x, pl.pos.y + 0.3f, wc.z), Vector3Scale(n, 7)); } }
    } break;
    case 6: {   // a spirit drifts straight through the barricade — seal it with an ofuda
        Cr *sp = &crs[vSp];
        vAim(crCenter(sp), 0.1f);
        if (sp->state != CS_DEAD && Vector3Distance(sp->pos, pl.pos) < 4.2f && vT > 60) { vPress(KEY_SEVEN); }
        if (sp->state == CS_DEAD && vT > 0) { vPhase = 7; vT = 0; }
        if (vT > 360) { sp->state = CS_DEAD; sp->deadT = 0; }
    } break;
    case 7:   // build a campfire, eat a hot meal
        vAim(Vector3Add(pl.pos, V3(sinf(pl.tyaw) * 2, 0.4f, cosf(pl.tyaw) * 2)), 0.05f);
        if (vT == 20) vPress(KEY_B);
        if (vT == 30 || vT == 38 || vT == 46) vPress(KEY_R);
        if (vT == 60) { vin.lmbP = true; vin.lmb = true; }
        if (vT == 70) vPress(KEY_B);
        if (vT == 90) vPress(KEY_ZERO);
        if (vT > 210) { vPhase = 8; vT = 0; }
        break;
    default: break;
    }
}
static void videoCapture(int frame) {
    Image im = LoadImageFromScreen();
    char fn[600]; snprintf(fn, sizeof fn, "%s/g_%05d.png", vidDir, frame);
    ExportImage(im, fn); UnloadImage(im);
}

// ============================================================ main
#if defined(_WIN32)
__declspec(dllimport) void *__stdcall GetCurrentProcess(void);
__declspec(dllimport) int __stdcall SetProcessWorkingSetSize(void *, size_t, size_t);
#endif
static FILE *gLog = NULL;
static void logToFile(int level, const char *text, va_list args) {
    if (!gLog) return;
    const char *lv = level == LOG_ERROR ? "ERROR" : level == LOG_WARNING ? "WARN " : level == LOG_INFO ? "INFO " : "DEBUG";
    fprintf(gLog, "[%s] ", lv); vfprintf(gLog, text, args); fputc('\n', gLog); fflush(gLog);
}
// ---- ambient music: three synthesised loops (Data/Audio), crossfaded by where you are
static Music mus[3]; static bool musOk[3]; static float musVol[3];
static void musicInit(void) {
    const char *nm[3] = {"Data/Audio/music_city.ogg", "Data/Audio/music_hills.ogg", "Data/Audio/music_under.ogg"};
    for (int i = 0; i < 3; i++) { if (!audioOk || !FileExists(P(nm[i]))) continue; mus[i] = LoadMusicStream(P(nm[i])); musOk[i] = mus[i].frameCount > 0;
        if (musOk[i]) { mus[i].looping = true; SetMusicVolume(mus[i], 0); PlayMusicStream(mus[i]); } }
}
static void musicUpdate(float dt, bool inGame) {
    float tgt[3] = {0, 0, 0};
    if (!inGame) tgt[0] = 1;
    else if (pl.pos.y < -40 || inBore(pl.pos.x, pl.pos.z, pl.pos.y)) tgt[2] = 1;
    else { float wk = wildK(pl.pos); tgt[1] = clampf(wk * 1.6f, 0, 1); tgt[0] = 1 - tgt[1]; }
    float duck = 1;
    if (inGame) for (int i = 0; i < nCr; i++) if (crs[i].on && crs[i].state == CS_CHASE && !crs[i].phantom && Vector3Distance(crs[i].pos, pl.pos) < 25) { duck = 0.35f; break; }   // chase sounds take over
    for (int i = 0; i < 3; i++) { if (!musOk[i]) continue;
        musVol[i] += (tgt[i] * duck - musVol[i]) * fminf(1, dt * 0.5f);
        SetMusicVolume(mus[i], musVol[i] * cfg.music * 0.55f);
        if (musVol[i] > 0.002f || tgt[i] > 0) UpdateMusicStream(mus[i]); }
}
#if defined(PLATFORM_WEB)
static int zankoMain(int argc, char **argv);
int main(void) { static char *av[] = {"zanko", NULL}; return zankoMain(1, av); }   // this toolchain only links an argument-less main
static int zankoMain(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
    aeroInitPaths(); cfgLoad(); keysLoad(); gsLoad();
    char user[32] = "Guest";
    // ---- startup arguments (set in the launcher: Settings > Startup arguments)
    int ramMB = 0, fpsCap = 0; bool argNewGame = false, argNoVsync = false; int argFull = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *nx = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--user") && nx) { strncpy(user, nx, 31); user[31] = 0; i++; }
        else if (!strcmp(a, "--ram") && nx) { ramMB = atoi(nx); i++; }
        else if (!strcmp(a, "--windowed")) argFull = 0;
        else if (!strcmp(a, "--fullscreen")) argFull = 1;
        else if (!strcmp(a, "--nomods")) noMods = true;
        else if (!strcmp(a, "--res") && nx) { int w = 0, h = 0; if (sscanf(nx, "%dx%d", &w, &h) == 2 && w >= 640 && h >= 360) { cfg.resW = w; cfg.resH = h; } i++; }
        else if (!strcmp(a, "--render") && nx) { int r = atoi(nx); if (r >= 120 && r <= 1080) cfg.renderH = r; i++; }
        else if (!strcmp(a, "--fov") && nx) { float f = (float)atof(nx); if (f >= 40 && f <= 120) cfg.fov = f; i++; }
        else if (!strcmp(a, "--seed") && nx) { gSeedArg = (unsigned int)strtoul(nx, NULL, 10); i++; }
        else if (!strcmp(a, "--novsync")) argNoVsync = true;
        else if (!strcmp(a, "--fps") && nx) { fpsCap = atoi(nx); i++; }
        else if (!strcmp(a, "--newgame")) argNewGame = true;
        else if (!strcmp(a, "--log")) { gLog = fopen(P("Data/log.txt"), "w"); if (gLog) SetTraceLogCallback(logToFile); }
    }
    if (argFull >= 0) cfg.fullscreen = argFull;
    if (argNoVsync) cfg.vsync = 0;
    if (ramMB >= 256) {   // memory allocation from the launcher: reserve a resident working set for the game process
#if defined(_WIN32)
        size_t mx = (size_t)ramMB * 1024u * 1024u, mn = mx / 2;
        if (SetProcessWorkingSetSize(GetCurrentProcess(), mn, mx)) TraceLog(LOG_INFO, "MEM: working set %d-%d MB", ramMB / 2, ramMB);
        else TraceLog(LOG_WARNING, "MEM: could not set working set to %d MB", ramMB);
#else
        TraceLog(LOG_INFO, "MEM: --ram %d ignored on this platform", ramMB);
#endif
    }
    bool shotMode = getenv("KIRI_SHOT") != NULL;
    vidDir = getenv("KIRI_VIDEO"); videoMode = vidDir != NULL; vin.on = videoMode; vidOn = videoMode;
    unsigned int flags = FLAG_WINDOW_RESIZABLE; if (cfg.vsync) flags |= FLAG_VSYNC_HINT;
    SetConfigFlags(flags);
    InitWindow(cfg.resW, cfg.resH, "Zank\xC5\x8D 2006");
    rlSetClipPlanes(0.08, 700.0);   // tighter near plane: far better depth precision (no flickering ground)
    SetWindowMinSize(800, 450);
    if (FileExists(P("Data/UI/icon.png"))) { Image ico = LoadImage(P("Data/UI/icon.png")); if (ico.data) { SetWindowIcon(ico); UnloadImage(ico); } }
    SetExitKey(KEY_NULL);
    SetTargetFPS(fpsCap > 0 ? fpsCap : gs.fpsCap);
#if !defined(PLATFORM_WEB)
    if (cfg.fullscreen) toggleBorderless();
#endif
    InitAudioDevice(); SetMasterVolume(cfg.volume);
    genSounds(); musicInit(); textInit();
    aeroLoadFont();
    profLoad(user);
    loadMods(); cheatsLoad(); mapLoad();
    if (getenv("KIRI_MAPSAVE")) { bool ok = mapSave(getenv("KIRI_MAPSAVE")); TraceLog(LOG_INFO, "MAPSAVE %s: %d hash %08x", getenv("KIRI_MAPSAVE"), ok, mapHash()); CloseWindow(); return 0; }
    loadTextures();
    sh = LoadShaderFromMemory(VS, FS);
    grSh = LoadShaderFromMemory(NULL, GR_FS); grOk = grSh.id > 0 && grSh.id != rlGetShaderIdDefault();
    if (grOk) { grLocSun = GetShaderLocation(grSh, "sunUV"); grLocK = GetShaderLocation(grSh, "rayK"); grLocCol = GetShaderLocation(grSh, "sunCol"); grLocAsp = GetShaderLocation(grSh, "aspect"); grLocDepth = GetShaderLocation(grSh, "depthTex"); grLocSky = GetShaderLocation(grSh, "skyCol"); }
    locView = GetShaderLocation(sh, "viewPos"); locFlashDir = GetShaderLocation(sh, "flashDir"); locFlashOn = GetShaderLocation(sh, "flashOn");
    locMuzzle = GetShaderLocation(sh, "muzzle"); locFog = GetShaderLocation(sh, "fogColor"); locFogD = GetShaderLocation(sh, "fogDensity");
    locEmis = GetShaderLocation(sh, "emissive"); locAmb = GetShaderLocation(sh, "ambient"); locLP = GetShaderLocation(sh, "lightPos");
    locLC = GetShaderLocation(sh, "lightCol"); locLR = GetShaderLocation(sh, "lightRange"); locLS = GetShaderLocation(sh, "lightSpot"); locNL = GetShaderLocation(sh, "numLights"); locSnap = GetShaderLocation(sh, "snapRes");
    locDesat = GetShaderLocation(sh, "desat"); locRage = GetShaderLocation(sh, "rage");
    for (int i = 0; i < T_COUNT; i++) { cube[i] = LoadModelFromMesh(GenMeshCube(1, 1, 1)); cube[i].materials[0].shader = sh; cube[i].materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex[i]; }
    scrRT = LoadRenderTexture(160, 96); SetTextureFilter(scrRT.texture, TEXTURE_FILTER_POINT);
    scrQuad = LoadModelFromMesh(genQuad()); scrQuad.materials[0].shader = sh; scrQuad.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = scrRT.texture;
    cyl = LoadModelFromMesh(GenMeshCylinder(1, 1, 8)); cyl.materials[0].shader = sh; cyl.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex[T_PLAIN];
    resetPlayer();
    prewarmAssets();
    if (getenv("KIRI_EXPORT")) { CloseAudioDevice(); CloseWindow(); return 0; }   // asset export only
    {   // 0.9.23: the world is built when a game starts or loads (behind the loading screen), not before the main menu; the Mod Maker and
        // the test harnesses (KIRI_* settings) still get one at once
#ifdef _WIN32
        char **envp = _environ;
#else
        extern char **environ; char **envp = environ;
#endif
        bool test = false; for (char **e = envp; e && *e && !test; e++) if (!strncmp(*e, "KIRI_", 5) && strncmp(*e, "KIRI_SNAP", 9) && strncmp(*e, "KIRI_MENUNEW", 12)) test = true;
#ifdef ZK_MODMAKER
        test = true;
#endif
        if (test) genWorld(12345); }
    saInit(P("Textures/ecoglass.png"), P("Textures/facade_a.png"));
#ifdef ZK_MODMAKER
    return editorMain();
#endif
    int rtH = 0, rtW = 0; RenderTexture2D rt = {0}, rt2 = {0}; bool rtDepth = false;   // rt2: the image after the sun rays
    float fogc[3] = {0.075f, 0.08f, 0.095f}; Color fogC = {19, 20, 24, 255};
    SetShaderValue(sh, locFog, fogc, SHADER_UNIFORM_VEC3);
    iconsInit();
    int frame = 0; bool quitReq = false; int stTest = -1; int pauseFrame = -1;
    if (argNewGame) { newGame(); state = ST_PLAY; DisableCursor(); }
    while (!WindowShouldClose()) {
        if (getenv("KIRI_FORAGETEST")) {   // 0.9.18: foraging, recipes, the rain catcher, and the forage save section
            static int fk[4] = {-1, -1, -1, -1};
            if (frame == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_PEACE] = true; pl.tod = cht.frozenTod = 13;
                forageEnsure(); int cnt[4] = {0}; for (int i = 0; i < nForage; i++) { cnt[forage[i].kind]++; if (fk[forage[i].kind] < 0) fk[forage[i].kind] = i; }
                for (int i = 0; i < invNSlots(); i++) { pl.sl[i].t = -1; pl.sl[i].n = 0; }
                TraceLog(LOG_INFO, "T_FORAGE patches %d: shiitake %d pale %d yomogi %d takenoko %d", nForage, cnt[0], cnt[1], cnt[2], cnt[3]); }
            for (int k = 0; k < 4; k++) if (frame == 10 + k * 25 && fk[k] >= 0) { Forage *F = &forage[fk[k]];   // stand 1.5 m off each kind, facing it
                pl.pos = V3(F->pos.x - 1.5f, F->pos.y + 0.05f, F->pos.z); pl.yaw = pl.tyaw = PI / 2; pl.pitch = pl.tpitch = -0.55f; pl.vy = 0; }
            for (int k = 0; k < 4; k++) if (frame == 30 + k * 25 && fk[k] >= 0) { char b[32]; snprintf(b, sizeof b, "forage_%d.png", k); TakeScreenshot(b);
                Forage *F = &forage[fk[k]]; Vector3 aim = V3(1, 0, 0); int it[4] = {IT_MUSHROOM, IT_PALEMUSH, IT_YOMOGI, IT_TAKENOKO}; int before = invCount(it[k]);
                bool ok = foragePrompt(aim, false); TraceLog(LOG_INFO, "T_FORAGE kind %d prompt %d '%s' (player %.1f %.1f %.1f patch %.1f %.1f %.1f)", k, ok, prompt, pl.pos.x, pl.pos.y, pl.pos.z, F->pos.x, F->pos.y, F->pos.z); foragePrompt(aim, true);
                TraceLog(LOG_INFO, "T_FORAGE kind %d picked %d, now ready in %.0f h; prompt after: %d", k, invCount(it[k]) - before, forageReady[fk[k]] - gameHours(), (foragePrompt(aim, false), 1)); }
            if (frame == 135) {
                for (int i = 0; i < invNSlots(); i++) { pl.sl[i].t = -1; pl.sl[i].n = 0; } giveBack(IT_WATER, 3); giveBack(IT_TAKENOKO, 1); giveBack(IT_YOMOGI, 2); giveBack(IT_MUSHROOM, 2); pl.nearFire = true;
                int ri_ = -1, rn = -1; for (int i = 0; i < N_RECIPE; i++) { if (recipes[i].out == IT_TEA) ri_ = i; if (recipes[i].out == IT_NABE && rn < 0) rn = i; }
                const char *m1 = recipeMissing(ri_), *m2 = recipeMissing(rn); craft(ri_); craft(rn);
                TraceLog(LOG_INFO, "T_FORAGE craft tea missing '%s' nabe missing '%s' -> tea %d nabe %d", m1 ? m1 : "-", m2 ? m2 : "-", invCount(IT_TEA), invCount(IT_NABE));
                pl.food = 30; pl.water = 30; pl.warmth = 40; float f0 = pl.food, w0 = pl.water, h0 = pl.warmth; consumeItem(IT_NABE); float f1 = pl.food; consumeItem(IT_TEA);
                TraceLog(LOG_INFO, "T_FORAGE ate nabe food %.0f->%.0f, tea water %.0f->%.0f warmth %.0f->%.0f, bottles %d", f0, f1, w0, pl.water, h0, pl.warmth, invCount(IT_BOTTLE));
                // a rain catcher in the open, an hour of heavy rain
                Vector3 c = V3(pl.pos.x + 1.5f, pl.pos.y, pl.pos.z); int bi = nBuild++; builds[bi] = (Build){V3(c.x - 0.6f, c.y, c.z - 0.6f), V3(c.x + 0.6f, c.y + 1.3f, c.z + 0.6f), -1, BK_RAINCATCH, 6, 6, true, false, 0, -1, 0, -1};
                rainK = 1; catchTick(1.0f); float lv = builds[bi].fuel; rainK = 0;
                pl.yaw = pl.tyaw = PI / 2; pl.pitch = pl.tpitch = -0.3f; giveBack(IT_BOTTLE, 1); int wb = invCount(IT_WATER);
                bool cp = catchPrompt(V3(pl.pos.x, pl.pos.y + 1.6f, pl.pos.z), V3(1, -0.3f, 0), false); TraceLog(LOG_INFO, "T_FORAGE catcher after 1 h of rain: %.2f bottles; prompt %d '%s'", lv, cp, prompt);
                catchPrompt(V3(pl.pos.x, pl.pos.y + 1.6f, pl.pos.z), V3(1, -0.3f, 0), true); TraceLog(LOG_INFO, "T_FORAGE catcher filled a bottle: water %d -> %d, left %.2f", wb, invCount(IT_WATER), builds[bi].fuel); }
            if (frame == 140) {   // 0.9.21: the drying rack: 16 h of dry daylight turns fish, shiitake and daikon into food that keeps; rain stops it
                int bi = nBuild++; Vector3 c = V3(pl.pos.x + 1.6f, pl.pos.y, pl.pos.z - 1.5f);
                builds[bi] = (Build){V3(c.x - 0.7f, c.y, c.z - 0.3f), V3(c.x + 0.7f, c.y + 1.4f, c.z + 0.3f), -1, BK_RACK, 6, 6, true, false, 0, -1, 0, -1};
                builds[bi].cont = addCont(CK_RACK, V3(c.x, c.y, c.z), 0, 0, false); Cont *C = &conts[builds[bi].cont];
                C->s[0] = (Slot){IT_FISH, 2, 0}; C->s[1] = (Slot){IT_MUSHROOM, 3, 0}; C->s[2] = (Slot){IT_DAIKON, 1, 0}; C->s[3] = (Slot){IT_RAG, 1, 0};
                rainK = 1; rackTick(10); float wet = builds[bi].fuel; rainK = 0; pl.tod = 12; rackTick(8); float half = builds[bi].fuel; int t0 = C->s[0].t;
                rackTick(8.5f);
                TraceLog(LOG_INFO, "T_RACK rain 10 h: %.1f h dried; dry 8 h: %.1f (fish still raw %d); after 16.5 h: slots %s x%d, %s x%d, %s x%d, %s x%d; timer %.1f", wet, half, t0 == IT_FISH,
                         idef[C->s[0].t].name, C->s[0].n, idef[C->s[1].t].name, C->s[1].n, idef[C->s[2].t].name, C->s[2].n, idef[C->s[3].t].name, C->s[3].n, builds[bi].fuel);
                for (int i = 0; i < invNSlots(); i++) { pl.sl[i].t = -1; pl.sl[i].n = 0; } giveBack(IT_WATER, 1); giveBack(IT_DRYSHIITAKE, 2); giveBack(IT_KIRIBOSHI, 1); giveBack(IT_HIMONO, 1); pl.nearFire = true;
                int rw = -1, rg = -1; for (int i = 0; i < N_RECIPE; i++) { if (!strcmp(recipes[i].name, "Winter nabe")) rw = i; if (!strcmp(recipes[i].name, "Grill himono")) rg = i; }
                craft(rw); craft(rg); TraceLog(LOG_INFO, "T_RACK winter nabe %d, grilled himono %d", invCount(IT_NABE), invCount(IT_GRILLFISH));
                pl.yaw = pl.tyaw = 2.3f; pl.pitch = pl.tpitch = -0.2f; }
            if (frame == 145) {   // 0.9.25: seawater from the shore, salt at a fire, takuan and salted fish
                int shore = 0; Vector3 at = {0}, wdir = {0};
                for (float x = -WEST + 10; x < CITY + WILD - 10; x += 3) for (float z = -WILD + 10; z < CITY + WILD - 10; z += 3) {
                    float h = terrainH(x, z); if (cityLand(x, z) || inRiverRaw(x, z) || h < SEA_Y + 0.1f || h > SEA_Y + 2.2f) continue;
                    for (int k = 0; k < 4; k++) { float dx = k == 0 ? 2.5f : k == 1 ? -2.5f : 0, dz = k == 2 ? 2.5f : k == 3 ? -2.5f : 0;
                        if (!cityLand(x + dx, z + dz) && terrainH(x + dx, z + dz) < SEA_Y - 0.4f) { if (!shore) { at = V3(x, h, z); wdir = V3(dx, 0, dz); } shore++; break; } } }
                TraceLog(LOG_INFO, "T_SALT shore spots within reach of the sea: %d (first %.0f %.1f %.0f)", shore, at.x, at.y, at.z);
                for (int i = 0; i < invNSlots(); i++) { pl.sl[i].t = -1; pl.sl[i].n = 0; }
                if (shore) { pl.pos = V3(at.x, at.y + 0.05f, at.z); giveBack(IT_BOTTLE, 2); Vector3 aim = Vector3Normalize(V3(wdir.x, -0.4f, wdir.z));
                    bool p0 = survPrompt(V3(pl.pos.x, pl.pos.y + 1.6f, pl.pos.z), aim, false); TraceLog(LOG_INFO, "T_SALT prompt %d '%s'", p0, prompt);
                    survPrompt(V3(pl.pos.x, pl.pos.y + 1.6f, pl.pos.z), aim, true); survPrompt(V3(pl.pos.x, pl.pos.y + 1.6f, pl.pos.z), aim, true); TraceLog(LOG_INFO, "T_SALT seawater %d, bottles %d", invCount(IT_SEAWATER), invCount(IT_BOTTLE)); }
                for (int i = 0; i < invNSlots(); i++) { pl.sl[i].t = -1; pl.sl[i].n = 0; } giveBack(IT_SEAWATER, 2); giveBack(IT_DAIKON, 1); giveBack(IT_FISH, 1); pl.nearFire = true;
                int rs = -1, rp = -1, rf = -1; for (int i = 0; i < N_RECIPE; i++) { if (recipes[i].out == IT_SALT && recipes[i].in[0][0] == IT_SEAWATER) rs = i; if (recipes[i].out == IT_TAKUAN) rp = i; if (recipes[i].out == IT_SALTFISH) rf = i; }
                craft(rs); int salt = invCount(IT_SALT), bt = invCount(IT_BOTTLE); giveBack(IT_SALT, 1); craft(rp); craft(rf);
                TraceLog(LOG_INFO, "T_SALT boiled: salt %d, bottles back %d; takuan %d, salted fish %d, salt left %d", salt, bt, invCount(IT_TAKUAN), invCount(IT_SALTFISH), invCount(IT_SALT));
                pl.water = 50; consumeItem(IT_SALTFISH); TraceLog(LOG_INFO, "T_SALT ate salted fish: water 50 -> %.0f", pl.water); }
            if (frame == 150) TakeScreenshot("forage_catcher.png");
            if (frame == 152) { pl.yaw = pl.tyaw = 2.6f; } if (frame == 158) TakeScreenshot("forage_rack.png");
            if (frame == 160) { float r0 = forageReady[fk[0]]; saveGame(); forageReady[fk[0]] = 0; bool ld = loadGame(); TraceLog(LOG_INFO, "T_FORAGE save/load %d: patch ready %.1f vs %.1f", ld, forageReady[fk[0]], r0); }
            if (frame == 175) { pl.tod = cht.frozenTod = 23; if (fk[1] >= 0) { forageReady[fk[1]] = 0; Forage *F = &forage[fk[1]]; pl.pos = V3(F->pos.x - 1.5f, F->pos.y + 0.05f, F->pos.z); pl.yaw = pl.tyaw = PI / 2; pl.pitch = pl.tpitch = -0.55f; } }
            if (frame == 195) TakeScreenshot("forage_pale_night.png");
            if (frame == 196) break; }
        if (getenv("KIRI_RIGTEST")) {   // remote-player animation: a row of fake players in different poses, seen side-on
        static int set = 0; if (!set) set = atoi(getenv("KIRI_RIGTEST"));
        if (frame == 70) TakeScreenshot("rig_side.png");
        if (frame == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_PEACE] = true; gRigTest = true; pl.tpitch = pl.pitch = -0.12f; }
        if (frame >= 6) { Vector3 d = V3(sinf(pl.yaw), 0, cosf(pl.yaw)), r = V3(cosf(pl.yaw), 0, -sinf(pl.yaw));
            static Vector3 base; if (frame == 6) base = pl.pos;
            pl.pos = base; pl.vy = 0;
            for (int k = 1; k < MP_MAX; k++) { RPlayer *q = &rps[k]; bool first = !q->on; q->on = true; q->alive = true; q->hp = 100; q->flash = false; q->held = -1; q->an = 0; q->act = 0; for (int j = 0; j < 4; j++) q->wear[j] = -1; snprintf(q->name, 16, "P%d", k);
                Vector3 at = Vector3Add(Vector3Add(base, Vector3Scale(d, 5.0f)), Vector3Scale(r, (k - 4) * 1.15f)); float yw = pl.yaw - PI / 2; q->pitch = 0; q->yaw = yw;
                int sc = (set - 1) * 7 + k; float tt = frame * 0.05f;
                switch (sc) {
                case 1: break;   // idle
                case 2: at = Vector3Add(at, Vector3Scale(d, sinf(tt) * 0.0f)); at.x += 0; q->wear[2] = IT_WORKPANTS; q->wear[1] = IT_COAT; break;
                case 3: q->an = 4; q->wear[1] = IT_LEATHER; break;
                case 4: q->held = IT_KATANA; if (frame % 10 == 0) q->ev += 8; break;
                case 5: q->held = IT_PISTOL; if (frame % 30 == 0) q->ev += 1; q->pitch = 0.1f; break;
                case 6: q->flash = true; if (frame % 8 == 0) q->ev += 8; break;
                case 7: q->alive = frame < 40; q->wear[0] = IT_HARDHAT; break;
                case 8: q->act = ANIM_EAT; break;
                case 9: q->an = 2; break;
                case 10: q->an = 1; break;
                case 11: q->held = IT_SHOTGUN; if (frame % 30 == 0) q->ev += 1; break;
                case 12: q->held = IT_AXE; q->an = 8; break;
                case 13: q->an = 16; break;
                case 14: q->flash = true; q->pitch = 0.6f; q->wear[0] = IT_RIOTHELM; break; }
                if (sc == 2 || sc == 3) { static float wk[16]; float sp = sc == 2 ? 1.6f : 5.5f; wk[k] += sp * GetFrameTime(); float m = fmodf(wk[k], 4.0f) - 2.0f; at = Vector3Add(at, V3(-sinf(yw) * 0 + sinf(yw) * m * 0, 0, 0)); q->pos = Vector3Add(at, V3(sinf(yw) * m, 0, cosf(yw) * m)); if (first) q->shown = q->pos; }
                else { q->pos = at; if (first) { q->shown = at; q->shownYaw = yw; } } }
            int shots[] = {30, 33, 36, 60, 63, 66}; for (int i = 0; i < 6; i++) if (frame == shots[i]) { char b[48]; snprintf(b, sizeof b, "rig%d_%d.png", set, i); TakeScreenshot(b); }
            if (frame == 67) break; } }
        if (getenv("KIRI_PERF2")) {   // 0.9.22: frame time over 6 places x 4 directions (60 frames each, the first 15 not counted)
            static const float P[6][3] = {{228, -999, 114}, {263, -999, 149}, {150, -999, 60}, {400, -999, 300}, {654, -999, 406}, {100, -999, 500}};
            static double acc[6], all = 0; static int nf[6], na = 0;
            if (frame == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_PEACE] = true; pl.tod = cht.frozenTod = 13; }
            int f = frame - 10; if (f >= 0 && f < 6 * 4 * 60) { int sp = f / 240, dr = (f / 60) % 4, fi = f % 60;
                if (fi == 0) { float y = baseGroundY(P[sp][0], P[sp][2], 400); pl.pos = V3(P[sp][0], y + 0.05f, P[sp][2]); pl.yaw = pl.tyaw = dr * PI / 2; pl.pitch = pl.tpitch = 0; pl.vy = 0; }
                if (fi > 15) { acc[sp] += GetFrameTime(); nf[sp]++; all += GetFrameTime(); na++; } }
            if (f == 6 * 4 * 60) { for (int k = 0; k < 6; k++) TraceLog(LOG_INFO, "PERF2 place %d (%.0f, %.0f): %.1f ms", k, P[k][0], P[k][2], 1000 * acc[k] / nf[k]); TraceLog(LOG_INFO, "PERF2 all: %.1f ms per frame (%.1f fps) over %d frames%s", 1000 * all / na, na / all, na, getenv("KIRI_OLDDRAW") ? " [0.9.21 drawing]" : ""); break; } }
        if (getenv("KIRI_PERF")) { static double acc = 0; static int nf = 0; if (frame == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; }
            if (frame > 40 && frame <= 160) { acc += GetFrameTime(); nf++; } if (frame == 161) { TraceLog(LOG_INFO, "PERF %.1f ms per frame over %d frames at the spawn | chunks per frame: %.1f culled by view, %.1f drawn (%.1f with detail, %.1f as blocks), fog %.4f", acc / nf * 1000, nf, perfCnt[0] / 161.0, perfCnt[1] / 161.0, perfCnt[2] / 161.0, perfCnt[3] / 161.0, gFogD); break; } }
        if (getenv("KIRI_SAVESHOT")) { if (frame == 8) { savesKind = 0; state = ST_SAVES; } if (frame == 30) TakeScreenshot("shot_saves.png"); if (frame == 31) { savesKind = 1; } if (frame == 50) TakeScreenshot("shot_mpsaves.png");
            if (frame == 51) { savesKind = 0; saveKind = 0; saveSlot = 2; pendTrS = 1; pendTrW = 1; pendingLoad = 2; } if (frame == 60) { saveGame(); state = ST_SAVES; } if (frame == 80) TakeScreenshot("shot_saves2.png"); if (frame == 81) break; }
        if (getenv("KIRI_MENUNEW") && frame == 40) { TraceLog(LOG_INFO, "MENUNEW at the menu: world solids %d", worldSolids); saveKind = 0; saveSlot = 7; pendTrS = 0; pendTrW = 0; pendingLoad = 2; }   // 0.9.23 test: a new game from the menu with no world built before it
        if (getenv("KIRI_MENUNEW") && frame == 120) TraceLog(LOG_INFO, "MENUNEW in game: world solids %d, state %d, player %.0f %.0f %.0f", worldSolids, state, pl.pos.x, pl.pos.y, pl.pos.z);
        if (pendingLoad) { int pk = pendingLoad; pendingLoad = 0;   // 0.9.14: a load or a new game, behind the loading screen
            if (pk == 1) { if (loadGame()) { state = ST_PLAY; DisableCursor(); } else say("The save could not be read."); }
            else if (pk == 2) { newGame(); pl.trS = pendTrS; pl.trW = pendTrW; applyTraits(); saveGame(); state = ST_PLAY; DisableCursor(); }
            else { bool ok = pk == 4 ? loadGame() : (gSeedArg = 0, newGame(), saveGame(), true);
                if (!ok) say("The world could not be read."); else if (savesHost()) { state = ST_PLAY; DisableCursor(); } } }
        frame++;
        padMenuNav = padActive && !IsCursorHidden() && (state != ST_PLAY || cht.menu);
        inputUpdate(); uiFrame = frame;
        { static const char *sn = (const char *)1; if (sn == (const char *)1) sn = getenv("KIRI_SNAP");   // screenshots at given frames: "75,110,..."; quits after the last
          if (sn) { const char *q = sn; int fr2, n, last = 0; while (sscanf(q, "%d%n", &fr2, &n) == 1) { last = fr2; if (fr2 == frame) TakeScreenshot(TextFormat("snap_%d.png", frame)); q += n; if (*q == ',') q++; else break; } if (frame > last + 2) break; } }
        {   // menu focus for the pad: D-pad or a flick of the left stick steps, held it repeats; A presses
            static float rep = 0; static int held = 0; int mv = (padP(GAMEPAD_BUTTON_LEFT_FACE_DOWN) ? 1 : 0) - (padP(GAMEPAD_BUTTON_LEFT_FACE_UP) ? 1 : 0), sd = (padP(GAMEPAD_BUTTON_LEFT_FACE_RIGHT) ? 1 : 0) - (padP(GAMEPAD_BUTTON_LEFT_FACE_LEFT) ? 1 : 0);
            int sy = padMoveV.y > 0.6f ? 1 : padMoveV.y < -0.6f ? -1 : 0, sx = padMoveV.x > 0.6f ? 2 : padMoveV.x < -0.6f ? -2 : 0, cur = sy ? sy : sx;
            if (cur == 0) { held = 0; rep = 0; } else { rep -= GetFrameTime(); if (cur != held || rep <= 0) { if (sy) mv = sy; else sd = sx / 2; rep = cur != held ? 0.4f : 0.12f; held = cur; } }
            padMenuNav = padActive && !IsCursorHidden() && (state != ST_PLAY || cht.menu); aNavBegin(padMenuNav, mv, sd, padP(GAMEPAD_BUTTON_RIGHT_FACE_DOWN)); }
#if !defined(PLATFORM_WEB)
        { static bool muted = false; bool m = gs.muteUnfocus && !IsWindowFocused(); if (m != muted) { muted = m; SetMasterVolume(m ? 0 : cfg.volume); } }
#endif
        if (aBlipOk) SetSoundVolume(aBlip, gs.ui); if (aErrOk) SetSoundVolume(aErr, gs.ui);
        float dt = fminf(GetFrameTime(), 0.05f), t = (float)GetTime();
        {   // door test: KIRI_DOORTEST=1 walks up to a shut, unlocked door, presses use, checks it opens and stops blocking, presses again
            static int dt0 = -1, df = 0, di = -1;
            if (dt0 < 0) dt0 = getenv("KIRI_DOORTEST") ? 1 : 0;
            if (dt0 == 1) { df++;
                if (df == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_PEACE] = cht.on[CH_NEEDS] = true; DisableCursor();
                    int nShut = 0, nLock = 0, nOpen = 0; for (int i = 0; i < nOps; i++) if (ops[i].type == OP_DOOR) { if (ops[i].state == 1) { nShut++; if (ops[i].locked) nLock++; } else if (ops[i].state == 0) nOpen++; }
                    TraceLog(LOG_INFO, "DOORTEST doors: %d shut (%d locked), %d open", nShut, nLock, nOpen);
                    for (int i = 0; i < nOps; i++) if (ops[i].type == OP_DOOR && ops[i].state == 1 && !ops[i].locked && ops[i].mn.y < 1) { di = i; break; }
                    if (di >= 0) { Open *o = &ops[di]; Vector3 c = opCenter(o), n = opNormal(o); pl.pos = Vector3Add(V3(c.x, o->fy, c.z), Vector3Scale(n, 1.2f)); pl.pos.y = groundAt(V3(pl.pos.x, o->fy + 1, pl.pos.z), 0.3f, 2); pl.vy = 0;
                        pl.tyaw = pl.yaw = atan2f(-n.x, -n.z); pl.tpitch = pl.pitch = -0.1f; vin.on = true; memset(vin.down, 0, sizeof vin.down); memset(vin.pressed, 0, sizeof vin.pressed); } }
                if (df == 12 && di >= 0) { TraceLog(LOG_INFO, "DOORTEST before: state %d solid off %d prompt '%s'", ops[di].state, sol[ops[di].sid].off, prompt); vin.pressed[KEY_E] = 1; }
                if (df == 13) memset(vin.pressed, 0, sizeof vin.pressed);
                if (df == 30 && di >= 0) { TraceLog(LOG_INFO, "DOORTEST after use: state %d solid off %d swing %.2f", ops[di].state, sol[ops[di].sid].off, ops[di].swing); TakeScreenshot("door_open.png"); vin.pressed[KEY_E] = 1; }
                if (df == 31) memset(vin.pressed, 0, sizeof vin.pressed);
                if (df == 50 && di >= 0) { TraceLog(LOG_INFO, "DOORTEST after second use: state %d solid off %d swing %.2f", ops[di].state, sol[ops[di].sid].off, ops[di].swing); TakeScreenshot("door_shut.png"); }
                if (df == 51) { int li = -1; for (int i = 0; i < nOps; i++) if (ops[i].type == OP_DOOR && ops[i].state == 1 && ops[i].locked && ops[i].mn.y < 1) { li = i; break; }   // then a locked one, first without a key, then with one
                    di = li; if (li >= 0) { Open *o = &ops[li]; Vector3 c = opCenter(o), n = opNormal(o); pl.pos = Vector3Add(V3(c.x, o->fy, c.z), Vector3Scale(n, 1.2f)); pl.pos.y = groundAt(V3(pl.pos.x, o->fy + 1, pl.pos.z), 0.3f, 2); pl.vy = 0;
                        pl.tyaw = pl.yaw = atan2f(-n.x, -n.z); pl.tpitch = pl.pitch = -0.1f; } }
                if (df == 58 && di >= 0) { TraceLog(LOG_INFO, "DOORTEST locked: prompt '%s'", prompt); vin.pressed[KEY_E] = 1; }
                if (df == 59) memset(vin.pressed, 0, sizeof vin.pressed);
                if (df == 66 && di >= 0) { TraceLog(LOG_INFO, "DOORTEST locked, no key: state %d locked %d msg '%s'", ops[di].state, ops[di].locked, msg); invAdd(IT_KEY, 1); }
                if (df == 70 && di >= 0) { TraceLog(LOG_INFO, "DOORTEST with key: prompt '%s'", prompt); vin.pressed[KEY_E] = 1; }
                if (df == 71) memset(vin.pressed, 0, sizeof vin.pressed);
                if (df == 85 && di >= 0) { TraceLog(LOG_INFO, "DOORTEST key used: state %d locked %d solid off %d keys left %d msg '%s'", ops[di].state, ops[di].locked, sol[ops[di].sid].off, invCount(IT_KEY), msg); TakeScreenshot("door_key.png"); }
                if (df == 86) { vin.on = false; break; } } }
        {   // 0.9.8 stow test: KIRI_STOWTEST=1 holds E at a cupboard with a katana out: it must go away before the search starts, and come back
            static int stt = -1, sf2 = 0, sc = -1;
            if (stt < 0) stt = getenv("KIRI_STOWTEST") ? 1 : 0;
            if (stt == 1) { sf2++;
                if (sf2 == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_PEACE] = cht.on[CH_NEEDS] = true; pl.tod = 12; DisableCursor(); for (int i = 0; i < nCr; i++) crs[i].on = false;
                    pl.hands = (Slot){IT_KATANA, 1, 0}; pl.weapon = 0; pl.flash = false;
                    for (int i = 0; i < nCont; i++) { Cont *c = &conts[i]; if (!c->on || c->kind == CK_PILE || searchTime(c->kind) < 1.0f || c->pos.y > 1 || c->pos.y < 0) continue;
                        Vector3 f = V3(sinf(c->yaw), 0, cosf(c->yaw)), p = Vector3Add(c->pos, Vector3Scale(f, 1.3f)); if (!pointFree(p.x, p.z, 0.3f, c->pos.y + 0.1f)) continue;
                        sc = i; pl.pos = V3(p.x, c->pos.y, p.z); pl.pos.y = groundAt(V3(p.x, c->pos.y + 1, p.z), 0.3f, 2) + 0.02f; pl.tyaw = pl.yaw = atan2f(-f.x, -f.z); pl.tpitch = pl.pitch = -0.35f; break; }
                    TraceLog(LOG_INFO, "STOWTEST container %d", sc); }
                if (sf2 == 40) { vin.on = true; memset(vin.down, 0, sizeof vin.down); memset(vin.pressed, 0, sizeof vin.pressed); vin.pressed[KEY_E] = 1; vin.down[KEY_E] = 1; }
                if (sf2 == 41) memset(vin.pressed, 0, sizeof vin.pressed);
                if (sf2 >= 40 && sf2 <= 160 && sf2 % 6 == 0) TraceLog(LOG_INFO, "STOWTEST f%d stow %.2f searchC %d searchT %.2f useQ %d inv %d prompt '%s'", sf2, vmStow, pl.searchC, pl.searchT, useQ, pl.invOpen, prompt);
                if (sf2 == 35 || sf2 == 46 || sf2 == 52 || sf2 == 70) TakeScreenshot(TextFormat("stow_%03d.png", sf2));
                if (sf2 == 165) { vin.down[KEY_E] = 0; pl.invOpen = false; DisableCursor(); }
                if (sf2 == 175 || sf2 == 190) { TakeScreenshot(TextFormat("stow_%03d.png", sf2)); TraceLog(LOG_INFO, "STOWTEST after f%d stow %.2f", sf2, vmStow); }
                if (sf2 == 200) { pl.flash = true; } if (sf2 == 212 || sf2 == 230 || sf2 == 260) { TakeScreenshot(TextFormat("stow_torch_%03d.png", sf2)); TraceLog(LOG_INFO, "STOWTEST torch f%d K %.2f", sf2, vmTorchK); }
                if (sf2 == 270) quitReq = true; } }
        {   // basement test: KIRI_BASETEST=1 walks each half flight of a basement stair, down then up, with simulated input (0.9.8: half landings)
            static int bt = -1, bf = 0, sA = -1, sB = -1;
            if (bt < 0) bt = getenv("KIRI_BASETEST") ? 1 : 0;
            if (bt == 1) { bf++;
                if (bf == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_PEACE] = cht.on[CH_NEEDS] = true; pl.tod = 12; DisableCursor();
                    for (int i = 0; i < nCr; i++) crs[i].on = false;
                    int seen = 0; for (int i = 0; i < nStair; i++) if (fabsf(stairs[i].top.y - SIDEH) < 0.05f && fabsf(stairs[i].bot.y - (SIDEH - FH / 2)) < 0.05f) { if (seen++ == 3) { sA = i; break; } }
                    if (sA >= 0) for (int i = 0; i < nStair; i++) if (fabsf(stairs[i].top.y - (SIDEH - FH / 2)) < 0.05f && fabsf(stairs[i].bot.y - (SIDEH - FH)) < 0.05f && Vector3Distance(stairs[i].top, stairs[sA].bot) < 3) { sB = i; break; }
                    TraceLog(LOG_INFO, "BASETEST flights %d %d", sA, sB); }
                int leg = (bf - 10) / 70, lf = (bf - 10) % 70; int st = leg == 0 || leg == 3 ? sA : sB; bool down = leg < 2;
                if (bf >= 10 && leg < 4 && st >= 0) { Stair *S2 = &stairs[st]; Vector3 from = down ? S2->top : S2->bot, to = down ? S2->bot : S2->top;
                    if (lf == 0) { pl.pos = Vector3Add(from, V3(0, 0.02f, 0)); pl.vy = 0; Vector3 d = Vector3Subtract(to, from); pl.tyaw = pl.yaw = atan2f(d.x, d.z); pl.tpitch = pl.pitch = down ? -0.3f : 0.1f; pl.flash = true; pl.batt = 100;
                        vin.on = true; memset(vin.down, 0, sizeof vin.down); vin.down[KEY_W] = 1; }
                    if (lf == 69) { TraceLog(LOG_INFO, "BASETEST %s half %d: from %.2f to %.2f reached y %.2f", down ? "down" : "up", leg == 0 || leg == 3 ? 1 : 2, from.y, to.y, pl.pos.y); if (leg == 1) TakeScreenshot("base_bottom.png"); } }
                if (bf == 10 + 4 * 70) { vin.on = false; break; } } }
        {   // look test: KIRI_LOOK="x y z yaw pitch name;..." stands there at noon (y < -500: on the ground), waits, takes name.png, quits
            static const char *lk = NULL; static int li = 0, lf = 0; static char spec[2048]; if (frame == 1) { lk = getenv("KIRI_LOOK"); if (lk) snprintf(spec, sizeof spec, "%s", lk); }
            if (lk && frame == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_PEACE] = cht.on[CH_NEEDS] = cht.on[CH_TIME] = true; if (getenv("KIRI_FLY")) cht.on[CH_NOCLIP] = true; pl.tod = 12; cht.frozenTod = 12; if (getenv("KIRI_LOOKTOD")) pl.tod = cht.frozenTod = (float)atof(getenv("KIRI_LOOKTOD")); DisableCursor();
                if (getenv("KIRI_LAMPLIST")) for (int i = 0; i < nLamp; i++) if (lights[lamps[i].light].mode != 2 && fabsf(lamps[i].pos.x - 228) < 150 && fabsf(lamps[i].pos.z - 114) < 150) TraceLog(LOG_INFO, "LAMP %d %.1f %.1f dir %.0f %.0f kind %d mode %d", i, lamps[i].pos.x, lamps[i].pos.z, lamps[i].dir.x, lamps[i].dir.z, lampKind(i), lights[lamps[i].light].mode);
                for (int b = 0; b < nBore; b++) TraceLog(LOG_INFO, "LOOK bore %d: portal %.1f %.1f fy %.1f dir %d kind %d len %.0f", b, bores[b].px, bores[b].pz, bores[b].fy, bores[b].dir, bores[b].kind, bores[b].len);
                { int nm = 0; for (float x = -2000; x < 2000 && nm < 3; x += 2) for (float z = -2000; z < 2000 && nm < 3; z += 2) if (inPoly(dRiver, DRIVER_N, x, z) && fabsf(coast_d(x, z) - 8) < 1) { TraceLog(LOG_INFO, "LOOK mouth %.0f %.0f cs %.1f", x, z, coastSigned(x, z)); for (float a = 0; a < 6.28f; a += 0.2f) TraceLog(LOG_INFO, "LOOK yaw %.1f cs %.1f sea %d riv %d", a, coastSigned(x + sinf(a) * 25, z + cosf(a) * 25), seaSide(x + sinf(a) * 25, z + cosf(a) * 25), inPoly(dRiver, DRIVER_N, x + sinf(a) * 25, z + cosf(a) * 25)); nm++; x += 40; break; } }
                { Vector3 w_ = seaSidePt(nCoast / 2, 30); Vector3 c_ = coastP[nCoast / 2 + 3]; Vector3 d_ = Vector3Normalize(V3(w_.x - coastP[nCoast / 2].x, 0, w_.z - coastP[nCoast / 2].z));
                  TraceLog(LOG_INFO, "LOOK sw c %.1f %.1f d %.3f %.3f", c_.x, c_.z, d_.x, d_.z);
                  for (float o = 0; o <= 30; o += 2) { float x = c_.x + d_.x * o, z = c_.z + d_.z * o; TraceLog(LOG_INFO, "LOOK sw o %.0f guard %d mr %d h %.2f cd %.1f cs %.1f seaw %d sea %d city %d town %d", o, ribbonGuard(coastP, x, z, 5.2f), mainRoadAt(x, z, 0.3f), terrainH(x, z), coast_d(x, z), coastSigned(x, z), coastSeaward(x, z), seaSide(x, z), cityLand(x, z), inTownRaw(x, z)); } }
                if (getenv("KIRI_CRSHOT")) { cht.on[CH_PEACE] = false; for (int i = 0; i < nCr; i++) crs[i].on = false; float bx, bz; int t0 = 10; if (sscanf(getenv("KIRI_CRSHOT"), "%f %f %d", &bx, &bz, &t0) >= 2)
                    for (int t = t0; t < t0 + 8; t++) { int s2 = spawnAt(V3(bx + (t - t0 - 3.5f) * 2.2f, SIDEH, bz), t, false); if (s2 >= 0) { crs[s2].yaw = PI; crs[s2].t = 0; } } }
                if (getenv("KIRI_GORESHOT")) { int k = 0; static const int pat[8] = {GB_HEAD, GB_ARM0, GB_ARM1 | GB_LEG0, GB_HEAD | GB_ARM1, GB_LEG1, GB_ARM0 | GB_ARM1, GB_HEAD, 0};
                    for (int i = 0; i < nCr; i++) { if (!crs[i].on) continue; Gore *g = &gore[i]; g->lost = g->pend = pat[k % 8]; for (int q = 0; q < 5; q++) g->severT[q] = 0.0001f;
                        for (int w2 = 0; w2 < 4; w2++) g->w[g->nw++] = (Wound){fr(-1.2f, 1.2f), crHeight(crs[i].type) * fr(0.5f, 1.0f), fr(0.08f, 0.16f)};
                        if (k % 2 == 1 || getenv("KIRI_GOREDEAD")) { crs[i].state = CS_DEAD; crs[i].deadT = 0.001f; g->dStyle = (k / 2) % 5; g->dSide = 1; g->twK = 1; }
                        k++; } }
                if (getenv("KIRI_MAPSHOT")) { pl.mapOpen = true; EnableCursor(); float zx, tx, tz; if (sscanf(getenv("KIRI_MAPSHOT"), "%f %f %f", &zx, &tx, &tz) == 3) { mapZoom = zx; mapTgt = (Vector2){tx, tz}; } }
                if (getenv("KIRI_INVSHOT")) { invAdd(IT_COAT, 1); invAdd(IT_HARDHAT, 1); invAdd(IT_BOOTS, 1); invAdd(IT_WORKPANTS, 1); invAdd(IT_STABVEST, 1); invAdd(IT_NAGINATA, 1); invAdd(IT_TETSUBO, 1); invAdd(IT_BEANIE, 1);
                    pl.invOpen = true; EnableCursor(); TraceLog(LOG_INFO, "INVSHOT armor %.2f warm %.1f stam %.2f weight %.1f", wearArmor(), wearWarm(), wearStam(), invWeight()); }
                if (getenv("KIRI_INVC")) { for (int i = 0; i < nCont; i++) if (conts[i].on && conts[i].kind == CK_FRIDGE) { lootFill(&conts[i]); for (int k = 0; k < 4; k++) if (conts[i].s[k].t < 0) conts[i].s[k] = (Slot){IT_WATER, 1, 0}; conts[i].pos = Vector3Add(pl.pos, V3(1, 0, 0)); pl.openC = i; break; } }
                if (getenv("KIRI_MECHTEST")) {   // 0.9.14 mechanics: spoilage, fishing water, relief drop
                    invAdd(IT_FOOD, 2); spoilTick(30); float a1 = foodAge(IT_FOOD); spoilTick(20); float a2 = foodAge(IT_FOOD); spoilTick(30); float a3 = foodAge(IT_FOOD);
                    TraceLog(LOG_INFO, "MECHTEST spoil onigiri after 30h %.2f (%s), 50h %.2f (%s), 80h %.2f (%s)", a1, freshWord(a1), a2, freshWord(a2), a3, freshWord(a3));
                    int found = 0, tried = 0; for (int i = 0; i < DRIVER_N && found < 3; i++) for (int d8 = 0; d8 < 8 && found < 3; d8++) { tried++; float an = d8 * PI / 4; Vector3 p = V3(dRiver[i][0] + cosf(an) * 3, 0, dRiver[i][1] + sinf(an) * 3);
                            if (inRiverRaw(p.x, p.z)) continue; p.y = baseGround(p.x, p.z); pl.pos = p; Vector3 w;
                            for (int a8 = 0; a8 < 8; a8++) { float b = a8 * PI / 4; if (waterAhead(V3(cosf(b), -0.2f, sinf(b)), &w)) { found++; TraceLog(LOG_INFO, "MECHTEST fishing: water ahead from %.1f %.1f %.1f -> %.1f %.1f", p.x, p.y, p.z, w.x, w.z); break; } } }
                    TraceLog(LOG_INFO, "MECHTEST fishing spots found %d (tried %d river points)", found, tried);
                    pl.pos = V3(SPAWN_X, SIDEH + 0.1f, SPAWN_Z); dropPlace(); TraceLog(LOG_INFO, "MECHTEST drop on %d cont %d searched %d", drop.on, drop.cont, drop.cont >= 0 ? conts[drop.cont].searched : -1);
                    TraceLog(LOG_INFO, "MECHTEST panic %.1f", gPanic); }
                if (getenv("KIRI_BEDTEST")) { int ok = 0, tried = 0; for (int i = 0; i < nWBed && tried < 200; i += 7) { tried++; Vector3 mn = wBedMn[i], mx = wBedMx[i], c = V3((mn.x + mx.x) / 2, mn.y, (mn.z + mx.z) / 2);
                        Vector3 eye = V3(c.x, mn.y + 1.6f, c.z), aim = V3(0, -1, 0); if (facingWBed(eye, aim, 2.0f) >= 0) ok++; }
                    TraceLog(LOG_INFO, "BEDTEST %d world beds; standing at the bed, sleep offered at %d of %d", nWBed, ok, tried); }
                if (getenv("KIRI_HOUSEDBG")) for (int h = 0; h < DHOUSES_N; h++) { float x = pads[1 + h].x, z = pads[1 + h].z, w = dHouses[h][2] / 2, d = dHouses[h][3] / 2, py = pads[1 + h].y, mn = 1e9f, mxh = -1e9f, td = 1e9f;
                    for (int c = 0; c < 9; c++) { float cx = x + (c % 3 - 1) * w, cz = z + (c / 3 - 1) * d, th = terrainH(cx, cz); mn = fminf(mn, th); mxh = fmaxf(mxh, th); td = fminf(td, touge_d(cx, cz)); }
                    TraceLog(LOG_INFO, "HOUSE %d %.1f %.1f pad %.2f terr %.2f..%.2f touge %.1f lane %.1f", h, x, z, py, mn, mxh, td, pathDist(laneP, nLane, x, z, NULL)); }
                if (getenv("KIRI_HOUSEDBG")) for (int b = 0; b < nBore; b++) { Bore *br = &bores[b]; for (float a = -10; a <= br->len + 10; a += 6) { Vector3 c = boreAt(br, a, 0, 0), s0 = boreAt(br, a, -br->w / 2 - 1, 0), s1 = boreAt(br, a, br->w / 2 + 1, 0);
                    TraceLog(LOG_INFO, "BOREH %d a %.0f at %.1f %.1f top %.2f terr %.2f side %.2f %.2f skip %d", b, a, c.x, c.z, br->fy + br->h + 0.5f, terrainH(c.x, c.z), terrainH(s0.x, s0.z), terrainH(s1.x, s1.z), terrainSkip(c.x - 1, c.z - 1)); } }
                if (getenv("KIRI_TOUGE")) for (int i = 0; i < nTouge; i++) TraceLog(LOG_INFO, "TOUGE %d %.2f %.2f y %.2f ground %.2f terr %.2f", i, tougeP[i].x, tougeP[i].z, tougeP[i].y, groundAt(V3(tougeP[i].x, tougeP[i].y + 1.5f, tougeP[i].z), 0.05f, 8), terrainH(tougeP[i].x, tougeP[i].z));
                if (getenv("KIRI_SOLAT")) { float kx, ky, kz; if (sscanf(getenv("KIRI_SOLAT"), "%f %f %f", &kx, &ky, &kz) == 3) { query(kx - 0.1f, kz - 0.1f, kx + 0.1f, kz + 0.1f); for (int k = 0; k < qn; k++) { Solid *s2 = &sol[qb[k]]; Vector3 L = solL(s2, V3(kx, ky, kz));
                    if (L.x > s2->mn.x && L.x < s2->mx.x && L.z > s2->mn.z && L.z < s2->mx.z && fabsf(s2->mx.y - ky) < 3) TraceLog(LOG_INFO, "SOLAT %.2f..%.2f x %.2f..%.2f z %.2f..%.2f", s2->mn.y, s2->mx.y, s2->mn.x, s2->mx.x, s2->mn.z, s2->mx.z); } } }
                if (getenv("KIRI_RIVW")) { static Vector3 rv[MAX_PATH]; int nr = loadPath(dRiverLine, DRIVERLINE_N, rv); for (int i = 0; i < nr; i += 3) { Vector2 nn = pnorm(rv, nr, i); float w[2]; for (int sg = 0; sg < 2; sg++) { float o = 0; while (o < 20 && inPoly(dRiver, DRIVER_N, rv[i].x + nn.x * o * (sg ? 1 : -1), rv[i].z + nn.y * o * (sg ? 1 : -1))) o += 0.1f; w[sg] = o; }
                    TraceLog(LOG_INFO, "RIVW %d %.1f %.1f  -:%.1f +:%.1f raw-:%d raw+:%d st-:%d st+:%d", i, rv[i].x, rv[i].z, w[0], w[1], inRiverRaw(rv[i].x - nn.x * 3.5f, rv[i].z - nn.y * 3.5f), inRiverRaw(rv[i].x + nn.x * 3.5f, rv[i].z + nn.y * 3.5f), mainRoadAt(rv[i].x - nn.x * 5.5f, rv[i].z - nn.y * 5.5f, 0), mainRoadAt(rv[i].x + nn.x * 5.5f, rv[i].z + nn.y * 5.5f, 0)); } }
                if (getenv("KIRI_SOLNEAR")) { float kx, ky, kz, kr; if (sscanf(getenv("KIRI_SOLNEAR"), "%f %f %f %f", &kx, &ky, &kz, &kr) == 4) { query(kx - kr, kz - kr, kx + kr, kz + kr); for (int k = 0; k < qn; k++) { Solid *s2 = &sol[qb[k]]; if (s2->mx.y <= ky + 0.42f || s2->mn.y >= ky + 1.7f) continue; { Vector3 L = solL(s2, V3(kx, 0, kz)); if (L.x < s2->mn.x - kr || L.x > s2->mx.x + kr || L.z < s2->mn.z - kr || L.z > s2->mx.z + kr) continue; TraceLog(LOG_INFO, "SOLNEAR local pt %.2f,%.2f box %.2f..%.2f x %.2f..%.2f z %.2f..%.2f", L.x, L.z, s2->mn.y, s2->mx.y, s2->mn.x, s2->mx.x, s2->mn.z, s2->mx.z); }
                    Vector3 c0 = xfP(s2->f, s2->mn), c1 = xfP(s2->f, s2->mx); TraceLog(LOG_INFO, "SOLNEAR f%d y %.2f..%.2f world %.2f,%.2f .. %.2f,%.2f  size %.2f x %.2f", s2->f, s2->mn.y, s2->mx.y, c0.x, c0.z, c1.x, c1.z, s2->mx.x - s2->mn.x, s2->mx.z - s2->mn.z); } } }
                if (getenv("KIRI_STANDAT")) { float kx, kz, ky; if (sscanf(getenv("KIRI_STANDAT"), "%f %f %f", &kx, &kz, &ky) == 3) { int kf = curXf; curXf = 0; for (int j = -10; j <= 10; j++) { char row[64]; int n = 0; for (int i = -15; i <= 15; i++) row[n++] = (i == 0 && j == 0) ? '@' : standFree(kx + i * 0.1f, kz + j * 0.1f, ky) ? '.' : '#'; row[n] = 0; TraceLog(LOG_INFO, "STANDAT %s", row); } curXf = kf; } }
                if (getenv("KIRI_NETDUMP")) TraceLog(LOG_INFO, "STATIONAT %.1f %.1f", stationCenter.x, stationCenter.z);
                if (getenv("KIRI_PROFILE")) { float x0, z0, x1, z1; if (sscanf(getenv("KIRI_PROFILE"), "%f %f %f %f", &x0, &z0, &x1, &z1) == 4) for (int k = 0; k <= 40; k++) { float u = k / 40.0f, x = Lerp(x0, x1, u), z = Lerp(z0, z1, u);
                    TraceLog(LOG_INFO, "PROFILE %.2f %.2f ground %.3f street %d city %d terrain %.2f", x, z, groundAt(V3(x, 50, z), 0.05f, 100), mainRoadAt(x, z, 0), cityLand(x, z), terrainH(x, z)); } }
                if (getenv("KIRI_MANGATEST")) { pl.watchKind = 2; pl.watchT = MANGA_T; mangaStep = 0; }
                if (getenv("KIRI_HOLES")) { int tot = 0, bad = 0, pitN = 0;   // town ground with nothing to stand on within 2 m below
                    for (float x = -480; x < 1780; x += 1.0f) for (float z = -240; z < 1280; z += 1.0f) { if (!cityLand(x, z)) continue; tot++;
                        float g = groundAt(V3(x, SIDEH + 1.0f, z), 0.05f, 2.5f); if (g > SIDEH - 1.6f) continue; bool ip = inPit(x, z); if (ip) { pitN++; continue; }
                        bad++; if (bad <= 25) TraceLog(LOG_INFO, "HOLE %.0f %.0f g %.2f hole %d", x, z, g, inHole(x, z)); }
                    TraceLog(LOG_INFO, "HOLES %d of %d town points have no ground (and %d in basement stair openings)", bad, tot, pitN); }
                if (getenv("KIRI_NETDUMP")) { FILE *f = fopen(getenv("KIRI_NETDUMP"), "w"); if (f) {
                    for (int s2 = 0; s2 < nStreet; s2++) { fprintf(f, "S %d %g %d", s2, stW10[s2] / 10.0, stKind[s2]); for (int i = 0; i < ST_N(s2); i++) fprintf(f, " %.2f,%.2f", ST_P(s2)[i].x, ST_P(s2)[i].z); fputc('\n', f); }
                    fprintf(f, "C 7.4 0"); for (int i = 0; i < nCoast; i++) fprintf(f, " %.2f,%.2f", coastP[i].x, coastP[i].z); fputc('\n', f);
                    fprintf(f, "T 6 0"); for (int i = 0; i < nTouge; i++) fprintf(f, " %.2f,%.2f", tougeP[i].x, tougeP[i].z); fputc('\n', f);
                    fprintf(f, "A 14 0"); for (int i = 0; i < nAvenue; i++) fprintf(f, " %.2f,%.2f", avenueP[i].x, avenueP[i].z); fputc('\n', f);
                    { static Vector3 rv3[MAX_PATH]; int nr3 = loadPath(dRiverLine, DRIVERLINE_N, rv3); fprintf(f, "R 8 0"); for (int i = 0; i < nr3; i++) fprintf(f, " %.2f,%.2f", rv3[i].x, rv3[i].z); fputc('\n', f); }
                    fprintf(f, "L 3 0"); for (int i = 0; i < nRail; i++) fprintf(f, " %.2f,%.2f", railP[i].x, railP[i].z); fputc('\n', f);
                    for (int b = 0; b < nBore; b++) fprintf(f, "B %d %.1f %.1f %d %d %.0f\n", b, bores[b].px, bores[b].pz, bores[b].dir, bores[b].kind, bores[b].len);
                    fclose(f); } }
                if (getenv("KIRI_KAT")) { float kx, kz; sscanf(getenv("KIRI_KAT"), "%f %f", &kx, &kz); for (int s2 = 0; s2 < nStreet; s2++) { float d = pathDist(ST_P(s2), ST_N(s2), kx, kz, NULL); if (d < 12) TraceLog(LOG_INFO, "KATST street %d kind %d w %.1f dist %.1f n %d", s2, stKind[s2], stW10[s2] / 10.0f, d, ST_N(s2)); }
                    TraceLog(LOG_INFO, "KATST coast %.1f avenue n %d", nCoast > 1 ? pathDist(coastP, nCoast, kx, kz, NULL) : -1.0f, nAvenue); }
                if (getenv("KIRI_FINDS")) { TraceLog(LOG_INFO, "FIND stn %.1f %.1f t %.3f %.3f y %.2f", stnCX, stnCZ, stnTX, stnTZ, stnY);
                    static Vector3 rv2[MAX_PATH]; int nr2 = loadPath(dRiverLine, DRIVERLINE_N, rv2); rvWallP = rv2; rvWallN = nr2;
                    for (int sg = -1; sg <= 1; sg += 2) { rvWallSg = sg; riverSkipPrep(); int prev = -1; for (int i = 0; i < nr2; i++) { Vector2 nn = pnorm(rv2, nr2, i); Vector3 q = V3(rv2[i].x + nn.x * 4 * sg, 0, rv2[i].z + nn.y * 4 * sg); int sk = riverWallSkip(q);
                        if (!sk) { float gx = q.x + nn.x * 1.5f * sg, gz = q.z + nn.y * 1.5f * sg, g = groundAt(V3(gx, 30, gz), 0.05f, 60); if (g < SIDEH - 0.3f) TraceLog(LOG_INFO, "FIND lone sg %d i %d %.1f %.1f g %.2f th %.2f city %d", sg, i, q.x, q.z, g, terrainH(gx, gz), cityLand(gx, gz)); }
                        if (sk != prev) TraceLog(LOG_INFO, "FIND river sg %d i %d %.1f %.1f skip %d n %.2f %.2f th %.2f", sg, i, q.x, q.z, sk, nn.x, nn.y, terrainH(q.x, q.z)); prev = sk; } } }
                TraceLog(LOG_INFO, "LOOK touge end %.1f %.1f %.1f, before %.1f %.1f", tougeP[nTouge - 1].x, tougeP[nTouge - 1].y, tougeP[nTouge - 1].z, tougeP[nTouge - 4].x, tougeP[nTouge - 4].z); }
            if (lk && getenv("KIRI_MANGATEST") && (frame == 300 || frame == 400)) TraceLog(LOG_INFO, "MANGATEST frame %d: reading %d, time left %.2f, spreads turned %d", frame, pl.watchT > 0, pl.watchT, mangaStep);
            if (lk && frame > 10) { char *p = spec; for (int k = 0; k < li && p; k++) { p = strchr(p, ';'); if (p) p++; }
                if (!p || !*p) { TraceLog(LOG_INFO, "LOOK done"); break; }
                float x, y, z, yw, pt; char nm[64]; if (sscanf(p, "%f %f %f %f %f %63[^;]", &x, &y, &z, &yw, &pt, nm) == 6) {
                    if (lf == 0) { if (y < -500) y = groundAt(V3(x, 200, z), 0.3f, 400) + 0.05f; pl.pos = V3(x, y, z); pl.vy = 0; pl.tyaw = pl.yaw = yw; pl.tpitch = pl.pitch = pt; if (!getenv("KIRI_CRSHOT")) for (int i = 0; i < nCr; i++) crs[i].on = false; }
                    pl.vy = 0; pl.pos.y = pl.pos.y;
                    if (++lf == 24) { TakeScreenshot(TextFormat("%s.png", nm)); lf = 0; li++; } }
                else { li++; lf = 0; } }
        }
        {   // viewmodel stills: KIRI_VM=1 holds each animation at fixed points and takes a picture (vm_*.png), then quits
            static int vm = -1; if (vm < 0) vm = getenv("KIRI_VM") ? 1 : 0;
            struct { int it, anim; float at, shot; int mag; bool torch; const char *nm; } V[] = {
                {IT_FOOD, ANIM_EAT, 0.5f, -1, 0, true, "vm_eat_food_torch"}, {IT_WATER, ANIM_DRINK, 0.5f, -1, 0, true, "vm_drink_water_torch"}, {IT_KATANA, ANIM_EAT, 0.5f, -1, 0, true, "vm_eat_with_katana"}, {IT_REVOLVER, -1, 0, -1, 4, false, "vm_rev_idle"}, {IT_REVOLVER, ANIM_EQUIP, 0.22f, -1, 4, false, "vm_rev_draw"}, {IT_REVOLVER, ANIM_EQUIP, 0.58f, -1, 4, false, "vm_rev_cock"},
                {IT_REVOLVER, -1, 0, 0.02f, 4, false, "vm_rev_fire"}, {IT_REVOLVER, -1, 0, 0.16f, 3, false, "vm_rev_recock"},
                {IT_REVOLVER, ANIM_RELOAD, 0.14f, -1, 2, false, "vm_rev_reload1_open"}, {IT_REVOLVER, ANIM_RELOAD, 0.275f, -1, 2, false, "vm_rev_reload2_eject"},
                {IT_REVOLVER, ANIM_RELOAD, 0.44f, -1, 2, false, "vm_rev_reload3_loader"}, {IT_REVOLVER, ANIM_RELOAD, 0.55f, -1, 2, false, "vm_rev_reload4_insert"},
                {IT_REVOLVER, ANIM_RELOAD, 0.75f, -1, 2, false, "vm_rev_reload5_spin"}, {IT_REVOLVER, ANIM_RELOAD, 0.86f, -1, 2, false, "vm_rev_reload6_close"},
                {IT_REVOLVER, ANIM_INSPECT, 0.1f, -1, 6, false, "vm_rev_inspect1"}, {IT_REVOLVER, ANIM_INSPECT, 0.3f, -1, 6, false, "vm_rev_inspect2_spin"},
                {IT_REVOLVER, ANIM_INSPECT, 0.5f, -1, 6, false, "vm_rev_inspect3_look"}, {IT_REVOLVER, ANIM_INSPECT, 0.78f, -1, 6, false, "vm_rev_inspect4_twirl"},
                {IT_REVOLVER, -1, 0, -1, 6, true, "vm_rev_phone"}, {IT_KATANA, -1, 0, -1, 0, false, "vm_katana_idle"}, {-1, -1, 0, -1, 0, false, "vm_fists_idle"},
                {IT_BAT, ANIM_INSPECT, 0.7f, -1, 0, false, "vm_bat_inspect"}, {IT_BAT, ANIM_INSPECT, 0.3f, -1, 0, false, "vm_bat_inspect_shoulder"},
                {IT_KNIFE, ANIM_INSPECT, 0.26f, -1, 0, false, "vm_knife_inspect_face1"}, {IT_KNIFE, ANIM_INSPECT, 0.5f, -1, 0, false, "vm_knife_inspect_face2"}, {IT_KNIFE, ANIM_INSPECT, 0.73f, -1, 0, false, "vm_knife_inspect_flip"}, {IT_KNIFE, -1, 0, -1, 0, false, "vm_knife_idle"}, {IT_FOOD, -1, 0, -1, 0, false, "vm_food_hold"}, {IT_WATER, -1, 0, -1, 0, false, "vm_water_hold"}, {IT_BANDAGE, -1, 0, -1, 0, true, "vm_bandage_hold"},
                {IT_AXE, ANIM_INSPECT, 0.3f, -1, 0, false, "vm_axe_inspect"}, {IT_AXE, ANIM_INSPECT, 0.66f, -1, 0, false, "vm_axe_inspect_thumb"},
                {IT_KATANA, ANIM_INSPECT, 0.53f, -1, 0, false, "vm_katana_inspect_edge"}, {IT_REVOLVER, -1, 0, 0.05f, 4, false, "vm_hitmarker"},
                {IT_REVOLVER, ANIM_TURNGUN, 0.25f, -1, 6, false, "vm_turn1"}, {IT_REVOLVER, ANIM_TURNGUN, 0.6f, -1, 6, false, "vm_turn2"}, {IT_REVOLVER, ANIM_TURNGUN, 0.93f, -1, 6, false, "vm_turn3"},
                {IT_WAKIZASHI, -1, 0, -1, 0, false, "vm_new_wakizashi"}, {IT_NAGINATA, -1, 0, -1, 0, false, "vm_new_naginata"}, {IT_BOKKEN, -1, 0, -1, 0, false, "vm_new_bokken"}, {IT_GOLFCLUB, -1, 0, -1, 0, false, "vm_new_golfclub"}, {IT_SHOVEL, -1, 0, -1, 0, false, "vm_new_shovel"}, {IT_MACHETE, -1, 0, -1, 0, false, "vm_new_machete"}, {IT_CLEAVER, -1, 0, -1, 0, false, "vm_new_cleaver"}, {IT_SICKLE, -1, 0, -1, 0, false, "vm_new_sickle"}, {IT_WRENCH, -1, 0, -1, 0, false, "vm_new_wrench"}, {IT_BATON, -1, 0, -1, 0, false, "vm_new_baton"}, {IT_TETSUBO, -1, 0, -1, 0, false, "vm_new_tetsubo"}, {IT_PICKAXE, -1, 0, -1, 0, false, "vm_new_pickaxe"}, {IT_SCALPEL, -1, 0, -1, 0, false, "vm_new_scalpel"}, {IT_FIREEXT, -1, 0, -1, 0, false, "vm_new_fireext"}, {IT_UMBRELLA, -1, 0, -1, 0, false, "vm_new_umbrella"}, {IT_STOPSIGN, -1, 0, -1, 0, false, "vm_new_stopsign"},
                {IT_PISTOL, -1, 0, -1, 8, false, "vm_g_pistol_idle"}, {IT_PISTOL, -1, 0, 0.02f, 7, false, "vm_g_pistol_fire"}, {IT_PISTOL, ANIM_RELOAD, 0.45f, -1, 0, false, "vm_g_pistol_reload"}, {IT_PISTOL, ANIM_INSPECT, 0.35f, -1, 8, false, "vm_g_pistol_inspect"},
                {IT_SHOTGUN, -1, 0, -1, 2, false, "vm_g_shotgun_idle"}, {IT_SHOTGUN, -1, 0, 0.02f, 1, false, "vm_g_shotgun_fire"}, {IT_SHOTGUN, ANIM_RELOAD, 0.5f, -1, 0, false, "vm_g_shotgun_reload"},
                {IT_ROCK, -1, 0, -1, 0, false, "vm_g_rock_idle"}, {IT_ROCK, 103, 0.2f, -1, 0, false, "vm_g_rock_throw"}, {IT_MOLOTOV, -1, 0, -1, 0, false, "vm_g_molotov_idle"}, {IT_FIRECRACKER, -1, 0, -1, 0, false, "vm_g_firecracker_idle"},
                {IT_UMBRELLA, 101, 0, -1, 0, false, "vm_g_umbrella_open"}, {IT_FIREEXT, 102, 0, -1, 0, false, "vm_g_extinguisher_spray"},
                {IT_NAGINATA, 100, 0.45f, -1, 1, false, "vm_g_naginata_thrust"}, {IT_NAGINATA, 100, 0.42f, -1, 0, false, "vm_g_naginata_sweep"}, {IT_SICKLE, 100, 0.2f, -1, 0, false, "vm_g_sickle_raise"}, {IT_SICKLE, 100, 0.45f, -1, 0, false, "vm_g_sickle_hook"},
                {IT_MACHETE, ANIM_FLOURISH, 0.2f, -1, 0, false, "vm_g_machete_flourish"}, {IT_BAT, ANIM_FLOURISH, 0.45f, -1, 0, false, "vm_g_bat_flourish"},
                {-1, 104, 0.3f, -1, 3, false, "vm_g_manga1_lift"}, {-1, 104, 0.9f, -1, 3, false, "vm_g_manga2_opening"}, {-1, 104, 1.6f, -1, 3, false, "vm_g_manga3_open"},
                {-1, 104, 2.15f, -1, 3, false, "vm_g_manga4_turn"}, {-1, 104, 2.45f, -1, 3, false, "vm_g_manga5_turn"}, {-1, 104, 5.0f, -1, 17, false, "vm_g_manga6_other"}, {-1, 104, 6.1f, -1, 17, false, "vm_g_manga7_close"},
                {-1, 100, 0.42f, -1, 0, false, "vm_p_fist0_jab"}, {-1, 100, 0.42f, -1, 10, false, "vm_p_fist1_leftjab"}, {-1, 100, 0.42f, -1, 20, false, "vm_p_fist2_hook"}, {-1, 100, 0.42f, -1, 30, false, "vm_p_fist3_upper"}, {-1, 100, 0.42f, -1, 40, false, "vm_p_fist4_lefthook"},
                {IT_KATANA, 100, 0.2f, -1, 10, false, "vm_p_kat1_sweep_a"}, {IT_KATANA, 100, 0.4f, -1, 10, false, "vm_p_kat1_sweep_b"}, {IT_KATANA, 100, 0.2f, -1, 20, false, "vm_p_kat2_diag_a"}, {IT_KATANA, 100, 0.42f, -1, 20, false, "vm_p_kat2_diag_b"},
                {IT_BAT, 100, 0.2f, -1, 10, false, "vm_p_bat1_sweep_a"}, {IT_BAT, 100, 0.42f, -1, 10, false, "vm_p_bat1_sweep_b"}, {IT_KNIFE, 100, 0.42f, -1, 10, false, "vm_p_knife1_slash"}, {IT_KNIFE, 100, 0.2f, -1, 20, false, "vm_p_knife2_over_a"}, {IT_KNIFE, 100, 0.45f, -1, 20, false, "vm_p_knife2_over_b"},
                {IT_AXE, 100, 0.2f, -1, 10, false, "vm_p_axe1_side_a"}, {IT_AXE, 100, 0.42f, -1, 10, false, "vm_p_axe1_side_b"},
                {IT_AXE, -1, 0, -1, 0, false, "vm_q_axe_idle"}, {IT_KATANA, -1, 0, -1, 0, false, "vm_q_katana_idle"}, {IT_BAT, -1, 0, -1, 0, false, "vm_q_bat_idle"}, {IT_NAGINATA, -1, 0, -1, 0, false, "vm_q_naginata_idle"}, {IT_AXE, 100, 0.42f, -1, 0, false, "vm_q_axe_chop"}, {IT_BAT, 100, 0.42f, -1, 0, false, "vm_q_bat_over"},
                {IT_KATANA, 100, 0.42f, -1, 11, false, "vm_p_kat1_sweep_c"}, {IT_KATANA, 100, 0.42f, -1, 21, false, "vm_p_kat2_diag_c"}, {IT_KATANA, 100, 0.42f, -1, 0, false, "vm_p_kat0_over"}, {IT_SICKLE, 100, 0.42f, -1, 10, false, "vm_p_sickle1_hook"}, {IT_SICKLE, 100, 0.42f, -1, 11, false, "vm_p_sickle1_hook_b"},
                {IT_REVOLVER, -1, 0, 0.01f, 4, false, "vm_g_flash_revolver"}, {IT_PISTOL, -1, 0, 0.01f, 7, false, "vm_g_flash_pistol"}, {IT_SHOTGUN, -1, 0, 0.01f, 1, false, "vm_g_flash_shotgun"}};
            int NV = (int)(sizeof V / sizeof V[0]);
            if (vm == 1 && frame == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_PEACE] = cht.on[CH_NEEDS] = cht.on[CH_TIME] = true; pl.tod = 12; cht.frozenTod = 12;
                invAdd(IT_AMMO, 24); pl.pos = V3(SPAWN_X, 0, SPAWN_Z); pl.pos.y = groundAt(V3(SPAWN_X, 30, SPAWN_Z), 0.3f, 40) + 0.05f; pl.tyaw = pl.yaw = 0.6f; pl.tpitch = pl.pitch = 0.05f; }
            if (vm == 1 && frame >= 6 && frame < 18) { if (frame == 6) { settingsBack = ST_PLAY; EnableCursor(); } state = ST_SETTINGS; setTab = (frame - 6) / 2 % 5;
                if ((frame - 6) % 2 == 1 && frame < 16) TakeScreenshot(TextFormat("vm_settings%d.png", (frame - 6) / 2)); }
            if (vm == 1 && frame == 18) { settingsBack = ST_PLAY; state = ST_CONTROLS; EnableCursor(); capA = A_RELOAD; capS = 0; }
            if (vm == 1 && frame == 26) { TakeScreenshot("vm_controls.png"); capA = -1;
                int old = bindK[A_JUMP][0]; bindSet(A_JUMP, 0, KEY_V); bindSet(A_USE, 1, KEY_V); keysDefaults(); keysLoad();
                TraceLog(LOG_INFO, "KEYTEST jump %d use-alt %d (V=%d, jump lost V: %s) name '%s' pad A '%s'", bindK[A_JUMP][0], bindK[A_USE][1], KEY_V, bindK[A_JUMP][0] == 0 ? "yes" : "no", keyName(bindK[A_USE][1]), padName(bindP[A_JUMP]));
                char hb[96] = "[hold E] Search desk  [SPACE] vault"; keySubst(hb, sizeof hb); TraceLog(LOG_INFO, "KEYTEST hint '%s'", hb);
                bindK[A_JUMP][0] = old; bindK[A_USE][1] = 0; keysSave(); state = ST_PLAY; DisableCursor(); }
            if (vm == 1 && frame == 27) {   // a wall placed turned 30 degrees by the wheel: its solid must carry a frame and block
                pl.sl[0] = (Slot){IT_HAMMER, 1, 0}; pl.sl[1] = (Slot){IT_PLANKS, 20, 0}; pl.sl[2] = (Slot){IT_NAILS, 40, 0}; pl.hands = (Slot){-1, 0, 0}; pl.weapon = 0;
                pl.pos = V3(STN_X + 12, 0, STN_Z + 12); pl.pos.y = groundAt(V3(pl.pos.x, 30, pl.pos.z), 0.3f, 40) + 0.02f; pl.vy = 0; pl.tyaw = pl.yaw = 0; pl.tpitch = pl.pitch = 0.25f; pl.buildKind = BK_WALL; pl.build = true; bkRot = 30; int nb0 = nBuild; placeBuild();
                Build *b = nb0 < nBuild ? &builds[nBuild - 1] : NULL;
                TraceLog(LOG_INFO, "BUILDTEST msg '%s' pos %.1f %.1f %.1f", msg, pl.pos.x, pl.pos.y, pl.pos.z); TraceLog(LOG_INFO, "BUILDTEST placed %d axis %d yaw %.1f sid %d frame %d", b != NULL, b ? b->axis : -1, b ? buildYaw(b) * RAD2DEG : 0, b ? b->sid : -1, b && b->sid >= 0 ? sol[b->sid].f : -1);
                if (b) { Vector3 c = buildC(b); Vector3 d = V3(sinf(buildYaw(b)), 0, cosf(buildYaw(b)));   // walk straight at it through its middle
                    TraceLog(LOG_INFO, "BUILDTEST point in front free %d, centre free %d", pointFree(c.x - d.x * 0.6f, c.z - d.z * 0.6f, 0.3f, c.y + 0.2f), pointFree(c.x, c.z, 0.05f, c.y + 0.2f)); }
                bkRot = 15; pl.tyaw = pl.yaw = 0.3f; }
            if (vm == 1 && frame == 30) { TakeScreenshot("vm_build_rot.png"); pl.build = false; }
            if (vm == 1 && frame > 30) { int q = (frame - 31) / 5, k = (frame - 31) % 5;
                if (q >= NV && !getenv("KIRI_VMSEQ")) {   // last: let the insanity turn play out in full and check it ends the run
                    static int tf = 0; if (tf == 0) { cht.on[CH_GOD] = false; pl.hands = (Slot){IT_REVOLVER, 1, 0}; pl.weapon = 1; pl.mag = 6; animId = ANIM_NONE; animPlay(ANIM_TURNGUN); }
                    tf++;
                    if (tf == 400 || state == ST_DEAD) { TraceLog(LOG_INFO, "VM: turn test: state %s, hp %.0f, selfShot %d, anim %d", state == ST_DEAD ? "DEAD" : "not dead", pl.hp, selfShot, animId);
                        if (state == ST_DEAD) { static int dd = 0; if (++dd < 30) goto vmDone; TakeScreenshot("vm_turn_dead.png"); }
                        TraceLog(LOG_INFO, "VM: %d stills", NV); break; }
                }
                vmDone:;
                if (q >= NV && getenv("KIRI_VMSEQ")) {   // then the revolver in motion at 30 fps: draw, three shots, reload, inspect (vmseq_####.png)
                    static int sf = 0; static const float segT[4] = {0.85f, 1.5f, REV_RELOAD, 3.0f}; float tt = sf / 30.0f; int sg = 0;
                    while (sg < 4 && tt >= segT[sg]) { tt -= segT[sg]; sg++; }
                    if (sg >= 4) { TraceLog(LOG_INFO, "VM: %d stills, %d sequence frames", NV, sf); break; }
                    pl.hands = (Slot){IT_REVOLVER, 1, 0}; pl.weapon = 1; pl.flash = false; pl.tpitch = pl.pitch = 0.05f; pl.tyaw = pl.yaw = 0.6f;
                    if (sg == 0) { animPlay(ANIM_EQUIP); animT = tt; pl.mag = 3; revShotT = 9; pl.kick = 0; }
                    if (sg == 1) { animId = ANIM_NONE; float st = fmodf(tt, 0.5f); pl.mag = 3 - (int)(tt / 0.5f); revShotT = st; pl.kick = fmaxf(0, 1 - st * 6); pl.muzzle = st < 0.05f ? 0.05f : 0; }
                    if (sg == 2) { if (animId != ANIM_RELOAD) animPlay(ANIM_RELOAD); animT = tt; pl.mag = 0; pl.kick = 0; pl.muzzle = 0; revShotT = 9; }
                    if (sg == 3) { if (animId != ANIM_INSPECT) animPlay(ANIM_INSPECT); animT = tt; pl.mag = 6; }
                    if (sf > 0) { char nm[64]; snprintf(nm, sizeof nm, "vmseq_%04d.png", sf - 1); TakeScreenshot(nm); }
                    sf++; }
                else if (q < NV) {
                bool vSkip = getenv("KIRI_VMONLY") && strncmp(V[q].nm, getenv("KIRI_VMONLY"), strlen(getenv("KIRI_VMONLY")));
                if (vSkip && k == 0) frame += 4;
                if (!vSkip && k == 0) { for (int ci = 0; ci < nCr; ci++) crs[ci].on = false;   // nothing wandering into the still
                    pl.hands = (Slot){(short)V[q].it, 1, 0}; pl.weapon = V[q].it == IT_REVOLVER ? 1 : V[q].it == IT_PISTOL ? 2 : V[q].it == IT_SHOTGUN ? 3 : 0; pl.mag = pl.magP = pl.magS = V[q].mag; pl.umbOpen = false; pl.umbK = 0; vmSpray = false; pl.watchT = 0; for (int i = 0; i < nCr; i++) crs[i].on = false;   /* nothing walks into the still */ pl.flash = V[q].torch; pl.batt = 100; animId = ANIM_NONE; pl.swingT = 0; pl.kick = 0; pl.muzzle = 0; revShotT = 9; pl.vy = 0; pl.tpitch = pl.pitch = 0.05f; pl.tyaw = pl.yaw = 0.6f; }
                if (!vSkip && k == 3 && V[q].anim >= 100) {   // 100 a swing at a point (mag = which way), 101 umbrella open, 102 spraying, 103 a throw
                    if (V[q].anim == 100 || V[q].anim == 103) { pl.swingDur = 0.6f; pl.swingT = pl.swingDur * (1 - V[q].at); pl.hitDone = true; vmSwingN = V[q].mag; }
                    if (V[q].anim == 101) { pl.umbOpen = true; pl.umbK = 1; }
                    if (V[q].anim == 102) vmSpray = true;
                    if (V[q].anim == 104) { if (mangaVol != V[q].mag) mangaRegen(V[q].mag); pl.watchKind = 2; pl.watchT = MANGA_T - V[q].at; } }
                if (!vSkip && k == 3 && V[q].anim < 100) { if (V[q].anim >= 0) { animPlay(V[q].anim); animT = animDur * V[q].at; if (V[q].anim == ANIM_EAT || V[q].anim == ANIM_DRINK) animItem = V[q].anim == ANIM_EAT ? IT_FOOD : IT_WATER; }
                    if (!strcmp(V[q].nm, "vm_hitmarker")) { hitMarkT = 0.3f; hitMarkKind = 2; }
                    if (V[q].shot >= 0) { revShotT = V[q].shot; pl.kick = fmaxf(0, 1 - V[q].shot * 6); pl.muzzle = V[q].shot < 0.07f ? 0.2f : 0; } }
                if (!vSkip && k == 4) { char nm[64]; snprintf(nm, sizeof nm, "%s.png", V[q].nm); TakeScreenshot(nm); } } }
        }
        if (upS && frame == 4) {   // every upward face big enough to stand on: is there something to stand on under it?
            int bad = 0, byT[T_COUNT] = {0}; static int gx[30000], gz[30000], gn[30000], gt[30000]; int ng = 0;
            for (int i = 0; i < nUps; i++) { float x = upS[i][0], y = upS[i][1], z = upS[i][2]; if (y < SEA_Y + 0.2f) continue;
                float g = groundAt(V3(x, y + 0.3f, z), 0.05f, 0.45f); if (g >= y - 0.2f) continue;
                bad++; int t = (int)upS[i][3]; if (t >= 0 && t < T_COUNT) byT[t]++;
                { static int shown[T_COUNT]; if (t >= 0 && t < T_COUNT && shown[t] < 6 && (i % 37) == 0 && (t != 2 || x < -180)) { shown[t]++; TraceLog(LOG_INFO, "UPSAMPLE t%d at %.1f %.2f %.1f: ground %.2f (city %d terrain %.2f bore %d)", t, x, y, z, g, cityLand(x, z), terrainH(x, z), inBore(x, z, y)); } }
                int cx = (int)floorf(x / 10), cz = (int)floorf(z / 10), f = -1; for (int k = 0; k < ng; k++) if (gx[k] == cx && gz[k] == cz && gt[k] == t) { f = k; break; }
                if (f < 0 && ng < 30000) { f = ng++; gx[f] = cx; gz[f] = cz; gt[f] = t; gn[f] = 0; } if (f >= 0) gn[f]++; }
            { int ts[3] = {0, 5, 1}; for (int q = 0; q < 3; q++) { float mnx = 1e9f, mxx = -1e9f, mnz = 1e9f, mxz = -1e9f, wd = 0; int c = 0;
                for (int i = 0; i < nUps; i++) { if ((int)upS[i][3] != ts[q]) continue; float x = upS[i][0], y = upS[i][1], z = upS[i][2]; if (y < SEA_Y + 0.2f) continue; float g = groundAt(V3(x, y + 0.3f, z), 0.05f, 0.45f); if (g >= y - 0.2f) continue;
                    c++; mnx = fminf(mnx, x); mxx = fmaxf(mxx, x); mnz = fminf(mnz, z); mxz = fmaxf(mxz, z); wd = fmaxf(wd, y - g); if (c % 50 == 1) TraceLog(LOG_INFO, "UPT t%d %.1f %.2f %.1f g %.2f", ts[q], x, y, z, g); }
                TraceLog(LOG_INFO, "UPRANGE t%d: %d samples x %.0f..%.0f z %.0f..%.0f worst drop %.2f", ts[q], c, mnx, mxx, mnz, mxz, wd); } }
            char tb[600] = ""; for (int t = 0; t < T_COUNT; t++) if (byT[t]) { char t2[32]; snprintf(t2, 32, " t%d:%d", t, byT[t]); strncat(tb, t2, sizeof tb - strlen(tb) - 1); }
            TraceLog(LOG_INFO, "UPAUDIT %d of %d samples on upward faces have nothing to stand on within 20 cm (by texture:%s), %d 10 m cells", bad, nUps, tb, ng);
            for (int pass = 0; pass < 120; pass++) { int b = -1; int tt = pass / 8, want[15] = {0, 1, 2, 8, 9, 11, 12, 15, 19, 5, 24, 3, 4, 10, 26}; if (tt >= 15) break;
                for (int k = 0; k < ng; k++) if (gn[k] > 0 && gt[k] == want[tt] && (b < 0 || gn[k] > gn[b])) b = k; if (b < 0) continue;
                TraceLog(LOG_INFO, "UPAUDIT cell %d,%d (x %d..%d z %d..%d) texture %d: %d samples", gx[b], gz[b], gx[b] * 10, gx[b] * 10 + 10, gz[b] * 10, gz[b] * 10 + 10, gt[b], gn[b]); gn[b] = -gn[b]; } }
        if (getenv("KIRI_GDBG") && frame == 4) {   // how far below the drawn road and pavement the walkable ground lies
            int bad = 0, tot = 0; float worst = 0; int byK[5] = {0};
            for (int s2 = 0; s2 < nStreet; s2++) { const Vector3 *p = ST_P(s2); int n = ST_N(s2); float w = stW10[s2] / 10.0f; int k = stKind[s2]; if (k == 3) continue;
                float sy = k == 2 ? SIDEH + 0.045f : SIDEH + 0.03f;
                for (int i = 0; i < n; i++) { Vector2 nn = pnorm(p, n, i); for (int e = -1; e <= 1; e++) { float o2 = e * (w / 2 - 0.3f), x = p[i].x + nn.x * o2, z = p[i].z + nn.y * o2, ry = p[i].y + sy; tot++;
                    float g = groundAt(V3(x, ry + 0.4f, z), 0.25f, 0.42f); float d = ry - g;
                    if (d > 0.12f) { bad++; if (k < 5) byK[k]++; if (d > worst) worst = d; if (bad <= 12) TraceLog(LOG_INFO, "GDBG street %d kind %d at %.1f %.1f: road %.2f ground %.2f (city %d terrain %.2f)", s2, k, x, z, ry, g, cityLand(x, z), terrainH(x, z)); } } } }
            TraceLog(LOG_INFO, "GDBG %d of %d road points float over the ground by more than 12 cm (kinds %d %d %d %d %d), worst %.2f", bad, tot, byK[0], byK[1], byK[2], byK[3], byK[4], worst); }
        {   // feature test: KIRI_FEAT=1 sets up a generator, two lamps, bodies, a fire pool, a thrown rock and firecracker, then photographs them (KIRI_RAIN for rain)
            static int ft = -1; static Vector3 base; if (ft < 0) ft = getenv("KIRI_FEAT") ? 1 : 0;
            if (ft == 1 && frame == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_PEACE] = cht.on[CH_NEEDS] = cht.on[CH_TIME] = true; pl.tod = 21; cht.frozenTod = 21;
                for (int i = 0; i < nCr; i++) crs[i].on = false;
                pl.back = (Slot){IT_HIKEPACK, 1, 0}; invAdd(IT_HAMMER, 1); invAdd(IT_SCRAP, 8); invAdd(IT_NAILS, 30); invAdd(IT_BATTERY, 6); invAdd(IT_PLANKS, 6); invAdd(IT_FUEL, 2); invAdd(IT_KEY, 1);
                base = V3(SPAWN_X + 6, 0, SPAWN_Z + 6);
                { float bd = 1e9f; for (float dz = -90; dz <= 90; dz += 3) for (float dx = -90; dx <= 90; dx += 3) { float x = SPAWN_X + dx, z = SPAWN_Z + dz, g = groundAt(V3(x, 40, z), 0.3f, 60);   // an open, level spot near the spawn
                    if (g < -50 || !pointFree(x, z, 6.5f, g + 0.05f) || !pointFree(x, z - 5, 2.0f, g + 0.05f) || fabsf(groundAt(V3(x, g + 2, z + 6), 0.3f, 4) - g) > 0.4f || fabsf(groundAt(V3(x, g + 2, z - 5), 0.3f, 4) - g) > 0.4f) continue;
                    float d = dx * dx + dz * dz; if (d < bd) { bd = d; base = V3(x, 0, z); } } TraceLog(LOG_INFO, "FEAT spot %.1f %.1f", base.x, base.z); } pl.pos = base; pl.pos.y = groundAt(V3(base.x, 30, base.z), 0.3f, 40) + 0.05f; pl.vy = 0; pl.tyaw = pl.yaw = 0; pl.tpitch = pl.pitch = 0; }
            if (ft == 1 && frame >= 6 && frame <= 8) { const int K[3] = {BK_GENERATOR, BK_LAMP, BK_LAMP}; const float Y[3] = {0, 1.0f, -1.0f}; int n0 = nBuild;
                pl.tyaw = pl.yaw = Y[frame - 6]; pl.buildKind = K[frame - 6]; pl.build = true; bkRot = 0; placeBuild(); pl.build = false;
                TraceLog(LOG_INFO, "FEAT build %s placed %d msg '%s'", bkName[K[frame - 6]], nBuild > n0, msg); }
            if (ft == 1 && frame == 9) { int g = -1; for (int i = 0; i < nBuild; i++) if (builds[i].alive && builds[i].kind == BK_GENERATOR) g = i;
                if (g >= 0) { int f0 = invCount(IT_FUEL); invTake(IT_FUEL, 1); builds[g].fuel += 600; builds[g].open = true; TraceLog(LOG_INFO, "FEAT generator fuel %.0f running %d (petrol %d -> %d)", builds[g].fuel, genRunning(&builds[g]), f0, invCount(IT_FUEL)); }
                Vector3 f = V3(0, 0, 1), sd = V3(1, 0, 0);
                Vector3 p1 = Vector3Add(pl.pos, Vector3Add(Vector3Scale(f, 3.2f), Vector3Scale(sd, -1.2f))); p1.y = groundAt(V3(p1.x, pl.pos.y + 1, p1.z), 0.3f, 3) + 0.02f;
                int b1 = addCont(CK_BODY, p1, 0.4f, 0, false); if (b1 >= 0) conts[b1].var = 1;
                Vector3 p2 = Vector3Add(pl.pos, Vector3Add(Vector3Scale(f, 4.0f), Vector3Scale(sd, 1.4f))); p2.y = groundAt(V3(p2.x, pl.pos.y + 1, p2.z), 0.3f, 3) + 0.02f;
                int b2 = addCont(CK_BODY, p2, 1.9f, 15, false); if (b2 >= 0) conts[b2].var = 100 + MAX_CR - 1;
                lootFill(&conts[b1]); lootFill(&conts[b2]); { char tb[200] = ""; for (int k = 0; k < 2; k++) { Cont *c = &conts[k ? b2 : b1]; for (int j = 0; j < CSLOTS; j++) if (c->s[j].t >= 0) strncat(tb, TextFormat("%s%s x%d", tb[0] ? ", " : "", idef[c->s[j].t].name, c->s[j].n), sizeof tb - strlen(tb) - 1); strncat(tb, " | ", sizeof tb - strlen(tb) - 1); }
                    TraceLog(LOG_INFO, "FEAT bodies: victim / riot creature carry: %s", tb); }
                startBlaze(Vector3Add(pl.pos, Vector3Add(Vector3Scale(f, 6.0f), Vector3Scale(sd, -3.0f))), true);
                pl.hands = (Slot){IT_ROCK, 3, 0}; throwHeld(Vector3Add(pl.pos, V3(0, 1.6f, 0)), Vector3Normalize(V3(0.3f, 0.25f, 1)));
                pl.hands = (Slot){IT_FIRECRACKER, 1, 0}; throwHeld(Vector3Add(pl.pos, V3(0, 1.6f, 0)), Vector3Normalize(V3(-0.2f, 0.3f, 1)));
                pl.hands = (Slot){-1, 0, 0}; pl.swingT = 0; }
            static int featCr = -1;
            if (ft == 1 && frame == 20) cht.on[CH_PEACE] = true;
            if (ft == 1 && frame == 12) { cht.on[CH_PEACE] = false; featCr = spawnAt(Vector3Add(base, V3(-2.5f, 0, 5.5f)), 15, false); if (featCr >= 0) { crs[featCr].stun = 99; crDamage(featCr, 99, false); } }
            if (ft == 1 && frame == 59) { int nb = 0, nv = 0; for (int i = 0; i < nCont; i++) if (conts[i].on && conts[i].kind == CK_BODY) { if (conts[i].var >= 100) nb++; else nv++; }
                TraceLog(LOG_INFO, "FEAT bodies in the world: %d placed (victims, police, doctors), %d from kills (the riot officer killed at frame 12: %s)", nv, nb, featCr >= 0 ? "yes" : "no spawn"); }
            if (ft == 1 && frame == 60) { int pw = 0; for (int i = 0; i < lightPwN; i++) pw += lightPw[i]; int piles = 0; for (int i = 0; i < nCont; i++) if (conts[i].on && conts[i].kind == CK_PILE && conts[i].s[0].t == IT_ROCK) piles++;
                int lamps = 0; for (int i = 0; i < nBuild; i++) if (builds[i].alive && builds[i].kind == BK_LAMP && builds[i].light > 0 && lights[builds[i].light].mode == 0) lamps++;
                int bz = 0; for (int i = 0; i < MAX_BLAZE; i++) bz += blazes[i].on; int th = 0; for (int i = 0; i < MAX_THROW; i++) th += throws[i].on;
                TraceLog(LOG_INFO, "FEAT power: %d lights switched on by the generator, %d lamps lit | rock piles %d | fire pools %d | things still thrown/fizzing %d | rain %.2f wet %.1f roof %d", pw, lamps, piles, bz, th, rainK, pl.wet, pl.roof);
                pl.pos = Vector3Add(base, V3(0.5f, 0, -4.5f)); pl.pos.y = groundAt(V3(pl.pos.x, 30, pl.pos.z), 0.3f, 40) + 0.05f; pl.tyaw = pl.yaw = 0.05f; pl.tpitch = pl.pitch = -0.2f; }
            if (ft == 1 && frame == 75) TakeScreenshot("feat_night.png");
            if (ft == 1 && frame == 76) { pl.tod = 12; cht.frozenTod = 12; }
            if (ft == 1 && frame == 95) { TakeScreenshot("feat_day.png");
                pl.sl[0] = (Slot){IT_KNIFE, 1, 0}; pl.sl[1] = (Slot){IT_FOOD, 3, 0}; pl.wear[1] = (Slot){IT_COAT, 1, 0}; int n0 = nCont; dropPlayerBody();
                int items = 0; if (nCont > n0 || conts[n0 - 1].kind == CK_BODY) { for (int i = nCont - 1; i >= 0; i--) if (conts[i].on && conts[i].kind == CK_BODY && conts[i].var == 4) { for (int j = 0; j < CSLOTS; j++) if (conts[i].s[j].t >= 0) items += conts[i].s[j].n; break; } }
                TraceLog(LOG_INFO, "FEAT player body holds %d items, hands now %d, coat slot %d, wet %.1f", items, pl.hands.t, pl.wear[1].t, pl.wet); }
            if (ft == 1 && frame == 100) { TraceLog(LOG_INFO, "FEAT done"); break; }
        }
        {   // walk test: KIRI_WALK=1 walks the player (real physics) down the whole touge into town, along the coast road and every avenue
            static int wk = -1, walkTun = -1; static Vector3 route[20000]; static int nR = 0, ri0 = 0, seg[64], nSeg = 0, stuck = 0, falls = 0, jumps = 0, shots = 0; static float prog = 0, distSinceShot = 0, stuckT = 0; static Vector3 lastP;
            if (wk < 0) wk = getenv("KIRI_WALK") ? 1 : 0;
            if (wk == 1 && frame == 5) {
                gSeedArg = 4242; newGame(); gSeedArg = 0; state = ST_PLAY; cht.avail = true; cht.on[CH_GOD] = cht.on[CH_STAM] = cht.on[CH_PEACE] = cht.on[CH_NEEDS] = true; pl.tod = 12; cht.on[CH_TIME] = true; cht.frozenTod = 12;
                #define WADD(P, N, REV) do { seg[nSeg++] = nR; for (int q_ = 0; q_ < (N) && nR < 20000; q_++) route[nR++] = (P)[(REV) ? (N) - 1 - q_ : q_]; } while (0)
                WADD(tougeP, nTouge, 1); WADD(coastP, nCoast, 0);
                for (int s2 = 0; s2 < nStreet; s2++) if (stKind[s2] == 1 || stKind[s2] == 2) WADD(ST_P(s2), ST_N(s2), 0);
                seg[nSeg] = nR; ri0 = 1; walkTun = 0; pl.pos = route[0]; pl.pos.y = baseGroundY(route[0].x, route[0].z, 99) + 0.2f; pl.vy = 0; lastP = pl.pos; vin.on = true;
                TraceLog(LOG_INFO, "WALK route: %d points in %d stretches (touge %d, coast %d)", nR, nSeg, nTouge, nCoast); }
            if (wk == 1 && walkTun >= 0 && walkTun < 4 && frame > 5) {   // pictures of both railway tunnel mouths, from the track and from the side
                static int tf = 0; tf++;
                int end = walkTun < 2 ? 0 : nRail - 1, in = walkTun < 2 ? 10 : nRail - 11; Vector3 a = railP[in], b = railP[end]; Vector2 nn = pnorm(railP, nRail, in);
                Vector3 p = walkTun % 2 == 0 ? a : V3(a.x + nn.x * 9, 0, a.z + nn.y * 9);
                pl.pos = V3(p.x, baseGroundY(p.x, p.z, 99) + 0.1f, p.z); pl.vy = 0; pl.tyaw = pl.yaw = atan2f(b.x - p.x, b.z - p.z); pl.tpitch = pl.pitch = 0.04f;
                if (tf == 8) { char fn[64]; snprintf(fn, 64, "walk_train_tunnel_%d.png", walkTun); TakeScreenshot(fn); tf = 0; walkTun++; if (walkTun == 4) { pl.pos = route[0]; pl.pos.y = baseGroundY(route[0].x, route[0].z, 99) + 0.2f; lastP = pl.pos; } }
            }
            else             if (wk == 1 && frame > 5 && state == ST_PLAY) {
                memset(vin.down, 0, sizeof vin.down);
                if (ri0 >= nR) { TraceLog(LOG_INFO, "WALK done: %d stuck spots, %d falls, %d jumps between stretches, %d screenshots", stuck, falls, jumps, shots); break; }
                bool newSeg = false; for (int k = 1; k < nSeg; k++) if (seg[k] == ri0) newSeg = true;
                if (newSeg) { pl.pos = route[ri0]; pl.pos.y = groundAt(V3(route[ri0].x, 60, route[ri0].z), 0.3f, 80) + 0.1f; pl.vy = 0; ri0++; jumps++; lastP = pl.pos; stuckT = 0; }
                Vector3 tg = route[ri0]; float d = Vector2Distance((Vector2){pl.pos.x, pl.pos.z}, (Vector2){tg.x, tg.z});
                if (d < 1.6f) ri0++;
                else { pl.tyaw = pl.yaw = atan2f(tg.x - pl.pos.x, tg.z - pl.pos.z); pl.tpitch = pl.pitch = -0.08f; vin.down[KEY_W] = 1; vin.down[KEY_LEFT_SHIFT] = 1; }
                float mv = Vector3Distance(pl.pos, lastP); prog += mv; distSinceShot += mv; lastP = pl.pos;
                stuckT = mv < 0.02f ? stuckT + dt : 0;
                if (stuckT > 1.5f) { stuck++; if (stuck <= 40) TraceLog(LOG_INFO, "WALK stuck at %.1f %.1f %.1f (route point %d)", pl.pos.x, pl.pos.y, pl.pos.z, ri0); char fn[64]; if (stuck <= 12) { snprintf(fn, 64, "walk_stuck_%02d.png", stuck); TakeScreenshot(fn); }
                    pl.pos = route[ri0 < nR - 1 ? ri0 + 1 : ri0]; pl.pos.y = groundAt(V3(pl.pos.x, 60, pl.pos.z), 0.3f, 80) + 0.1f; pl.vy = 0; ri0++; stuckT = 0; lastP = pl.pos; }
                float gy = baseGroundY(pl.pos.x, pl.pos.z, pl.pos.y + 2);
                if (pl.pos.y < gy - 1.2f || pl.pos.y < -20) { falls++; if (falls <= 40) TraceLog(LOG_INFO, "WALK fell at %.1f %.1f y %.1f (ground %.1f)", pl.pos.x, pl.pos.z, pl.pos.y, gy);
                    pl.pos.y = gy + 0.2f; pl.vy = 0; }
                if (distSinceShot > 90) { distSinceShot = 0; char fn[64]; snprintf(fn, 64, "walk_%03d.png", shots++); TakeScreenshot(fn); }
            }
        }
        {   // multiplayer test: KIRI_MPHOST=1 hosts, KIRI_MPJOIN=<ip> joins; both log what they see of each other and of the shared town
            static int mpRole = -1, wi = -1, ci = -1; static unsigned int ch0 = 0;
            if (mpRole < 0) mpRole = getenv("KIRI_MPHOST") ? 1 : getenv("KIRI_MPJOIN") ? 2 : 0;
            if (mpRole == 1 && frame == 5) { gSeedArg = 4242; newGame(); gSeedArg = 0; netPvp = true; netHost(27015); state = ST_PLAY; TraceLog(LOG_INFO, "MPTEST host up: %s", netStatus); }
            if (mpRole == 2 && frame == 5) { netJoin(getenv("KIRI_MPJOIN"), 27015); TraceLog(LOG_INFO, "MPTEST joining: %s", netStatus); }
            if (mpRole == 1 && frame > 6) { static bool joined = false; static double jt = 0; if (!joined) { for (int k = 0; k < MP_MAX; k++) if (k != mySlot && rps[k].on && Vector3LengthSqr(rps[k].pos) > 1) { joined = true; jt = GetTime(); } } if ((!joined || GetTime() - jt < 30) && frame < 4000) frame = 7; }   // (30 s more: the client finishes building its world)   // the host waits for the client before running its steps
            if (mpRole && frame > 5) {
                if (wi < 0) for (int i = 0; i < nOps; i++) if (ops[i].type == OP_WINDOW && ops[i].state == 0) { wi = i; break; }
                if (ci < 0) for (int i = 0; i < nCont; i++) if (conts[i].kind == CK_FRIDGE || conts[i].kind == CK_SHELF) { ci = i; break; }
                if (mpRole == 1 && frame == 200) { pl.pos = V3(SPAWN_X, SIDEH + 0.1f, SPAWN_Z); pl.vy = 0; }
                if (mpRole == 2 && gameActive && frame % 60 == 0) { pl.pos = V3(SPAWN_X + 3, SIDEH + 0.1f, SPAWN_Z); pl.vy = 0; pl.tyaw = pl.yaw = -PI / 2; pl.tpitch = pl.pitch = 0; }
                if (mpRole == 1 && frame == 260) { pl.tyaw = pl.yaw = PI / 2; pl.tpitch = pl.pitch = 0; }
                if (mpRole == 1 && frame == 420 && wi >= 0) { breakWindow(&ops[wi]); lootFill(&conts[ci]); conts[ci].s[0] = (Slot){IT_KATANA, 1, 0}; ch0 = contHash(&conts[ci]); TraceLog(LOG_INFO, "MPTEST host broke window %d and put a katana in container %d", wi, ci); }
                {   static int di = -1;   // 0.9.1: a locked door unlocked, a coat and a pistol, a fire pool - all seen by the other machine
                    if (frame == 430 && di < 0) for (int i = 0; i < nOps; i++) if (ops[i].type == OP_DOOR && ops[i].locked) { di = i; break; }
                    if (mpRole == 1 && frame == 440 && di >= 0) { ops[di].locked = false; ops[di].state = 0; if (ops[di].sid >= 0) sol[ops[di].sid].off = true; pl.wear[1] = (Slot){IT_COAT, 1, 0}; pl.hands = (Slot){IT_PISTOL, 1, 0};
                        startBlaze(Vector3Add(pl.pos, V3(3, 0, 3)), true); netFx(1, Vector3Add(pl.pos, V3(3, 0, 3))); TraceLog(LOG_INFO, "MPTEST host unlocked door %d, wears a coat, holds a pistol, lit a fire pool", di); }
                    if (mpRole == 2 && (frame == 60 || frame == 300 || frame == 700)) TraceLog(LOG_INFO, "MPTEST client status f%d: %s (map %08x)", frame, netStatus, mapHash());
                    if (mpRole == 1 && (frame == 6 || frame == 400)) TraceLog(LOG_INFO, "MPTEST host map %08x", mapHash());
                    if (mpRole == 2 && frame == 710) { int bz = 0; for (int i = 0; i < MAX_BLAZE; i++) bz += blazes[i].on;
                        TraceLog(LOG_INFO, "MPTEST client sees door %d locked %d state %d | host wears body item %d (coat %d), holds %d (pistol %d) | fire pools %d | rain %.2f", di, di >= 0 ? ops[di].locked : -1, di >= 0 ? ops[di].state : -1, rps[0].wear[1], IT_COAT, rps[0].held, IT_PISTOL, bz, rainK); }
                    if (mpRole == 2 && frame == 711) { Vector3 d = Vector3Subtract(rps[0].pos, pl.pos); pl.tyaw = pl.yaw = atan2f(d.x, d.z); pl.tpitch = pl.pitch = -0.08f; }
                    if (mpRole == 2 && frame == 716) TakeScreenshot("mp_gear.png");
                    if (mpRole == 2 && frame == 718) { float hy = rps[0].yaw; Vector3 sd = V3(cosf(hy), 0, -sinf(hy)); pl.pos = Vector3Add(rps[0].pos, Vector3Add(Vector3Scale(sd, 2.2f), V3(sinf(hy) * 0.8f, 0, cosf(hy) * 0.8f))); pl.vy = 0;
                        Vector3 d = Vector3Subtract(rps[0].pos, pl.pos); pl.tyaw = pl.yaw = atan2f(d.x, d.z); pl.tpitch = pl.pitch = -0.1f; TraceLog(LOG_INFO, "MPTEST host yaw %.2f held %d", hy, rps[0].held); }
                    if (mpRole == 2 && frame == 724) TakeScreenshot("mp_gear_side.png"); }
                if (mpRole == 2 && frame == 700) { lootFill(&conts[ci]); TraceLog(LOG_INFO, "MPTEST client sees window %d state %d (1 = broken), container %d first slot item %d (katana %d), solid off %d", wi, ops[wi].state, ci, conts[ci].s[0].t, IT_KATANA, ops[wi].sid >= 0 ? sol[ops[wi].sid].off : -1); }
                if (frame == 640) { int n = 0; for (int k = 0; k < MP_MAX; k++) if (k != mySlot && rps[k].on) { n++; TraceLog(LOG_INFO, "MPTEST %s sees player %d '%s' at %.1f %.1f %.1f alive %d", mpRole == 1 ? "host" : "client", k, rps[k].name, rps[k].pos.x, rps[k].pos.y, rps[k].pos.z, rps[k].alive); }
                    int cr = 0; for (int i = 0; i < nCr; i++) if (crs[i].on) cr++; TraceLog(LOG_INFO, "MPTEST %s: %d other players, %d creatures, slot %d, tod %.2f", mpRole == 1 ? "host" : "client", n, cr, mySlot, pl.tod); }
                if (frame == 650) TakeScreenshot(mpRole == 1 ? "mp_host.png" : "mp_client.png");
                if (mpRole == 2 && frame == 660) { float hp0 = pl.hp; netPlayerDamage(0, 10, 0); TraceLog(LOG_INFO, "MPTEST client hit the host (PvP on), own hp %.0f", hp0); }
                if (mpRole == 1 && frame == 760) TraceLog(LOG_INFO, "MPTEST host hp after PvP hit: %.0f", pl.hp);
                if (frame == 800) { netStop("test over"); break; }
            }
        }
        musicUpdate(dt, gameActive && (state == ST_PLAY || state == ST_PAUSE));
        static float vtime = 0;
        if (videoMode) { dt = 1.0f / 30.0f; vtime += dt; t = vtime; videoScript(); if (vPhase >= 8 && vT > 40) break; }
        sw = (float)GetScreenWidth(); shh = (float)GetScreenHeight();
        int wantH = cfg.renderH, wantW = (int)(wantH * sw / shh);
        if (wantH != rtH || wantW != rtW) { if (rtH) { UnloadRenderTexture(rt); if (rt2.id) UnloadRenderTexture(rt2); }
            rt = grOk ? loadRTDepth(wantW, wantH) : (RenderTexture2D){0}; rtDepth = rt.id != 0; if (!rtDepth) rt = LoadRenderTexture(wantW, wantH);
            rt2 = rtDepth ? LoadRenderTexture(wantW, wantH) : (RenderTexture2D){0};
            SetTextureFilter(rt.texture, TEXTURE_FILTER_POINT); rtW = wantW; rtH = wantH; }
        { static int lastSm = -1; static unsigned int lastId = 0; if (gs.smooth != lastSm || rt.texture.id != lastId) { SetTextureFilter(rt.texture, gs.smooth ? TEXTURE_FILTER_BILINEAR : TEXTURE_FILTER_POINT); if (rt2.id) SetTextureFilter(rt2.texture, gs.smooth ? TEXTURE_FILTER_BILINEAR : TEXTURE_FILTER_POINT); lastSm = gs.smooth; lastId = rt.texture.id; } }
        aeroBegin(720);
        if (msgT > 0) msgT -= dt;

        // ---- debug screenshot automation
        if (shotMode) {
            if (frame == 2) { newGame(); state = ST_MENU; gameActive = false;
                int tested = 0, blocked = 0;   // sight through thin walls must be blocked
                for (int i = 0; i < nSol && tested < 300; i++) { Solid *s = &sol[i]; Vector3 sz = Vector3Subtract(s->mx, s->mn);
                    if (s->off || sz.y < 2.5f || sz.y > 3.5f) continue;
                    bool thinX = sz.x < 0.35f && sz.z > 1.5f, thinZ = sz.z < 0.35f && sz.x > 1.5f; if (!thinX && !thinZ) continue;
                    Vector3 c = Vector3Scale(Vector3Add(s->mn, s->mx), 0.5f);
                    Vector3 a = thinX ? V3(s->mn.x - 0.5f, c.y, c.z) : V3(c.x, c.y, s->mn.z - 0.5f), b = thinX ? V3(s->mx.x + 0.5f, c.y, c.z) : V3(c.x, c.y, s->mx.z + 0.5f);
                    a = xfP(s->f, a); b = xfP(s->f, b); tested++; if (!lineOfSight(a, b)) blocked++; }   // (turned buildings too)
                TraceLog(LOG_INFO, "LOSTEST: %d of %d thin walls block sight", blocked, tested); }
            if (frame == 39) gameActive = true;
            if (frame == 38) TraceLog(LOG_INFO, "EXTTEST %d street ends carried to a main road", nExt);
            if (frame == 38 && getenv("KIRI_TOWNDUMP")) {   // town coverage dump: 2 m cells
                FILE *f = fopen("town.ppm", "wb"); int N = HF_N; fprintf(f, "P6 %d %d 255\n", N, N);
                for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) { float x = HF_X0 + i * HF_S + 1, z = HF_X0 + j * HF_S + 1, h = terrainH(x, z); int hv = (int)clampf(60 + h * 6, 30, 200); unsigned char c[3] = {20, (unsigned char)hv, 30};
                    if (seaDepth(x, z) > 0) { c[0] = 30; c[1] = 70; c[2] = 140; }
                    if (inCore(x, z)) { c[0] = 190; c[1] = 186; c[2] = 176; }
                    bool rd = mainRoadAt(x, z, 0);
                    if (rd) { c[0] = 60; c[1] = 60; c[2] = 64; if (!inCore(x, z)) { c[0] = 255; c[1] = 0; c[2] = 255; } }
                    for (int m = 0; m < nMapFoot; m++) { Rectangle r = mapFoot[m]; if (x >= r.x && x <= r.x + r.width && z >= r.y && z <= r.y + r.height) { c[0] = 170; c[1] = 90; c[2] = 60; if (rd) { c[0] = 255; c[1] = 255; c[2] = 0; } break; } }
                    if (!inCore(x, z) && h > SIDEH + 0.4f && (rd || cityDist(x, z) < 3)) { c[0] = 255; c[1] = 40; c[2] = 40; }
                    fwrite(c, 1, 3, f); }
                fclose(f); }
            if (frame == 39) {   // overlap audit: every solid furniture piece against every other solid it intersects (5 cm inset)
                int bad = 0, shown = 0;
                for (int i = 0; i < nCont; i++) { Cont *c = &conts[i]; if (!c->on || c->sid < 0) continue; Solid *a = &sol[c->sid];
                    { Vector3 wmn, wmx; xfBox(a->f, a->mn, a->mx, &wmn, &wmx); query(wmn.x + 0.05f, wmn.z + 0.05f, wmx.x - 0.05f, wmx.z - 0.05f); }
                    for (int q = 0; q < qn; q++) { int id = qb[q]; if (id == c->sid) continue; Solid *b = &sol[id]; if (b->f != a->f) continue;
                        if (b->mx.y <= a->mn.y + 0.06f || b->mn.y >= a->mx.y - 0.05f) continue;
                        if (a->mn.x + 0.05f < b->mx.x && a->mx.x - 0.05f > b->mn.x && a->mn.z + 0.05f < b->mx.z && a->mx.z - 0.05f > b->mn.z) {
                            bad++; if (shown < 12) { shown++; TraceLog(LOG_INFO, "OVERLAP cont kind %d region %d at %.2f %.2f %.2f yaw %.2f  vs solid %d [%.2f %.2f %.2f]-[%.2f %.2f %.2f]", c->kind, c->region, c->pos.x, c->pos.y, c->pos.z, c->yaw, id, b->mn.x, b->mn.y, b->mn.z, b->mx.x, b->mx.y, b->mx.z); } break; } } }
                TraceLog(LOG_INFO, "OVERLAPTEST %d of %d containers intersect another solid", bad, nCont); }
            if (frame == 40) { state = ST_PLAY; pl.pos = V3(ROADW + PITCH + 2, 0, ROADW / 2); pl.tyaw = pl.yaw = PI / 2 + 0.3f; pl.tpitch = pl.pitch = 0.05f;
                for (int i = 0; i < nCr; i++) crs[i].on = false; nCr = 0;
                spawnCreature(V3(pl.pos.x + 5, 0, pl.pos.z + 1.8f), 0.01f, 0.02f, false); crs[0].pos = V3(pl.pos.x + 4.5f, 0, pl.pos.z + 1.2f); crs[0].type = 1; crs[0].yaw = -PI / 2;
                spawnCreature(pl.pos, 0.01f, 0.02f, false); crs[1].pos = V3(pl.pos.x + 7, 0, pl.pos.z - 1.5f); crs[1].type = 0; crs[1].yaw = -PI / 2;
                spawnCreature(pl.pos, 0.01f, 0.02f, false); crs[2].pos = V3(pl.pos.x + 3.5f, 0, pl.pos.z - 1.5f); crs[2].type = 3; crs[2].yaw = -PI / 2;
                spawnCreatureT(pl.pos, 0.01f, 0.02f, false, 4); crs[3].pos = V3(pl.pos.x + 9, 0.3f, pl.pos.z + 0.5f); crs[3].yaw = -PI / 2;
                invAdd(IT_AXE, 1); invAdd(IT_DUFFEL, 1); invAdd(IT_BANDAGE, 2); invAdd(IT_HAMMER, 1); invAdd(IT_PLANKS, 8); invAdd(IT_NAILS, 20); invAdd(IT_KATANA, 1); pl.wounds = 2; pl.hp = 60; }
            if (frame == 41 || frame == 42) { for (int i = 0; i < nCr; i++) crs[i].state = CS_WANDER; }
        }
#if !defined(PLATFORM_WEB)
        if (KP(KEY_F11)) { cfg.fullscreen = !cfg.fullscreen; toggleBorderless(); }
#endif

        // ---- update
        Vector3 eye, aim;
        if (state == ST_PLAY) {
#if !defined(PLATFORM_WEB)
            static int autoTest = -1; if (autoTest < 0) autoTest = getenv("KIRI_SHOT") || getenv("KIRI_BASETEST") || getenv("KIRI_STOWTEST") || getenv("KIRI_DOORTEST") || getenv("KIRI_WALK") || getenv("KIRI_VM") || getenv("KIRI_MPHOST") || getenv("KIRI_MPJOIN") ? 1 : 0;
            if (gs.pauseUnfocus && !autoTest && !IsWindowFocused() && netMode == NM_OFF && !vin.on) { state = ST_PAUSE; EnableCursor(); pauseFrame = frame; }
#endif
            if (cht.avail && KP(cht.key) && !pl.invOpen && !pl.mapOpen) { cht.menu = !cht.menu; if (cht.menu) EnableCursor(); else DisableCursor(); }
            if (escP() && cht.menu) { cht.menu = false; DisableCursor(); }
            else if (escP()) { if (pl.mapOpen) { pl.mapOpen = false; DisableCursor(); } else if (pl.invOpen) { pl.invOpen = false; pl.openC = -1; DisableCursor(); } else { state = ST_PAUSE; EnableCursor(); pauseFrame = frame; } }
            if (cht.menu) { eye = Vector3Add(pl.pos, V3(0, 1.6f, 0)); aim = dirOf(pl.tyaw, pl.tpitch); } else {   // the cheat menu pauses the world
#if defined(PLATFORM_WEB)
            {   // browser pointer lock: request on click, pause when the browser releases it (Esc)
                static bool webLocked = false;
                if (pl.invOpen || pl.mapOpen) webLocked = false;
                else if (IsCursorHidden()) webLocked = true;
                else if (webLocked) { webLocked = false; state = ST_PAUSE; }
                else if (state == ST_PLAY && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) DisableCursor();
            }
#else
            {   // the mouse is captured only while the window has focus: Alt-Tab lets go of it, clicking back in takes it again
                static bool hadFocus = true; bool foc = IsWindowFocused() || autoTest;
                if (!foc && hadFocus && IsCursorHidden()) EnableCursor();
                if (foc && state == ST_PLAY && !shotMode && !videoMode && !pl.invOpen && !pl.mapOpen && !IsCursorHidden() && (hadFocus || IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || padActive)) DisableCursor();
                if (!foc) hadFocus = false; else if (IsCursorHidden() || state != ST_PLAY || pl.invOpen || pl.mapOpen) hadFocus = true;
            }
#endif
            // hit-stop: a few frozen frames on impact sell the weight of a blow
            float wdt = dt;
            if (pl.hitStopT > 0) { pl.hitStopT -= dt; wdt = dt * 0.06f; }
            dt = wdt;
            updatePlayer(dt);
            updateSanity(dt, dirOf(pl.tyaw, pl.tpitch));
            survivalTick(dt);
            cheatTick(dt);
            if (pl.turned && pl.hp > 0) { pl.hp = 0; say("You have become one of them."); }
            eye = Vector3Add(pl.pos, V3(0, 1.6f + (pl.ground ? sinf(pl.bob * 2) * 0.035f * gs.bob : 0), 0));
            aim = dirOf(pl.tyaw, pl.tpitch);
            if (netMode == NM_CLIENT) netClientCreatures(dt); else if (!shotMode || frame > 44) updateCreatures(dt, aim);
            if (evacOn) { evacT -= dt; if (evacT <= 0) { state = ST_WIN; EnableCursor(); prof.wins++; prof.kills += pl.kills; prof.playtime += pl.time; if (pl.time > prof.best) prof.best = pl.time; profSave(); gameActive = false; } }
            if (pl.hp <= 0 && shotMode) TraceLog(LOG_INFO, "SHOT: died at frame %d pos %.1f %.1f %.1f", frame, pl.pos.x, pl.pos.y, pl.pos.z);
            if (pl.hp <= 0 && netMode != NM_OFF) { dropPlayerBody(); state = ST_DEAD; EnableCursor(); prof.deaths++; profSave(); play(sScreech, 1); }   // in a session the town goes on: respawn
            else if (pl.hp <= 0) { if (netMode == NM_OFF) deleteSave(); state = ST_DEAD; EnableCursor(); prof.deaths++; prof.kills += pl.kills; prof.playtime += pl.time; if (pl.time > prof.best) prof.best = pl.time; profSave(); gameActive = false; play(sScreech, 1); }
            }
        } else {
            float tt = t * 0.05f;
            eye = gameActive ? Vector3Add(pl.pos, V3(0, 1.6f, 0)) : V3(SPAWN_X + sinf(tt) * 1.5f, 2.2f, fmodf(t * 1.2f, 300) + 40);
            aim = gameActive ? dirOf(pl.tyaw, pl.tpitch) : Vector3Normalize(V3(sinf(t * 0.13f) * 0.4f, 0.02f, 1));
            if (audioOk) { if (!IsSoundPlaying(sDrone)) PlaySound(sDrone); SetSoundVolume(sStatic, 0); }
            if (netMode == NM_HOST && gameActive) updateCreatures(dt, aim);   // the host's menus don't stop the other players' night
            else if (netMode == NM_CLIENT && gameActive) netClientCreatures(dt);
        }
        netUpdate(dt);
        updateExtras(dt, eye, aim);
        updateFX(dt, eye);
        Vector3 shake = V3(fr(-1, 1) * pl.shake * 0.13f * gs.shake, fr(-1, 1) * pl.shake * 0.13f * gs.shake, 0);
        cam.position = Vector3Add(eye, shake);
        Vector3 view = (state == ST_PLAY || gameActive) ? dirOf(pl.yaw, pl.pitch) : aim;
        cam.target = Vector3Add(cam.position, view);
        cam.up = Vector3RotateByAxisAngle(V3(0, 1, 0), Vector3Normalize(view), pl.roll); cam.fovy = cfg.fov - pl.punch * 9.0f; cam.projection = CAMERA_PERSPECTIVE;
        if (pl.punch > 0) cam.target = Vector3Add(cam.target, V3(0, -pl.punch * 0.02f, 0));

        // ---- render 3D low-res
        float flash = (pl.flash && (vmTorchK > 0.9f || pl.build) && (state == ST_PLAY || gameActive)) ?   /* 0.9.8: only once the phone is out and open */ (pl.batt < 15 ? (hash2((int)(t * 15), 0, 1) > 0.3f ? 1 : 0.1f) : 1) : 0;
        if (!gameActive && state != ST_PLAY) flash = 0;
        float muzzle = pl.muzzle > 0 ? 1 : 0, amb = 0.30f, fogD = 0.055f, snap[2] = {(float)rtW * 2, (float)rtH * 2};   // (vertices snap to whole render pixels: the PS1 look without walls swimming a pixel wider and back)
        {   // the wilds are bright, clear and wrong; the subway is darker than the street
            float wk = (state == ST_PLAY || gameActive) ? wildK(cam.position) : 0;
            Vector3 dark = {0.075f, 0.08f, 0.095f}, sky = {0.46f, 0.70f, 0.94f};
            if (cam.position.y < -40 || inBore(cam.position.x, cam.position.z, cam.position.y)) { amb = 0.16f; fogD = 0.07f; dark = (Vector3){0.03f, 0.035f, 0.035f}; }
            else if (gameActive) {   // day: flat grey overcast over the dead city; night: the old darkness
                float dk = dayK(); float dusk = (pl.tod > 16 && pl.tod < 20.5f) ? sinf((pl.tod - 16) / 4.5f * PI) : 0;
                dark = Vector3Lerp(dark, (Vector3){0.47f, 0.50f, 0.53f}, dk); dark = Vector3Lerp(dark, (Vector3){0.42f, 0.27f, 0.22f}, dusk * 0.45f);
                amb = Lerp(amb, 0.82f, dk); fogD = Lerp(fogD, 0.028f, dk);   // 0.9.8: thicker: about 54 m by day, 28 m by night
            }
            Vector3 fc = Vector3Lerp(dark, sky, wk);
            amb = Lerp(amb, 0.95f, wk); fogD = Lerp(fogD, 0.009f, wk);
            if (cam.position.y > -5) { amb *= 1 - 0.2f * rainK; fogD *= 1 + 0.55f * rainK; fc = Vector3Lerp(fc, (Vector3){fc.x * 0.78f, fc.y * 0.84f, fc.z * 0.9f}, rainK); }   // rain: darker, closer
            amb *= gs.bright; fogD *= gs.fog;
            {   // into or out of a tunnel, indoors or out: the light and fog ease over to the new place instead of switching
                static float sAmb = -1, sFog; static Vector3 sFc, lastCam;
                bool jump = sAmb < 0 || Vector3Distance(lastCam, cam.position) > 25 || !(state == ST_PLAY || gameActive); lastCam = cam.position;
                if (jump) { sAmb = amb; sFog = fogD; sFc = fc; }
                else { float k = 1 - expf(-dt * 1.8f); sAmb += (amb - sAmb) * k; sFog += (fogD - sFog) * k; sFc = Vector3Lerp(sFc, fc, k); }
                amb = sAmb; fogD = sFog; fc = sFc; }
            fogc[0] = fc.x; fogc[1] = fc.y; fogc[2] = fc.z; fogC = (Color){(unsigned char)(fc.x * 255), (unsigned char)(fc.y * 255), (unsigned char)(fc.z * 255), 255};
            SetShaderValue(sh, locFog, fogc, SHADER_UNIFORM_VEC3);
        }
        SetShaderValue(sh, locView, &cam.position, SHADER_UNIFORM_VEC3);
        SetShaderValue(sh, locFlashDir, &aim, SHADER_UNIFORM_VEC3);
        SetShaderValue(sh, locFlashOn, &flash, SHADER_UNIFORM_FLOAT);
        SetShaderValue(sh, locMuzzle, &muzzle, SHADER_UNIFORM_FLOAT);
        { static int clr = -1; if (clr < 0) clr = getenv("KIRI_CLEAR") != NULL; if (clr) { amb = 1.0f; fogD = 0.002f; } }   // test shots: clear daylight
        SetShaderValue(sh, locAmb, &amb, SHADER_UNIFORM_FLOAT);
        if (gameActive) gFogSight = fogD > 1e-4f ? 1.52f / (fogD / fmaxf(gs.fog, 0.1f)) : 1e9f;   // (what creatures and the player see by: the weather's fog, not the view distance)
        if (!getenv("KIRI_CLEAR") && !getenv("KIRI_OLDDRAW")) fogD = fmaxf(fogD, 2.3f / gs.viewDist);   // 0.9.22: the fog is fully closed at the view distance, so nothing pops where drawing stops
        SetShaderValue(sh, locFogD, &fogD, SHADER_UNIFORM_FLOAT); gFogD = fogD;
        if (!gs.wobble) { snap[0] = snap[1] = 16384; }
        SetShaderValue(sh, locSnap, snap, SHADER_UNIFORM_VEC2);
        float desat = (state == ST_PLAY || gameActive) ? (pl.stage == 1 ? 0.35f : pl.stage >= 2 ? 0.65f : 0) + (pl.sanity < 30 ? (30 - pl.sanity) / 60.0f : 0) : 0;
        float rage = ((state == ST_PLAY || gameActive) && pl.stage == 3) ? pl.corrupt / 100.0f * (0.6f + 0.4f * sinf(t * 3)) : 0;
        desat = clampf(desat, 0, 0.9f) * gs.insanityFx; rage *= gs.insanityFx;
        SetShaderValue(sh, locDesat, &desat, SHADER_UNIFORM_FLOAT); SetShaderValue(sh, locRage, &rage, SHADER_UNIFORM_FLOAT);
        setupLights(cam.position, t);
        updateBroadcast(t);
        {   // jingle from nearest live screen
            static float jt = 4; jt -= dt;
            if (jt <= 0 && audioOk) { jt = fr(12, 20); int best = -1; float bd = 38;
                for (int i = 0; i < nScreen; i++) if (screens[i].light >= 0) { float d = Vector3Distance(screens[i].c, cam.position); if (d < bd) { bd = d; best = i; } }
                if (best >= 0) { SetSoundVolume(sJingle, 0.55f * powf(1 - bd / 38, 1.3f) * gs.amb); SetSoundPitch(sJingle, fr(0.86f, 1.0f)); PlaySound(sJingle); } }
        }
        if (getenv("KIRI_HOLESCAN") && gameActive && frame > 14) {   // 0.9.13 audit: the whole world drawn straight down (orthographic), magenta behind it; every magenta pixel inside the world is a hole in the ground
            const int PX = 1024; const float TW = 128.0f; RenderTexture2D hr = LoadRenderTexture(PX, PX); int holes = 0, tiles = 0; FILE *hf2 = fopen("/tmp/claude-0/holes.txt", "w");
            Camera3D keep = cam; float fz0 = 0.0001f; SetShaderValue(sh, locFogD, &fz0, SHADER_UNIFORM_FLOAT); gFogD = 0;
            for (float tz = -180; tz < 690; tz += TW) for (float tx = -440; tx < 690; tx += TW) {
                cam = (Camera3D){V3(tx + TW / 2, 600, tz + TW / 2), V3(tx + TW / 2, 0, tz + TW / 2), V3(0, 0, -1), TW, CAMERA_ORTHOGRAPHIC};
                rlSetClipPlanes(1, 2000); BeginTextureMode(hr); ClearBackground((Color){255, 0, 255, 255}); BeginMode3D(cam); if (terrainOk) for (int k = 0; k < nTerT; k++) { terTiles[k].transform = MatrixIdentity(); DrawModel(terTiles[k], V3(0, 0, 0), 1, WHITE); } rlDrawRenderBatchActive();   /* the ground alone: everything else left out */ EndMode3D(); EndTextureMode();
                Image im = LoadImageFromTexture(hr.texture); ImageFlipVertical(&im); Color *px = LoadImageColors(im); tiles++; int th = 0;
                for (int j = 0; j < PX; j++) for (int i = 0; i < PX; i++) { Color c = px[j * PX + i]; if (c.r != 255 || c.g != 0 || c.b != 255) continue;
                    float wx = tx + (i + 0.5f) * TW / PX, wz = tz + (j + 0.5f) * TW / PX; if (hfOut(wx, wz) || wx < HF_X0 || wx >= HF_X0 + (HF_N - 1) * HF_S || wz >= HF_X0 + (HF_N - 1) * HF_S) continue;
                    holes++; th++; if (hf2 && (holes < 4000)) fprintf(hf2, "%.1f %.1f\n", wx, wz); }
                if (th) { ExportImage(im, TextFormat("/tmp/claude-0/hole_%d_%d.png", (int)tx, (int)tz)); TraceLog(LOG_INFO, "HOLESCAN tile %.0f %.0f: %d pixels", tx, tz, th); }
                if (getenv("KIRI_HOLEALL")) ExportImage(im, TextFormat("/tmp/claude-0/gnd_%d_%d.png", (int)tx, (int)tz));
                UnloadImageColors(px); UnloadImage(im); }
            if (hf2) fclose(hf2); cam = keep; UnloadRenderTexture(hr);
            TraceLog(LOG_INFO, "HOLESCAN %d tiles, %d hole pixels (%.3f m each)", tiles, holes, TW / PX); break; }
        bool rayOut = false;
        bool backdrop = !gameActive && (state == ST_MENU || state == ST_SETTINGS || state == ST_CONTROLS || state == ST_LORE || state == ST_TRAITS);
        if (!backdrop) {
        BeginTextureMode(rt);
        ClearBackground(fogC);
        BeginMode3D(cam);
        drawWorld(cam.position, t);
        drawLampFx(cam.position);
        if (state == ST_PLAY && pl.build) { Vector3 mn, mx; bool ok = buildGhost(&mn, &mx); rlDrawRenderBatchActive();
            float cx = (mn.x + mx.x) / 2, cz = (mn.z + mx.z) / 2; rlPushMatrix(); rlTranslatef(cx, 0, cz); rlRotatef(bkYaw * RAD2DEG, 0, 1, 0); rlTranslatef(-cx, 0, -cz);
            DrawBoundingBox((BoundingBox){mn, mx}, ok ? (Color){111, 214, 208, 255} : (Color){200, 50, 40, 255});
            DrawBoundingBox((BoundingBox){Vector3Add(mn, V3(0.02f, 0.02f, 0.02f)), Vector3Subtract(mx, V3(0.02f, 0.02f, 0.02f))}, ok ? (Color){111, 214, 208, 255} : (Color){200, 50, 40, 255});
            rlDrawRenderBatchActive(); rlPopMatrix(); }
        if ((state == ST_PLAY || state == ST_PAUSE) && !getenv("KIRI_NOHUD")) drawViewmodel2(cam.position, aim);
        EndMode3D();
        EndTextureMode();
        rayOut = false;
        if (rtDepth && rt2.id && gs.godrays && gameActive && !getenv("KIRI_NORAYS")) {   // sun rays (and faint moon rays): from where the sun is, through the open sky in view
            float str; Vector3 sc, sd = sunDirAt(pl.tod, &str, &sc);
            Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position)); float facing = Vector3DotProduct(fwd, sd);
            float under = (cam.position.y < -40 || inBore(cam.position.x, cam.position.z, cam.position.y)) ? 0 : 1;
            float k = str * clampf((facing + 0.1f) / 0.5f, 0, 1) * (1 - 0.85f * rainK) * under * (0.75f + 0.5f * wildK(cam.position)) * gs.godrays;
            if (k > 0.01f) {
                Vector2 sp = GetWorldToScreenEx(Vector3Add(cam.position, Vector3Scale(sd, 500)), cam, rtW, rtH);
                Vector2 uv = {sp.x / rtW, 1 - sp.y / rtH}; float asp = (float)rtW / rtH;
                BeginTextureMode(rt2); BeginShaderMode(grSh);
                SetShaderValue(grSh, grLocSun, &uv, SHADER_UNIFORM_VEC2); SetShaderValue(grSh, grLocK, &k, SHADER_UNIFORM_FLOAT); SetShaderValue(grSh, grLocCol, &sc, SHADER_UNIFORM_VEC3); SetShaderValue(grSh, grLocAsp, &asp, SHADER_UNIFORM_FLOAT);
                SetShaderValueTexture(grSh, grLocDepth, rt.depth); { Vector3 skc = V3(fogC.r / 255.0f, fogC.g / 255.0f, fogC.b / 255.0f); SetShaderValue(grSh, grLocSky, &skc, SHADER_UNIFORM_VEC3); }
                DrawTextureRec(rt.texture, (Rectangle){0, 0, (float)rtW, -(float)rtH}, (Vector2){0, 0}, WHITE);
                EndShaderMode(); EndTextureMode(); rayOut = true; } }
        }

        // ---- composite + UI
        Vector2 cross = GetWorldToScreenEx(Vector3Add(cam.position, Vector3Scale(dirOf(pl.tyaw, pl.tpitch), 20)), cam, rtW, rtH);
        cross.x *= sw / rtW; cross.y *= shh / rtH;
        BeginDrawing();
        ClearBackground(BLACK);
        if (backdrop) saBackdrop(t, 0, 0, 0, 1.0f);
        else DrawTexturePro(rayOut ? rt2.texture : rt.texture, (Rectangle){0, 0, (float)rtW, -(float)rtH}, (Rectangle){0, 0, sw, shh}, (Vector2){0, 0}, 0, WHITE);
        static int noHud = -1; if (noHud < 0) noHud = getenv("KIRI_NOHUD") ? 1 : 0;   // clean captures for the website
        if (state == ST_PLAY && !noHud) { { float keepU = aU; if (gs.hudScale < 0.5f || gs.hudScale > 2) gs.hudScale = 1; aU *= gs.hudScale; drawHUD(cross, t); aU = keepU; } drawNameTags(); if (cht.menu) cheatMenu(t); }
        else {
            if (!backdrop) aBackground(state == ST_PAUSE ? 0.75f : 0.85f);
            aCorrupt = gameActive ? pl.stage : 0;
            p3Begin(t);
            if (state == ST_MENU) {
                slotNamesLoad(); if (!gameActive && netMode == NM_OFF) { saveKind = 0; saveSlot = slotLast[0]; }   // Continue: the single-player slot played last
                const char *l[] = {"Continue", "New Game", "Saved Games", "Multiplayer", "Settings", "Controls", "Lore", "Quit"}; bool en[] = {gameActive || saveExists(), netMode == NM_OFF, netMode == NM_OFF,
#ifdef PLATFORM_WEB
                    false,   // browsers cannot open UDP sockets: multiplayer is in the Windows build
#else
                    true,
#endif
                    true, true, true, true};
                int r = menuPanel("Seiry\xC5\xAB - Menu", l, 8, en); if (r >= 2) r = r == 2 ? 100 : r - 1;
                profilePanel();
                if (r == 0) { if (gameActive) { state = ST_PLAY; DisableCursor(); } else pendingLoad = 1; }
                if (r == 1) { if (videoMode) { newGame(); vSetupScene(); vT = 0; state = ST_PLAY; DisableCursor(); }
                    else { int fs = slotFirstFree(0); if (fs) { if (gameActive) saveGame(); gameActive = false; saveKind = 0; saveSlot = fs; state = ST_TRAITS; } else { say("Every save slot is in use: delete one to start a new game."); savesKind = 0; state = ST_SAVES; } } }   // 0.9.14: a new game goes in a free slot
                if (r == 100) { savesKind = 0; savesConfirm = savesRename = -1; state = ST_SAVES; }
                if (r == 2) state = ST_MP;
                if (r == 3) { settingsBack = ST_MENU; state = ST_SETTINGS; }
                if (r == 4) { settingsBack = ST_MENU; state = ST_CONTROLS; }
                if (r == 5) state = ST_LORE;
                if (r == 6) { quitReq = true; }
            } else if (state == ST_PAUSE) {
                const char *l[] = {"Resume", "Settings", "Controls", "Main Menu"};
                int r = menuPanel("Paused", l, 4, NULL);
                profilePanel();
                if (r == 0 || (escP() && frame != pauseFrame)) { state = ST_PLAY; DisableCursor(); }
                if (r == 1) { settingsBack = ST_PAUSE; state = ST_SETTINGS; }
                if (r == 2) { settingsBack = ST_PAUSE; state = ST_CONTROLS; }
                if (r == 3) { saveGame(); if (netMode != NM_OFF) { netStop("Left the game."); gameActive = false; } state = ST_MENU; }
            } else if (state == ST_LORE) { lorePanel(); if (escP()) state = ST_MENU; }
            else if (state == ST_MP) mpPanel();
            else if (state == ST_SAVES) { savesPanel(); if (state == ST_SAVES && escP() && savesRename < 0) state = savesKind ? ST_MP : ST_MENU; }
            else if (state == ST_TRAITS) traitsPanel();
            else if (state == ST_SETTINGS) { settingsPanel(); if (state == ST_SETTINGS && escP()) state = settingsBack; }
            else if (state == ST_CONTROLS) { bool wasCap = capA >= 0; controlsPanel(); if (state == ST_CONTROLS && !wasCap && capA < 0 && escP()) { keysSave(); state = settingsBack; } }
            else if (state == ST_DEAD || state == ST_WIN) {
                bool win = state == ST_WIN;
                if (selfShot && !win) DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), BLACK);   // it ends on black
                Rectangle tp = p3Panel(0, 0, 15, 600, 110, false);
                aGlow(win ? "SURVIVED" : pl.turned ? "TURNED" : "YOU DIED", tp.width / 2, 14 * aU, 64, win ? C_CYAN : C_RED);
                p3End(0);
                Rectangle p = p3Panel(1, 0, -5, 400, 270, true);
                float sw = p.width; (void)sw;
                aWindow(p, win ? "Run complete" : "Run over");
                char b[96];
                snprintf(b, sizeof b, "Survived  %02d:%02d", (int)pl.time / 60, (int)pl.time % 60); aTextC(b, sw / 2, p.y + 56 * aU, 20, C_BONE, false);
                snprintf(b, sizeof b, "Creatures put down  %d", pl.kills); aTextC(b, sw / 2, p.y + 88 * aU, 20, C_BONE, false);
                if (netMode != NM_OFF && !win) { if (aButton((Rectangle){sw / 2 - 140 * aU, p.y + 134 * aU, 280 * aU, 46 * aU}, "Respawn", true)) { resetPlayer(); pl.pos = V3(SPAWN_X, SIDEH + 0.1f, SPAWN_Z); state = ST_PLAY; DisableCursor(); } }
                else if (aButton((Rectangle){sw / 2 - 140 * aU, p.y + 134 * aU, 280 * aU, 46 * aU}, "New Game", true)) state = ST_TRAITS;
                if (aButton((Rectangle){sw / 2 - 140 * aU, p.y + 194 * aU, 280 * aU, 46 * aU}, "Main Menu", true)) { if (netMode != NM_OFF) { netStop("Left the game."); gameActive = false; } state = ST_MENU; }
                p3End(1);
            }
            p3Render(aCorrupt);
        }
        if (videoMode && state != ST_PLAY) aDrawCursor();
        if (gs.showFps) { const char *ft = TextFormat("%d FPS", GetFPS()); int fw = MeasureText(ft, 20); DrawRectangle(GetScreenWidth() - fw - 18, 6, fw + 12, 26, (Color){0, 0, 0, 140}); DrawText(ft, GetScreenWidth() - fw - 12, 9, 20, (Color){111, 214, 208, 255}); }
        EndDrawing();
        if (quitReq) break;
        if (videoMode) videoCapture(frame);
        if (shotMode) {
            if (frame == 30) TakeScreenshot("shot_menu.png");
            if (frame == 75) TakeScreenshot("shot_play.png");
            if (frame == 76) { pl.swingT = 0; pl.weapon = 0; state = ST_SETTINGS; settingsBack = ST_MENU; }
            if (frame == 80) TakeScreenshot("shot_settings.png");
            if (frame == 81) { state = ST_PLAY; pl.pos = V3(phonePos.x - 4, 1.05f, phonePos.z); pl.tyaw = pl.yaw = PI / 2; pl.tpitch = pl.pitch = 0; pl.build = true; }
            if (frame == 110) TakeScreenshot("shot_station.png");
            if (frame == 111) { pl.build = false; for (int i = 0; i < nScreen; i++) if (!screens[i].kiosk && screens[i].light >= 0 && lights[screens[i].light].mode == 0) { Screen *sc = &screens[i]; Vector3 o = V3(sinf(sc->ang), 0, cosf(sc->ang));
                pl.pos = Vector3Add(V3(sc->c.x, 0, sc->c.z), Vector3Scale(o, 11)); pl.pos.y = groundAt(V3(pl.pos.x, 3, pl.pos.z), 0.3f, 3); pl.tyaw = pl.yaw = sc->ang + PI; pl.tpitch = pl.pitch = 0.32f; invAdd(IT_REVOLVER, 1); { for (int q = 0; q < invNSlots(); q++) if (pl.sl[q].t == IT_REVOLVER) equipFromSlot(q); } pl.mag = 3; break; } }
            if (frame == 140) TakeScreenshot("shot_screen.png");
            if (frame == 150) updateBroadcast(20.0f);
            if (frame == 120 || frame == 150) { Image im = LoadImageFromTexture(scrRT.texture); ImageFlipVertical(&im); ImageResizeNN(&im, 480, 288); ExportImage(im, frame == 120 ? "feed_a.png" : "feed_b.png"); UnloadImage(im); }
            if (frame == 141) { for (int i = 0; i < nWard; i++) if (wards[i].kind == 2) { pl.pos = V3(wards[i].pos.x, SIDEH, wards[i].pos.z + 6); pl.tyaw = pl.yaw = PI; pl.tpitch = pl.pitch = 0.1f; break; } }
            if (frame == 160) TakeScreenshot("shot_shrine.png");
            if (frame == 161) { pl.pos = V3(ROADW + PITCH * 2 + 3, 0, ROADW / 2); pl.tyaw = pl.yaw = PI / 2; pl.tpitch = pl.pitch = 0;
                for (int i = 0; i < nCr; i++) crs[i].on = false;
                spawnCreatureT(pl.pos, 0.01f, 0.02f, false, 4); crs[0].pos = V3(pl.pos.x + 3.2f, 0.3f, pl.pos.z); crs[0].yaw = -PI / 2;
                spawnCreatureT(pl.pos, 0.01f, 0.02f, false, 1); crs[1].pos = V3(pl.pos.x + 6, 0, pl.pos.z + 2); crs[1].yaw = -PI / 2;
                spawnCreatureT(pl.pos, 0.01f, 0.02f, false, 3); crs[2].pos = V3(pl.pos.x + 4, 0, pl.pos.z - 1.8f); crs[2].yaw = -PI / 2; }
            if (frame == 163) { for (int i = 0; i < 3; i++) { crs[i].state = CS_WANDER; crs[i].spd = 0; } }
            if (frame == 175) TakeScreenshot("shot_creatures.png");
            if (frame == 176) state = ST_LORE;
            if (frame == 180) TakeScreenshot("shot_lore.png");
            if (frame == 181) { state = ST_PLAY; pl.stage = 3; pl.corrupt = 80; pl.sanity = 8; pl.hp = 24; }
            if (frame == 188) TakeScreenshot("shot_insane.png");
            if (frame == 189) { state = ST_PAUSE; }
            if (frame == 192) TakeScreenshot("shot_pause.png");
            if (frame == 194) { state = ST_PLAY; pl.stage = 0; pl.corrupt = 0; pl.sanity = 70; pl.hp = 80; pl.hurtT = 0;
                for (int i = 0; i < nCr; i++) crs[i].on = false;
                for (int i = 0; i < nCont; i++) if (conts[i].on && conts[i].kind == CK_WARDROBE) { Cont *c = &conts[i]; pl.pos = Vector3Add(c->pos, V3(sinf(c->yaw) * 1.2f, 0, cosf(c->yaw) * 1.2f));
                    pl.tyaw = pl.yaw = c->yaw + PI; pl.tpitch = pl.pitch = -0.2f; lootFill(c); slotsAdd(c->s, CSLOTS, IT_HIKEPACK, 1); slotsAdd(c->s, CSLOTS, IT_CROWBAR, 1); openInventory(i); break; } }
            if (frame == 198) TakeScreenshot("shot_inv.png");
            if (frame == 195) { for (int i = 0; i < nCont; i++) if (conts[i].on && conts[i].kind != CK_PILE) { Cont *c = &conts[i]; pl.pos = Vector3Add(c->pos, V3(sinf(c->yaw) * 1.2f, 0, cosf(c->yaw) * 1.2f)); pl.vy = 0; lootFill(c); openInventory(i); break; } }
            if (frame == 196) SetMousePosition(1180, 330);
            if (frame == 197) TakeScreenshot("shot_inv_hover.png");
            if (frame == 199) { pl.invOpen = false; pl.openC = -1;
                for (int i = 0; i < nStair; i++) if (stairs[i].top.y > 5 && stairs[i].top.y < 8) { pl.pos = stairs[i].top; Vector3 d = Vector3Subtract(stairs[i].top, stairs[i].bot); pl.tyaw = pl.yaw = atan2f(-d.x, -d.z); pl.tpitch = pl.pitch = -0.35f; pl.vy = 0; break; } }
            if (frame == 205) TakeScreenshot("shot_floor.png");
            if (frame == 206) { pl.pos = V3(subX0 + 30, SUBY + 0.9f, TUN_Z1 - 1.7f); pl.tyaw = pl.yaw = PI / 2 + 0.25f; pl.tpitch = pl.pitch = 0; pl.flash = true; pl.batt = 100; spawnUnderground(); }
            if (frame == 212) TakeScreenshot("shot_subway.png");
            if (frame == 213) { for (int i = 0; i < nCr; i++) crs[i].on = false; pl.pos = V3(-70, 0, CITY / 2); pl.pos.y = terrainH(pl.pos.x, pl.pos.z); pl.tyaw = pl.yaw = -PI / 2 - 0.4f; pl.tpitch = pl.pitch = 0.05f; }
            if (frame == 220) TakeScreenshot("shot_wild.png");
            if (frame == 221) { pl.pos = V3(-8, 0, CITY / 2 + 3); pl.tyaw = pl.yaw = PI / 2; }
            if (frame == 226) TakeScreenshot("shot_edge.png");
            if (frame == 227) {   // walk up a flight of stairs with simulated input
                vin.on = true; memset(vin.down, 0, sizeof vin.down);
                for (int i = 0; i < nStair; i++) if (stairs[i].bot.y < 1 && stairs[i].bot.y > 0 && stairs[i].top.y > 1.5f && stairs[i].top.y < 2.2f) { stTest = i; Vector3 d_ = Vector3Subtract(stairs[i].top, stairs[i].bot); if (fabsf(d_.x) > 0.5f && fabsf(d_.z) > 0.5f) break; }   // prefer a turned building
                if (stTest >= 0) { Vector3 d_ = Vector3Subtract(stairs[stTest].top, stairs[stTest].bot); TraceLog(LOG_INFO, "STAIRTEST stair dir %.2f %.2f (turned building: %s)", d_.x, d_.z, fabsf(d_.x) > 0.5f && fabsf(d_.z) > 0.5f ? "yes" : "no"); }
                if (stTest >= 0) { Stair *s = &stairs[stTest]; pl.pos = s->bot; Vector3 d = Vector3Subtract(s->top, s->bot); pl.tyaw = pl.yaw = atan2f(d.x, d.z); pl.tpitch = pl.pitch = 0; pl.vy = 0; pl.hp = 100; vin.down[KEY_W] = 1; }
            }
            if (frame > 228 && frame < 300 && frame % 8 == 0 && stTest >= 0) TraceLog(LOG_INFO, "STAIRDBG f%d pos %.1f %.1f %.1f ground %.2f base %.2f land %d", frame, pl.pos.x, pl.pos.y, pl.pos.z, groundAt(pl.pos, 0.3f, 0.42f), baseGroundY(pl.pos.x, pl.pos.z, pl.pos.y), cityLand(pl.pos.x, pl.pos.z));
            if (frame == 300) { if (stTest >= 0) TraceLog(LOG_INFO, "STAIRTEST: start %.2f top %.2f reached y %.2f", stairs[stTest].bot.y, stairs[stTest].top.y, pl.pos.y); TakeScreenshot("shot_upstairs.png"); vin.on = false; }
            if (frame == 301 && stTest >= 0) { vin.on = false; Stair *s = &stairs[stTest]; pl.pos = Vector3Add(s->top, Vector3Scale(Vector3Normalize(V3(s->top.x - s->bot.x, 0, s->top.z - s->bot.z)), 0.6f));
                Vector3 d = Vector3Subtract(s->bot, s->top); pl.tyaw = pl.yaw = atan2f(d.x, d.z); pl.tpitch = pl.pitch = -0.55f; pl.flash = true; pl.batt = 100; pl.vy = 0; }
            if (frame == 306) TakeScreenshot("shot_stairs_down.png");
            if (frame == 307) { vin.on = true; memset(vin.pressed, 0, sizeof vin.pressed); vin.pressed[KEY_ESCAPE] = 1; }
            if (frame == 308) { memset(vin.pressed, 0, sizeof vin.pressed); }
            if (frame == 310) { TraceLog(LOG_INFO, "ESCTEST: state after Esc = %s", state == ST_PAUSE ? "PAUSE (menu open)" : "PLAY (closed again)"); vin.on = false; state = ST_PLAY; }
            if (frame == 311) { pl.pos = V3(ROADW / 2, 0, ROADW + 20); pl.tyaw = pl.yaw = 0; pl.tpitch = pl.pitch = 0; for (int i = 0; i < nCr; i++) crs[i].on = false;
                int s2 = spawnAt(V3(ROADW / 2, 0, ROADW + 21.6f), 0, false); if (s2 >= 0) { crs[s2].yaw = PI; } }
            if (frame == 316) { for (int i = 0; i < nCr; i++) if (crs[i].on) { impactFX(&crs[i], 0.9f, false, V3(0, 0, 1)); break; } }
            if (frame == 317) TakeScreenshot("shot_hit.png");
            if (frame == 318) {   // second flight (switchback) from floor 1 to floor 2
                stTest = -1; for (int i = 0; i < nStair; i++) if (stairs[i].bot.y > 1.5f && stairs[i].bot.y < 2.2f && stairs[i].top.y > 3 && stairs[i].top.y < 4) { stTest = i; break; }   // 0.9.8: the second half flight, half landing to floor 1
                if (stTest >= 0) { vin.on = true; memset(vin.down, 0, sizeof vin.down); memset(vin.pressed, 0, sizeof vin.pressed); Stair *s = &stairs[stTest]; pl.pos = s->bot; Vector3 d = Vector3Subtract(s->top, s->bot); pl.tyaw = pl.yaw = atan2f(d.x, d.z); pl.tpitch = pl.pitch = 0; vin.down[KEY_W] = 1; }
            }
            if (frame == 390) { if (stTest >= 0) TraceLog(LOG_INFO, "STAIRTEST2: start %.2f top %.2f reached y %.2f", stairs[stTest].bot.y, stairs[stTest].top.y, pl.pos.y); else TraceLog(LOG_INFO, "STAIRTEST2: no second flight found"); vin.on = false; }
            if (frame == 391) { if (stTest >= 0) { Stair *s = &stairs[stTest]; pl.pos = Vector3Add(s->bot, V3(0, 0, 0)); Vector3 d = Vector3Subtract(s->bot, s->top); pl.tyaw = pl.yaw = atan2f(-d.x, -d.z) + 2.3f; pl.tpitch = pl.pitch = -0.25f; } }
            if (frame == 396) TakeScreenshot("shot_switchback.png");
            if (frame == 397) { vin.on = false; for (int i = 0; i < nCr; i++) crs[i].on = false; pl.pos = V3(ROADW / 2, 0, ROADW + 20); pl.tyaw = pl.yaw = 0; pl.tpitch = pl.pitch = 0; pl.flash = true; pl.batt = 100;
                int a1 = spawnAt(V3(ROADW / 2 - 0.9f, 0, ROADW + 23), 4, false), a2 = spawnAt(V3(ROADW / 2 + 0.9f, 0, ROADW + 23), 6, false);
                if (a1 >= 0) { crs[a1].yaw = PI; crs[a1].stun = 99; } if (a2 >= 0) { crs[a2].yaw = PI; crs[a2].stun = 99; } }
            if (frame == 399) for (int i = 0; i < nCr; i++) if (crs[i].on) TraceLog(LOG_INFO, "CMPTEST: type %d at %.1f %.1f %.1f", crs[i].type, crs[i].pos.x, crs[i].pos.y, crs[i].pos.z);
            if (frame == 398) TakeScreenshot("shot_svs_a.png");
            if (frame == 400) { TakeScreenshot("shot_spirit_vs_screamer.png"); for (int i = 0; i < nCr; i++) if (crs[i].on) { Vector2 s = GetWorldToScreen(crCenter(&crs[i]), cam); TraceLog(LOG_INFO, "CMPTEST screen type %d -> %.0f %.0f (cam %.1f %.1f %.1f -> %.1f %.1f %.1f)", crs[i].type, s.x, s.y, cam.position.x, cam.position.y, cam.position.z, cam.target.x, cam.target.y, cam.target.z); } }
            if (frame == 401) { int sp = -1; for (int i = 0; i < nCr; i++) { if (crs[i].on && crs[i].type == 6) crs[i].on = false; if (crs[i].on && crs[i].type == 4) sp = i; }
                if (sp >= 0) { pl.pos = V3(crs[sp].pos.x, 0, crs[sp].pos.z - 1.3f); Vector3 eye = V3(pl.pos.x, pl.pos.y + 1.6f, pl.pos.z);
                    Vector3 aim = Vector3Normalize(Vector3Subtract(crCenter(&crs[sp]), eye));
                    msg[0] = 0; meleeHit(eye, aim); TraceLog(LOG_INFO, "MELEETEST spirit only: '%s'", msg);
                    int s3 = spawnAt(V3(crs[sp].pos.x + 0.25f, 0, crs[sp].pos.z - 0.4f), 6, false); if (s3 >= 0) { crs[s3].stun = 99; crs[s3].pos.y = 0; }
                    msg[0] = 0; meleeHit(eye, aim); TraceLog(LOG_INFO, "MELEETEST spirit+screamer: '%s' screamer hurt=%.2f", msg, s3 >= 0 ? crs[s3].hurt : -1.0f); }
                else TraceLog(LOG_INFO, "MELEETEST: no spirit"); }
            static int spT = -1;
            if (frame == 402) { for (int i = 0; i < nCr; i++) crs[i].on = false; pl.wounds = 0; pl.hp = 100; pl.pos = V3(ROADW / 2, 0, ROADW + 20);
                spT = spawnAt(V3(ROADW / 2, 0, ROADW + 28), 4, true); if (spT >= 0) { crs[spT].state = CS_CHASE; crs[spT].chaseT = 38; } }
            if (frame > 402) { pl.wounds = 0; pl.hp = 100; pl.food = pl.water = 100; pl.infect = 0; } if (frame > 402 && frame < 760 && frame % 30 == 0 && spT >= 0) { Cr *c = &crs[spT]; TraceLog(LOG_INFO, "SPIRITTEST f%d on=%d state=%d chaseT=%.1f calm=%.1f dist=%.1f t=%.1f", frame, c->on, c->state, c->chaseT, c->calm, Vector3Distance(c->pos, pl.pos), GetTime()); if (!c->on) spT = -1; }
            if (frame == 760) { spT = -1; for (int i = 0; i < nCr; i++) crs[i].on = false; pl.hp = 100; pl.wounds = 0; pl.sick = 0; pl.infect = 0; invReset(); pl.tod = 12; pl.sleeping = false;
                // crafting
                invAdd(IT_RAG, 3); craft(0); TraceLog(LOG_INFO, "T_CRAFT bandage: %d (rags left %d)", invCount(IT_BANDAGE), invCount(IT_RAG));
                // water: stand at a rain barrel, fill a bottle
                int wi = -1; for (int i = 0; i < nWs; i++) if (wsrc[i].kind == 0) { wi = i; break; }
                if (wi >= 0) { pl.pos = V3(wsrc[wi].pos.x - 1.0f, wsrc[wi].pos.y, wsrc[wi].pos.z); pl.yaw = pl.tyaw = PI / 2; pl.pitch = pl.tpitch = 0;
                    invAdd(IT_BOTTLE, 2); Vector3 e = Vector3Add(pl.pos, V3(0, 1.6f, 0)), a = dirOf(pl.tyaw, pl.tpitch);
                    prompt[0] = 0; bool hp = survPrompt(e, a, false); TraceLog(LOG_INFO, "T_WATER prompt(%d): '%s'", hp, prompt);
                    survPrompt(e, a, true); TraceLog(LOG_INFO, "T_WATER filled: unboiled %d, bottles %d", invCount(IT_DIRTYWATER), invCount(IT_BOTTLE)); }
                else TraceLog(LOG_INFO, "T_WATER: no rain barrel");
                pl.nearFire = true; craft(2); pl.nearFire = false; TraceLog(LOG_INFO, "T_BOIL: water %d, unboiled %d", invCount(IT_WATER), invCount(IT_DIRTYWATER));
                consumeItem(IT_WATER); TraceLog(LOG_INFO, "T_DRINK: bottles back %d", invCount(IT_BOTTLE));
                // wear + break, repair
                pl.hands = (Slot){IT_AXE, 1, 996}; weaponWear(1); TraceLog(LOG_INFO, "T_WEAR axe at 990 + hit -> hands %d", pl.hands.t);
                pl.hands = (Slot){IT_PIPE, 1, 800}; invAdd(IT_HAMMER, 1); invAdd(IT_SCRAP, 1); invAdd(IT_NAILS, 4); craft(6); TraceLog(LOG_INFO, "T_REPAIR pipe 800 -> %d", pl.hands.w);
                // fracture + splint
                breakLeg("test"); invAdd(IT_SPLINT, 1); consumeItem(IT_SPLINT); TraceLog(LOG_INFO, "T_FRACTURE after splint: %d", pl.fracture); pl.fracT = 11.98f;
                getSick(50, "test"); TraceLog(LOG_INFO, "T_SICK start %.1f", pl.sick);
                // garden + spikes
                Vector3 gp = Vector3Add(pl.pos, V3(-1.5f, 0, 0));
                int gi = nBuild++; builds[gi] = (Build){V3(gp.x - 0.9f, gp.y, gp.z - 0.5f), V3(gp.x + 0.9f, gp.y + 0.3f, gp.z + 0.5f), -1, BK_GARDEN, 36, 36, true, true, 0, -1};
                int si = nBuild++; Vector3 sp = Vector3Add(pl.pos, V3(-3, 0, 4)); builds[si] = (Build){V3(sp.x - 0.55f, sp.y, sp.z - 0.55f), V3(sp.x + 0.55f, sp.y + 0.25f, sp.z + 0.55f), -1, BK_SPIKES, 6, 6, true, false, 0, -1};
                int vc = spawnAt(V3(sp.x, sp.y, sp.z), 0, false); if (vc >= 0) { crs[vc].stun = 99; TraceLog(LOG_INFO, "T_SPIKES victim hp before %.2f", crs[vc].hp); }
                pl.yaw = pl.tyaw = -PI / 2; Vector3 e = Vector3Add(pl.pos, V3(0, 1.6f, 0)), a = Vector3Normalize(Vector3Subtract(V3(gp.x, gp.y + 0.2f, gp.z), e));
                int d0 = invCount(IT_DAIKON); TraceLog(LOG_INFO, "T_GARDEN facing water %d garden %d (gi %d)", facingWater(a), facingBuild(e, a, 2.4f, BK_GARDEN), gi); survPrompt(e, a, true); TraceLog(LOG_INFO, "T_GARDEN harvest: daikon %d -> %d, replantable %d msg %s", d0, invCount(IT_DAIKON), builds[gi].open, msg);
            }
            if (frame == 800) { for (int i = 0; i < nBuild; i++) if (builds[i].kind == BK_SPIKES) TraceLog(LOG_INFO, "T_SPIKES trap uses left %.0f", builds[i].hp);
                for (int i = 0; i < nCr; i++) if (crs[i].on) TraceLog(LOG_INFO, "T_SPIKES creature %d hp %.2f state %d", crs[i].type, crs[i].hp, crs[i].state);
                TraceLog(LOG_INFO, "T_SICK after 40 frames %.1f, fracture %d, tod %.2f", pl.sick, pl.fracture, pl.tod); }
            if (frame == 805) { for (int i = 0; i < nCr; i++) crs[i].on = false; pl.pos = V3(ROADW / 2, 0, ROADW + 40); pl.yaw = pl.tyaw = 0; pl.pitch = pl.tpitch = 0.05f; pl.tod = 12.5f; }
            if (frame == 812) TakeScreenshot("shot_day.png");
            if (frame == 813) pl.tod = 18.2f;
            if (frame == 818) TakeScreenshot("shot_dusk.png");
            if (frame == 819) { pl.tod = 23; }
            if (frame == 824) TakeScreenshot("shot_nightclock.png");
            if (frame == 825) { // save / load round trip
                gameActive = true; state = ST_PLAY; pl.hp = 100; pl.day = 3; pl.tod = 9.5f; Vector3 p0 = pl.pos; int nb = nBuild, inv = invCount(IT_DAIKON), w0 = pl.hands.w; nMark = 2; marks[0] = (Vector2){100, 100}; marks[1] = (Vector2){40, 200};
                conts[5].searched = true; conts[5].filled = true;
                bool sv = saveGame(); pl.pos = V3(1, 1, 1); pl.day = 1; nMark = 0;
                bool ld = loadGame();
                TraceLog(LOG_INFO, "T_SAVE save %d load %d | pos %.1f,%.1f vs %.1f,%.1f | day %d tod %.1f | builds %d vs %d | daikon %d vs %d | wear %d vs %d | marks %d | cont5 searched %d",
                         sv, ld, pl.pos.x, pl.pos.z, p0.x, p0.z, pl.day, pl.tod, nBuild, nb, invCount(IT_DAIKON), inv, pl.hands.w, w0, nMark, conts[5].searched);
                for (int i = 0; i < nCr; i++) crs[i].on = false; state = ST_PLAY; }
            if (frame == 830) { pl.mapOpen = true; }
            if (frame == 834) TakeScreenshot("shot_map.png");
            if (frame == 835) { pl.mapOpen = false; pl.invOpen = true; pl.openC = -1; invAdd(IT_RAG, 4); invAdd(IT_PLANKS, 2); invAdd(IT_DIRTYWATER, 1); pl.hands = (Slot){IT_BAT, 1, 640}; }
            if (frame == 839) TakeScreenshot("shot_craft.png");
            if (frame == 840) { pl.invOpen = false; state = ST_TRAITS; }
            if (frame == 844) TakeScreenshot("shot_traits.png");
            if (frame == 845) { state = ST_PLAY; pl.sick = 60; pl.infect = 50; pl.fracture = 1; pl.wounds = 1; hintN = 0; prof.hints = 0; showHint(5); }
            if (frame == 850) TakeScreenshot("shot_status.png");
            #define SHOTAT(F, X, Y, Z, YAW, PITCH, NAME) if (frame == (F)) { for (int i_ = 0; i_ < nCr; i_++) crs[i_].on = false; pl.pos = V3(X, Y, Z); pl.tyaw = pl.yaw = (YAW); pl.tpitch = pl.pitch = (PITCH); pl.flash = true; pl.batt = 100; pl.vy = 0; } \
                if (frame == (F) + 6) TakeScreenshot(NAME);
            if (frame == 852) { gameActive = true; pl.hp = 100; pl.mapOpen = false; pl.invOpen = false; pl.sick = 0; pl.infect = 0; pl.fracture = 0; pl.wounds = 0; state = ST_PLAY; pl.tod = 11; hintN = 0; }
            SHOTAT(853, coastP[nCoast / 2].x, 0.2f, coastP[nCoast / 2].z, atan2f(coastP[nCoast / 2 + 4].x - coastP[nCoast / 2].x, coastP[nCoast / 2 + 4].z - coastP[nCoast / 2].z), -0.03f, "shot_coast.png")
            SHOTAT(860, bores[0].px, 0.2f, bores[0].pz + 24, PI, 0.08f, "shot_portal_w.png")
            SHOTAT(867, bores[0].px, 0.0f, bores[0].pz - 20, PI, 0.0f, "shot_tunnel_in.png")
            SHOTAT(874, bores[0].px, 0.0f, bores[0].pz - 70, PI, 0.0f, "shot_collapse.png")
            SHOTAT(881, tougeP[40].x, tougeP[40].y + 0.1f, tougeP[40].z, atan2f(tougeP[46].x - tougeP[40].x, tougeP[46].z - tougeP[40].z), 0.05f, "shot_touge.png")
            SHOTAT(888, HAMLET_X, pads[0].y + 0.1f, HAMLET_Z + 14, PI, -0.05f, "shot_hamlet.png")
            SHOTAT(895, bores[3].px - 9, bores[3].fy, bores[3].pz, PI / 2, 0.0f, "shot_oldtunnel.png")
            { int b_ = streetOfKind(3, 0); const Vector3 *q_ = ST_P(b_); int n_ = ST_N(b_);
              SHOTAT(902, q_[0].x, SIDEH + 0.1f, q_[0].z, atan2f(q_[n_ - 1].x - q_[0].x, q_[n_ - 1].z - q_[0].z), -0.05f, "shot_bridge.png") }
            SHOTAT(909, bores[1].px - 24, 0.2f, bores[1].pz, PI / 2, 0.02f, "shot_portal_se.png")
            { int a_ = streetOfKind(1, 0); const Vector3 *q_ = ST_P(a_); int m_ = ST_N(a_) / 3;
              SHOTAT(1032, q_[m_].x, SIDEH + 0.1f, q_[m_].z, atan2f(q_[m_ + 2].x - q_[m_].x, q_[m_ + 2].z - q_[m_].z), -0.03f, "shot_avenue.png") }
            { int t_ = streetOfKind(2, 0); const Vector3 *q_ = ST_P(t_); int n_ = ST_N(t_);
              SHOTAT(1040, q_[0].x, SIDEH + 0.1f, q_[0].z, atan2f(q_[n_ - 1].x - q_[0].x, q_[n_ - 1].z - q_[0].z), -0.05f, "shot_stairs.png") }
            { Vector3 w_ = seaSidePt(nCoast / 2, 30); Vector3 c_ = coastP[nCoast / 2 + 3]; Vector3 e_ = V3(c_.x + (w_.x - coastP[nCoast / 2].x) * 0.1f, SIDEH + 0.1f, c_.z + (w_.z - coastP[nCoast / 2].z) * 0.1f);
              SHOTAT(1056, e_.x, e_.y, e_.z, atan2f(w_.x - c_.x, w_.z - c_.z) - 0.6f, -0.35f, "shot_seawall.png") if (frame > 1056 && frame < 1062) pl.flash = false; }
            SHOTAT(1048, (float)SPAWN_X, 0.2f, (float)SPAWN_Z, 0.6f, 0.0f, "shot_spawn.png")
            if (frame == 916) { pl.tod = 21; pl.mapOpen = true; }
            if (frame == 921) TakeScreenshot("shot_map2.png");
            if (frame == 922) { pl.mapOpen = false;
                Vector3 a = V3(bores[0].px, 0.3f, bores[0].pz - 30); float g1 = groundAt(a, 0.3f, 0.42f);
                Vector3 b = V3(bores[0].px, terrainH(bores[0].px, bores[0].pz - 30) + 0.3f, bores[0].pz - 30); float g2 = groundAt(b, 0.3f, 0.42f);
                Vector3 sp = seaSidePt(nCoast / 2, 40); float d0 = terrainH(sp.x, sp.z); resolve(&sp, 0.3f, 1.7f, 0.42f);
                TraceLog(LOG_INFO, "T_GROUND in tunnel %.2f (floor 0) | on hill above %.2f (terrain %.2f) | sea push: depth %.2f -> pos %.1f,%.1f terrain %.2f | land(spawn)=%d land(after push)=%d",
                         g1, g2, terrainH(bores[0].px, bores[0].pz - 30), d0, sp.x, sp.z, terrainH(sp.x, sp.z), cityLand(SPAWN_X, SPAWN_Z), cityLand(sp.x, sp.z));
                { int ci_ = nCoast / 2; Vector2 nn_ = pnorm(coastP, nCoast, ci_); char buf_[600] = ""; for (int d_ = -10; d_ <= 24; d_ += 2) { float x_ = coastP[ci_].x + nn_.x * d_, z_ = coastP[ci_].z + nn_.y * d_; char t_[40]; snprintf(t_, 40, " %d:%.1f/%.1f%s", d_, terrainH(x_, z_), coastSigned(x_, z_), cityLand(x_, z_) ? "L" : ""); strcat(buf_, t_); } TraceLog(LOG_INFO, "T_COASTPROF%s", buf_); }
                for (int b2 = 0; b2 < nBore; b2++) { Bore *bb = &bores[b2]; Vector3 mid = boreAt(bb, bb->len / 2, 0, 0); TraceLog(LOG_INFO, "T_BORE %d floor %.1f terrain above mid %.1f (ceiling %.1f)", b2, bb->fy, terrainH(mid.x, mid.z), bb->fy + bb->h + 0.5f); } }
            if (frame == 924) {   // a lit shop sign, head-on, at night
                pl.tod = 21; int best = -1;
                for (int i = 0; i < nSign; i++) if (!signs[i].plate && !signs[i].f && signs[i].tex == T_SIGNH && signs[i].text < JP_NSHOP + 1) { best = i; if (signs[i].text == SGN_KONBINI) break; }
                if (best >= 0) { Sign *s = &signs[best]; Vector3 c = xfP(s->f, Vector3Scale(Vector3Add(s->mn, s->mx), 0.5f)); float yw[4] = {0, -PI / 2, PI, PI / 2}; Vector3 off[4] = {V3(0, 0, -7), V3(7, 0, 0), V3(0, 0, 7), V3(-7, 0, 0)};
                    pl.pos = V3(c.x + off[s->face & 3].x, 0.05f, c.z + off[s->face & 3].z); pl.tyaw = pl.yaw = yw[s->face & 3]; pl.tpitch = pl.pitch = atan2f(c.y - 1.6f, 7); pl.vy = 0;
                    TraceLog(LOG_INFO, "T_SIGN text %d face %d at %.1f %.1f %.1f", s->text, s->face, c.x, c.y, c.z); }
                for (int i = 0; i < nCr; i++) crs[i].on = false; }
            if (frame == 930) TakeScreenshot("shot_sign.png");
            if (frame == 931) { pl.tod = 12; pl.tpitch = pl.pitch = -0.1f; pl.hands = (Slot){IT_KATANA, 1, 0}; animPlay(ANIM_INSPECT); }
            for (int q = 0; q < 4; q++) { if (frame == 932 + q * 7) { animId = ANIM_INSPECT; animT = animDur * (0.12f + 0.24f * q); } if (frame == 934 + q * 7) { char nm[40]; snprintf(nm, sizeof nm, "shot_inspect%d.png", q); TakeScreenshot(nm); } }
            if (frame == 963) { animId = ANIM_NONE; forceGuard = true; }
            if (frame == 972) TakeScreenshot("shot_guard.png");
            if (frame == 973) { forceGuard = false; pl.hands = (Slot){-1, 0, 0}; animUse(ANIM_EAT, IT_FOOD); }
            if (frame == 980) animT = animDur * 0.45f;
            if (frame == 982) TakeScreenshot("shot_eat.png");
            if (frame == 990) { animId = ANIM_NONE; pl.watchKind = 2; pl.watchT = 7; }
            if (frame == 1004) { TakeScreenshot("shot_manga.png"); Image mi = LoadImageFromTexture(mangaRT.texture); ExportImage(mi, "dbg_manga.png"); UnloadImage(mi); }
            if (frame == 1012) { pl.watchT = 0; pl.watchKind = 0; pl.hands = (Slot){IT_REVOLVER, 1, 0}; pl.mag = 3; animPlay(ANIM_RELOAD); }
            if (frame == 1018) animT = animDur * 0.4f;
            if (frame == 1020) TakeScreenshot("shot_reload.png");
            {   int kinds[5] = {0, 1, 2, 3, 6}; const char *nm[5] = {"shot_int_house.png", "shot_int_apt.png", "shot_int_shop.png", "shot_int_konbini.png", "shot_int_office.png"};
                for (int q = 0; q < 5; q++) { int F = 1062 + q * 7;
                    if (frame == F) { for (int i = 0; i < nCr; i++) crs[i].on = false; pl.tod = 12; pl.flash = true; pl.batt = 100;
                        for (int i = 0; i < nCont; i++) { Cont *c = &conts[i]; if (!c->on || c->region != kinds[q] || c->pos.y > 1 || !(c->kind == CK_FRIDGE || c->kind == CK_DESK || c->kind == CK_SHELF)) continue;
                            Vector3 p = Vector3Add(c->pos, V3(sinf(c->yaw) * 3.0f, 0, cosf(c->yaw) * 3.0f)); if (!pointFree(p.x, p.z, 0.3f, c->pos.y + 0.05f)) continue;
                            pl.pos = p; pl.tyaw = pl.yaw = c->yaw + PI + 0.35f; pl.tpitch = pl.pitch = -0.25f; pl.vy = 0; break; } }
                    if (frame == F + 5) TakeScreenshot(nm[q]); } }
            if (frame == 1100) { pl.pos = V3(SPAWN_X, 0, SPAWN_Z); pl.tyaw = pl.yaw = 0.6f; pl.tpitch = pl.pitch = 0; pl.hands = (Slot){IT_KATANA, 1, 0}; animId = ANIM_NONE; pl.flash = false; pl.blocking = false; forceGuard = false; }
            if (frame == 1106) TakeScreenshot("shot_katana_idle.png");
            if (frame == 1107) { pl.hands = (Slot){IT_BAT, 1, 0}; }
            if (frame == 1112) TakeScreenshot("shot_bat_idle.png");
            if (frame == 1113) { pl.hands = (Slot){IT_KATANA, 1, 0}; pl.flash = true; }
            if (frame == 1118) TakeScreenshot("shot_katana_phone.png");
            for (int q = 0; q < 3; q++) { int F = 1121 + q * 7, i = nCoast * (q + 1) / 4; Vector2 nn = pnorm(coastP, nCoast, i);
                if (frame == F) { for (int c2 = 0; c2 < nCr; c2++) crs[c2].on = false; pl.tod = 12; pl.flash = false; pl.hands = (Slot){-1, 0, 0};
                    pl.pos = V3(coastP[i].x + nn.x * 2.5f, 0.1f, coastP[i].z + nn.y * 2.5f); pl.tyaw = pl.yaw = atan2f(-nn.x, -nn.y) + 0.7f; pl.tpitch = pl.pitch = 0.02f; pl.vy = 0; }
                if (frame == F + 5) { char nm[40]; snprintf(nm, sizeof nm, "shot_coastfront%d.png", q); TakeScreenshot(nm); } }
            if (frame == 1143) { pl.mapOpen = true; pl.tod = 12; }
            if (frame == 1149) TakeScreenshot("shot_map3.png");
            {   // weapon animation stills: each held at a fixed point of its curve
                struct { int it, anim; float sw, at; const char *nm; } W[] = {
                    {IT_KATANA, -1, 0.18f, 0, "shot_w_katana_windup.png"}, {IT_KATANA, -1, 0.40f, 0, "shot_w_katana_cut.png"}, {IT_KATANA, ANIM_EQUIP, 0, 0.35f, "shot_w_katana_draw.png"},
                    {IT_KATANA, ANIM_FLOURISH, 0, 0.2f, "shot_w_katana_chiburi.png"}, {IT_BAT, -1, 0.22f, 0, "shot_w_bat_windup.png"}, {IT_BAT, -1, 0.42f, 0, "shot_w_bat_sweep.png"},
                    {IT_AXE, -1, 0.25f, 0, "shot_w_axe_raise.png"}, {IT_AXE, -1, 0.42f, 0, "shot_w_axe_chop.png"}, {IT_KNIFE, -1, 0.45f, 0, "shot_w_knife_stab.png"}};
                for (int q = 0; q < 9; q++) { int F = 1151 + q * 4;
                    if (frame == F) { pl.mapOpen = false; pl.pos = V3(SPAWN_X, 0, SPAWN_Z); pl.tyaw = pl.yaw = 0.6f; pl.tpitch = pl.pitch = 0; pl.flash = false; pl.hands = (Slot){(short)W[q].it, 1, 0}; animId = ANIM_NONE; }
                    if (frame == F + 2) { if (W[q].anim >= 0) { animPlay(W[q].anim); animT = animDur * W[q].at; pl.swingT = 0; } else { animId = ANIM_NONE; pl.swingDur = meleeCd(); pl.swingT = pl.swingDur * (1 - W[q].sw); } }
                    if (frame == F + 3) TakeScreenshot(W[q].nm); } }
            if (frame == 1160) { pl.hands = (Slot){IT_REVOLVER, 1, 50}; pl.mag = 2; cht.on[CH_GOD] = cht.on[CH_AMMO] = cht.on[CH_WEAR] = cht.on[CH_NEEDS] = true; pl.food = 10; hurtPlayer(60, 1); }
            if (frame == 1163) { TraceLog(LOG_INFO, "T_CHEAT avail %d mod '%s' key %d | god hp %.0f wounds %d | ammo %d | wear %d | food %.0f", cht.avail, cht.mod, cht.key, pl.hp, pl.wounds, pl.mag, pl.hands.w, pl.food);
                cht.on[CH_NOCLIP] = true; vin.on = true; memset(vin.down, 0, sizeof vin.down); vin.down[KEY_SPACE] = true; cht.menu = false; }
            if (frame == 1164) cht.on[CH_NOCLIP] = true;
            if (frame == 1170) { TraceLog(LOG_INFO, "T_CHEAT noclip y after 6 frames rising: %.2f", pl.pos.y); vin.down[KEY_SPACE] = false; vin.on = false; cht.on[CH_NOCLIP] = false; cht.menu = true; EnableCursor(); }
            if (frame == 1175) TakeScreenshot("shot_cheats.png");
            if (frame == 1176) { cht.menu = false; for (int i = 0; i < CH_N; i++) cht.on[i] = false; }
            static int wtS = -1; static float wtSide = 0;
            if (frame == 1204) {   // walk into the wall of a turned building: the player must stay on his side of it
                wtS = -1; for (int i = 0; i < nSol; i++) { Solid *s = &sol[i]; Vector3 sz = Vector3Subtract(s->mx, s->mn); if (!s->f || s->off || s->mn.y > 0.3f || sz.y < 2.5f || !(sz.x < 0.35f && sz.z > 3.0f)) continue;
                    if (fabsf(xfs[s->f].s) < 0.3f) continue; wtS = i; break; }
                if (wtS >= 0) { Solid *s = &sol[wtS]; Vector3 c = Vector3Scale(Vector3Add(s->mn, s->mx), 0.5f); Vector3 L = V3(s->mn.x - 0.7f, SIDEH, c.z); Vector3 W = xfP(s->f, L); Vector3 dir = xfD(s->f, V3(1, 0, 0));
                    pl.pos = W; pl.vy = 0; pl.tyaw = pl.yaw = atan2f(dir.x, dir.z); pl.tpitch = pl.pitch = 0; wtSide = -1; vin.on = true; memset(vin.down, 0, sizeof vin.down); vin.down[KEY_W] = 1; for (int i = 0; i < nCr; i++) crs[i].on = false; } }
            if (frame > 1204 && frame < 1215 && wtS >= 0) { Solid *s = &sol[wtS]; Vector3 L = xfI(s->f, pl.pos); TraceLog(LOG_INFO, "WALLDBG f%d local %.2f %.2f %.2f world %.2f %.2f", frame, L.x, L.y, L.z, pl.pos.x, pl.pos.z); }
            if (frame == 1215 && wtS >= 0) { Solid *s = &sol[wtS]; Vector3 L = xfI(s->f, pl.pos); vin.on = false;
                TraceLog(LOG_INFO, "WALLTEST turned wall (frame angle %.0f deg): player local x %.2f, wall from %.2f to %.2f -> %s", xfYaw(s->f) * RAD2DEG, L.x, s->mn.x, s->mx.x, L.x < s->mn.x ? "blocked" : "WENT THROUGH"); }
            if (frame == 6 && getenv("KIRI_FLOAT2")) { int n = 0;   // debug: street-level things over ground that is lower (river banks, slopes)
                for (int i = 0; i < nSol; i++) { Solid *so = &sol[i]; if (so->off || so->f != 0) continue; if (so->mn.y < SIDEH - 0.25f || so->mn.y > SIDEH + 0.4f) continue;
                    Vector3 sz = Vector3Subtract(so->mx, so->mn); if (sz.x > 8 || sz.z > 8) continue;
                    float worst = 1e9f; for (int k = 0; k < 5; k++) { float x = k == 0 ? (so->mn.x + so->mx.x) / 2 : (k & 1) ? so->mn.x : so->mx.x, z = k == 0 ? (so->mn.z + so->mx.z) / 2 : (k & 2) ? so->mn.z : so->mx.z; float g = baseGroundY(x, z, so->mn.y + 0.5f); if (g < worst) worst = g; }
                    if (worst < so->mn.y - 0.35f) { if (n < 60) TraceLog(LOG_INFO, "FLOAT2 %.1f %.1f y %.2f..%.2f size %.2f x %.2f ground %.2f", (so->mn.x + so->mx.x) / 2, (so->mn.z + so->mx.z) / 2, so->mn.y, so->mx.y, sz.x, sz.z, worst); n++; } }
                TraceLog(LOG_INFO, "FLOAT2 %d in all", n); }
            if (frame == 6 && getenv("KIRI_FLOAT")) { int n = 0;   // debug: solid boxes with nothing under them and nothing beside them
                for (int i = 0; i < nSol; i++) { Solid *so = &sol[i]; if (so->off) continue; Vector3 sz = Vector3Subtract(so->mx, so->mn);
                    if (sz.x < 0.2f || sz.z < 0.2f || sz.y < 0.05f || sz.x > 6 || sz.z > 6 || sz.y > 3) continue;
                    Vector3 cl = Vector3Scale(Vector3Add(so->mn, so->mx), 0.5f), c = xfP(so->f, cl);
                    bool off0 = so->off; so->off = true;
                    float sup = groundAt(V3(c.x, so->mn.y - 0.005f, c.z), 0.3f, 0);
                    bool att = false;
                    if (so->mn.y - sup > 0.3f) {
                        for (int k = 0; k < 12 && !att; k++) { float fx = (k % 4 == 0) ? -0.5f : (k % 4 == 1) ? 0.5f : 0, fz = (k % 4 == 2) ? -0.5f : (k % 4 == 3) ? 0.5f : 0; float yy = so->mn.y + sz.y * (0.1f + 0.4f * (k / 4));
                            Vector3 pl2 = V3(cl.x + fx * (sz.x + 0.1f), yy, cl.z + fz * (sz.z + 0.1f)), pw = xfP(so->f, pl2);
                            query(pw.x - 0.02f, pw.z - 0.02f, pw.x + 0.02f, pw.z + 0.02f);
                            for (int q = 0; q < qn; q++) { Solid *t = &sol[qb[q]]; if (t->off) continue; Vector3 L = solL(t, pw); if (L.x > t->mn.x - 0.02f && L.x < t->mx.x + 0.02f && L.z > t->mn.z - 0.02f && L.z < t->mx.z + 0.02f && yy > t->mn.y - 0.02f && yy < t->mx.y + 0.02f) { att = true; break; } } }
                        if (!att) { if (n < 40) TraceLog(LOG_INFO, "FLOAT %.1f %.1f y %.2f..%.2f size %.2f x %.2f (support %.2f)", c.x, c.z, so->mn.y, so->mx.y, sz.x, sz.z, sup); n++; } }
                    so->off = off0; }
                TraceLog(LOG_INFO, "FLOAT %d in all", n); }
            if (frame == 6 && getenv("KIRI_ROADSOLIDS")) { int n = 0;   // debug: solids standing on a road
                for (int i = 0; i < nSol; i++) { Solid *so = &sol[i]; if (so->off) continue; Vector3 sz = Vector3Subtract(so->mx, so->mn); if (sz.y < 0.35f || so->mn.y > 1.0f || so->mn.y < -1.5f) continue;
                    Vector3 c = xfP(so->f, Vector3Scale(Vector3Add(so->mn, so->mx), 0.5f)); if (!mainRoadAt(c.x, c.z, -0.6f)) continue;
                    if (n++ < 60) TraceLog(LOG_INFO, "ROADSOLID %.1f %.1f y %.2f..%.2f size %.2f x %.2f", c.x, c.z, so->mn.y, so->mx.y, sz.x, sz.z); }
                TraceLog(LOG_INFO, "ROADSOLID %d in all", n); }
            if (frame == 6) { char wb2[2000] = ""; for (int i = 0; i < wallAuditN && i < 24; i++) { char t2[64]; snprintf(t2, 64, " (%.0f,%.0f t%d w%.1f h%.1f)", wallAuditP[i].x, wallAuditP[i].z, wallAuditT[i], wallAuditW[i], wallAuditH[i]); strcat(wb2, t2); } TraceLog(LOG_INFO, "WALLAUDIT %d upright faces stand on a road:%s", wallAuditN, wb2); if (wallAuditN) { Vector3 q = wallAuditP[0]; int st = -1; for (int s2 = 0; s2 < nStreet; s2++) if (pathDist(ST_P(s2), ST_N(s2), q.x, q.z, NULL) < stW10[s2] / 20.0f) st = s2; TraceLog(LOG_INFO, "WALLAUDIT first: coast_d %.1f street %d kind %d touge %.1f north %.1f bores %d", coast_d(q.x, q.z), st, st >= 0 ? stKind[st] : -1, pathDist(tougeP, nTouge, q.x, q.z, NULL), pathDist(northP, nNorth, q.x, q.z, NULL), inBore(q.x, q.z, SIDEH)); } }
            if (frame == 6) {   // walkability audit: every street and the coast road, centre and edges: solid ground at the drawn height, nothing in the way
                int holes = 0, blocked = 0, total = 0; char hb[400] = "", bb[400] = "";
                for (int s2 = -1; s2 < nStreet; s2++) { const Vector3 *p = s2 < 0 ? coastP : ST_P(s2); int n = s2 < 0 ? nCoast : ST_N(s2); float w = s2 < 0 ? 9.0f : stW10[s2] / 10.0f;
                    if (s2 >= 0 && stKind[s2] == 3) continue;
                    for (int i = 0; i < n; i++) { Vector2 nn = pnorm(p, n, i); for (int e = -1; e <= 1; e++) { float o2 = e * (w / 2 - 0.5f); float x = p[i].x + nn.x * o2, z = p[i].z + nn.y * o2; total++;
                        float g = groundAt(V3(x, SIDEH + 0.4f, z), 0.25f, 0.42f);
                        if (g < SIDEH - 0.3f) { holes++; if (holes <= 8) { char t2[48]; snprintf(t2, 48, " (%.0f,%.0f g%.1f)", x, z, g); strcat(hb, t2); } if (holes <= 4) TraceLog(LOG_INFO, "HOLEDBG street %d kind %d at %.1f %.1f: land %d terrain %.2f coast_d %.1f cs %.1f river %d sea %d bore %d", s2, s2 >= 0 ? stKind[s2] : -1, x, z, cityLand(x, z), terrainH(x, z), coast_d(x, z), coastSigned(x, z), inRiverRaw(x, z), seaSide(x, z), inBore(x, z, SIDEH)); }
                        else if (!pointFree(x, z, 0.3f, SIDEH + 0.25f) && e == 0) { if (blocked < 12) { query(x - 0.3f, z - 0.3f, x + 0.3f, z + 0.3f); for (int q = 0; q < qn; q++) { Solid *so = &sol[qb[q]]; Vector3 L_ = solL(so, V3(x, 0, z)); if (so->mx.y > SIDEH + 0.25f && so->mn.y < SIDEH + 1.8f && L_.x + 0.3f > so->mn.x && L_.x - 0.3f < so->mx.x && L_.z + 0.3f > so->mn.z && L_.z - 0.3f < so->mx.z) TraceLog(LOG_INFO, "BLOCKDBG at %.1f %.1f solid %d f%d mn %.1f %.1f %.1f mx %.1f %.1f %.1f street %d kind %d", x, z, qb[q], so->f, so->mn.x, so->mn.y, so->mn.z, so->mx.x, so->mx.y, so->mx.z, s2, s2 >= 0 ? stKind[s2] : -1); } } blocked++; if (blocked <= 8) { char t2[48]; snprintf(t2, 48, " (%.0f,%.0f)", x, z); strcat(bb, t2); } } } } }
                TraceLog(LOG_INFO, "WALKAUDIT %d points: %d with no ground under the road%s | %d blocked on a centre line%s", total, holes, hb, blocked, bb);
                {   // steps: walking any road's centre line, the ground never jumps by more than a kerb's worth between two paces
                    int steps = 0, pts = 0; char sb2[600] = "";
                    for (int r = -4; r < nStreet; r++) { const Vector3 *p = r == -4 ? coastP : r == -3 ? tougeP : r == -2 ? northP : r == -1 ? avenueP : ST_P(r); int n = r == -4 ? nCoast : r == -3 ? nTouge : r == -2 ? nNorth : r == -1 ? nAvenue : ST_N(r);
                        if (n < 2 || (r >= 0 && stKind[r] == 2)) continue; float prev = -1e9f;
                        for (int i = 0; i + 1 < n; i++) { float L = Vector3Distance(p[i], p[i + 1]); int m = (int)ceilf(L / 0.6f); if (m < 1) m = 1;
                            for (int k = 0; k < m; k++) { Vector3 q = Vector3Lerp(p[i], p[i + 1], (float)k / m); float from = prev > -1e8f ? prev + 1.2f : terrainH(q.x, q.z) + 3.0f; float stp = prev > -1e8f ? 0.0f : 6.0f; if (prev < -1e8f) for (int b = 0; b < nBore; b++) if (Vector2Distance((Vector2){q.x, q.z}, (Vector2){bores[b].px, bores[b].pz}) < 14) { from = bores[b].fy + 1.5f; stp = 0; } if (from < SIDEH + 1.2f && cityLand(q.x, q.z)) from = SIDEH + 1.2f;
                                float g = groundAt(V3(q.x, from, q.z), 0.05f, stp); pts++;
                                if (prev > -1e8f && fabsf(g - prev) > 0.2f) { steps++; if (steps <= 14) { char t2[64]; snprintf(t2, 64, " (r%d %.0f,%.0f %+.2f)", r, q.x, q.z, g - prev); strcat(sb2, t2); } }
                                prev = g; } } }
                    TraceLog(LOG_INFO, "STEPAUDIT %d paces along every road: %d steps over 0.2 m%s", pts, steps, sb2); }
                {   // the top of every flight: room to stand there and to walk on off it (a person 0.6 m wide)
                    int keepF = curXf; curXf = 0; int tops = 0, tight = 0; char tb[500] = "";
                    for (int k = 0; k < nStair; k++) { Vector3 b = stairs[k].bot, t = stairs[k].top; if (t.y < b.y + 1.0f) continue; tops++;
                        Vector2 dv = Vector2Normalize((Vector2){t.x - b.x, t.z - b.z}); int okN = 0;
                        for (int e = 0; e < 3; e++) { float o = e * 0.4f; if (standFree(t.x + dv.x * o, t.z + dv.y * o, t.y)) okN++; }
                        bool side = false; for (int sg = -1; sg <= 1 && !side; sg += 2) for (float o = 0.6f; o <= 1.6f && !side; o += 0.2f) if (standFree(t.x - dv.y * sg * o, t.z + dv.x * sg * o, t.y) && standFree(t.x - dv.y * sg * (o - 0.3f), t.z + dv.x * sg * (o - 0.3f), t.y)) side = true;   // or off to one side of the landing
                        if (!standFree(t.x, t.z, t.y) || (okN < 3 && !side)) { tight++; if (strlen(tb) < 440) { char q[96]; snprintf(q, 96, " (%.1f,%.1f y%.1f from %.1f,%.1f ok%d)", t.x, t.z, t.y, b.x, b.z, okN); strcat(tb, q); } } }
                    curXf = keepF; TraceLog(LOG_INFO, "STAIRTOP %d flight tops: %d without room to step off%s", tops, tight, tb); }
                TraceLog(LOG_INFO, "ROOMAUDIT %d rooms on planned floors: %d cannot be walked into%s", raRooms, raBad, raList); TraceLog(LOG_INFO, "ROOMAUDIT toilets in house corners %d; with one doorway: %d in corners, %d where the plan put them; with none %d; left as a way through (made halls) %d", jpToiletCorner, jpToiletOne[1], jpToiletOne[0], jpToiletZero, jpToiletPass); TraceLog(LOG_INFO, "ROOMAUDIT doorways added %d, leading nowhere removed %d, rooms with no wall to put one in %d", jpDoorsAdded, jpDoorsPruned, jpRoomsShut); for (int u = 0; u < 2; u++) { char hb[400] = ""; for (int p = 0; p < 20; p++) if (raHist[u][0][p] + raHist[u][1][p]) { char t[40]; snprintf(t, 40, " p%d:%d/%d", p, raHist[u][1][p], raHist[u][0][p] + raHist[u][1][p]); strcat(hb, t); } TraceLog(LOG_INFO, "ROOMAUDIT %s (plan: bad/all)%s", u ? "upstairs" : "ground", hb); } }
            if (frame == 1149) TraceLog(LOG_INFO, "FEAT parks %d at %.1f %.1f mirror %.1f %.1f", nFeatPark, featPark.x, featPark.z, featMirror.x, featMirror.z);
            if (frame == 1191 || frame == 1197) { state = ST_PLAY; pl.hp = 100; cht.menu = false; pl.invOpen = pl.mapOpen = false; gameActive = true; }
            if (frame == 1191) { Vector3 c = Vector3Add(featPark, Vector3Scale(featParkFace, 13)); pl.pos = V3(c.x, SIDEH + 0.1f, c.z); pl.vy = 0; Vector3 d = Vector3Subtract(featPark, c); pl.tyaw = pl.yaw = atan2f(d.x, d.z); pl.tpitch = pl.pitch = -0.18f; pl.tod = 13; pl.flash = false; for (int i = 0; i < nCr; i++) crs[i].on = false; }
            if (frame == 1196) TakeScreenshot("shot_parking.png");
            if (frame == 1197) { Vector3 c = Vector3Subtract(featMirror, Vector3Scale(featMirrorDir, 9)); pl.pos = V3(c.x, SIDEH + 0.1f, c.z); pl.vy = 0; pl.tyaw = pl.yaw = atan2f(featMirrorDir.x, featMirrorDir.z); pl.tpitch = pl.pitch = 0.05f; }
            if (frame == 1202) TakeScreenshot("shot_junction.png");
            if (frame == 1220) break;
        }
    }
    if (gameActive) saveGame();
    if (gameActive) { prof.kills += pl.kills; prof.playtime += pl.time; if (pl.time > prof.best) prof.best = pl.time; profSave(); }
    cfgSave();
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
