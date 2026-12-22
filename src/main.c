/* main.c - REDXEHT for the Neo Geo Pocket Color
 * Studio So Not Kansai. Original IP: the mech, the caves, the enemies and AXIOM.
 *
 * A transforming mech fights through ten caves. The mech, the enemies and the
 * boss are polygon models pre-rendered on the PC (tools/mkredxeht.py); the
 * caves are tile maps (tools/mklevels.py) on scroll plane 2, streamed in a
 * column at a time. The laser is drawn into a small pool of plane 1 tiles.
 *
 * Controls (robot)            Controls (jet)
 *   Left/Right  walk            D-pad      fly
 *   Up          jump            A          laser, forward
 *   A           laser, auto-aim B          back to robot (needs room)
 *   B           transform       A + B      shield
 *   A + B       shield          Option     pause
 *   Option      pause
 */

#define CARTHDR_IMPL
#include "carthdr.h"
#include "ngpc.h"
#include "library.h"
#include "rx_data.h"
#include "levels.h"
#include "sound.h"

/* the PC sim counts CPU time with COST(); on the cartridge it is nothing */
#ifndef COST
#define COST(n)
#endif

#define TRAM      ((u16 *)0xA000)
#define MAP1      ((u16 *)0x9000)
#define MAP2      ((u16 *)0x9800)
#define SPAL      ((u16 *)0x8200)
#define PAL1      ((u16 *)0x8280)
#define PAL2      ((u16 *)0x8300)
#define R_BGPAL   (*(u16 *)0x83E0)
#define R_BGCTL   (*(volatile u8 *)0x8118)
#define R_S1X     (*(volatile u8 *)0x8032)
#define R_S1Y     (*(volatile u8 *)0x8033)
#define R_S2X     (*(volatile u8 *)0x8034)
#define R_S2Y     (*(volatile u8 *)0x8035)
#define SPR_RAM   ((u8 *)0x8800)
#define SPR_PALR  ((u8 *)0x8C00)

/* tile RAM */
#define UI_BASE   1
#define BG_BASE   60
#define FX_BASE   64
#define LZ_BASE   70           /* laser canvas: LZ_POOL tiles (70..125) */
#define LZ_POOL   56
#define MECH_BUF  128          /* 2 x MECH_POOL (128..155) */
#define ST_BASE   160          /* small enemies and the spawner, always loaded (160..255) */
#define BIG_BUF   260          /* guardian / AXIOM: 2 x BIG_POOL (260..305) */

/* sprite palettes */
#define SP_MECH   0
#define SP_ENEMY  1
#define SP_BOSS   2
#define SP_SHOT   3
#define SP_FLASH  4
#define SP_BURST  5
/* plane 1 palettes */
#define P1_TEXT   0
#define P1_GREEN  1
#define P1_RED    2
#define P1_ORANGE 3
#define P1_LASER  4
#define P1_DIM    5

#define PLAY_H    144
#define WORLD_W   ((s16)(LV_W * 8))
#define WORLD_H   ((s16)(LV_H * 8))
#define CAM_MAXX  ((s16)(WORLD_W - 160))
#define CAM_MAXY  ((s16)(WORLD_H - PLAY_H))

/* modes */
#define G_TITLE   0
#define G_INTRO   1
#define G_PLAY    2
#define G_CLEAR   3
#define G_OVER    4
#define G_END     5
#define G_DYING   6

/* the mech's forms */
#define F_ROBOT   0
#define F_JET     1
#define F_UP      2            /* transforming robot -> jet */
#define F_DOWN    3            /* jet -> robot */
#define F_TURN    4

#define E_MAX     20
#define S_MAX     12
#define FX_MAX    8
#define B_MAX     3
#define ENERGY_MAX 1000U

typedef struct {
    s16 x, y;           /* centre, world px */
    s16 vx, vy;         /* 1/16 px a frame */
    s16 fx, fy;         /* sub-pixel accumulators */
    u8 type, hp, t, fr, flash, st, sp, tm;   /* tm: fire timer for the big ones */
    s8 dir;
} ENEMY;

typedef struct { s16 x, y, vx, vy, fx, fy; u8 on, t; } SHOT;
typedef struct { s16 x, y; u8 t, big; } BURST;
typedef struct { s16 x0, y0, x1, y1; } BEAM;

static u8 mode, cave, best_cave, paused;
static u16 mode_tk, rnd;
static u8 pad, prev, press;
static u16 frames_drawn;     /* the sim reads this to check the frame rate */
static u8 fps, fps_n, fps_vb;
static u8 char_tile[64];

/* the cave */
static const u8 *lmap;
static u8 broken[LV_W * LV_H / 8];
static u8 sp_state[64];
static s16 camx, camy;
static s16 col_lo, col_hi;   /* map columns now on plane 2 */

/* the mech */
static s16 mx, my, mfx, mfy, mvx, mvy;   /* hip, world px; 1/16 accumulators and speeds */
static s8 face;
static u8 form, ft, mframe, on_ground, walk_t, turn_i;
static u16 energy, score;
static u8 shield, hurt_t, fire_t, dying_t;
static u8 mbuf, mshown;

/* things */
static ENEMY en[E_MAX];
static SHOT shot[S_MAX];
static BURST fx[FX_MAX];
static BEAM beam[B_MAX];
static u8 nbeam, beam_t;
static u8 boss_i, boss_phase, boss_on, bbuf, bshown_fr;
static u16 boss_hp, boss_hpmax;

/* sprites: handed out front to back each frame */
static u8 spn, spn_last;

/* laser canvas */
static u8 lcell[18 * 32];     /* by plane-1 map offset: row * 32 + column */
static u16 lused[LZ_POOL];   /* tile budget: ends at BIG_BUF + 2 * BIG_POOL, well under 512 */
static u8 nlused;

/* HUD cache */
static u16 hud_en, hud_score, hud_boss;
static u8 hud_sh;

/* ---------------------------------------------------------------- small helpers */
static u16 rand16(void) {
    u16 lsb;
    lsb = (u16)(rnd & 1U);
    rnd = (u16)(rnd >> 1);
    if (lsb) rnd = (u16)(rnd ^ 0xB400U);
    return rnd;
}
static s16 absv(s16 v) { if (v < 0) return (s16)(0 - v); return v; }
static s16 sgn(s16 v) { if (v < 0) return -1; if (v > 0) return 1; return 0; }
static s16 clampv(s16 v, s16 lo, s16 hi) { if (v < lo) return lo; if (v > hi) return hi; return v; }
/* signed divide without a signed divide */
static s16 sdiv(s16 v, u16 d) {
    if (v < 0) return (s16)(0 - (s16)((u16)(0 - v) / d));
    return (s16)((u16)v / d);
}
static u8 slen(const char *t) { u8 n; n = 0; while (t[n]) n++; return n; }
static void set_pal(u16 *base, u8 p, u16 c0, u16 c1, u16 c2, u16 c3) {
    u16 *q;
    q = base + (u16)p * 4;
    q[0] = c0; q[1] = c1; q[2] = c2; q[3] = c3;
}
/* move an accumulator by a 1/16 speed; returns whole pixels to move */
static s16 sub_step(s16 *acc, s16 v) {
    s16 n;
    *acc = (s16)(*acc + v);
    n = 0;
    while (*acc >= 16) { *acc = (s16)(*acc - 16); n++; }
    while (*acc <= -16) { *acc = (s16)(*acc + 16); n--; }
    return n;
}

/* ---------------------------------------------------------------- text (plane 1) */
static void put_text(u8 x, u8 y, const char *t, u8 pal) {
    u16 *m;
    u8 ch;
    m = MAP1 + (u16)y * 32 + x;
    while (*t && x < 20) {
        ch = (u8)*t;
        if (ch >= 'a' && ch <= 'z') ch = (u8)(ch - 32);
        *m++ = (u16)((UI_BASE + char_tile[(ch - 32) & 63]) | ((u16)pal << 9));
        t++; x++;
    }
}
static void put_centre(u8 y, const char *t, u8 pal) { put_text((u8)(10 - (slen(t) >> 1)), y, t, pal); }
static void clear_row(u8 y) {
    u16 *m;
    u8 x;
    m = MAP1 + (u16)y * 32;
    for (x = 0; x < 32; x++) m[x] = (u16)(UI_BASE + T_BLANK);
}
static void clear_text(void) { u8 y; for (y = 0; y < 18; y++) clear_row(y); }
static void num_str(char *b, u16 v, u8 digits) {
    u8 i;
    b[digits] = 0;
    for (i = digits; i > 0; i--) { b[i - 1] = (char)('0' + v % 10U); v = (u16)(v / 10U); }
}
static void put_bar(u8 x, u8 y, u16 v, u16 vmax, u8 tiles, u8 pal) {
    u16 px, i, *m;
    s16 n;
    m = MAP1 + (u16)y * 32 + x;
    if (v > vmax) v = vmax;
    px = (u16)(((u32)v * (u32)(tiles * 8U)) / (u32)vmax);
    for (i = 0; i < tiles; i++) {
        n = (s16)px - (s16)(i * 8U);
        if (n < 0) n = 0;
        if (n > 8) n = 8;
        m[i] = (u16)((UI_BASE + T_BAR0 + (u16)n) | ((u16)pal << 9));
    }
}

/* ---------------------------------------------------------------- the map */
static u8 tile_at(s16 tx, s16 ty) {
    u16 i;
    u8 t;
    if (tx < 0 || tx >= LV_W || ty < 0 || ty >= LV_H) return T_ROCK;
    i = (u16)(((u16)tx << 5) | (u16)ty);           /* LV_H is 32 */
    t = lmap[i];
    if (t == T_CRACK && (broken[i >> 3] & (u8)(1U << (i & 7U)))) return T_EMPTY;
    return t;
}
static u8 solid(s16 x, s16 y) {
    u16 i;
    u8 t;
    COST(90);
    if (x < 0 || y < 0 || x >= WORLD_W || y >= WORLD_H) return 1;
    i = (u16)((((u16)x >> 3) << 5) | ((u16)y >> 3));
    t = lmap[i];
    if (t == T_EMPTY) return 0;
    if (t == T_CRACK && (broken[i >> 3] & (u8)(1U << (i & 7U)))) return 0;
    return 1;
}
/* rock anywhere on a vertical line x, y0..y1, or a horizontal line y, x0..x1 (every 8 px) */
static u8 col_hit(s16 x, s16 y0, s16 y1) {
    s16 y;
    for (y = y0; ; y = (s16)(y + 8)) {
        if (y > y1) y = y1;
        if (solid(x, y)) return 1;
        if (y == y1) return 0;
    }
}
static u8 row_hit(s16 y, s16 x0, s16 x1) {
    s16 x;
    for (x = x0; ; x = (s16)(x + 8)) {
        if (x > x1) x = x1;
        if (solid(x, y)) return 1;
        if (x == x1) return 0;
    }
}
/* is the box (hip-relative) clear at hip (x, y)? */
static u8 box_free(s16 x, s16 y, s16 x0, s16 y0, s16 x1, s16 y1) {
    s16 py;
    for (py = (s16)(y + y0); ; py = (s16)(py + 8)) {
        if (py > y + y1) py = (s16)(y + y1);
        if (row_hit(py, (s16)(x + x0), (s16)(x + x1))) return 0;
        if (py == y + y1) break;
    }
    return 1;
}
static void load_column(s16 tx) {
    u16 *m;
    s16 ty;
    const u8 *src;
    u16 i;
    u8 t;
    if (tx < 0 || tx >= LV_W) return;
    m = MAP2 + ((u16)tx & 31U);
    i = (u16)((u16)tx << 5);
    src = lmap + i;
    COST(32 * 60);
    for (ty = 0; ty < LV_H; ty++, i++) {
        t = src[ty];
        if (t == T_EMPTY) *m = 0;
        else if (t == T_ROCK) *m = (u16)(BG_BASE + BG_ROCK);
        else if (t == T_SEAM) *m = (u16)((BG_BASE + BG_SEAM) | (1U << 9));
        else if (broken[i >> 3] & (u8)(1U << (i & 7U))) *m = 0;
        else *m = (u16)((BG_BASE + BG_CRACK) | (2U << 9));
        m += 32;
    }
}
static void stream_map(void) {
    s16 lo, hi;
    lo = (s16)(((u16)camx >> 3) - 1);
    hi = (s16)(lo + 22);
    while (col_lo > lo) { col_lo--; load_column(col_lo); }
    while (col_hi < hi) { col_hi++; load_column(col_hi); }
    if (col_lo < lo) col_lo = lo;
    if (col_hi > hi) col_hi = hi;
}
static void break_tile(s16 tx, s16 ty) {
    u16 i;
    i = (u16)(((u16)tx << 5) | (u16)ty);
    broken[i >> 3] = (u8)(broken[i >> 3] | (u8)(1U << (i & 7U)));
    if (tx >= col_lo && tx <= col_hi) MAP2[(u16)ty * 32 + ((u16)tx & 31U)] = 0;
}

/* ---------------------------------------------------------------- sprites */
static void spr(u16 tile, s16 x, s16 y, u8 pal, u8 flip) {
    u8 *p;
    COST(200);
    if (spn >= 64) return;
    if (x < -8 || x > 167 || y < -8 || y > 143) return;      /* not over the HUD row */
    p = SPR_RAM + (u16)spn * 4;
    p[0] = (u8)(tile & 255U);
    p[1] = (u8)(0x18U | ((tile >> 8) & 1U) | flip);
    p[2] = (u8)x;
    p[3] = (u8)y;
    SPR_PALR[spn] = pal;
    spn++;
}
static void spr_end(void) {
    u8 k;
    for (k = spn; k < spn_last; k++) SPR_RAM[(u16)k * 4 + 1] = 0;
    spn_last = spn;
}
static void hide_all(void) {
    u8 k;
    for (k = 0; k < 64; k++) SPR_RAM[(u16)k * 4 + 1] = 0;
    spn_last = 0;
}

static void draw_mech(void) {
    const MFRAME *f;
    u16 base, t, s, *dst;
    const u16 *src;
    s16 hx, hy, sx;
    u8 c, r, k, used, pal;
    if (mframe != mshown) {
        mbuf = (u8)(mbuf ^ 1U);
        base = (u16)(MECH_BUF + (u16)mbuf * MECH_POOL);
        f = &mech_frames[mframe];
        used = 0;
        for (s = 0; s < M_SLOTS; s++) {
            t = f->slot[s];
            if (t == 0xFFFFU) continue;
            COST(160);
            dst = TRAM + (base + used) * 8U;
            src = mech_tiles[t];
            for (k = 0; k < 8; k++) dst[k] = src[k];
            used++;
        }
        mshown = mframe;
    }
    if (mode == G_DYING || mode == G_OVER) return;
    if (hurt_t && (hurt_t & 2U)) return;              /* blink while hurt */
    f = &mech_frames[mframe];
    base = (u16)(MECH_BUF + (u16)mbuf * MECH_POOL);
    hx = (s16)(mx - camx); hy = (s16)(my - camy);
    pal = SP_MECH;
    used = 0; c = 0; r = 0;
    for (s = 0; s < M_SLOTS; s++) {
        if (f->slot[s] != 0xFFFFU) {
            if (face > 0) {
                sx = (s16)(hx - M_HIPX + (s16)c * 8);
                spr((u16)(base + used), sx, (s16)(hy - M_HIPY + (s16)r * 8), pal, 0);
            } else {
                sx = (s16)(hx + M_HIPX - (s16)c * 8 - 7);
                spr((u16)(base + used), sx, (s16)(hy - M_HIPY + (s16)r * 8), pal, 0x80U);
            }
            used++;
        }
        c++;
        if (c == M_COLS) { c = 0; r++; }
    }
}

static void draw_enemy(ENEMY *e, u8 fr, u8 pal) {
    const EFRAME *f;
    u16 base, t, s, n, *dst;
    const u16 *src;
    s16 sx, sy, x0, y0;
    u8 c, r, k, used, flip;
    f = &eframes[fr];
    n = (u16)((u16)f->w * (u16)f->h);
    if (f->big) {
        if (fr != bshown_fr) {
            bbuf = (u8)(bbuf ^ 1U);
            base = (u16)(BIG_BUF + (u16)bbuf * BIG_POOL);
            used = 0;
            for (s = 0; s < n; s++) {
                t = en_slots[f->first + s];
                if (t == 0xFFFFU) continue;
                COST(160);
                dst = TRAM + (base + used) * 8U;
                src = big_tiles[t];
                for (k = 0; k < 8; k++) dst[k] = src[k];
                used++;
            }
            bshown_fr = fr;
        }
        base = (u16)(BIG_BUF + (u16)bbuf * BIG_POOL);
    } else base = ST_BASE;
    x0 = (s16)(e->x - camx - (s16)f->w * 4);
    y0 = (s16)(e->y - camy - (s16)f->h * 4);
    if (x0 > 168 || y0 > 152 || x0 + (s16)f->w * 8 < -8 || y0 + (s16)f->h * 8 < -8) return;
    flip = 0;
    if (e->dir < 0 && !f->big) flip = 0x80U;
    used = 0; c = 0; r = 0;
    for (s = 0; s < n; s++) {
        t = en_slots[f->first + s];
        if (t != 0xFFFFU) {
            if (flip) sx = (s16)(x0 + (s16)(f->w - 1 - c) * 8);
            else sx = (s16)(x0 + (s16)c * 8);
            sy = (s16)(y0 + (s16)r * 8);
            if (f->big) { spr((u16)(base + used), sx, sy, pal, flip); used++; }
            else spr((u16)(base + t), sx, sy, pal, flip);
        }
        c++;
        if (c == f->w) { c = 0; r++; }
    }
}

/* ---------------------------------------------------------------- the laser canvas (plane 1) */
static void laser_clear(void) {
    u8 i;
    for (i = 0; i < nlused; i++) {
        MAP1[lused[i]] = (u16)(UI_BASE + T_BLANK);
        lcell[lused[i]] = 0xFF;
    }
    nlused = 0;
}
static const u16 LMASK[8] = { 0x4000, 0x1000, 0x0400, 0x0100, 0x0040, 0x0010, 0x0004, 0x0001 };
/* Bresenham, looking a tile up only when the line crosses into a new one */
static void lline(s16 x0, s16 y0, s16 x1, s16 y1) {
    s16 dx, dy, sx, sy, err, e2, n;
    u16 key, last, *t;
    u8 a, k;
    dx = absv((s16)(x1 - x0)); dy = absv((s16)(y1 - y0));
    sx = sgn((s16)(x1 - x0)); sy = sgn((s16)(y1 - y0));
    err = (s16)(dx - dy);
    last = 0xFFFFU; t = 0;
    for (n = 0; n < 200; n++) {
        COST(60);
        if (x0 >= 0 && x0 < 160 && y0 >= 0 && y0 < PLAY_H) {
            key = (u16)((((u16)y0 >> 3) << 5) | ((u16)x0 >> 3));
            if (key != last) {
                last = key;
                a = lcell[key];
                if (a == 0xFF) {
                    if (nlused >= LZ_POOL) return;
                    a = nlused;
                    lcell[key] = a; lused[a] = key; nlused++;
                    t = TRAM + ((u16)(LZ_BASE + a) << 3);
                    for (k = 0; k < 8; k++) t[k] = 0;
                    MAP1[key] = (u16)((LZ_BASE + a) | ((u16)P1_LASER << 9));
                }
                t = TRAM + ((u16)(LZ_BASE + a) << 3);
            }
            t[(u16)y0 & 7U] = (u16)(t[(u16)y0 & 7U] | LMASK[(u16)x0 & 7U]);
        }
        if (x0 == x1 && y0 == y1) break;
        e2 = (s16)(err * 2);
        if (e2 > -dy) { err = (s16)(err - dy); x0 = (s16)(x0 + sx); }
        if (e2 < dx) { err = (s16)(err + dx); y0 = (s16)(y0 + sy); }
    }
}
static void draw_beams(void) {
    u8 i;
    laser_clear();
    for (i = 0; i < nbeam; i++)
        lline((s16)(beam[i].x0 - camx), (s16)(beam[i].y0 - camy), (s16)(beam[i].x1 - camx), (s16)(beam[i].y1 - camy));
}

/* ---------------------------------------------------------------- effects */
static void burst(s16 x, s16 y, u8 big) {
    u8 i;
    for (i = 0; i < FX_MAX; i++)
        if (fx[i].t == 0) { fx[i].x = x; fx[i].y = y; fx[i].t = 1; fx[i].big = big; return; }
}
static void fire_shot(s16 x, s16 y, s16 tx, s16 ty, u8 speed) {
    u8 i;
    s16 dx, dy, m;
    dx = (s16)(tx - x); dy = (s16)(ty - y);
    m = absv(dx);
    if (absv(dy) > m) m = absv(dy);
    if (m == 0) m = 1;
    for (i = 0; i < S_MAX; i++)
        if (!shot[i].on) {
            shot[i].on = 1; shot[i].t = 0;
            shot[i].x = x; shot[i].y = y; shot[i].fx = 0; shot[i].fy = 0;
            shot[i].vx = sdiv((s16)(dx * (s16)speed), (u16)m);
            shot[i].vy = sdiv((s16)(dy * (s16)speed), (u16)m);
            sfx(SFX_EFIRE);
            return;
        }
}

/* ---------------------------------------------------------------- damage */
static void hurt(u16 n) {
    if (hurt_t || mode != G_PLAY) return;
    if (shield) n = (u16)((n + 3U) >> 2);
    if (energy > n) energy = (u16)(energy - n); else energy = 0;
    hurt_t = 24;
    sfx(SFX_HURT);
}
static void gain(u16 n) {
    energy = (u16)(energy + n);
    if (energy > ENERGY_MAX) energy = ENERGY_MAX;
}

/* enemy sizes: half-width used for hits */
static s16 e_rad(u8 type) {
    if (type == EN_SPAWNER) return 10;
    if (type == EN_GUARDIAN) return 14;
    if (type == EN_BOSS) { if (boss_phase == 2) return 10; return 16; }
    return 6;
}
static const u8 E_HP[10] = { 2, 1, 3, 4, 1, 2, 3, 8, 30, 0 };
static const u8 E_PTS[10] = { 10, 10, 20, 25, 5, 10, 20, 50, 200, 0 };

static void kill_enemy(u8 i) {
    ENEMY *e;
    e = &en[i];
    if (e->type == EN_GUARDIAN) {
        burst(e->x, e->y, 1); burst((s16)(e->x - 10), (s16)(e->y + 6), 1); burst((s16)(e->x + 10), (s16)(e->y - 6), 1);
        sfx(SFX_BIGBOOM);
        gain(300);
        nbeam = 0; beam_t = 0; laser_clear();
        mode = G_CLEAR; mode_tk = 0;
    } else {
        burst(e->x, e->y, 0);
        sfx(SFX_BOOM);
        gain(12);
        if (e->type == EN_SPAWNER) gain(40);
    }
    score = (u16)(score + E_PTS[e->type]);
    if (e->sp != 0xFF) sp_state[e->sp] = 2;
    e->st = 0;
}

static void damage_enemy(u8 i, u8 n) {
    ENEMY *e;
    e = &en[i];
    e->flash = 3;
    if (e->type == EN_BOSS) {
        if (boss_hp > n) boss_hp = (u16)(boss_hp - n); else boss_hp = 0;
        sfx(SFX_HIT);
        if (boss_hp == 0) {
            boss_phase++;
            burst(e->x, e->y, 1);
            if (boss_phase == 1) { boss_hp = boss_hpmax = 24; sfx(SFX_ALARM); }
            else if (boss_phase == 2) { boss_hp = boss_hpmax = 30; sfx(SFX_ALARM); }
            else {
                sfx(SFX_BIGBOOM);
                score = (u16)(score + 1000);
                e->st = 0;
                nbeam = 0; beam_t = 0; laser_clear();
                mode = G_END; mode_tk = 0;
            }
        }
        return;
    }
    if (e->hp > n) { e->hp = (u8)(e->hp - n); sfx(SFX_HIT); }
    else { e->hp = 0; kill_enemy(i); }
    if (e->type == EN_GUARDIAN) boss_hp = e->hp;
}

/* ---------------------------------------------------------------- the laser */
static void laser_fire(void) {
    s16 ex, ey, d, best[B_MAX], tx, ty, x, y, dx, dy, steps, k;
    u8 bi[B_MAX], nb, i, j, hit;
    ENEMY *e;
    if (form == F_JET) { ex = (s16)(mx + EMIT_JX * face); ey = (s16)(my + EMIT_JY); }
    else { ex = (s16)(mx + EMIT_RX * face); ey = (s16)(my + EMIT_RY); }
    /* up to three nearest enemies in front of you */
    nb = 0;
    for (i = 0; i < E_MAX; i++) {
        e = &en[i];
        if (!e->st) continue;
        dx = (s16)(e->x - ex); dy = (s16)(e->y - ey);
        if (dx * face < -4) continue;
        if (form == F_JET && absv(dy) > absv(dx) + 8) continue;   /* the jet only shoots forward */
        d = (s16)(absv(dx) + absv(dy));
        if (d > 150 && !(e->type == EN_GUARDIAN || e->type == EN_BOSS)) continue;
        if (d > 200) continue;
        if (nb < B_MAX) { best[nb] = d; bi[nb] = i; nb++; }
        else {
            k = 0;
            for (j = 1; j < B_MAX; j++) if (best[j] > best[k]) k = j;
            if (d < best[k]) { best[k] = d; bi[k] = i; }
        }
    }
    nbeam = 0;
    if (nb == 0) {
        /* nothing to lock on: straight ahead, up to 96 px */
        bi[0] = 0xFF; nb = 1;
    }
    for (j = 0; j < nb; j++) {
        if (bi[j] == 0xFF) { tx = (s16)(ex + 96 * face); ty = ey; }
        else { tx = en[bi[j]].x; ty = en[bi[j]].y; }
        /* walk the beam in 4 px steps; rock stops it, cracked rock breaks */
        dx = (s16)(tx - ex); dy = (s16)(ty - ey);
        steps = absv(dx);
        if (absv(dy) > steps) steps = absv(dy);
        steps = (s16)((u16)steps >> 3);
        hit = 1;
        x = ex; y = ey;
        for (k = 1; k <= steps; k++) {
            x = (s16)(ex + sdiv((s16)(dx * k), (u16)steps));
            y = (s16)(ey + sdiv((s16)(dy * k), (u16)steps));
            if (solid(x, y)) {
                if (x >= 0 && y >= 0 && tile_at((s16)((u16)x >> 3), (s16)((u16)y >> 3)) == T_CRACK) {
                    /* a shot breaks a chunk six tiles tall: enough for the robot or the jet */
                    s16 cx, cy;
                    cx = (s16)((u16)x >> 3);
                    for (cy = (s16)(((u16)y >> 3) - 2); cy <= (s16)(((u16)y >> 3) + 3); cy++)
                        if (tile_at(cx, cy) == T_CRACK) break_tile(cx, cy);
                    burst(x, y, 0);
                    sfx(SFX_CRACK);
                }
                hit = 0;
                break;
            }
        }
        if (steps <= 0) { x = tx; y = ty; }
        else if (hit) { x = tx; y = ty; }
        beam[nbeam].x0 = ex; beam[nbeam].y0 = ey; beam[nbeam].x1 = x; beam[nbeam].y1 = y;
        nbeam++;
        if (hit && bi[j] != 0xFF && en[bi[j]].st) damage_enemy(bi[j], 1);
    }
    beam_t = 5;
    draw_beams();
    sfx(SFX_LASER);
}

/* ---------------------------------------------------------------- the mech's box, mirrored for facing */
static s16 bx0, by0, bx1, by1;
static void set_box(u8 jet) {
    if (jet) { bx0 = JB_X0; by0 = JB_Y0; bx1 = JB_X1; by1 = JB_Y1; }
    else { bx0 = RB_X0; by0 = RB_Y0; bx1 = RB_X1; by1 = RB_Y1; }
    if (face < 0) { s16 t; t = bx0; bx0 = (s16)(0 - bx1); bx1 = (s16)(0 - t); }
}
static u8 mech_is_jet(void) {
    if (form == F_JET) return 1;
    if (form == F_UP && ft >= 9) return 1;
    if (form == F_DOWN && ft < 9) return 1;
    return 0;
}
static u8 unstick_t;
static void move_mech(void) {
    s16 n, st, e;
    unstick_t++;
    if ((unstick_t & 15U) == 0 && !box_free(mx, my, bx0, by0, bx1, by1)) {
        /* already overlapping (shouldn't happen): move freely until clear */
        mx = (s16)(mx + sub_step(&mfx, mvx));
        my = (s16)(my + sub_step(&mfy, mvy));
        return;
    }
    n = sub_step(&mfx, mvx);
    while (n) {
        st = sgn(n);
        if (st > 0) e = (s16)(mx + 1 + bx1); else e = (s16)(mx - 1 + bx0);
        if (!col_hit(e, (s16)(my + by0), (s16)(my + by1))) mx = (s16)(mx + st);
        else { mfx = 0; break; }
        n = (s16)(n - st);
    }
    n = sub_step(&mfy, mvy);
    while (n) {
        st = sgn(n);
        if (st > 0) e = (s16)(my + 1 + by1); else e = (s16)(my - 1 + by0);
        if (!row_hit(e, (s16)(mx + bx0), (s16)(mx + bx1))) my = (s16)(my + st);
        else { mvy = 0; mfy = 0; break; }
        n = (s16)(n - st);
    }
}

static const u8 TURN_SEQ[5] = { MF_TURN30, MF_TURN60, MF_TURN90, MF_TURN60, MF_TURN30 };
static u8 shield_t, drain_t;

static void try_jet(void) {
    set_box(1);
    if (box_free(mx, my, bx0, by0, bx1, by1)) { form = F_UP; ft = 0; mvx = 0; mvy = 0; sfx(SFX_XFORM); }
    else sfx(SFX_NO);
}
static void try_robot(void) {
    s16 k;
    set_box(0);
    for (k = 0; k <= 20; k++)
        if (box_free(mx, (s16)(my - k), bx0, by0, bx1, by1)) {
            my = (s16)(my - k);
            form = F_DOWN; ft = 0; mvx = 0; mvy = 0; sfx(SFX_XFORM);
            return;
        }
    sfx(SFX_NO);
}

static void mech_tick(void) {
    s16 dirx, diry;
    if (hurt_t) hurt_t--;
    if (fire_t) fire_t--;
    dirx = 0; diry = 0;
    if (pad & J_LEFT) dirx = -1;
    if (pad & J_RIGHT) dirx = 1;
    if (pad & J_UP) diry = -1;
    if (pad & J_DOWN) diry = 1;
    /* A + B: shield */
    if ((pad & (J_A | J_B)) == (J_A | J_B) && (press & (J_A | J_B))) {
        shield = (u8)(shield ^ 1U);
        sfx(SFX_SHIELD);
        fire_t = 12;
    }
    /* energy: the shield and the jet both burn it */
    if (shield) { shield_t++; if (shield_t >= 6) { shield_t = 0; if (energy) energy--; } }
    if (form == F_JET) { drain_t++; if (drain_t >= 12) { drain_t = 0; if (energy) energy--; } }
    switch (form) {
    case F_ROBOT:
        if (dirx && dirx != face) {
            if (on_ground) { form = F_TURN; ft = 0; mframe = MF_TURN30; return; }
            face = (s8)dirx;
        }
        if (on_ground && (press & J_UP)) { mvy = -92; sfx(SFX_JUMP); }
        mvx = (s16)(dirx * 20);
        mvy = (s16)(mvy + 5);
        if (mvy > 96) mvy = 96;
        set_box(0);
        move_mech();
        on_ground = row_hit((s16)(my + by1 + 1), (s16)(mx + bx0), (s16)(mx + bx1));
        if (on_ground && mvy > 0) mvy = 0;
        if (!on_ground) mframe = MF_JUMP;
        else if (dirx) { walk_t++; mframe = (u8)(MF_WALK0 + ((walk_t >> 3) & 3U)); }
        else mframe = MF_STAND;
        if ((press & J_B) && !(pad & J_A)) try_jet();
        break;
    case F_TURN:
        ft++;
        if (ft == 6) face = (s8)(0 - face);
        if (ft >= 10) { form = F_ROBOT; mframe = MF_STAND; break; }
        mframe = TURN_SEQ[ft >> 1];
        break;
    case F_UP:
        ft++;
        if (ft >= 18) { form = F_JET; mframe = MF_JET; break; }
        mframe = (u8)(MF_XF1 + ft / 3U);
        break;
    case F_DOWN:
        ft++;
        if (ft >= 18) { form = F_ROBOT; mframe = MF_STAND; mvy = 0; on_ground = 0; break; }
        mframe = (u8)(MF_XF6 - ft / 3U);
        break;
    case F_JET:
        if (dirx) face = (s8)dirx;
        mvx = (s16)(dirx * 40); mvy = (s16)(diry * 36);
        if (dirx && diry) { mvx = (s16)(dirx * 30); mvy = (s16)(diry * 27); }
        set_box(1);
        move_mech();
        if (diry < 0) mframe = MF_JETUP;
        else if (diry > 0) mframe = MF_JETDN;
        else mframe = MF_JET;
        if ((press & J_B) && !(pad & J_A)) try_robot();
        break;
    }
    /* the laser: hold A */
    if ((pad & J_A) && !(pad & J_B) && fire_t == 0 && (form == F_ROBOT || form == F_JET)) {
        laser_fire();
        fire_t = 9;
    }
    if (energy == 0) {
        mode = G_DYING; mode_tk = 0; dying_t = 0;
        nbeam = 0; beam_t = 0; laser_clear();
        burst(mx, (s16)(my - 6), 1);
        sfx(SFX_BIGBOOM);
    }
}

/* ---------------------------------------------------------------- enemies */
static const s16 DX8[8] = { 100, 70, 0, -70, -100, -70, 0, 70 };
static const s16 DY8[8] = { 0, 70, 100, 70, 0, -70, -100, -70 };

static u8 n_active(void) { u8 i, n; n = 0; for (i = 0; i < E_MAX; i++) if (en[i].st) n++; return n; }

static ENEMY *new_enemy(u8 type, s16 x, s16 y, u8 sp) {
    u8 i;
    ENEMY *e;
    for (i = 0; i < E_MAX; i++)
        if (!en[i].st) {
            e = &en[i];
            e->st = 1; e->type = type; e->x = x; e->y = y; e->vx = 0; e->vy = 0; e->fx = 0; e->fy = 0;
            e->hp = E_HP[type]; e->tm = 0; e->t = (u8)(rand16() & 63U); e->fr = 0; e->flash = 0; e->sp = sp;
            e->dir = 1;
            if (mx < x) e->dir = -1;
            return e;
        }
    return 0;
}

static void wake_enemies(void) {
    const SPAWN *s;
    ENEMY *e;
    u8 i, n;
    s16 px, py;
    s = lv_spawn[cave];
    n = lv_nspawn[cave];
    for (i = 0; i < n; i++) {
        if (sp_state[i]) continue;
        /* widen to 16 bits BEFORE multiplying: cc900 does u8 * int in 8 bits, so x * 8
           wrapped at 256 and put every enemy in the first screen */
        px = (s16)((u16)s[i].x * 8U + 8U); py = (s16)((u16)s[i].y * 8U + 8U);
        if (s[i].type == EN_GUARDIAN || s[i].type == EN_BOSS) { px = (s16)((u16)s[i].x * 8U); py = (s16)((u16)s[i].y * 8U + 4U); }
        if (px < camx - 16 || px > camx + 176) continue;
        e = new_enemy(s[i].type, px, py, i);
        if (!e) return;
        sp_state[i] = 1;
        if (e->type == EN_BOSS) {
            boss_on = 1; boss_phase = 0; boss_hp = 32; boss_hpmax = 32; boss_i = (u8)(e - en);
            sfx(SFX_ALARM);
        } else if (e->type == EN_GUARDIAN) {
            boss_on = 1; boss_hpmax = (u16)(24U + (u16)cave * 4U); boss_hp = boss_hpmax; e->hp = (u8)boss_hpmax; boss_i = (u8)(e - en);
            sfx(SFX_ALARM);
        }
    }
    /* put the ones far off screen back to sleep */
    for (i = 0; i < E_MAX; i++) {
        e = &en[i];
        if (!e->st || e->type == EN_GUARDIAN || e->type == EN_BOSS) continue;
        if (e->x < camx - 64 || e->x > camx + 224) {
            e->st = 0;
            if (e->sp != 0xFF) sp_state[e->sp] = 0;
        }
    }
}

static void e_move(ENEMY *e, s16 r) {
    s16 n, st;
    n = sub_step(&e->fx, e->vx);
    while (n) {
        st = sgn(n);
        if (solid((s16)(e->x + st + st * r), e->y)) { e->vx = (s16)(0 - e->vx); e->dir = (s8)(0 - e->dir); e->fx = 0; break; }
        e->x = (s16)(e->x + st);
        n = (s16)(n - st);
    }
    n = sub_step(&e->fy, e->vy);
    while (n) {
        st = sgn(n);
        if (solid(e->x, (s16)(e->y + st + st * r))) { e->vy = (s16)(0 - e->vy); e->fy = 0; break; }
        e->y = (s16)(e->y + st);
        n = (s16)(n - st);
    }
}
static void home(ENEMY *e, s16 maxx, s16 maxy, u8 every) {
    s16 dx, dy;
    if (e->t % every) return;
    dx = (s16)(mx - e->x); dy = (s16)((my - 6) - e->y);
    e->vx = clampv((s16)(e->vx + sgn(dx) * 2), (s16)(0 - maxx), maxx);
    e->vy = clampv((s16)(e->vy + sgn(dy) * 2), (s16)(0 - maxy), maxy);
    if (dx < 0) e->dir = -1; else e->dir = 1;
}

static u8 big_frame(ENEMY *e) {
    if (e->type == EN_GUARDIAN) return (u8)(EF_GUARDIAN + ((e->t >> 3) % 3U));
    if (boss_phase == 0) return (u8)(EF_BOSS + ((e->t >> 3) & 3U));
    if (boss_phase == 1) return (u8)(EF_BOSS + 4 + ((e->t >> 3) % 3U));
    return (u8)(EF_BOSS + 7 + ((e->t >> 3) % 3U));
}

static void enemy_tick(u8 i) {
    ENEMY *e;
    s16 dx, dy, d, r;
    u8 k, w;
    COST(600);
    e = &en[i];
    e->t++;
    if (e->flash) e->flash--;
    dx = (s16)(mx - e->x); dy = (s16)((my - 6) - e->y);
    d = (s16)(absv(dx) + absv(dy));
    r = e_rad(e->type);
    switch (e->type) {
    case EN_HEXER:
        if (d < 130) home(e, 10, 8, 4);
        e_move(e, r);
        e->fr = (u8)(EF_HEXER + ((e->t >> 3) & 3U));
        break;
    case EN_DRONE:
        if (d < 160) home(e, 16, 12, 3);
        e_move(e, r);
        e->fr = (u8)(EF_DRONE + ((e->t >> 2) & 3U));
        break;
    case EN_CHEVRON:
        if (d < 150) {
            e->vx = (s16)(e->dir * 22);
            e->vy = (s16)(sgn(dy) * 6);
        }
        e_move(e, r);
        e->fr = (u8)(EF_CHEVRON + ((e->t >> 3) & 3U));
        break;
    case EN_SPLIT:
        if (e->t & 64U) e->vy = 4; else e->vy = -4;
        e_move(e, r);
        w = (u8)(e->t & 127U);
        if (w >= 104) e->fr = (u8)(EF_SPLIT + 1 + (w - 104U) / 8U); else e->fr = EF_SPLIT;
        if (e->fr > EF_SPLIT + 3) e->fr = EF_SPLIT + 3;
        if (w == 120 && d < 150) fire_shot(e->x, e->y, mx, (s16)(my - 6), 22);
        break;
    case EN_STACKER:
        w = (u8)(e->t & 127U);
        if (w < 80) e->fr = EF_STACKER; else if (w < 96) e->fr = EF_STACKER + 1; else e->fr = EF_STACKER + 2;
        if (w == 100 && d < 150) {
            fire_shot(e->x, e->y, mx, (s16)(my - 6), 20);
            fire_shot(e->x, e->y, mx, (s16)(my - 30), 20);
            fire_shot(e->x, e->y, mx, (s16)(my + 18), 20);
        }
        break;
    case EN_CRAWLER:
        e->vx = (s16)(e->dir * 8);
        if (solid((s16)(e->x + e->dir * 9), e->y) || !solid((s16)(e->x + e->dir * 9), (s16)(e->y + 10))) {
            e->dir = (s8)(0 - e->dir); e->vx = (s16)(0 - e->vx);
        }
        e_move(e, r);
        e->fr = (u8)(EF_CRAWLER + ((e->t >> 3) & 1U));
        break;
    case EN_TURRET:
        if (dx < 0) e->dir = -1; else e->dir = 1;
        if (dy < -40) e->fr = EF_TURRET + 2; else if (dy < -12) e->fr = EF_TURRET + 1; else e->fr = EF_TURRET;
        if ((e->t & 63U) == 0 && d < 150) fire_shot((s16)(e->x + e->dir * 7), (s16)(e->y - 3), mx, (s16)(my - 6), 22);
        break;
    case EN_SPAWNER:
        if (e->t >= 240) e->fr = EF_SPAWNER + 2; else if (e->t >= 208) e->fr = EF_SPAWNER + 1; else e->fr = EF_SPAWNER;
        if (e->t == 255 && d < 170 && n_active() < 9) {          /* keep enough sprites for everyone */
            if (solid((s16)(e->x - 14), e->y)) new_enemy(EN_DRONE, (s16)(e->x + 16), e->y, 0xFF);
            else new_enemy(EN_DRONE, (s16)(e->x - 16), e->y, 0xFF);
        }
        break;
    case EN_GUARDIAN:
        if ((e->t & 1U) == 0) { e->vy = (s16)(sgn(dy) * 6); e->vx = 0; e_move(e, 16); }
        e->tm++;
        if (e->tm >= 44) {
            e->tm = 0;
            fire_shot(e->x, e->y, mx, (s16)(my - 6), 22);
            fire_shot(e->x, e->y, mx, (s16)(my - 34), 22);
            fire_shot(e->x, e->y, mx, (s16)(my + 22), 22);
        }
        e->fr = big_frame(e);
        break;
    case EN_BOSS:
        e->tm++;
        if (boss_phase == 0) {
            e->vy = (s16)(sgn(dy) * 4);
            e_move(e, 18);
            if (e->tm >= 36) {
                e->tm = 0;
                fire_shot((s16)(e->x - 14), (s16)(e->y - 14), mx, (s16)(my - 6), 22);
                fire_shot((s16)(e->x - 14), (s16)(e->y + 14), mx, (s16)(my - 6), 22);
            }
        } else if (boss_phase == 1) {
            e->vy = (s16)(sgn(dy) * 6);
            e_move(e, 18);
            if (e->tm >= 60) {
                e->tm = 0;
                for (k = 0; k < 8; k++) fire_shot(e->x, e->y, (s16)(e->x + DX8[k]), (s16)(e->y + DY8[k]), 18);
            }
        } else {
            home(e, 12, 12, 2);
            e_move(e, 12);
            if (e->tm >= 40) { e->tm = 0; fire_shot(e->x, e->y, mx, (s16)(my - 6), 26); }
        }
        e->fr = big_frame(e);
        break;
    }
    /* touching you hurts (the box was set once this frame in play_tick) */
    if (e->x + r > mx + bx0 && e->x - r < mx + bx1 && e->y + r > my + by0 && e->y - r < my + by1) {
        if (e->type == EN_GUARDIAN || e->type == EN_BOSS) hurt(60); else hurt(30);
    }
}

static void shots_tick(void) {
    u8 i;
    SHOT *s;
    for (i = 0; i < S_MAX; i++) {
        s = &shot[i];
        if (!s->on) continue;
        s->t++;
        s->x = (s16)(s->x + sub_step(&s->fx, s->vx));
        s->y = (s16)(s->y + sub_step(&s->fy, s->vy));
        if (s->t > 220 || solid(s->x, s->y) || s->x < camx - 16 || s->x > camx + 176 || s->y < camy - 16 || s->y > camy + 160) { s->on = 0; continue; }
        if (s->x > mx + bx0 && s->x < mx + bx1 && s->y > my + by0 && s->y < my + by1) { s->on = 0; hurt(40); }
    }
}

static void fx_tick(void) {
    u8 i;
    for (i = 0; i < FX_MAX; i++) if (fx[i].t) { fx[i].t++; if (fx[i].t > 15) fx[i].t = 0; }
}

/* ---------------------------------------------------------------- camera and HUD */
static void camera(u8 snap) {
    s16 tx, ty;
    tx = clampv((s16)(mx - 80 + face * 20), 0, CAM_MAXX);
    ty = clampv((s16)(my - 76), 0, CAM_MAXY);
    if (snap) { camx = tx; camy = ty; return; }
    camx = (s16)(camx + clampv((s16)(tx - camx), -4, 4));
    camy = (s16)(camy + clampv((s16)(ty - camy), -4, 4));
}

static void hud(u8 force) {
    char b[8];
    u16 pct;
    u8 x, pal;
    pct = (u16)((energy + 9U) / 10U);
    if (force) for (x = 0; x < 20; x++) MAP1[18 * 32 + x] = (u16)(UI_BASE + T_PANEL);
    if (force || pct != hud_en) {
        hud_en = pct;
        put_text(0, 18, "EN", P1_TEXT);
        pal = P1_GREEN;
        if (energy < 250) pal = P1_ORANGE;
        put_bar(2, 18, energy, ENERGY_MAX, 6, pal);
        num_str(b, pct, 3);
        put_text(8, 18, b, P1_TEXT);
    }
    if (force || shield != hud_sh) {
        hud_sh = shield;
        if (shield) put_text(12, 18, "SH", P1_GREEN); else put_text(12, 18, "SH", P1_DIM);
    }
    if (boss_on) {
        if (force || boss_hp != hud_boss || hud_score != 0xFFFFU) {
            hud_boss = boss_hp; hud_score = 0xFFFFU;
            put_bar(14, 18, boss_hp, boss_hpmax, 6, P1_RED);
        }
    } else if (force || score != hud_score) {
        hud_score = score;
        num_str(b, score, 5);
        b[5] = '0'; b[6] = 0;
        put_text(14, 18, b, P1_TEXT);
    }
}

/* ---------------------------------------------------------------- caves */
static void start_cave(u8 c) {
    u16 k;
    s16 x;
    cave = c;
    lmap = lv_map[cave];
    for (k = 0; k < sizeof broken; k++) broken[k] = 0;
    for (k = 0; k < 64; k++) sp_state[k] = 0;
    for (k = 0; k < E_MAX; k++) en[k].st = 0;
    for (k = 0; k < S_MAX; k++) shot[k].on = 0;
    for (k = 0; k < FX_MAX; k++) fx[k].t = 0;
    nbeam = 0; beam_t = 0; laser_clear();
    boss_on = 0; boss_phase = 0; bshown_fr = 0xFF;
    mx = 40; my = (s16)(240 - RB_Y1 - 1); mfx = 0; mfy = 0; mvx = 0; mvy = 0;
    face = 1; form = F_ROBOT; ft = 0; mframe = MF_STAND; on_ground = 1;
    shield = 0; hurt_t = 0; fire_t = 0;
    if (energy < 600) energy = 600;
    camera(1);
    col_lo = (s16)(((u16)camx >> 3) - 1);
    col_hi = (s16)(col_lo + 22);
    for (x = col_lo; x <= col_hi; x++) load_column(x);
    clear_text();
    hud(1);
}

static u8 rot;
static void draw_world(void) {
    u8 i, k, f, pal;
    ENEMY *e;
    spn = 0;
    for (i = 0; i < S_MAX; i++)
        if (shot[i].on) spr(FX_BASE + FX_SHOT, (s16)(shot[i].x - camx - 4), (s16)(shot[i].y - camy - 4), SP_SHOT, 0);
    for (i = 0; i < FX_MAX; i++)
        if (fx[i].t) {
            if (fx[i].big) {
                f = FX_BIG;
                if (fx[i].t > 10) f = FX_BURST1;
                spr((u16)(FX_BASE + f), (s16)(fx[i].x - camx - 8), (s16)(fx[i].y - camy - 8), SP_BURST, 0);
                spr((u16)(FX_BASE + f), (s16)(fx[i].x - camx), (s16)(fx[i].y - camy - 8), SP_BURST, 0x80);
                spr((u16)(FX_BASE + f), (s16)(fx[i].x - camx - 8), (s16)(fx[i].y - camy), SP_BURST, 0x40);
                spr((u16)(FX_BASE + f), (s16)(fx[i].x - camx), (s16)(fx[i].y - camy), SP_BURST, 0xC0);
            } else {
                f = FX_BURST0;
                if (fx[i].t > 5) f = FX_BURST1;
                if (fx[i].t > 10) f = FX_BURST2;
                spr((u16)(FX_BASE + f), (s16)(fx[i].x - camx - 4), (s16)(fx[i].y - camy - 4), SP_BURST, 0);
            }
        }
    if (shield && (mode_tk & 8U)) set_pal(SPAL, SP_MECH, 0, 0x0BFB, 0x0686, 0x0FFF);
    else set_pal(SPAL, SP_MECH, 0, PAL_MECH_1, PAL_MECH_2, PAL_MECH_3);
    draw_mech();
    /* the big one first so it gets its sprites, then the rest */
    for (i = 0; i < E_MAX; i++) {
        e = &en[i];
        if (!e->st || (e->type != EN_GUARDIAN && e->type != EN_BOSS)) continue;
        pal = SP_BOSS;
        if (e->type == EN_GUARDIAN) pal = SP_ENEMY;
        if (e->flash) pal = SP_FLASH;
        draw_enemy(e, e->fr, pal);
    }
    /* small ones last, starting somewhere new each frame: if sprites run out,
       they flicker instead of the same one vanishing */
    rot++;
    if (rot >= E_MAX) rot = 0;
    for (k = 0; k < E_MAX; k++) {
        i = (u8)(k + rot);
        if (i >= E_MAX) i = (u8)(i - E_MAX);
        e = &en[i];
        if (!e->st || e->type == EN_GUARDIAN || e->type == EN_BOSS) continue;
        pal = SP_ENEMY;
        if (e->flash) pal = SP_FLASH;
        draw_enemy(e, e->fr, pal);
    }
    spr_end();
    R_S2X = (u8)((u16)camx & 255U);
    R_S2Y = (u8)((u16)camy & 255U);
}

static void play_tick(void) {
    u8 i;
    mech_tick();
    camera(0);
    stream_map();
    if ((mode_tk & 3U) == 0) wake_enemies();
    set_box(mech_is_jet());
    for (i = 0; i < E_MAX; i++) if (en[i].st) enemy_tick(i);
    shots_tick();
    fx_tick();
    if (beam_t) { beam_t--; if (beam_t == 0) { nbeam = 0; laser_clear(); } }
}

/* ---------------------------------------------------------------- screens */
static const char * const CAVE_NUM[10] = { "CAVE 1", "CAVE 2", "CAVE 3", "CAVE 4", "CAVE 5", "CAVE 6", "CAVE 7", "CAVE 8", "CAVE 9", "CAVE 10" };
static const u8 TITLE_SPIN[8] = { MF_STAND, MF_TURN30, MF_TURN60, MF_TURN90, MF_TURN90, MF_TURN60, MF_TURN30, MF_STAND };

static void blank_world(void) {
    u16 k;
    for (k = 0; k < 32 * 32; k++) MAP2[k] = 0;
    for (k = 0; k < 32 * 32; k++) MAP1[k] = (u16)(UI_BASE + T_BLANK);
    R_S2X = 0; R_S2Y = 0;
    hide_all();
    nlused = 0;
    for (k = 0; k < 18 * 32; k++) lcell[k] = 0xFF;
}

static void go_title(void) {
    blank_world();
    mode = G_TITLE; mode_tk = 0;
    put_centre(2, "REDXEHT", P1_GREEN);
    put_centre(4, "A MECH. TEN CAVES.", P1_DIM);
    put_centre(17, "STUDIO SO NOT KANSAI", P1_DIM);
}

static void title_frame(void) {
    char b[12];
    u8 k;
    if ((mode_tk & 31U) == 0) {
        if (mode_tk & 32U) put_centre(13, "PRESS A", P1_TEXT); else clear_row(13);
    }
    if (best_cave > 0) {
        put_text(4, 15, "<", P1_DIM); put_text(15, 15, ">", P1_DIM);
        for (k = 0; k < 10; k++) b[k] = ' ';
        b[10] = 0;
        put_text(5, 15, b, P1_TEXT);
        put_centre(15, CAVE_NUM[cave], P1_TEXT);
        if ((press & J_LEFT) && cave > 0) { cave--; sfx(SFX_MOVE); }
        if ((press & J_RIGHT) && cave < best_cave) { cave++; sfx(SFX_MOVE); }
    }
    if (press & J_A) {
        sfx(SFX_OK);
        energy = ENERGY_MAX; score = 0;
        hide_all();
        start_cave(cave);
        mode = G_INTRO; mode_tk = 0;
    }
}

static void intro_frame(void) {
    if (mode_tk == 1) {
        put_centre(7, CAVE_NUM[cave], P1_GREEN);
        put_centre(9, lv_name[cave], P1_TEXT);
    }
    if (mode_tk > 100 || (mode_tk > 20 && (press & J_A))) { clear_text(); mode = G_PLAY; mode_tk = 0; }
}

static void clear_frame(void) {
    u8 i;
    if (mode_tk == 1) {
        for (i = 0; i < S_MAX; i++) shot[i].on = 0;
        put_centre(8, "CAVE CLEAR", P1_GREEN);
        sfx(SFX_CLEAR);
    }
    if ((mode_tk & 15U) == 0 && mode_tk < 60) burst((s16)(en[boss_i].x + (s16)(rand16() & 31U) - 16), (s16)(en[boss_i].y + (s16)(rand16() & 31U) - 16), 1);
    fx_tick();
    if (mode_tk > 160) {
        cave++;
        if (cave > best_cave) best_cave = cave;
        start_cave(cave);
        mode = G_INTRO; mode_tk = 0;
    }
}

static void dying_frame(void) {
    fx_tick();
    if ((mode_tk & 7U) == 0 && mode_tk < 64) { burst((s16)(mx + (s16)(rand16() & 31U) - 16), (s16)(my + (s16)(rand16() & 31U) - 22), 1); sfx(SFX_BOOM); }
    if (mode_tk > 100) {
        mode = G_OVER; mode_tk = 0;
        put_centre(7, "GAME OVER", P1_ORANGE);
        put_centre(10, "A: TRY AGAIN", P1_TEXT);
        put_centre(12, "OPTION: TITLE", P1_DIM);
    }
}

static void over_frame(void) {
    if (mode_tk < 30) return;
    if (press & J_A) {
        sfx(SFX_OK);
        energy = ENERGY_MAX; score = 0;
        start_cave(cave);
        mode = G_INTRO; mode_tk = 0;
    } else if (press & J_OPTION) go_title();
}

static void end_frame(void) {
    char b[8];
    ENEMY *e;
    e = &en[boss_i];
    fx_tick();
    if ((mode_tk & 7U) == 0 && mode_tk < 120) { burst((s16)(e->x + (s16)(rand16() & 63U) - 32), (s16)(e->y + (s16)(rand16() & 63U) - 32), 1); sfx(SFX_BOOM); }
    if (mode_tk == 140) {
        sfx(SFX_CLEAR);
        put_centre(4, "AXIOM IS DOWN", P1_GREEN);
        put_centre(6, "THE CAVES ARE QUIET", P1_TEXT);
        num_str(b, score, 5); b[5] = '0'; b[6] = 0;
        put_centre(9, "SCORE", P1_DIM);
        put_centre(10, b, P1_TEXT);
        put_centre(13, "THANKS FOR PLAYING", P1_TEXT);
    }
    if (mode_tk > 300 && (press & J_A)) { cave = 0; go_title(); }
}

/* ---------------------------------------------------------------- setup and the loop */
static void load_gfx(void) {
    u8 i;
    const char *fc;
    u16 k;
    for (k = 0; k < 8; k++) TRAM[k] = 0;
    InstallTileSetAt((const unsigned short (*)[8])ui_tiles, (u16)(N_UI * 8), UI_BASE);
    InstallTileSetAt((const unsigned short (*)[8])bg_tiles, (u16)(N_BG * 8), BG_BASE);
    InstallTileSetAt((const unsigned short (*)[8])fx_tiles, (u16)(N_FX * 8), FX_BASE);
    InstallTileSetAt((const unsigned short (*)[8])st_tiles, (u16)(N_ST_TILES * 8), ST_BASE);
    /* plane 2: the cave */
    set_pal(PAL2, 0, 0, 0x0433, 0x0665, 0x0211);     /* rock: body, edge light, edge shadow */
    set_pal(PAL2, 1, 0, 0x0433, 0x0665, 0x05C3);     /* rock with a green-lit seam */
    set_pal(PAL2, 2, 0, 0x0433, 0x0665, 0x0369);     /* cracked rock */
    /* plane 1: text, bars, the laser. colour 2 is the black panel behind text */
    set_pal(PAL1, P1_TEXT, 0, 0x0FFF, 0x0100, 0x0333);
    set_pal(PAL1, P1_GREEN, 0, 0x06F5, 0x0100, 0x0333);
    set_pal(PAL1, P1_RED, 0, 0x034F, 0x0100, 0x0333);
    set_pal(PAL1, P1_ORANGE, 0, 0x00AF, 0x0100, 0x0333);
    set_pal(PAL1, P1_LASER, 0, 0x06F5, 0x06F5, 0x06F5);
    set_pal(PAL1, P1_DIM, 0, 0x0666, 0x0100, 0x0222);
    /* sprites */
    set_pal(SPAL, SP_MECH, 0, PAL_MECH_1, PAL_MECH_2, PAL_MECH_3);
    set_pal(SPAL, SP_ENEMY, 0, PAL_ENEMY_1, PAL_ENEMY_2, PAL_ENEMY_3);
    set_pal(SPAL, SP_BOSS, 0, PAL_BOSS_1, PAL_BOSS_2, PAL_BOSS_3);
    set_pal(SPAL, SP_SHOT, 0, 0x0FFF, 0x0CCC, 0x0888);
    set_pal(SPAL, SP_FLASH, 0, 0x0FFF, 0x0FFF, 0x0FFF);
    set_pal(SPAL, SP_BURST, 0, 0x0FFF, 0x00AF, 0x00FF);
    R_BGPAL = 0x0100;
    R_BGCTL = 0x80;
    R_S1X = 0; R_S1Y = 0;
    fc = FONT_CHARS;
    k = 0;
    for (i = 0; fc[i]; i++) if (fc[i] == ' ') k = i;
    for (i = 0; i < 64; i++) char_tile[i] = (u8)k;
    for (i = 0; fc[i]; i++) char_tile[((u8)fc[i] - 32) & 63] = i;
}

void main(void) {
    u8 vb, now, el, i;
    InitNGPC();
    SysSetSystemFont();
    ClearScreen(SCR_1_PLANE);
    ClearScreen(SCR_2_PLANE);
    rnd = 0xACE1U;
    load_gfx();
    sound_init();
    mbuf = 0; mshown = 0xFF; bbuf = 0; bshown_fr = 0xFF; spn_last = 64;
    cave = 0; best_cave = 0; paused = 0; energy = ENERGY_MAX; score = 0;
    nlused = 0;
    go_title();
    prev = 0;
    vb = VBCounter;
    while (1) {
        while (VBCounter == vb) ;
        now = VBCounter;
        el = (u8)(now - vb);
        vb = now;
        if (el > 2) el = 2;
        sfx_flush();
        for (i = 0; i < el; i++) {
            pad = JOYPAD;
            press = (u8)(pad & (u8)~prev);
            prev = pad;
            rand16();
            if (mode == G_PLAY && (press & J_OPTION)) {
                paused = (u8)(paused ^ 1U);
                if (paused) {
                    char fb[8];
                    put_centre(8, "PAUSE", P1_TEXT);
                    fb[0] = 'F'; fb[1] = 'P'; fb[2] = 'S'; fb[3] = ' ';
                    fb[4] = (char)('0' + fps / 10U); fb[5] = (char)('0' + fps % 10U); fb[6] = 0;
                    put_centre(10, fb, P1_DIM);
                } else { clear_row(8); clear_row(10); }
            }
            if (paused) continue;
            mode_tk++;
            if (mode == G_TITLE) title_frame();
            else if (mode == G_INTRO) intro_frame();
            else if (mode == G_PLAY) play_tick();
            else if (mode == G_CLEAR) clear_frame();
            else if (mode == G_DYING) dying_frame();
            else if (mode == G_OVER) over_frame();
            else if (mode == G_END) end_frame();
        }
        if (mode == G_TITLE) {
            /* the mech turns round on the title */
            spn = 0;
            camx = 0; camy = 0; mx = 80; my = 80;
            mframe = TITLE_SPIN[(mode_tk >> 4) & 7U];
            face = 1;
            if ((mode_tk >> 7) & 1U) face = -1;
            draw_mech();
            spr_end();
        } else {
            draw_world();
            hud(0);
        }
        frames_drawn++;
        /* frames drawn in the last second, for the pause screen */
        fps_n++;
        fps_vb = (u8)(fps_vb + el);
        if (fps_vb >= 60) { fps = fps_n; fps_n = 0; fps_vb = 0; }
    }
}
