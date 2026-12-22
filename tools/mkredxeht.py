#!/usr/bin/env python3
"""REDXEHT game data: renders every sprite frame from the polygon models and writes
src/rx_data.c / src/rx_data.h. Run after mklevels.py (which writes src/levels.c/.h).

  mech:    36 px polygon mech, 5x5-tile frames, double-buffered sprite pool in the game
  enemies: small ones (16x16) and the spawner (24x24) live in tile RAM all the time;
           the guardian (32x32) and AXIOM (48x48) are copied into a double buffer
  tiles:   plane 2 cave tiles, plane 1 font and bars, sprite FX
All art original."""
import os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkmech_dry as M
import mkmech36 as N
import mkboss as B
from font5 import FONT5

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
SRC = os.path.join(ROOT, 'src')

def ngpc(rgb):
    r, g, b = rgb
    return (b >> 4) << 8 | (g >> 4) << 4 | (r >> 4)

def words(t):
    w = []
    for y in range(8):
        v = 0
        for x in range(8):
            v = (v << 2) | int(t[y * 8 + x])
        w.append(v)
    return w

def cut(idx):
    H, W = idx.shape
    out = []
    for r in range(H // 8):
        for c in range(W // 8):
            t = idx[r * 8:(r + 1) * 8, c * 8:(c + 1) * 8]
            out.append(None if not t.any() else tuple(int(v) for v in t.flatten()))
    return out

class TileSet:
    def __init__(self): self.tiles = []; self.ids = {}
    def add(self, t):
        if t not in self.ids: self.ids[t] = len(self.tiles); self.tiles.append(t)
        return self.ids[t]
    def slots(self, idx):
        return [0xFFFF if t is None else self.add(t) for t in cut(idx)]

def bbox(idx, hx, hy):
    ys, xs = np.nonzero(idx)
    return (int(xs.min()) - hx, int(ys.min()) - hy, int(xs.max()) - hx, int(ys.max()) - hy)

# ------------------------------------------------------------------ mech
JUMP = dict(M.ROBOT, fthigh=-20, fshin=-140, bthigh=-60, bshin=-150, hy=1.0, rupper=-60, rfore=-10, lupper=-40, lfore=10)
MECH = ([('STAND', M.ROBOT, 0)] + [('WALK%d' % i, p, 0) for i, p in enumerate(M.WALK)] +
        [('TURN%d' % t, M.ROBOT, t) for t in (30, 60, 90)] +
        [('XF%d' % i, p, 0) for i, p in enumerate(M.TRANSFORM) if i > 0] +
        [('JET', M.JETS[0], 0), ('JETUP', M.JETS[1], 0), ('JETDN', M.JETS[2], 0), ('JUMP', JUMP, 0)])
HIP_X, HIP_Y = N.HIPX, N.FH - 1 - N.HIPY          # hip in the frame, from the top-left

# ------------------------------------------------------------------ enemies
def er(parts, W, H, oy=None, s=1.0):
    return M.render(N.xform(parts, np.eye(3), s), W, H, W // 2, H // 2 if oy is None else oy)

ENEMY = [  # name, frames (index images), big?
    ('HEXER', [er(N.hexer(a), 16, 16) for a in (0, 30, 60, 90)], 0),
    ('CHEVRON', [er(N.chevron(a), 16, 16) for a in (0, 45, 90, 135)], 0),
    ('SPLIT', [er(N.splitring(a), 16, 16) for a in (0, 30, 60, 90)], 0),
    ('STACKER', [er(N.stacker(t), 16, 16) for t in (0, 1, 2)], 0),
    ('DRONE', [er(M.drone(a), 16, 16, s=0.9) for a in (0, 45, 90, 135)], 0),
    ('CRAWLER', [er(M.crawler(i), 16, 16, 1) for i in (0, 1)], 0),
    ('TURRET', [er(M.turret(a), 16, 16, 1) for a in (0, 25, 50)], 0),
    ('SPAWNER', [er(M.spawner(p), 24, 24) for p in (0.0, 0.5, 1.0)], 0),
    ('GUARDIAN', [er(M.guardian(i * 15), 32, 32) for i in range(3)], 1),
    ('BOSS', [B.rend(p) for _, frs in B.PHASES for p in frs], 1),
]

# ------------------------------------------------------------------ tiles
def tile(rows):
    return tuple(int(c) for r in rows for c in r)

def bg_tiles():
    rock = ['22222221', '21111113', '21111113', '21111113', '21111113', '21111113', '21111113', '13333333']
    seam = ['22222221', '21111111', '21111111', '21333311', '21111111', '21111111', '21111111', '11111111']
    crack = ['22222221', '21131113', '21113113', '21311313', '23111131', '21311113', '21131113', '13333333']
    return [tile(rock), tile(seam), tile(crack)]

FONT_CHARS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ/ :.+-'!<>"
def glyph(ch):
    g = FONT5[ch]
    t = [[2] * 8 for _ in range(8)]
    w = len(g[0]) if g else 0
    x0 = (8 - w) // 2
    for y, row in enumerate(g):
        for x, c in enumerate(row):
            if c == '#': t[y][x0 + x] = 1
    return tuple(v for r in t for v in r)

def ui_tiles():
    U = [glyph(c) for c in FONT_CHARS]
    bar0 = len(U)
    for n in range(9):                                   # energy / boss bar, 0..8 px filled
        t = [[2] * 8 for _ in range(8)]
        for x in range(8):
            for y in range(2, 6): t[y][x] = 1 if x < n else 3
        U.append(tuple(v for r in t for v in r))
    blank = len(U); U.append(tuple([0] * 64))
    panel = len(U); U.append(tuple([2] * 64))
    return U, bar0, blank, panel

def fx_tiles():
    shot = ['00000000', '00000000', '00000000', '00011000', '00011000', '00000000', '00000000', '00000000']
    b0 = ['00000000', '00011000', '00122100', '01233210', '01233210', '00122100', '00011000', '00000000']
    b1 = ['10000001', '01000010', '00200200', '00033000', '00033000', '00200200', '01000010', '10000001']
    b2 = ['10000001', '00000000', '00000000', '00000000', '00000000', '00000000', '00000000', '10000001']
    big = ['00011000', '00122100', '01233210', '12333321', '12333321', '01233210', '00122100', '00011000']
    return [tile(shot), tile(b0), tile(b1), tile(b2), tile(big)]

# ------------------------------------------------------------------ emit
def arr_tiles(name, tiles):
    L = ['const u16 %s[%d][8] = {' % (name, max(1, len(tiles)))]
    for t in tiles: L.append('  {%s},' % ','.join('0x%04X' % w for w in words(t)))
    if not tiles: L.append('  {0}')
    L.append('};')
    return L

def main():
    C = ['/* generated by tools/mkredxeht.py: do not edit */', '#include "ngpc.h"', '#include "rx_data.h"', '']
    Hh = ['/* generated by tools/mkredxeht.py: do not edit */', '#ifndef RX_DATA_H', '#define RX_DATA_H', '#include "ngpc.h"', '']
    # mech
    mt = TileSet(); mframes = []; pool = 0
    for name, p, turn in MECH:
        idx = N.mech36(p, turn)
        s = mt.slots(idx); mframes.append((name, s, idx)); pool = max(pool, sum(1 for v in s if v != 0xFFFF))
    stand = mframes[0][2]; jet = [f for f in mframes if f[0] == 'JET'][0][2]
    rb = bbox(stand, HIP_X, HIP_Y); jb = bbox(jet, HIP_X, HIP_Y)
    rh = max(-rb[0], rb[2]) - 2; jh = max(-jb[0], jb[2]) - 1
    Hh += ['#define M_COLS 5', '#define M_SLOTS 25', '#define M_HIPX %d' % HIP_X, '#define M_HIPY %d' % HIP_Y,
           '#define MECH_POOL %d' % pool, '#define N_MECH_TILES %d' % len(mt.tiles)]
    for i, (name, s, _) in enumerate(mframes): Hh.append('#define MF_%s %d' % (name, i))
    Hh.append('#define N_MF %d' % len(mframes))
    Hh += ['/* boxes round the hip: robot standing, jet level (x0, y0, x1, y1) */',
           '/* symmetric in x, so turning round never pushes the box into a wall */',
           '#define RB_X0 (%d)' % -rh, '#define RB_Y0 (%d)' % rb[1], '#define RB_X1 (%d)' % rh, '#define RB_Y1 (%d)' % rb[3],
           '#define JB_X0 (%d)' % -jh, '#define JB_Y0 (%d)' % jb[1], '#define JB_X1 (%d)' % jh, '#define JB_Y1 (%d)' % jb[3],
           '/* where the laser leaves: the chest lens (robot), the nose (jet) */',
           '#define EMIT_RX 4', '#define EMIT_RY (-8)', '#define EMIT_JX %d' % (jb[2] - 1), '#define EMIT_JY (-6)',
           'typedef struct { u16 slot[25]; } MFRAME;', 'extern const u16 mech_tiles[][8];', 'extern const MFRAME mech_frames[];', '']
    C += arr_tiles('mech_tiles', mt.tiles)
    C.append('const MFRAME mech_frames[%d] = {' % len(mframes))
    for name, s, _ in mframes: C.append('  {{%s}}, /* %s */' % (','.join(str(v) for v in s), name))
    C.append('};')
    # enemies
    st = TileSet(); bt = TileSet(); eframes = []; slots = []; bigpool = 0
    Hh.append('typedef struct { u8 w, h, big; u16 first; } EFRAME;   /* w, h in tiles */')
    for name, frs, big in ENEMY:
        Hh.append('#define EF_%s %d' % (name, len(eframes)))
        Hh.append('#define EN_%s_FRAMES %d' % (name, len(frs)))
        for idx in frs:
            ts = bt if big else st
            s = ts.slots(idx)
            if big: bigpool = max(bigpool, sum(1 for v in s if v != 0xFFFF))
            eframes.append((idx.shape[1] // 8, idx.shape[0] // 8, big, len(slots), name))
            slots += s
    Hh += ['#define N_EF %d' % len(eframes), '#define N_ST_TILES %d' % len(st.tiles), '#define N_BIG_TILES %d' % len(bt.tiles),
           '#define BIG_POOL %d' % bigpool,
           'extern const u16 st_tiles[][8];', 'extern const u16 big_tiles[][8];', 'extern const EFRAME eframes[];', 'extern const u16 en_slots[];', '']
    C += arr_tiles('st_tiles', st.tiles) + arr_tiles('big_tiles', bt.tiles)
    C.append('const EFRAME eframes[%d] = {' % len(eframes))
    for w, h, big, first, name in eframes: C.append('  {%d,%d,%d,%d}, /* %s */' % (w, h, big, first, name))
    C.append('};')
    C.append('const u16 en_slots[%d] = {' % len(slots))
    for k in range(0, len(slots), 24): C.append('  ' + ','.join(str(v) for v in slots[k:k + 24]) + ',')
    C.append('};')
    # plane and fx tiles
    bg = bg_tiles(); U, bar0, blank, panel = ui_tiles(); fx = fx_tiles()
    C += arr_tiles('bg_tiles', bg) + arr_tiles('ui_tiles', U) + arr_tiles('fx_tiles', fx)
    Hh += ['#define N_BG %d' % len(bg), '#define BG_ROCK 0', '#define BG_SEAM 1', '#define BG_CRACK 2',
           '#define N_UI %d' % len(U), '#define T_BAR0 %d' % bar0, '#define T_BLANK %d' % blank, '#define T_PANEL %d' % panel,
           '#define FONT_CHARS "%s"' % FONT_CHARS,
           '#define N_FX %d' % len(fx), '#define FX_SHOT 0', '#define FX_BURST0 1', '#define FX_BURST1 2', '#define FX_BURST2 3', '#define FX_BIG 4',
           'extern const u16 bg_tiles[][8];', 'extern const u16 ui_tiles[][8];', 'extern const u16 fx_tiles[][8];', '']
    # palettes, as NGPC 0x0BGR
    P = lambda name, d: Hh.append('#define %s_1 0x%04X\n#define %s_2 0x%04X\n#define %s_3 0x%04X' % (
        name, ngpc(d[1]), name, ngpc(d[2]), name, ngpc(d[3])))
    P('PAL_MECH', N.PAL); P('PAL_ENEMY', N.EPAL); P('PAL_BOSS', B.BPAL)
    Hh += ['#endif', '']
    open(os.path.join(SRC, 'rx_data.c'), 'w').write('\n'.join(C) + '\n')
    open(os.path.join(SRC, 'rx_data.h'), 'w').write('\n'.join(Hh))
    static = len(st.tiles)
    print('mech: %d frames, %d tiles, pool %d sprites; robot box %s, jet box %s' % (len(mframes), len(mt.tiles), pool, rb, jb))
    for name, s, _ in mframes: print('   %-6s %2d sprites' % (name, sum(1 for v in s if v != 0xFFFF)))
    print('enemies: %d frames, %d static tiles, %d big tiles (copied), big pool %d sprites' % (len(eframes), static, len(bt.tiles), bigpool))
    print('ui %d tiles, bg %d, fx %d' % (len(U), len(bg), len(fx)))

if __name__ == '__main__':
    main()
