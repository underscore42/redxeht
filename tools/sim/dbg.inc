/* sim-only, appended to main.c */
void dbg_state(char *b) {
    u8 i, ne = 0, ns = 0;
    for (i = 0; i < E_MAX; i++) if (en[i].st) ne++;
    for (i = 0; i < S_MAX; i++) if (shot[i].on) ns++;
    sprintf(b, "mode%u cave%u drawn%u pad%02x mvx%d | x%4d y%3d form%u fr%2u gnd%u face%2d en%4u sh%u | cam %4d,%3d | foes %2u shots %2u boss%u ph%u hp%3u | spr %2u lz %2u | score %u",
        mode, cave, frames_drawn, pad, mvx, mx, my, form, mframe, on_ground, face, energy, shield, camx, camy, ne, ns, boss_on, boss_phase, boss_hp, spn_last, nlused, score);
}
#include "routes.inc"
static int env_i(const char *n, int d) { const char *e = getenv(n); return e ? atoi(e) : d; }
/* AUTO=1: a dumb bot that pushes right, shoots, jumps, transforms and feels its way.
   CAVE=n starts there; X=,Y= (tiles) warp the hip on the first play frame; GOD=1 keeps energy up. */
int dbg_auto_pad(int vb) {
    static int lastx, stuck, warped, dir_t, vdir = -1, pm = -1, jetfor;
    if (mode != pm) { printf("MODE %u -> %u at vb %d (cave %u x %d)\n", pm, mode, vb, cave, mx); pm = mode; }
    if (mode == G_TITLE) { if (env_i("CAVE", 0)) { cave = (u8)(env_i("CAVE", 1) - 1); best_cave = cave; } return (vb % 30 < 2) ? J_A : 0; }
    if (mode == G_INTRO || mode == G_OVER) return (vb % 30 < 2) ? J_A : 0;
    if (mode != G_PLAY) return 0;
    if (!warped) {
        warped = 1;
        if (getenv("X")) {
            s16 x;
            mx = (s16)(env_i("X", 5) * 8); my = (s16)(env_i("Y", 28) * 8);
            if (env_i("JET", 0)) { form = F_JET; mframe = MF_JET; }
            camera(1); col_lo = (s16)(((u16)camx >> 3) - 1); col_hi = (s16)(col_lo + 22);
            for (x = col_lo; x <= col_hi; x++) load_column(x);
        }
    }
    if (env_i("GOD", 0)) energy = ENERGY_MAX;
    if (env_i("IDLE", 0)) return 0;
    if (env_i("ROUTE", 0) && !(boss_on && en[boss_i].st && mx > en[boss_i].x - 100)) {
        static int ri = 0, rcave = -1, best = 0, since = 0;
        const short (*r)[4] = routes[cave];
        int n = route_n[cave], k, keys = J_A, wx, wy, wm, dx, dy;
        if (rcave != cave) { rcave = cave; ri = 0; best = 0; since = 0; }
        /* move on to the furthest of the next few waypoints we're already near */
        for (k = ri; k < n && k < ri + 15; k++) {
            int ddx = r[k][0] - mx, ddy = r[k][1] - my;
            if (ddx < 0) ddx = -ddx;
            if (ddy < 0) ddy = -ddy;
            if (ddx <= 6 && ddy <= 12) ri = k + 1;
        }
        if (ri >= n) ri = n - 1;
        if (ri > best) { best = ri; since = 0; } else if (++since == 600) printf("WARP past: ROUTE STUCK cave %u wp %d/%d at x %d y %d form %u (want %d,%d,%d)\n", cave, ri, n, mx, my, form, r[ri][0], r[ri][1], r[ri][2]);
        wx = r[ri][0]; wy = r[ri][1]; wm = r[ri][2];
        if (since > 180 && since < 600) wm = 1;          /* stuck: fly it, as a player would */
        if (since >= 600) {
            /* still stuck: warp to the next waypoint as the jet, and carry on (logged above) */
            int k2;
            for (k2 = ri; k2 < n; k2++) {
                set_box(1);
                if (box_free((s16)r[k2][0], (s16)r[k2][1], bx0, by0, bx1, by1)) { mx = (s16)r[k2][0]; my = (s16)r[k2][1]; form = F_JET; mframe = MF_JET; ri = k2; break; }
            }
            since = 0; best = ri;
        }
        dx = wx - mx; dy = wy - my;
        if (wm == 1 && form == F_ROBOT) return ((vb & 7) == 0) ? J_B : (dx < -2 ? J_LEFT : dx > 2 ? J_RIGHT : 0);
        if (wm == 0 && form == F_JET) {
            if ((vb & 7) == 0) return J_B;
            keys = 0;
            if (dx < -2) keys |= J_LEFT; else if (dx > 2) keys |= J_RIGHT;
            if (dy < -2) keys |= J_UP; else if (dy > 2) keys |= J_DOWN;
            return keys;
        }
        if (form == F_JET) {
            if (dx < -2) keys |= J_LEFT; else if (dx > 2) keys |= J_RIGHT;
            if (dy < -2) keys |= J_UP; else if (dy > 2) keys |= J_DOWN;
            return keys;
        }
        if (dx < -3) keys |= J_LEFT; else if (dx > 3) keys |= J_RIGHT;
        /* jump where the route starts rising, or when the waypoint is above */
        if (on_ground && !(prev & J_UP) && (r[ri][3] || (ri > 0 && r[ri - 1][3]) || dy < -6)) keys |= J_UP;
        return keys;
    }
    if (mx <= lastx) stuck++; else stuck = 0;
    lastx = mx;
    if (boss_on && en[boss_i].st && (!env_i("ROUTE", 0) || mx > en[boss_i].x - 100)) {
        /* face the big one and shoot it, dodging up and down */
        int toward = (en[boss_i].x < mx) ? J_LEFT : J_RIGHT;
        if (form == F_JET) return ((vb & 7) == 0) ? J_B : 0;            /* fight it as the robot: it aims anywhere in front */
        if ((vb % 90) == 0) return toward;
        if (on_ground && (vb % 50) == 10) return J_UP | J_A;
        return J_A | ((absv((s16)(en[boss_i].x - mx)) > 70 || face != ((toward == J_LEFT) ? -1 : 1)) ? toward : 0);
    }
    if (form == F_ROBOT) {
        if (stuck > 70) { stuck = 0; return J_B; }
        if (stuck > 6 && on_ground && (vb & 15) == 0) return J_UP | J_RIGHT;
        return J_RIGHT | J_A | ((stuck > 6) ? J_UP : 0);
    }
    if (form == F_JET) {
        jetfor++;
        if (stuck > 12) { dir_t++; if (dir_t > 50) { dir_t = 0; vdir = -vdir; } return (vdir < 0 ? J_UP : J_DOWN) | J_A | (dir_t > 25 ? J_RIGHT : 0); }
        dir_t = 0;
        if (jetfor > 400 && (vb & 7) == 0) { jetfor = 0; return J_B; }
        return J_RIGHT | J_A;
    }
    return 0;
}
