#include "Settings.h"

#include "Config.h"
#include "Host.h"
#include "SpiderLegs.h"
#include "SpiderTemper.h"

namespace Settings
{
	namespace
	{
		constexpr auto kScript = "Blu3_BurnItWithFire_MCM"sv;

		enum Kind
		{
			kHeader,
			kToggle,
			kSlider,
			kRight,  // go on in the right column
		};

		struct Item
		{
			int         page;
			int         kind;
			const char* section;
			const char* key;
			const char* label;
			const char* help;
			float       def = 0, min = 0, max = 1, step = 1;
			const char* format = "{0}";
		};

		// clang-format off
		const Item kItems[] = {
			// General
			{ 0, kHeader, "", "", "Main Features", "" },
			{ 0, kToggle, "Spider", "bEnabled", "Enable Mod", "Turns the entire mod on or off, including procedural leg movement, wall climbing and all features below.", 1 },
			{ 0, kToggle, "Lurk", "bEnabled", "Lurking", "Out of combat, spiders climb walls and ceilings, wait there and drop on targets that pass underneath.", 1 },
			{ 0, kToggle, "Fight", "bEnabled", "Combat Behavior", "Enables leaping, faster movement, higher aggression, calls for help and giant spider behavior.", 1 },
			{ 0, kToggle, "Flank", "bEnabled", "Flanking", "When spiders outnumber the player, one at a time climbs around to attack from behind. The flanking spider stays in view.", 1 },
			{ 0, kToggle, "Ambush", "bEnabled", "Ceiling Hole Ambushes", "Spiders placed in ceiling holes crawl out and down the wall instead of falling to the floor.", 0 },
			{ 0, kToggle, "Trees", "bEnabled", "Tree Hiding", "Outdoors, regular spiders are smaller and hide on tree trunks until a target comes close. Does not affect giant spiders.", 1 },
			{ 0, kToggle, "Young", "bEnabled", "Spiderlings", "Adds small, weak spiderlings around regular and giant spiders.", 1 },
			// Lurking
			{ 1, kHeader, "", "", "Positioning", "" },
			{ 1, kSlider, "Lurk", "fShare", "Lurking Spiders per Group", "Maximum percentage of a group that lurks on walls and ceilings. At least one spider in a group stays on the floor.", 60, 0, 100, 5, "{0}%" },
			{ 1, kSlider, "Lurk", "iMaxLurkers", "Maximum Lurking Spiders", "Maximum number of spiders that can lurk at the same time.", 4, 0, 12, 1 },
			{ 1, kSlider, "Lurk", "fWallShare", "Wall Preference", "Percentage of lurking spiders that prefer walls over ceilings.", 40, 0, 100, 5, "{0}%" },
			{ 1, kSlider, "Lurk", "fWebs", "Cobweb Preference", "Chance that an idle lurking spider moves to a nearby cobweb.", 65, 0, 100, 5, "{0}%" },
			{ 1, kSlider, "Lurk", "fDangle", "Thread Hanging Chance", "Chance that an idle spider lowers itself from the ceiling on a thread. Only occurs while no target is detected.", 40, 0, 100, 5, "{0}%" },
			{ 1, kHeader, "", "", "Awareness", "" },
			{ 1, kSlider, "Lurk", "fStalkSpeed", "Stalking Speed", "Movement speed of a lurking spider approaching a detected target, in game units per second.", 170, 60, 400, 10 },
			{ 1, kSlider, "Lurk", "fMemory", "Detection Memory", "Time in seconds that a lurking spider keeps tracking a target after losing detection.", 6, 1, 30, 1, "{0} s" },
			{ 1, kRight, "", "", "", "" },
			{ 1, kHeader, "", "", "Attacking", "" },
			{ 1, kSlider, "Lurk", "fTrigger", "Drop Distance", "Horizontal distance to the target at which a lurking spider drops. Measured in game units (70 units = 1 metre).", 160, 60, 400, 10 },
			{ 1, kSlider, "Lurk", "fPatience", "Maximum Wait in Combat", "Time in seconds after combat starts before lurking spiders move in and attack.", 10, 2, 60, 1, "{0} s" },
			{ 1, kHeader, "", "", "Retreating", "" },
			{ 1, kToggle, "Lurk", "bFlee", "Retreat When Injured", "Spiders injured on the floor can retreat up a nearby wall and return to the fight later.", 1 },
			{ 1, kSlider, "Lurk", "fFleeChance", "Retreat Chance", "Chance that an injured spider retreats. Requires Retreat When Injured.", 60, 0, 100, 5, "{0}%" },
			{ 1, kSlider, "Lurk", "iMaxFlees", "Maximum Retreats", "Maximum number of times each spider can retreat. Requires Retreat When Injured.", 2, 0, 5, 1 },
			{ 1, kSlider, "Lurk", "fBoltChance", "Reposition When Hit", "Chance that a lurking spider moves to another position when hit, instead of dropping.", 60, 0, 100, 5, "{0}%" },
			// Combat
			{ 2, kHeader, "", "", "Giant Spiders", "" },
			{ 2, kSlider, "Fight", "iCall", "Spiderlings per Call", "Maximum number of spiderlings a giant spider summons each time it backs away. Set to 0 to disable. Requires Spiderlings.", 3, 0, 8, 1 },
			{ 2, kSlider, "Fight", "fCallEvery", "Call Interval", "Average time in seconds between calls. Heavy hits shorten it. A giant only calls again when at most one summoned spiderling is left.", 16, 4, 60, 1, "{0} s" },
			{ 2, kToggle, "Fight", "bSqueeze", "Fit Through Tunnels", "Large spiders shrink temporarily to pass through narrow tunnels, only until their first encounter with the player.", 0 },
			{ 2, kToggle, "Fight", "bGiantsClimb", "Giants Climb Walls", "Giant spiders attack across walls and ceilings instead of backing away and calling spiderlings.", 0 },
			{ 2, kHeader, "", "", "Giants Climb Walls", "" },
			{ 2, kSlider, "Fight", "fRushSpeed", "Climbing Speed", "Movement speed of giant spiders on walls and ceilings, in game units per second. Requires Giants Climb Walls.", 330, 150, 600, 10 },
			{ 2, kSlider, "Fight", "fRushWeave", "Evasion Angle", "Maximum angle of side-to-side movement while climbing. Higher values make them harder to hit. Requires Giants Climb Walls.", 35, 0, 60, 5, "{0} deg" },
			{ 2, kSlider, "Fight", "fRushEvery", "Climbing Interval", "Time in seconds that giant spiders fight on the ground between climbs. Requires Giants Climb Walls.", 4, 1, 30, 1, "{0} s" },
			{ 2, kSlider, "Fight", "fKnockOff", "Knockdown Threshold", "Damage from a single hit, as a percentage of health, that knocks a giant spider off a wall. Requires Giants Climb Walls.", 12, 2, 50, 1, "{0}%" },
			{ 2, kRight, "", "", "", "" },
			{ 2, kHeader, "", "", "Regular Spiders", "" },
			{ 2, kSlider, "Fight", "fPounceEvery", "Leap Interval", "Average time in seconds between leap attacks for each spider. Set to 0 to disable leaps from the ground.", 6, 0, 30, 1, "{0} s" },
			{ 2, kSlider, "Fight", "fRunSpeed", "Movement Speed", "Running speed multiplier. 1.00x is the vanilla speed.", 1.25f, 0.75f, 2, 0.05f, "{2}x" },
			{ 2, kSlider, "Fight", "fAggression", "Aggression", "Combat aggression. 0 is vanilla behavior. At 1, spiders do not circle, back off or hesitate.", 1, 0, 1, 0.1f, "{1}" },
			{ 2, kSlider, "Fight", "fAlert", "Call for Help Range", "Distance at which other spiders with line of sight join combat. Set to 0 to disable. Measured in game units (70 units = 1 metre).", 600, 0, 2000, 50 },
			{ 2, kHeader, "", "", "Flanking", "" },
			{ 2, kSlider, "Flank", "iMinSpiders", "Minimum Spiders", "Minimum number of spiders in combat required for flanking. They must also outnumber the player and followers.", 3, 2, 8, 1 },
			{ 2, kSlider, "Flank", "fEvery", "Flanking Interval", "Approximate time in seconds between flanking attempts.", 10, 2, 60, 1, "{0} s" },
			{ 2, kSlider, "Flank", "fSpeed", "Flanking Speed", "Movement speed of the flanking spider, in game units per second.", 300, 150, 500, 10 },
			// Outdoors
			{ 3, kHeader, "", "", "Tree Hiding", "" },
			{ 3, kSlider, "Trees", "fSize", "Spider Size", "Size multiplier for spiders that hide in trees. 1.00x is their normal size.", 0.6f, 0.3f, 1, 0.05f, "{2}x" },
			{ 3, kSlider, "Trees", "iMost", "Maximum Spiders in Trees", "Maximum number of spiders that can hide in trees at the same time.", 6, 0, 15, 1 },
			{ 3, kSlider, "Trees", "fRange", "Tree Search Range", "Maximum distance at which a spider looks for a suitable tree. Measured in game units (70 units = 1 metre).", 1300, 300, 3000, 100 },
			{ 3, kSlider, "Trees", "fMaxHeight", "Maximum Height", "Maximum height a spider climbs on a tree trunk. Measured in game units (70 units = 1 metre).", 460, 220, 600, 20 },
			{ 3, kSlider, "Trees", "fLeap", "Leap Distance", "Distance to the target at which a spider leaps from a tree. Measured in game units (70 units = 1 metre).", 380, 150, 800, 10 },
			{ 3, kSlider, "Trees", "fPatience", "Maximum Wait in Combat", "Time in seconds that a spider stays in a tree during combat before climbing down to attack.", 10, 2, 60, 1, "{0} s" },
			{ 3, kRight, "", "", "", "" },
			{ 3, kHeader, "", "", "Falkreath Forests", "" },
			{ 3, kSlider, "Trees", "fFalkreath", "Tree Spider Chance", "Chance that a spider appears in a nearby tree, checked periodically while travelling through the forests around Falkreath.", 2, 0, 50, 1, "{0}%" },
			{ 3, kToggle, "Trees", "bFalkreathCalm", "Passive Tree Spiders", "Spiders added by Tree Spider Chance avoid the player and only attack when damaged.", 1 },
			{ 3, kSlider, "Young", "fWild", "Spiderling Pack Chance", "Chance that a pack of spiderlings appears nearby, checked periodically while travelling through the forests around Falkreath.", 0, 0, 50, 1, "{0}%" },
			// Spiderlings
			{ 4, kHeader, "", "", "Spawning", "" },
			{ 4, kSlider, "Young", "fChance", "Spawn Chance", "Chance that a spider is accompanied by spiderlings. Only affects spiders that have not been encountered yet.", 75, 0, 100, 5, "{0}%" },
			{ 4, kSlider, "Young", "iEach", "Maximum per Spider", "Maximum number of spiderlings accompanying a regular spider.", 3, 0, 8, 1 },
			{ 4, kSlider, "Young", "iGiants", "Maximum per Giant", "Maximum number of spiderlings accompanying a giant spider.", 5, 0, 12, 1 },
			{ 4, kSlider, "Young", "iMost", "Maximum Active Spiderlings", "Maximum number of living spiderlings at the same time.", 10, 0, 30, 1 },
			{ 4, kRight, "", "", "", "" },
			{ 4, kHeader, "", "", "Attributes", "" },
			{ 4, kSlider, "Young", "fSize", "Size", "Size multiplier relative to a small frostbite spider. Only affects new spiderlings.", 0.4f, 0.2f, 0.8f, 0.05f, "{2}x" },
			{ 4, kSlider, "Young", "fSpeed", "Movement Speed", "Movement speed multiplier. 1.0x is the speed of a small frostbite spider.", 1.4f, 0.5f, 2.5f, 0.1f, "{1}x" },
			{ 4, kSlider, "Young", "fHealth", "Health", "Health points of each spiderling.", 5, 1, 100, 1 },
			{ 4, kSlider, "Young", "fDamage", "Damage", "Damage multiplier relative to a small frostbite spider.", 0.3f, 0, 1, 0.05f, "{2}x" },
			// Advanced
			{ 5, kHeader, "", "", "Performance", "" },
			{ 5, kSlider, "Spider", "iMaxSpiders", "Maximum Procedural Spiders", "Maximum number of spiders with procedural leg movement, nearest first. Other spiders use vanilla animations.", 16, 1, 30, 1 },
			{ 5, kSlider, "Spider", "fRadius", "Procedural Leg Range", "Maximum distance from the player for procedural leg movement. Measured in game units (70 units = 1 metre).", 2500, 1000, 5000, 100 },
			{ 5, kHeader, "", "", "Game Settings", "" },
			{ 5, kToggle, "Fight", "bQuickAttacks", "Remove NPC Attack Delay", "Removes the delay before NPCs attack when they reach a target. Affects all NPCs. Has no effect with FluidMotionNPC installed.", 0 },
			{ 5, kRight, "", "", "", "" },
			{ 5, kHeader, "", "", "Logging", "" },
			{ 5, kToggle, "Lurk", "bLog", "Lurking", "Writes lurking events to BurnItWithFire.log. Useful for bug reports.", 1 },
			{ 5, kToggle, "Fight", "bLog", "Combat", "Writes combat events to BurnItWithFire.log. Useful for bug reports.", 1 },
			{ 5, kToggle, "Flank", "bLog", "Flanking", "Writes flanking events to BurnItWithFire.log. Useful for bug reports.", 1 },
			{ 5, kToggle, "Trees", "bLog", "Trees", "Writes tree hiding events to BurnItWithFire.log. Useful for bug reports.", 1 },
			{ 5, kToggle, "Young", "bLog", "Spiderlings", "Writes spiderling events to BurnItWithFire.log. Useful for bug reports.", 1 },
			{ 5, kToggle, "Spider", "bLog", "Leg Movement (Verbose)", "Writes detailed leg movement data to BurnItWithFire.log. Produces large log files.", 0 },
			{ 5, kToggle, "Crawl", "bLog", "Climbing (Verbose)", "Writes detailed climbing data to BurnItWithFire.log. Produces large log files.", 0 },
		};
		// clang-format on

		using Self = RE::StaticFunctionTag*;

		const Item* At(int a_i) { return a_i >= 0 && a_i < static_cast<int>(std::size(kItems)) ? &kItems[a_i] : nullptr; }
		float       Default(const Item& i) { return Config::Shipped(i.section, i.key, i.def); }

		int First(Self, int a_page)
		{
			const auto it = std::ranges::find(kItems, a_page, &Item::page);
			return it == std::end(kItems) ? -1 : static_cast<int>(it - std::begin(kItems));
		}
		int Count(Self, int a_page) { return static_cast<int>(std::ranges::count(kItems, a_page, &Item::page)); }
		int KindOf(Self, int a_i) { return At(a_i) ? At(a_i)->kind : -1; }

		RE::BSFixedString Label(Self, int a_i) { return At(a_i) ? At(a_i)->label : ""; }
		RE::BSFixedString Help(Self, int a_i) { return At(a_i) ? At(a_i)->help : ""; }
		RE::BSFixedString Format(Self, int a_i) { return At(a_i) ? At(a_i)->format : ""; }
		float             Low(Self, int a_i) { return At(a_i) ? At(a_i)->min : 0.0f; }
		float             High(Self, int a_i) { return At(a_i) ? At(a_i)->max : 1.0f; }
		float             Step(Self, int a_i) { return At(a_i) ? At(a_i)->step : 1.0f; }
		float             Normal(Self, int a_i) { return At(a_i) ? Default(*At(a_i)) : 0.0f; }
		float             Value(Self, int a_i) { return At(a_i) ? Config::Value(At(a_i)->section, At(a_i)->key, At(a_i)->def) : 0.0f; }
		void              Change(Self, int a_i, float a_v)
		{
			if (const auto* i = At(a_i); i && i->section[0]) {
				Config::Change(i->section, i->key, std::clamp(a_v, i->min, i->max), i->def);
			}
		}
		void ResetAll(Self) { Config::ForgetChanges(); }
		void Use(Self)
		{
			// On the main thread, between frames.
			SKSE::GetTaskInterface()->AddTask([] { Apply(); });
		}
		RE::BSFixedString Version(Self) { return "1.0.0"; }
		RE::BSFixedString Mode(Self) { return Host::Mode(); }

		bool Bind(RE::BSScript::IVirtualMachine* a_vm)
		{
			// (true: may be called without waiting for the next frame, so a page opens at once.)
			a_vm->RegisterFunction("First", kScript, First, true);
			a_vm->RegisterFunction("Count", kScript, Count, true);
			a_vm->RegisterFunction("KindOf", kScript, KindOf, true);
			a_vm->RegisterFunction("Label", kScript, Label, true);
			a_vm->RegisterFunction("Help", kScript, Help, true);
			a_vm->RegisterFunction("Format", kScript, Format, true);
			a_vm->RegisterFunction("Low", kScript, Low, true);
			a_vm->RegisterFunction("High", kScript, High, true);
			a_vm->RegisterFunction("Step", kScript, Step, true);
			a_vm->RegisterFunction("Normal", kScript, Normal, true);
			a_vm->RegisterFunction("Value", kScript, Value, true);
			a_vm->RegisterFunction("Change", kScript, Change, true);
			a_vm->RegisterFunction("ResetAll", kScript, ResetAll, true);
			a_vm->RegisterFunction("Use", kScript, Use, true);
			a_vm->RegisterFunction("Version", kScript, Version, true);
			a_vm->RegisterFunction("Mode", kScript, Mode, true);
			return true;
		}
	}

	void Register()
	{
		if (const auto* p = SKSE::GetPapyrusInterface()) {
			p->Register(Bind);
		}
	}

	void Pause()
	{
		// A game setting, for every NPC. FluidMotionNPC sets it itself.
		static std::optional<float> normal;
		auto*                       all = RE::GameSettingCollection::GetSingleton();
		auto*                       s = all ? all->GetSetting("fCombatAttackAnimationDrivenDelayTime") : nullptr;
		if (!s || !Host::Alone()) {
			return;
		}
		const bool quick = Config::Get().fight.quickAttacks;
		if (quick && !normal) {
			normal = s->data.f;
			s->data.f = (std::min)(s->data.f, 0.5f);
		} else if (!quick && normal) {
			s->data.f = *normal;
			normal.reset();
		}
	}

	void Apply()
	{
		const auto old = Config::Get().fight.runSpeed;
		const bool was = Config::Get().spider.enabled && Config::Get().spider.omni, fought = Config::Get().fight.enabled;
		Config::Load();
		const bool is = Host::Connected() && Config::Get().spider.enabled && Config::Get().spider.omni;
		if (was != is || old != Config::Get().fight.runSpeed || fought != Config::Get().fight.enabled) {
			SpiderLegs::ApplyMovement(false);
			SpiderLegs::ApplyMovement(is);
		}
		Pause();
		SpiderTemper::Apply();
	}
}
