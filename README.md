# Burn It With Fire

Frostbite spiders that lurk on ceilings and drop on you. SKSE plugin for Skyrim SE/AE.

**Requires** SKSE64 and Address Library. **Optional:** SkyUI for the in-game menu (MCM).
Works with or without FluidMotionNPC. With it installed the two share spiders through its public API.
**Replaces** FluidMotionSpiders. Disable it; if both are installed Burn It With Fire stays inactive and says so in its log.

## What it does now

- Out of combat, a frostbite spider picks a flat piece of ceiling it can really reach: floor, wall, ceiling.
- It hangs there and drops when it has noticed you and you walk under it or just past it, when it is hurt, or 10 s after a fight starts.
- In a group some hang and the rest stay on the floor (`fShare`, `iMaxLurkers`).
- Some prefer walls. Hanging spiders wander at random until they notice the player (the game's own detection). Then they
  creep closer over walls and ceilings and wait a little way off. In a long fight they close in and drop one after another.
- Hurt on the floor, a spider may run up the nearest wall, rest, and come back overhead. Hit while hanging, it may scuttle
  off instead of dropping.
- In a fight, giant spiders stay on the ground. Now and then they back away, facing their target, and call a few young ones out
  from under them. (`bGiantsClimb`: they run over walls and ceilings at their target instead; a hard hit knocks them off.) Smaller ones run faster, circle and back off less, and join fights they can see nearby.
- On the ground every spider now and then crouches and leaps at its target with the game's leaping bite.
- Optional, off by default (`[Ambush]`): spiders asleep in ceiling holes crawl out, down a wall, and leap from there, instead of falling out. Where there is no
  rock to climb they still fall. The ones in Helgen keep are left alone.
- Idle spiders prefer the rock beside cobwebs.
- Outdoors the smaller spiders are smaller still and hide up in the trees. Once they have noticed you they keep the trunk between you and them, and leap when you come close (`[Trees]` in the INI).
- Grown spiders may have a few tiny young ones around them that die in one hit. They rush at you
  as a pack: no spitting, climbing or leaping. They never appear in front of your eyes, and are
  removed when you leave (`[Young]` in the INI). Optionally, packs of wild ones in the forests around
  Falkreath (`fWild`, off by default).
- Very rarely a grown spider sits in a tree in those forests. It hides from you and only fights when you hurt it (`fFalkreath`).
- Optional, off by default (`bSqueeze`): big spiders that are stuck at a small tunnel make their own way through, tucked in as small as it takes, and are full size
  again when there is room. Only to reach someone the first time: after that they keep to their place.
- Spiders that have not noticed you sometimes hang from the ceiling on a thread. They climb back up when they do.
- When the spiders outnumber you (three or more, and more than you and your followers), one at a time goes round behind you
  over the walls or ceiling. It climbs in front of you and waits if you look away. It comes down a
  wall behind you and steps off.
- Lurking leaves alone: giant spiders, pets, summons, and spiders in the game's own scripted ambushes.
- For saves, hanging spiders are put on the floor, so uninstalling cannot leave one on a ceiling.
- Everything from FluidMotionSpiders (IK legs, climbing to reach you in combat) is still there.

Settings: the MCM in game, or `SKSE/Plugins/BurnItWithFire.ini`. Changes from the MCM are kept in `BurnItWithFire_MCM.ini`, on top of the other.

## Building

Push to GitHub. Actions builds it and attaches `BurnItWithFire.zip` to the run (also on the `ci-out` branch).

The plugin and the menu's script are ready made in `dist`. To rebuild them: `python3 tools/make_esp.py` writes `Blu3_BurnItWithFire.esp`, and
`papyrus-compiler compile -nocache -i dist/Source/Scripts -o dist/Scripts -h tools/papyrus`
(https://github.com/russo-2025/papyrus-compiler) compiles the script.

## Tests

`tests/flank.cpp`, `tests/trees.cpp` `tests/brood.cpp` and `tests/matron.cpp` (same command) check the flanking, the hiding in trees, the young and the giants, `tools/make_silk.cpp` makes the thread's model and texture.

`tests/sim.cpp` runs the real climbing and lurking code in simulated rooms and caves, without the game:

    g++ -std=c++23 -O2 -fpermissive -w -include tests/PCH.h tests/sim.cpp src/SpiderClimb.cpp src/SpiderLurk.cpp src/SpiderPath.cpp src/SpiderFight.cpp src/SpiderAmbush.cpp src/SpiderFlank.cpp src/SpiderSqueeze.cpp src/SpiderWebs.cpp src/SpiderTrees.cpp src/SpiderBrood.cpp src/SpiderMatron.cpp tests/stubs.cpp -o sim && ./sim
    g++ -std=c++23 -O2 -fpermissive -w -include tests/PCH.h tests/fight.cpp src/SpiderFight.cpp src/SpiderClimb.cpp src/SpiderLurk.cpp src/SpiderPath.cpp src/SpiderAmbush.cpp src/SpiderFlank.cpp src/SpiderSqueeze.cpp src/SpiderWebs.cpp src/SpiderTrees.cpp src/SpiderBrood.cpp src/SpiderMatron.cpp tests/stubs.cpp -o fight && ./fight

## License

GPL-3.0, see `LICENSE`. Fork of [FluidMotionSpiders](https://github.com/Tonycubed2/FluidMotionSpiders) by tonycubed2,
which was split out of Fluid Motion: Pathfinding Overhaul by megakuutti. See `NOTICE.md`.
