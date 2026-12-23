# SpiderPack

Frostbite spiders that lurk on ceilings and drop on you. SKSE plugin for Skyrim SE/AE.

**Requires** SKSE64, Address Library and FluidMotionNPC v6 or newer.
**Replaces** FluidMotionSpiders. Disable it; if both are installed SpiderPack stays inactive and says so in its log.

## What it does now (step 1)

- Out of combat, a frostbite spider picks a flat piece of ceiling it can really reach: floor, wall, ceiling.
- It hangs there and drops when you walk under it or just past it, when it is hurt, or 10 s after a fight starts.
- Works with spider replacers without patches: bone lengths and scales are read from the installed skeleton, and
  skeletons it does not know climb with their own leg animation.
- Long-bodied replacers tip over corners gradually: the body is measured from the replacer's own mesh, the tail end
  stays on the old surface until there is room, and feet follow the surface around corners.
- Leaves alone: giant spiders, pets, summons, and spiders in the game's own scripted ambushes.
- For saves, hanging spiders are put on the floor, so uninstalling cannot leave one on a ceiling.
- Everything from FluidMotionSpiders (IK legs, climbing to reach you in combat) is still there.

Planned: packs with a shared target and staggered drops, attack turns and roles, retreat and lurk again, MCM.

Settings: `SKSE/Plugins/SpiderPack.ini`.

## Building

Push to GitHub. Actions builds it and attaches `SpiderPack.zip` to the run (also on the `ci-out` branch).

## Tests

`tests/sim.cpp` runs the real climbing and lurking code in simulated rooms and caves, without the game:

    g++ -std=c++23 -O2 -include tests/PCH.h tests/sim.cpp src/SpiderClimb.cpp src/SpiderLurk.cpp -o sim && ./sim
    g++ -std=c++23 -O2 -include tests/PCH.h tests/shape.cpp -o shape && ./shape

## License

GPL-3.0, see `LICENSE`. Fork of [FluidMotionSpiders](https://github.com/Tonycubed2/FluidMotionSpiders) by tonycubed2,
which was split out of Fluid Motion: Pathfinding Overhaul by megakuutti. See `NOTICE.md`.
