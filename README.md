# SpiderPack

Frostbite spiders that lurk on ceilings and drop on you. SKSE plugin for Skyrim SE/AE.

**Requires** SKSE64, Address Library and FluidMotionNPC v6 or newer.
**Replaces** FluidMotionSpiders. Disable it; if both are installed SpiderPack stays inactive and says so in its log.

## What it does now

- Out of combat, a frostbite spider picks a flat piece of ceiling it can really reach: floor, wall, ceiling.
- It hangs there and drops when you walk under it or just past it, when it is hurt, or 10 s after a fight starts.
- In a group some hang and the rest stay on the floor (`fShare`, `iMaxLurkers`).
- Some prefer walls. Hanging spiders find their way over walls and ceilings after the player, wait a little way off, and
  shuffle about while they wait. In a long fight they close in and drop one after another.
- Hurt on the floor, a spider may run up the nearest wall, rest, and come back overhead. Hit while hanging, it may scuttle
  off instead of dropping.
- Leaves alone: giant spiders, pets, summons, and spiders in the game's own scripted ambushes.
- For saves, hanging spiders are put on the floor, so uninstalling cannot leave one on a ceiling.
- Everything from FluidMotionSpiders (IK legs, climbing to reach you in combat) is still there.

Planned: packs with a shared target and staggered drops, attack turns and roles, retreat and lurk again, MCM.

Settings: `SKSE/Plugins/SpiderPack.ini`.

## Building

Push to GitHub. Actions builds it and attaches `SpiderPack.zip` to the run (also on the `ci-out` branch).

## Tests

`tests/sim.cpp` runs the real climbing and lurking code in simulated rooms and caves, without the game:

    g++ -std=c++23 -O2 -include tests/PCH.h tests/sim.cpp src/SpiderClimb.cpp src/SpiderLurk.cpp src/SpiderPath.cpp -o sim && ./sim

## License

GPL-3.0, see `LICENSE`. Fork of [FluidMotionSpiders](https://github.com/Tonycubed2/FluidMotionSpiders) by tonycubed2,
which was split out of Fluid Motion: Pathfinding Overhaul by megakuutti. See `NOTICE.md`.
