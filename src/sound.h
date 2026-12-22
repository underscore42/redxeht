/* sound.h - REDXEHT sound effects (Studio So Not Kansai) */
#ifndef SOUND_H
#define SOUND_H
#include "ngpc.h"
#include "library.h"

/* ids are 1-based: PlaySound(1) plays the first row */
#define SFX_LASER     1    /* the laser fires */
#define SFX_HIT       2    /* a beam hits an enemy */
#define SFX_BOOM      3    /* an enemy blows up */
#define SFX_BIGBOOM   4    /* guardian, AXIOM, you */
#define SFX_XFORM     5    /* transform */
#define SFX_JUMP      6
#define SFX_EFIRE     7    /* an enemy fires */
#define SFX_HURT      8    /* you're hit */
#define SFX_SHIELD    9    /* shield on / off */
#define SFX_NO       10    /* can't transform here */
#define SFX_MOVE     11    /* menu move */
#define SFX_OK       12    /* menu select */
#define SFX_CRACK    13    /* cracked rock breaks */
#define SFX_CLEAR    14    /* cave clear */
#define SFX_ALARM    15    /* the guardian or AXIOM wakes, AXIOM changes phase */
#define N_SFX        15

void sound_init(void);
void sfx(u8 id);           /* ask for an effect this frame (highest priority wins) */
void sfx_flush(void);      /* once per frame, in V-blank: hand it to the Z80 */
#endif
