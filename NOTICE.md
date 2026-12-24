# NOTICE

Burn It With Fire (called SpiderPack during development) is a modified version of **FluidMotionSpiders** by tonycubed2 (https://github.com/Tonycubed2/FluidMotionSpiders),
GPL-3.0. Changed December 2026:

- Added lurking on ceilings (`src/SpiderLurk.*`), its settings, and tests.
- Climbing: planned route to a ceiling spot; hitbox hangs below ceilings; flat floor to vertical wall, uneven corners and
  dips in ceilings no longer stop a spider; positions are made safe before saving.
- Legs: the body rolls over when a spider drops; crawling spiders keep priority for IK.
- Renamed the plugin, its INI and its log.
- No longer needs FluidMotionNPC: the frame, animation and path hooks (`src/OwnHooks.*`, `src/PathProbe.*`) are taken from
  FluidMotionNPC by tonycubed2 (https://github.com/Tonycubed2/FluidMotionNPC, GPL-3.0), itself from Fluid Motion by megakuutti.
- Added flanking, tree hiding, young spiders, an in-game menu and a small plugin file.

The original notice follows.


FluidMotionSpiders is a modified version of **Fluid Motion: Pathfinding Overhaul** by **megakuutti**,
released under the GNU General Public License v3.0 (see `LICENSE`).

Original work Copyright (C) megakuutti.
Modifications Copyright (C) 2026 Tony Torres (tonycubed2).

## What was changed

- Only the spider features were kept: procedural IK legs for frostbite and dwarven spiders and
  wall / ceiling crawling in combat. Everything else lives in FluidMotionNPC or was removed.
- Built as its own SKSE plugin that requires FluidMotionNPC and talks to it through FluidMotionNPC's
  public API (traversal state, claim, post-graph and frame callbacks) instead of linking into it.
- Wall crawling is part of the spider feature (no separate toggle).
- Added a skeleton fit check (non-vanilla spider skeletons keep vanilla legs) and a race exclusion list.
- Removed the AE-only pre-render hook, crash breadcrumbs and diagnostic probes.
- Builds for Skyrim SE 1.5.97, AE 1.6.1170 / 1.7.99 / 1.7.104 and Skyrim VR 1.4.15.

## Third-party code

Built with CommonLibSSE-NG (GPL-3.0-or-later WITH Modding Exception AND GPL-3.0 Linking Exception);
see `CommonLibSSE-NG-EXCEPTIONS.md` and `THIRD_PARTY_NOTICES.md`.
