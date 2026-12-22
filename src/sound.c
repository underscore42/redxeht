/* sound.c - REDXEHT sound effects.
 *
 * The SFX driver runs on the Z80. PlaySound() writes one mailbox the Z80
 * reads each V-blank, so only one new effect can start per frame: sfx()
 * keeps the most important request and sfx_flush() sends it once a frame.
 * Channels 1 and 2 only (channel 0 is contested; see the ngpc-dev notes).
 *
 * Tone is a divider: about 96000 / tone Hz, so a bigger number is a lower
 * note, and a positive step makes the pitch fall. 0x3FF is the floor.
 *
 * The table MUST be const: the startup never copies initialised data into
 * RAM, so a non-const table is all zeros on hardware and nothing plays.
 */
#include "sound.h"

static const SOUNDEFFECT game_sounds[N_SFX] = {
 /*      Ch Len Rpt  Tone   Step  TSpd OWB  TLo    THi   Vol VS VSpd OWB VLo VHi */
 /* 1 LASER  */ { 1,  3, 0, 0x0030,0x0018,1,0, 0x0030,0x00C0, 11,3,1,0,0,15 },
 /* 2 HIT    */ { 2,  2, 0, 0x0200,0x0080,1,0, 0x0200,0x0400, 10,4,1,0,0,15 },
 /* 3 BOOM   */ { 2, 12, 0, 0x0030,0x0006,2,0, 0x0010,0x0080, 15,1,2,0,0,15 },
 /* 4 BIGBOOM*/ { 2, 30, 0, 0x0300,0x0010,1,0, 0x0300,0x03FF, 15,1,3,0,0,15 },
 /* 5 XFORM  */ { 1, 10, 0, 0x00A0,0x0030,1,1, 0x0080,0x0180, 12,1,2,0,0,15 },
 /* 6 JUMP   */ { 1,  4, 0, 0x0100,0x0020,1,0, 0x0100,0x0200, 10,3,1,0,0,15 },
 /* 7 EFIRE  */ { 1,  3, 0, 0x0090,0x0010,1,0, 0x0090,0x00C0,  8,3,1,0,0,15 },
 /* 8 HURT   */ { 2,  8, 0, 0x0100,0x0020,2,0, 0x0080,0x0380, 14,2,2,0,0,15 },
 /* 9 SHIELD */ { 1, 12, 0, 0x0080,0x0010,1,1, 0x0070,0x0090, 12,1,2,1,6,12 },
 /*10 NO     */ { 1,  4, 0, 0x0300,0x0001,8,0, 0x0300,0x0310, 10,2,1,0,0,15 },
 /*11 MOVE   */ { 1,  2, 0, 0x0180,0x0040,1,0, 0x0180,0x0200,  9,4,1,0,0,15 },
 /*12 OK     */ { 1,  5, 0, 0x00C0,0x0020,1,1, 0x00A0,0x00E0, 13,2,1,0,0,15 },
 /*13 CRACK  */ { 2,  5, 0, 0x0280,0x0060,1,0, 0x0280,0x03FF, 13,3,1,0,0,15 },
 /*14 CLEAR  */ { 1, 24, 0, 0x00A0,0x0008,2,1, 0x0070,0x00C0, 15,1,2,1,6,15 },
 /*15 ALARM  */ { 1, 20, 0, 0x0060,0x0004,1,1, 0x0060,0x0070, 13,1,4,0,0,15 }
};

/* which request wins a frame: bigger = more important */
static const u8 prio[N_SFX + 1] = {
    0,
    1, 3, 5, 9,   /* LASER HIT BOOM BIGBOOM */
    6, 2, 2, 7,   /* XFORM JUMP EFIRE HURT */
    6, 4,         /* SHIELD NO */
    3, 4,         /* MOVE OK */
    5, 9, 8       /* CRACK CLEAR ALARM */
};

static u8 pending;

void sound_init(void) {
    InstallSoundDriver();
    InstallSounds(game_sounds, N_SFX);
    pending = 0;
}

void sfx(u8 id) {
    if (id == 0 || id > N_SFX) return;
    if (pending == 0 || prio[id] >= prio[pending]) pending = id;
}

void sfx_flush(void) {
    if (pending) {
        PlaySound(pending);
        pending = 0;
    }
}
