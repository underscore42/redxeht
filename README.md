# REDXEHT

A transforming-mech run-and-gun for the Neo Geo Pocket Color, from **Studio So Not Kansai**.

![cave 1](screenshots/cave1.gif)

You're a white and grey polygon mech in a machine-infested cave system. On foot you walk,
jump and fire an auto-aiming laser that fans out to the three nearest enemies. Press B
and you fold down into a jet. Fight through ten caves, each ending in a guardian. The
last one ends in **AXIOM**.

A homage to the 1985 classic of the genre; the name is a nod. **Original IP:** the mech,
the caves, the enemies, AXIOM, the art and the code are all our own. Free ROM, not for sale.

## Controls

| Input | Robot | Jet |
|---|---|---|
| D-pad | Walk; Up jumps | Fly in 8 directions |
| A (hold) | Laser: locks onto up to 3 enemies in front | Laser: forward |
| B | Transform to jet | Back to robot (needs room) |
| A + B | Shield on/off | Shield on/off |
| Option | Pause | Pause |

- **Energy** is everything. Hits take it, the shield and the jet burn it slowly, and
  destroying enemies gives it back. Run dry and it's over.
- **Cracked rock** (brown) breaks when you shoot it.
- On the title, Left/Right picks any cave you've reached this session.

## The caves

![caves](design/levels_overview.png)

| # | Cave | # | Cave |
|---|---|---|---|
| 1 | Intake | 6 | Lattice |
| 2 | Vents | 7 | Narrows |
| 3 | Coils | 8 | Deep Works |
| 4 | Hive | 9 | Spine |
| 5 | Stairwell | 10 | Core, and AXIOM |

![AXIOM](screenshots/axiom.png)

## Building

Same toolchain as the other Studio So Not Kansai games: `cc900` under Wine, with the T900
binaries from the private `ngpcbins` repo next to this one (see `toolchain.mk`).

```sh
mkdir -p lib && cp /path/to/your/system.lib lib/   # the SNK SDK library: never committed
make                                 # -> bin/redxeht.ngp
```

The game data is generated. After changing a model or a cave builder:

```sh
python3 tools/mklevels.py      # caves -> src/levels.c/.h, design/levels_overview.png
python3 tools/mkredxeht.py     # mech, enemies, AXIOM, tiles -> src/rx_data.c/.h
```

Both need Python 3 with numpy and Pillow.

## Testing on the PC

`tools/sim` runs the real game C natively with the NGPC's video memory mapped into an
array, and renders frames the way the K2GE would.

```sh
tools/sim/build.sh                                   # -> /tmp/rx-sim/sim
cd /tmp/rx-sim
AUTO=1 ROUTE=1 GOD=1 SECS=3000 LOGN=600 ./sim        # a bot plays all ten caves
AUTO=1 ROUTE=1 CAVE=7 SECS=600 EVERY=30 ./sim        # cave 7, no god mode, a frame every 30
```

`ROUTE=1` has the bot follow the route the level checker found through each cave.

## Status

Built and played end to end in the PC sim:
- The bot finishes all ten caves, the guardians and AXIOM.
- Caves 1–9 are survivable without god mode by a bot that never dodges.
- No frames are dropped, using the sim's CPU-cost estimates; real hardware has the last word.

**Not yet run on hardware or in an emulator.** First things to check there:
- the frame rate in busy rooms;
- sprite flicker;
- the laser canvas on plane 1;
- the sound table.
