#!/usr/bin/env python3
"""REDXEHT: ten caves. Each is a strip 240 x 32 tiles (12 screens wide, the scroll plane's
full 32 rows tall, so only columns need streaming). Layouts are generated from a seed per
cave by themed builders, then every cave is checked: the mech must be able to get from
the start to the guardian (or boss) room using walk, jump, fall, transform and flight.

Outputs: src/levels.c + src/levels.h (column-major tile codes + spawn lists),
design/levels_overview.png, design/level_XX.png. All layouts original."""
import os, sys, random
from collections import deque
import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..')
W, H = 240, 32
E, ROCK, SEAM, CRACK = 0, 1, 2, 3          # tile codes; CRACK = shoot to break
ROBOT_H, ROBOT_W = 5, 3                    # 36 px mech, in tiles (with a little slack)
JET_H, JET_W = 3, 5
JUMP = 6                                   # rows a jump can climb
RISE_DRIFT = (5, 3, 1)                     # rows of rise left at which the jump can also move a tile sideways
FALL_DRIFT = (0, 1, 2, 4, 7, 11, 15)       # rows fallen at which a fall can move a tile sideways (~ sqrt)
FALL_CAP = 17
ROOM = 22                                  # guardian room width at the right end

# enemy codes (spawn list)
HEXER, CHEVRON, SPLIT, STACKER, DRONE, CRAWLER, TURRET, SPAWNER, GUARDIAN, BOSS = range(10)
ENAME = ['hexer', 'chevron', 'split', 'stacker', 'drone', 'crawler', 'turret', 'spawner', 'guardian', 'boss']

class Cave:
    def __init__(self, seed):
        self.g = np.full((H, W), ROCK, np.uint8)
        self.r = random.Random(seed)
        self.spawns = []
    def carve(self, x0, y0, x1, y1, v=E):
        x0, x1 = max(1, x0), min(W - 1, x1); y0, y1 = max(2, y0), min(H - 2, y1)
        if x1 > x0 and y1 > y0: self.g[y0:y1, x0:x1] = v
    def fill(self, x0, y0, x1, y1, v=ROCK):
        x0, x1 = max(0, x0), min(W, x1); y0, y1 = max(0, y0), min(H, y1)
        if x1 > x0 and y1 > y0: self.g[y0:y1, x0:x1] = v

# ------------------------------------------------------------------ shared pieces
def start_and_room(c, boss=False):
    c.carve(1, 18, 16, 30)                             # start bay, floor at row 30
    rw = 32 if boss else ROOM
    c.carve(W - rw, 4, W - 1, 30)                      # the guardian / boss room
    c.fill(W - rw, 4, W - rw + 1, 30)                  # its left wall...
    c.carve(W - rw, 22, W - rw + 1, 30)                # ...with a floor-level way in
    c.carve(W - rw, 7, W - rw + 1, 12)                 # ...and a high one
    c.spawns.append((W - rw // 2, 16, BOSS if boss else GUARDIAN))
    return W - rw

def maze(c, x0, y0, cols, rows, cell=6):
    """recursive backtracker; corridors cell-1 wide and tall, so robot and jet both fit"""
    seen = set(); st = [(0, 0)]; seen.add((0, 0))
    def room(i, j): c.carve(x0 + i * cell, y0 + j * cell, x0 + i * cell + cell - 1, y0 + j * cell + cell - 1)
    room(0, 0)
    while st:
        i, j = st[-1]
        nb = [(i + di, j + dj) for di, dj in ((1, 0), (-1, 0), (0, 1), (0, -1))
              if 0 <= i + di < cols and 0 <= j + dj < rows and (i + di, j + dj) not in seen]
        if not nb: st.pop(); continue
        ni, nj = c.r.choice(nb); seen.add((ni, nj)); room(ni, nj)
        ax, ay = x0 + min(i, ni) * cell, y0 + min(j, nj) * cell
        if ni != i: c.carve(ax + cell - 1, ay, ax + cell, ay + cell - 1)
        else: c.carve(ax, ay + cell - 1, ax + cell - 1, ay + cell)
        st.append((ni, nj))
    for _ in range(cols * rows // 5):                  # a few loops so it's not a single path
        i, j = c.r.randrange(cols - 1), c.r.randrange(rows)
        ax, ay = x0 + i * cell, y0 + j * cell
        c.carve(ax + cell - 1, ay, ax + cell, ay + cell - 1)

def crack_wall(c, x, y0, y1, w=2):
    c.fill(x, y0, x + w, y1, CRACK)

# ------------------------------------------------------------------ the ten caves
def intake(c):
    """1 INTAKE: one tall hall with steps and ledges, a cracked wall halfway"""
    rx = start_and_room(c)
    c.carve(16, 10, rx, 30)
    x = 26
    while x < rx - 10:
        h = c.r.randint(2, 5); c.fill(x, 30 - h, x + c.r.randint(4, 8), 30)
        if c.r.random() < 0.7:
            y = c.r.randint(15, 21); c.fill(x + 6, y, x + 6 + c.r.randint(6, 12), y + 1)
        x += c.r.randint(14, 20)
    for x in range(20, rx, 9): c.fill(x, 10, x + c.r.randint(3, 6), 10 + c.r.randint(1, 4))
    crack_wall(c, 120, 10, 30)
    return [(HEXER, 14), (CHEVRON, 8), (TURRET, 3)]

def vents(c):
    """2 VENTS: an upper and a lower duct, blocked in turn, joined by shafts"""
    rx = start_and_room(c)
    c.carve(16, 4, rx, 12); c.carve(16, 21, rx, 30)
    x = 24
    while x < rx - 8:
        c.carve(x, 11, x + 6, 22)                                          # a shaft: jet-wide
        nx = x + c.r.randint(18, 26)
        if c.r.random() < 0.5: c.fill(x + 10, 21, x + 12, 30)                 # block below: go up
        else: c.fill(x + 10, 4, x + 12, 12)                                   # block above: go down
        x = nx
    return [(CRAWLER, 10), (HEXER, 10), (CHEVRON, 6)]

def coils(c):
    """3 COILS: a robot walkway on top with drops into a maze below"""
    rx = start_and_room(c)
    c.carve(16, 3, rx, 10)
    for x in range(30, rx - 10, c.r.randint(20, 30)): c.carve(x, 9, x + 4, 13)
    maze(c, 18, 12, (rx - 20) // 6, 3)
    c.carve(16, 18, 24, 30)
    return [(HEXER, 12), (SPLIT, 8), (CRAWLER, 6)]

def hive(c):
    """4 HIVE: big chambers joined by low tunnels only the jet fits through"""
    rx = start_and_room(c)
    x = 16; prev = (18, 30)
    while x < rx - 6:
        w = c.r.randint(16, 24); y0 = c.r.randint(4, 12); y1 = c.r.randint(24, 30)
        c.carve(x + 4, y0, min(x + 4 + w, rx), y1)
        ty = c.r.randint(max(y0, prev[0]) + 1, min(y1, prev[1]) - 4) if min(y1, prev[1]) - 4 > max(y0, prev[0]) + 1 else min(y1, prev[1]) - 4
        c.carve(x, ty, x + 5, ty + 4)                                         # 4 rows: jet only
        prev = (y0, y1); x += 4 + w
    c.carve(rx - 6, 22, rx + 1, 30)
    return [(SPAWNER, 6), (DRONE, 12), (HEXER, 8)]

def stairwell(c):
    """5 STAIRWELL: a band that climbs and drops in steps, plus a crawlway under it"""
    rx = start_and_room(c)
    y = 22; x = 16
    while x < rx:
        c.carve(x, y - 7, x + 7, y + 1)
        y = max(9, min(29, y + c.r.choice((-4, -3, 3, 4))))
        x += 6
    c.carve(16, 24, rx, 30)
    for x in range(40, rx, 34): crack_wall(c, x, 24, 30)
    return [(CHEVRON, 12), (TURRET, 6), (CRAWLER, 8)]

def lattice(c):
    """6 LATTICE: an open frame of pillars and beams with gaps"""
    rx = start_and_room(c)
    c.carve(16, 3, rx, 30)
    pill = list(range(26, rx - 6, 12))
    for x in pill:
        gy = c.r.randint(6, 20); c.fill(x, 3, x + 2, gy); c.fill(x, gy + 9, x + 2, 30)
    x = 18
    while x < rx - 4:                                   # one row of short beams to stand on
        L = c.r.randint(4, 7); y = c.r.choice((14, 20))
        for bx in range(x, x + L):
            if all(abs(bx - px) > 4 for px in pill): c.fill(bx, y, bx + 1, y + 1)
        x += L + c.r.randint(8, 12)
    return [(DRONE, 16), (STACKER, 8), (HEXER, 8)]

def narrows(c):
    """7 NARROWS: long jet-only tunnels, cracked plugs, rest chambers with turrets"""
    rx = start_and_room(c)
    x = 16; y = 24
    while x < rx:
        L = c.r.randint(16, 26)
        c.carve(x, y, min(x + L, rx), y + 4)
        if c.r.random() < 0.5: crack_wall(c, x + L // 2, y, y + 4, 1)
        x += L
        if x >= rx: break
        ny = c.r.randint(6, 24)
        c.carve(x, min(y, ny) - 3, x + 12, max(y, ny) + 5)                    # a chamber
        y = ny; x += 12
    c.carve(rx - 6, 22, rx + 1, 30)
    return [(TURRET, 10), (CHEVRON, 10), (DRONE, 6)]

def deepworks(c):
    """8 DEEP WORKS: a maze on top, chambers and catwalks below"""
    rx = start_and_room(c)
    maze(c, 18, 3, (rx - 20) // 6, 2)
    c.carve(16, 16, rx, 30)
    for x in range(22, rx - 10, c.r.randint(16, 22)):
        c.fill(x, 21, x + c.r.randint(5, 9), 22)
        c.fill(x + 10, 16, x + 12, 16 + c.r.randint(3, 7))
    for x in range(30, rx - 10, 28): c.carve(x, 14, x + 4, 17)
    return [(SPLIT, 10), (STACKER, 8), (SPAWNER, 3), (CRAWLER, 6)]

def spine(c):
    """9 SPINE: a thick central beam; obstacles above and below make you switch sides"""
    rx = start_and_room(c)
    c.carve(16, 3, rx, 30); c.fill(20, 14, rx, 18)
    x = 30
    while x < rx - 10:
        c.carve(x, 14, x + 5, 18)                                              # a gap in the beam
        if c.r.random() < 0.5: c.fill(x + 10, 3, x + 12, 14)
        else: c.fill(x + 10, 18, x + 12, 30)
        x += c.r.randint(20, 28)
    return [(HEXER, 10), (CHEVRON, 10), (SPLIT, 6), (TURRET, 4)]

def core(c):
    """10 CORE: a gauntlet of everything so far, then the boss chamber"""
    rx = start_and_room(c, boss=True)
    c.carve(16, 3, 80, 30)
    for x in range(26, 78, 12):
        gy = c.r.randint(6, 22); c.fill(x, 3, x + 2, gy); c.fill(x, gy + 7, x + 2, 30)
    maze(c, 80, 6, 10, 3)
    c.carve(136, 18, 142, 23)
    x = 140; y = 18
    while x < rx:
        c.carve(x, y, min(x + 14, rx), y + 4); x += 14
        if x >= rx: break
        ny = c.r.randint(8, 24); c.carve(x, min(y, ny) - 3, x + 10, max(y, ny) + 5); y = ny; x += 10
    c.carve(rx - 6, 22, rx + 1, 30)
    return [(HEXER, 8), (CHEVRON, 8), (SPLIT, 6), (STACKER, 6), (TURRET, 4), (SPAWNER, 2)]

CAVES = [('INTAKE', intake), ('VENTS', vents), ('COILS', coils), ('HIVE', hive), ('STAIRWELL', stairwell),
         ('LATTICE', lattice), ('NARROWS', narrows), ('DEEP WORKS', deepworks), ('SPINE', spine), ('CORE', core)]

# ------------------------------------------------------------------ checks
def fits(g, h, w):
    """fit[y, x]: an h x w box with top-left (x, y) is clear (cracked tiles count as clear)"""
    solid = (g == ROCK) | (g == SEAM)
    f = np.zeros((H, W), bool)
    for y in range(H - h + 1):
        for x in range(W - w + 1):
            f[y, x] = not solid[y:y + h, x:x + w].any()
    return f, solid

def reachable(g, goal_x):
    rf, solid = fits(g, ROBOT_H, ROBOT_W)
    jf, _ = fits(g, JET_H, JET_W)
    def ground(x, y): return y + ROBOT_H < H and solid[y + ROBOT_H, x:x + ROBOT_W].any()
    sx, sy = 4, 30 - ROBOT_H
    assert rf[sy, sx], 'start blocked'
    seen = {(sx, sy, 'R', 0): None}; q = deque([(sx, sy, 'R', 0)])
    while q:
        cur = q.popleft(); x, y, m, j = cur
        if x >= goal_x:
            path = []
            while cur is not None: path.append(cur); cur = seen[cur]
            reachable.path = path[::-1]
            return True, len(seen)
        nxt = []
        if m == 'R':
            # j: rows of rise left in this jump (0 = falling, or standing)
            if ground(x, y):
                for dx in (-1, 1):
                    if 0 <= x + dx < W - ROBOT_W and rf[y, x + dx]: nxt.append((x + dx, y, 'R', 0))
                if y > 0 and rf[y - 1, x]:
                    nxt.append((x, y - 1, 'R', JUMP - 1))
                    for dx in (-1, 1):
                        if 0 <= x + dx < W - ROBOT_W and rf[y - 1, x + dx]: nxt.append((x + dx, y - 1, 'R', JUMP - 1))
            elif j > 0:
                # rising: the real jump covers about 3 tiles sideways over its 6 rows
                if y > 0 and rf[y - 1, x]:
                    nxt.append((x, y - 1, 'R', j - 1))
                    if j in RISE_DRIFT:
                        for dx in (-1, 1):
                            if 0 <= x + dx < W - ROBOT_W and rf[y - 1, x + dx] and rf[y, x + dx]: nxt.append((x + dx, y - 1, 'R', j - 1))
                nxt.append((x, y, 'R', -1))                                  # top of the arc
            else:
                # falling: j = -(rows fallen + 1); sideways drift gets rarer as you speed up
                f = -j - 1 if j < 0 else 0
                nj = -min(f + 2, FALL_CAP)
                if y + 1 < H and rf[y + 1, x]:
                    nxt.append((x, y + 1, 'R', nj))
                if f in FALL_DRIFT:
                    for dx in (-1, 1):
                        if 0 <= x + dx < W - ROBOT_W and rf[y, x + dx]:
                            if y + 1 < H and rf[y + 1, x + dx]: nxt.append((x + dx, y + 1, 'R', nj))
                            else: nxt.append((x + dx, y, 'R', nj))
            if 0 <= x - 1 and y + 2 < H and jf[y + 2, x - 1]: nxt.append((x - 1, y + 2, 'J', 0))   # transform
        else:
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, ny = x + dx, y + dy
                if 0 <= nx < W and 0 <= ny < H and jf[ny, nx]: nxt.append((nx, ny, 'J', 0))
            if y - 2 >= 0 and x + 1 < W and rf[y - 2, x + 1]: nxt.append((x + 1, y - 2, 'R', 0))      # back to robot
        for s in nxt:
            if s not in seen: seen[s] = cur; q.append(s)
    return False, len(seen)

def place_enemies(c, wants, room_x):
    g = c.g; free = g == E
    tries = 0
    for typ, n in wants:
        placed = 0
        while placed < n and tries < 20000:
            tries += 1
            x = c.r.randint(26, room_x - 3); y = c.r.randint(3, H - 4)
            if not free[y:y + 2, x:x + 2].all(): continue
            if typ in (CRAWLER, TURRET, STACKER) and not (g[y + 2, x:x + 2] != E).all(): continue
            if typ == SPAWNER and not ((g[y:y + 2, x - 1] != E).all() or (g[y:y + 2, x + 2] != E).all()): continue
            if any(abs(x - sx) < 4 and abs(y - sy) < 3 for sx, sy, _ in c.spawns): continue
            c.spawns.append((x, y, typ)); placed += 1
    c.spawns.sort()

def decorate(c):
    """seams: green-lit panels on some rock tiles that face open space"""
    g = c.g
    for y in range(1, H - 1):
        for x in range(1, W - 1):
            if g[y, x] == ROCK and (g[y + 1, x] == E or g[y - 1, x] == E) and c.r.random() < 0.025:
                g[y, x] = SEAM

def build(idx, name, fn):
    for attempt in range(50):
        c = Cave(1000 * (idx + 1) + attempt)
        wants = fn(c)
        room_x = W - (32 if name == 'CORE' else ROOM)
        ok, n = reachable(c.g, room_x + 2)
        if ok:
            c.path = reachable.path
            decorate(c); place_enemies(c, wants, room_x)
            return c, attempt, n
    raise SystemExit('cave %d %s: no finishable layout in 50 seeds' % (idx + 1, name))

# ------------------------------------------------------------------ output
COL = {E: (8, 9, 14), ROCK: (70, 74, 86), SEAM: (60, 200, 90), CRACK: (150, 96, 60)}
ECOL = {GUARDIAN: (255, 128, 40), BOSS: (255, 60, 40), TURRET: (230, 230, 230), SPAWNER: (255, 200, 60)}

def picture(c, S):
    a = np.zeros((H, W, 3), np.uint8)
    for k, col in COL.items(): a[c.g == k] = col
    im = Image.fromarray(a).resize((W * S, H * S), Image.NEAREST); d = ImageDraw.Draw(im)
    for x, y, t in c.spawns:
        col = ECOL.get(t, (255, 150, 60))
        r = S * (4 if t in (GUARDIAN, BOSS) else 1)
        d.rectangle([x * S, y * S, x * S + r + S - 1, y * S + r + S - 1], fill=col)
    d.rectangle([4 * S, 25 * S, 7 * S - 1, 30 * S - 1], outline=(255, 255, 255))   # the mech at the start
    return im

def emit(caves):
    os.makedirs(os.path.join(ROOT, 'src'), exist_ok=True)
    with open(os.path.join(ROOT, 'src', 'levels.h'), 'w') as f:
        f.write('/* generated by tools/mklevels.py: do not edit */\n#ifndef LEVELS_H\n#define LEVELS_H\n')
        f.write('#define LV_W %d\n#define LV_H %d\n#define N_LEVELS %d\n' % (W, H, len(caves)))
        f.write('#define T_EMPTY 0\n#define T_ROCK 1\n#define T_SEAM 2\n#define T_CRACK 3\n')
        for i, n in enumerate(ENAME): f.write('#define EN_%s %d\n' % (n.upper(), i))
        f.write('typedef struct { u8 x, y, type; } SPAWN;\n')
        f.write('extern const u8 * const lv_map[N_LEVELS];      /* column-major: map[x*LV_H + y] */\n')
        f.write('extern const SPAWN * const lv_spawn[N_LEVELS];\nextern const u8 lv_nspawn[N_LEVELS];\n')
        f.write('extern const char * const lv_name[N_LEVELS];\n#endif\n')
    with open(os.path.join(ROOT, 'src', 'levels.c'), 'w') as f:
        f.write('/* generated by tools/mklevels.py: do not edit */\n#include "ngpc.h"\n#include "levels.h"\n\n')
        for i, (name, c) in enumerate(caves):
            col = c.g.T.flatten()
            f.write('static const u8 map%d[%d] = {\n' % (i, len(col)))
            for k in range(0, len(col), 32): f.write('  ' + ','.join(str(v) for v in col[k:k + 32]) + ',\n')
            f.write('};\nstatic const SPAWN sp%d[%d] = {\n' % (i, len(c.spawns)))
            for x, y, t in c.spawns: f.write('  {%d,%d,EN_%s},\n' % (x, y, ENAME[t].upper()))
            f.write('};\n')
        f.write('const u8 * const lv_map[N_LEVELS] = {%s};\n' % ','.join('map%d' % i for i in range(len(caves))))
        f.write('const SPAWN * const lv_spawn[N_LEVELS] = {%s};\n' % ','.join('sp%d' % i for i in range(len(caves))))
        f.write('const u8 lv_nspawn[N_LEVELS] = {%s};\n' % ','.join(str(len(c.spawns)) for _, c in caves))
        f.write('const char * const lv_name[N_LEVELS] = {%s};\n' % ','.join('"%s"' % n for n, _ in caves))

if __name__ == '__main__':
    caves = []
    for i, (name, fn) in enumerate(CAVES):
        c, att, n = build(i, name, fn)
        caves.append((name, c))
        cnt = {}
        for _, _, t in c.spawns: cnt[ENAME[t]] = cnt.get(ENAME[t], 0) + 1
        print('%2d %-10s seed try %d, %5d states searched, %2d spawns %s' % (i + 1, name, att, n, len(c.spawns), cnt))
        picture(c, 4).save(os.path.join(ROOT, 'design', 'level_%02d.png' % (i + 1)))
    S = 3
    ov = Image.new('RGB', (W * S + 120, len(caves) * (H * S + 10) + 30), (0, 0, 0)); d = ImageDraw.Draw(ov)
    d.text((8, 8), 'REDXEHT: caves 1-10 (240 x 32 tiles each; orange = enemies, big = guardian / boss)', fill=(220, 220, 220))
    for i, (name, c) in enumerate(caves):
        y = 26 + i * (H * S + 10)
        ov.paste(picture(c, S), (0, y))
        d.text((W * S + 8, y + 40), '%d %s' % (i + 1, name), fill=(80, 255, 110))
    ov.save(os.path.join(ROOT, 'design', 'levels_overview.png'))
    emit(caves)
    # the route each check found, as hip positions, for the PC sim's bot
    L = ['/* generated by tools/mklevels.py: the checker route through each cave, for the sim bot */']
    ns = []
    for i, (name, c) in enumerate(caves):
        pts = []
        for k, (x, y, m, j) in enumerate(c.path):
            if m == 'R': hx, hy = x * 8 + 12, y * 8 + 40 - 15
            else: hx, hy = x * 8 + 20, y * 8 + 18
            rise = 1 if (m == 'R' and j > 0) else 0
            if not pts or (1 if m == 'J' else 0) != pts[-1][2] or rise != pts[-1][3] or k % 3 == 0 or k == len(c.path) - 1:
                pts.append((hx, hy, 1 if m == 'J' else 0, rise))
        ns.append(len(pts))
        L.append('static const short route%d[][4] = {%s};' % (i, ','.join('{%d,%d,%d,%d}' % p for p in pts)))
    L.append('static const short (* const routes[10])[4] = {%s};' % ','.join('route%d' % i for i in range(len(caves))))
    L.append('static const int route_n[10] = {%s};' % ','.join(str(n) for n in ns))
    open(os.path.join(ROOT, 'tools', 'sim', 'routes.inc'), 'w').write('\n'.join(L) + '\n')
