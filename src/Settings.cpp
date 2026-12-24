#include "Settings.h"

#include "Config.h"
#include "Host.h"
#include "SpiderLegs.h"
#include "SpiderTemper.h"

namespace Settings
{
	namespace
	{
		constexpr auto kScript = "SpiderPack_MCM"sv;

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
			{ 0, kHeader, "", "", "What they do", "" },
			{ 0, kToggle, "Spider", "bEnabled", "SpiderPack", "Everything on or off: legs that find their footing, climbing and all of the below.", 1 },
			{ 0, kToggle, "Lurk", "bEnabled", "Lurk on walls and ceilings", "Spiders that have nobody to fight climb up, hang there and drop on you.", 1 },
			{ 0, kToggle, "Fight", "bEnabled", "Fight harder", "Giants rush over the walls, the others leap, run faster and join each other's fights.", 1 },
			{ 0, kToggle, "Flank", "bEnabled", "Go round behind you", "When they outnumber you, one at a time climbs past you, in plain sight, and comes at you from behind.", 1 },
			{ 0, kToggle, "Ambush", "bEnabled", "Crawl out of ceiling holes", "Spiders asleep in a hole in the ceiling crawl down a wall instead of falling out.", 1 },
			{ 0, kToggle, "Trees", "bEnabled", "Hide in trees", "Outdoors the smaller spiders are smaller still and wait on tree trunks.", 1 },
			{ 0, kToggle, "Young", "bEnabled", "Young spiders", "Tiny spiders around the grown ones. One hit kills them.", 1 },
			// Lurking
			{ 1, kHeader, "", "", "Up there", "" },
			{ 1, kSlider, "Lurk", "fShare", "How many hang", "At most this share of a group is on the walls and ceiling. One always stays on the floor.", 60, 0, 100, 5, "{0}%" },
			{ 1, kSlider, "Lurk", "iMaxLurkers", "Never more than", "At most this many at once.", 4, 0, 12, 1 },
			{ 1, kSlider, "Lurk", "fWallShare", "Prefer walls", "How many would rather hang on a wall than on the ceiling.", 40, 0, 100, 5, "{0}%" },
			{ 1, kSlider, "Lurk", "fWebs", "Prefer cobwebs", "How often one that moves about goes to a cobweb.", 65, 0, 100, 5, "{0}%" },
			{ 1, kSlider, "Lurk", "fDangle", "Hang on a thread", "How often one that has not noticed anyone lets itself down on a thread.", 40, 0, 100, 5, "{0}%" },
			{ 1, kSlider, "Lurk", "fStalkSpeed", "Creeping speed", "How fast it creeps closer once it has noticed you.", 170, 60, 400, 10 },
			{ 1, kSlider, "Lurk", "fMemory", "Remembers you for", "How long it still knows about you after losing sight of you.", 6, 1, 30, 1, "{0} s" },
			{ 1, kRight, "", "", "", "" },
			{ 1, kHeader, "", "", "Coming down", "" },
			{ 1, kSlider, "Lurk", "fTrigger", "Drops when this close", "How near you have to pass underneath.", 160, 60, 400, 10 },
			{ 1, kSlider, "Lurk", "fPatience", "Waits at most", "Once a fight has started it closes in after this long.", 10, 2, 60, 1, "{0} s" },
			{ 1, kToggle, "Lurk", "bFlee", "Run up a wall when hurt", "A spider that is badly hurt on the floor may run up the nearest wall and come back later.", 1 },
			{ 1, kSlider, "Lurk", "fFleeChance", "Chance of that", "", 60, 0, 100, 5, "{0}%" },
			{ 1, kSlider, "Lurk", "iMaxFlees", "Times per spider", "", 2, 0, 5, 1 },
			{ 1, kSlider, "Lurk", "fBoltChance", "Scuttle off when shot", "Chance that one you hit up there runs off instead of dropping.", 60, 0, 100, 5, "{0}%" },
			// Fighting
			{ 2, kHeader, "", "", "Giants", "" },
			{ 2, kSlider, "Fight", "iCall", "Calls young ones", "Now and then a giant backs away and calls at most this many. 0 = never.", 3, 0, 8, 1 },
			{ 2, kSlider, "Fight", "fCallEvery", "Time between calls", "A hard hit makes it sooner. Only while no more than one of the last ones is left.", 16, 4, 60, 1, "{0} s" },
			{ 2, kToggle, "Fight", "bGiantsClimb", "Giants on the walls", "Instead of backing off and calling, giants rush at you over walls and ceilings.", 0 },
			{ 2, kSlider, "Fight", "fRushSpeed", "Speed on the walls", "How fast giants run over walls and ceilings.", 330, 150, 600, 10 },
			{ 2, kSlider, "Fight", "fRushWeave", "Weaving", "How far they swing left and right on the way. More is harder to hit.", 35, 0, 60, 5, "{0} deg" },
			{ 2, kSlider, "Fight", "fRushEvery", "Time between rushes", "How long they fight on the ground in between.", 4, 1, 30, 1, "{0} s" },
			{ 2, kSlider, "Fight", "fKnockOff", "Knocked off by", "A hit for this much of its health makes it fall.", 12, 2, 50, 1, "{0}%" },
			{ 2, kToggle, "Fight", "bSqueeze", "Squeeze through tunnels", "Big spiders tuck themselves in to reach you the first time. Once you have met they stay in their place.", 1 },
			{ 2, kRight, "", "", "", "" },
			{ 2, kHeader, "", "", "The others", "" },
			{ 2, kSlider, "Fight", "fPounceEvery", "Time between leaps", "On average, for each spider. 0 = they never leap off the ground.", 6, 0, 30, 1, "{0} s" },
			{ 2, kSlider, "Fight", "fRunSpeed", "Run speed", "Compared to the normal game.", 1.25f, 0.75f, 2, 0.05f, "{2}x" },
			{ 2, kSlider, "Fight", "fAggression", "Aggression", "0 = as in the normal game, 1 = they never hold back.", 1, 0, 1, 0.1f, "{1}" },
			{ 2, kSlider, "Fight", "fAlert", "Call for help", "Spiders this near, and in sight, join a fight.", 600, 0, 2000, 50 },
			{ 2, kHeader, "", "", "Going round you", "" },
			{ 2, kSlider, "Flank", "iMinSpiders", "Spiders needed", "Only when at least this many fight you, and more than you and your followers.", 3, 2, 8, 1 },
			{ 2, kSlider, "Flank", "fEvery", "Time between tries", "", 10, 2, 60, 1, "{0} s" },
			{ 2, kSlider, "Flank", "fSpeed", "Speed", "", 300, 150, 500, 10 },
			// Trees and young
			{ 3, kHeader, "", "", "In trees", "" },
			{ 3, kSlider, "Trees", "fSize", "Size", "Compared to their normal size.", 0.6f, 0.3f, 1, 0.05f, "{2}x" },
			{ 3, kSlider, "Trees", "iMost", "At most", "This many in trees at once.", 6, 0, 15, 1 },
			{ 3, kSlider, "Trees", "fRange", "Looks for a tree within", "", 1300, 300, 3000, 100 },
			{ 3, kSlider, "Trees", "fMaxHeight", "Height, at most", "How far up the trunk.", 460, 220, 600, 20 },
			{ 3, kSlider, "Trees", "fLeap", "Leaps when this close", "", 380, 150, 800, 10 },
			{ 3, kSlider, "Trees", "fPatience", "Waits at most", "In a fight it comes down after this long.", 10, 2, 60, 1, "{0} s" },
			{ 3, kSlider, "Trees", "fFalkreath", "One near Falkreath", "How likely a spider sits in a tree nearby, every so often on your way through the forests there.", 2, 0, 50, 1, "{0}%" },
			{ 3, kToggle, "Trees", "bFalkreathCalm", "It leaves you alone", "It hides from you and only fights when you hurt it.", 1 },
			{ 3, kRight, "", "", "", "" },
			{ 3, kHeader, "", "", "Young spiders", "" },
			{ 3, kSlider, "Young", "fChance", "Chance", "How many of the grown spiders have young with them. For spiders you have not met yet.", 75, 0, 100, 5, "{0}%" },
			{ 3, kSlider, "Young", "iEach", "Per spider, at most", "", 3, 0, 8, 1 },
			{ 3, kSlider, "Young", "iGiants", "Per giant, at most", "", 5, 0, 12, 1 },
			{ 3, kSlider, "Young", "iMost", "Together, at most", "Alive at the same time.", 10, 0, 30, 1 },
			{ 3, kSlider, "Young", "fWild", "Packs near Falkreath", "How likely a few of them live nearby, every so often on your way through the forests there.", 0, 0, 50, 1, "{0}%" },
			{ 3, kSlider, "Young", "fSize", "Size", "Compared to a small frostbite spider. For new ones.", 0.4f, 0.2f, 0.8f, 0.05f, "{2}x" },
			{ 3, kSlider, "Young", "fSpeed", "Speed", "How fast they rush at you.", 1.4f, 0.5f, 2.5f, 0.1f, "{1}x" },
			{ 3, kSlider, "Young", "fHealth", "Health", "", 5, 1, 100, 1 },
			{ 3, kSlider, "Young", "fDamage", "Damage", "Compared to a grown one.", 0.3f, 0, 1, 0.05f, "{2}x" },
			// Technical
			{ 4, kHeader, "", "", "Performance", "" },
			{ 4, kSlider, "Spider", "iMaxSpiders", "Spiders with real footing", "The nearest ones. The others use the normal walking animation.", 16, 1, 30, 1 },
			{ 4, kSlider, "Spider", "fRadius", "Up to this far away", "", 2500, 1000, 5000, 100 },
			{ 4, kHeader, "", "", "Everyone", "" },
			{ 4, kToggle, "Fight", "bQuickAttacks", "No pause before attacks", "All NPCs attack as soon as they reach you, a game setting. FluidMotionNPC does the same; only used without it.", 0 },
			{ 4, kRight, "", "", "", "" },
			{ 4, kHeader, "", "", "SpiderPack.log", "" },
			{ 4, kToggle, "Lurk", "bLog", "Lurking", "", 1 },
			{ 4, kToggle, "Fight", "bLog", "Fighting", "", 1 },
			{ 4, kToggle, "Flank", "bLog", "Going round you", "", 1 },
			{ 4, kToggle, "Trees", "bLog", "Trees", "", 1 },
			{ 4, kToggle, "Young", "bLog", "Young spiders", "", 1 },
			{ 4, kToggle, "Spider", "bLog", "Legs (a lot)", "", 0 },
			{ 4, kToggle, "Crawl", "bLog", "Climbing (a lot)", "", 0 },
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
