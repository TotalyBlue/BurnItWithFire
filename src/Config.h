#pragma once

namespace Config
{
	// Procedural IK legs (frostbite + dwarven spiders).
	struct Spider
	{
		bool  enabled = true;
		int   maxSpiders = 16;
		float radius = 2500.0f;
		float stepDist = 20.0f;
		float stepDistMax = 32.0f;
		float stepDistSpeed = 0.07f;
		float overshoot = 0.6f;
		float stepHeight = 12.0f;
		float swingFrac = 0.45f;
		float swingFracSlow = 0.33f;
		float swingMin = 0.08f;
		float swingMax = 0.80f;
		float swingSlow = 30.0f;
		float sideStep = 0.5f;
		float footSpeed = 0.0f;
		float bodyTime = 0.10f;
		float maxTiltDeg = 25.0f;
		float fade = 0.15f;
		int   maxPerFrame = 6;
		bool  recommit = true;
		bool  omni = true;
		float maxTurnDeg = 75.0f;
		float sideSpeed = 0.6f;
		float backSpeed = 0.5f;
		float fitMaxDeg = 35.0f;
		float fitWarnSec = 3.0f;
		std::vector<std::string> races;
		std::vector<std::string> excludeRaces;
		bool  log = false;
	};

	// Wall / ceiling crawling in combat (part of the legs feature, no separate toggle).
	struct Climb
	{
		float speed = 230.0f;
		float accel = 600.0f;
		float turnDeg = 90.0f;
		float engage = 2500.0f;
		float minRise = 80.0f;
		float stuckSec = 1.5f;
		float stopDist = 105.0f;
		float hover = 30.0f;
		float stand = 34.0f;
		float maxAngleDeg = 100.0f;
		float sideFrac = 0.6f;
		float backFrac = 0.5f;
		float sepRadius = 60.0f;
		float maxSeconds = 40.0f;
		float cooldown = 3.0f;
		bool  climbTrees = false;  // v2: tree trunks are walked around, not climbed
		std::vector<std::string> noCrawl;  // v3: objects with holes (model path parts) are walked around, not crawled on
		float pounceDist = 200.0f;         // v3: on a wall/ceiling within this distance of its target: drop down onto it
		float failWait = 8.0f;             // v3: after a failed crawl, don't start another from the same spot for this long
		bool  log = false;
	};

	// Lurking on ceilings out of combat, creeping after the player, then dropping.
	struct Lurk
	{
		bool  enabled = true;
		bool  interiorOnly = true;
		int   maxLurkers = 4;
		float share = 60.0f;         // percent of the group that may hang at once; one always stays on the floor
		float chance = 100.0f;       // percent, rolled once per spider per load
		float minStart = 500.0f;     // player must be at least this far away before a spider goes up
		float minHeight = 200.0f;
		float maxHeight = 900.0f;
		float searchRadius = 600.0f;
		float wallReach = 700.0f;    // how far the chosen ceiling spot may be from the wall it climbs
		float trigger = 160.0f;      // drop when the player will be this close underneath
		float patience = 10.0f;      // seconds a spider keeps its distance once a fight has started, then it closes in
		float cooldown = 30.0f;
		bool  stalk = true;          // hanging spiders creep along the ceiling toward the player
		float stalkRange = 2000.0f;
		float stalkStop = 300.0f;    // and stop this far short (sideways)
		float stalkSpeed = 170.0f;
		float stalkMove = 700.0f;    // longest crawl in one go
		float stalkPause = 1.0f;     // average seconds between moves
		float memory = 6.0f;         // seconds it still knows about the player after losing them
		bool  idle = true;           // hanging spiders shuffle about now and then
		float dangle = 40.0f;        // % of idle moves that are hanging from a thread instead
		int   dangleMax = 3;         // at once
		std::vector<std::string> webs;  // parts of model paths that are cobwebs, lower case
		float webShare = 65.0f;         // % of idle moves that go to one of them
		float idlePause = 6.0f;
		float wallShare = 40.0f;     // percent that would rather hang on a wall than on the ceiling
		bool  flee = true;           // hurt on the floor: run up a wall
		float fleeChance = 60.0f;
		float fleeSpeed = 340.0f;
		float fleeHeight = 280.0f;
		float fleeRest = 5.0f;       // seconds up there before it closes in again
		float fleeCooldown = 12.0f;
		int   maxFlees = 2;          // per spider
		float boltChance = 60.0f;    // hit while hanging: scuttle off instead of dropping
		int   bolts = 2;
		float dropGap = 1.5f;        // least time between two spiders dropping
		float ceilStand = 70.0f;     // how far below the ceiling the hitbox sits
		std::vector<std::string> races;
		std::vector<std::string> excludeRaces;
		bool  log = true;
	};

	// Fighting.
	struct Fight
	{
		bool                     enabled = true;
		std::vector<std::string> races;       // which spiders this is about
		std::vector<std::string> rushRaces;   // these rush over walls and ceilings
		float                    rushSpeed = 330.0f;
		float                    rushWeave = 35.0f;   // degrees left and right of its line
		float                    rushEvery = 4.0f;    // seconds on the ground between rushes
		float                    rushMax = 14.0f;     // longest time on the walls per rush
		float                    leapRange = 700.0f;  // jumps at its target from this far (sideways)
		bool                     squeeze = false;       // big spiders make themselves small in tunnels
		bool                     giantsClimb = false;   // giants rush over the walls; otherwise they back off and call young ones
		float                    callEvery = 16.0f;     // seconds between that
		int                      call = 3;              // at most this many
		float                    backOff = 230.0f;      // speed
		bool                     quickAttacks = false;  // no pause before NPCs attack (all of them, a game setting)
		std::vector<std::string> noLeapRaces;           // these never leap, off a wall or off the floor
		float                    pounceEvery = 6.0f;  // on the ground: average seconds between leaping bites, 0 = off
		float                    pounceMin = 230.0f;  // from this far
		float                    pounceMax = 600.0f;
		float                    knockOff = 12.0f;    // a hit for this percent of its health knocks it off
		float                    aggression = 1.0f;   // 0 = the game's own combat style, 1 = all out
		float                    runSpeed = 1.25f;    // run speed of the smaller spiders
		float                    alert = 600.0f;      // spiders this close, and in sight, join each other's fights
		bool                     log = true;
	};

	struct Data
	{
		struct Young
		{
			bool  enabled = true;
			float chance = 75.0f;  // percent of the grown ones that have any
			int   each = 3;        // at most, 1 to this many
			int   giants = 5;      // the same for giants
			int   most = 10;       // alive at once
			float size = 0.4f;
			float health = 5.0f;
			float damage = 0.3f;
			float speed = 1.4f;    // so that their short legs keep up
			float wild = 0.0f;     // percent, every so often in Falkreath's forests
			bool  log = true;
		} young;
		struct Trees
		{
			bool  enabled = true;
			float size = 0.6f;         // of their normal size
			int   most = 6;            // in trees at once
			float range = 1300.0f;     // a tree this close
			float minHeight = 220.0f;
			float maxHeight = 460.0f;
			float leap = 380.0f;       // the player is this close: leaps
			float patience = 10.0f;    // seconds of a fight it stays up there without a chance to leap
			float gap = 1.5f;          // between two leaps
			float speed = 200.0f;
			float idlePause = 9.0f;
			float falkreath = 2.0f;    // percent, every so often: one in a tree in the forests around Falkreath
			bool  calm = true;         // which leaves you alone
			bool  log = true;
		} trees;
		struct Flank
		{
			bool  enabled = true;
			int   minSpiders = 3;
			float every = 10.0f;
			float speed = 300.0f;
			bool  log = true;
		} flank;
		struct Ambush
		{
			bool  enabled = false;
			float speed = 420.0f;
			bool  log = true;
		} ambush;
		Fight  fight;
		Spider spider;
		Climb  climb;
		Lurk   lurk;
	};

	const Data& Get();
	void        Load();

	// For the menu. What the player changed is kept in a file of its own, on top of BurnItWithFire.ini, so an update of the mod
	// does not lose it.
	float Value(const char* a_section, const char* a_key, float a_default);
	float Shipped(const char* a_section, const char* a_key, float a_default);  // as in BurnItWithFire.ini
	void  Change(const char* a_section, const char* a_key, float a_value, float a_default);
	void  ForgetChanges();
}
