#include "Config.h"

namespace Config
{
	namespace
	{
		constexpr auto kShipped = "Data/SKSE/Plugins/BurnItWithFire.ini";
		constexpr auto kChanged = "Data/SKSE/Plugins/BurnItWithFire_MCM.ini";

		// The animation threads may be reading the old settings while new ones come in from the menu, so old ones are kept.
		std::deque<Data>         g_all(1);
		std::atomic<const Data*> g_now{ &g_all.front() };
		std::mutex               g_lock;
		CSimpleIniA              g_shipped, g_changed;

		float Number(const CSimpleIniA& a_ini, const char* a_section, const char* a_key, float a_default)
		{
			return a_key[0] == 'b' ? (a_ini.GetBoolValue(a_section, a_key, a_default > 0.5f) ? 1.0f : 0.0f) : static_cast<float>(a_ini.GetDoubleValue(a_section, a_key, a_default));
		}

		std::vector<std::string> SplitList(std::string_view a_s)
		{
			std::vector<std::string> out;
			std::size_t              i = 0;
			while (i <= a_s.size()) {
				const auto  j = a_s.find(',', i);
				const auto  end = j == std::string_view::npos ? a_s.size() : j;
				std::string t(a_s.substr(i, end - i));
				const auto  b = t.find_first_not_of(" \t");
				const auto  e = t.find_last_not_of(" \t");
				if (b != std::string::npos) {
					out.push_back(t.substr(b, e - b + 1));
				}
				if (j == std::string_view::npos) {
					break;
				}
				i = j + 1;
			}
			return out;
		}
	}

	const Data& Get() { return *g_now.load(std::memory_order_acquire); }

	float Shipped(const char* a_section, const char* a_key, float a_default)
	{
		std::scoped_lock l(g_lock);
		return Number(g_shipped, a_section, a_key, a_default);
	}

	float Value(const char* a_section, const char* a_key, float a_default)
	{
		std::scoped_lock l(g_lock);
		return Number(g_changed, a_section, a_key, Number(g_shipped, a_section, a_key, a_default));
	}

	void Change(const char* a_section, const char* a_key, float a_value, float a_default)
	{
		std::scoped_lock l(g_lock);
		if (std::fabs(a_value - Number(g_shipped, a_section, a_key, a_default)) < 0.0005f) {
			g_changed.Delete(a_section, a_key, true);
		} else {
			const auto text = a_key[0] == 'b' ? std::string(a_value > 0.5f ? "true" : "false") : a_key[0] == 'i' ? std::format("{}", std::lround(a_value)) : std::format("{:.3g}", a_value);
			g_changed.SetValue(a_section, a_key, text.c_str());
		}
		if (g_changed.SaveFile(kChanged) < 0) {
			logger::error("Config: could not write {}", kChanged);
		}
	}

	void ForgetChanges()
	{
		std::scoped_lock l(g_lock);
		g_changed.Reset();
		g_changed.SaveFile(kChanged);
	}

	void Load()
	{
		std::scoped_lock l(g_lock);
		CSimpleIniA      ini;
		ini.SetUnicode();
		if (ini.LoadFile(kShipped) < 0) {
			logger::warn("Config: BurnItWithFire.ini not found, using defaults");
		}
		const bool changed = ini.LoadFile(kChanged) >= 0;  // on top
		g_shipped.Reset();
		g_shipped.SetUnicode();
		g_shipped.LoadFile(kShipped);
		g_changed.Reset();
		g_changed.SetUnicode();
		g_changed.LoadFile(kChanged);
		Data d;

		{
			auto& sp = d.spider;
			auto  spf = [&](const char* a_key, float& a_v) { a_v = static_cast<float>(ini.GetDoubleValue("Spider", a_key, a_v)); };
			sp.enabled = ini.GetBoolValue("Spider", "bEnabled", sp.enabled);
			sp.maxSpiders = std::clamp(static_cast<int>(ini.GetLongValue("Spider", "iMaxSpiders", sp.maxSpiders)), 1, 30);
			sp.maxPerFrame = std::clamp(static_cast<int>(ini.GetLongValue("Spider", "iMaxStartsPerFrame", sp.maxPerFrame)), 1, 8);
			spf("fRadius", sp.radius);
			spf("fStepDist", sp.stepDist);
			spf("fStepDistSpeed", sp.stepDistSpeed);
			spf("fStepDistMax", sp.stepDistMax);
			spf("fOvershoot", sp.overshoot);
			spf("fStepHeight", sp.stepHeight);
			spf("fSwingFrac", sp.swingFrac);
			spf("fSwingFracSlow", sp.swingFracSlow);
			spf("fSwingMin", sp.swingMin);
			spf("fSwingMax", sp.swingMax);
			spf("fSwingSlow", sp.swingSlow);
			spf("fFootSpeed", sp.footSpeed);
			spf("fSideStep", sp.sideStep);
			spf("fBodyTime", sp.bodyTime);
			spf("fMaxTiltDeg", sp.maxTiltDeg);
			spf("fFade", sp.fade);
			sp.recommit = ini.GetBoolValue("Spider", "bRecommit", sp.recommit);
			sp.omni = ini.GetBoolValue("Spider", "bOmni", sp.omni);
			spf("fMaxTurnDeg", sp.maxTurnDeg);
			spf("fSideSpeed", sp.sideSpeed);
			spf("fBackSpeed", sp.backSpeed);
			spf("fFitMaxDeg", sp.fitMaxDeg);
			spf("fFitWarnSec", sp.fitWarnSec);
			sp.races = SplitList(ini.GetValue("Spider", "sRaces", "Spider"));
			sp.excludeRaces = SplitList(ini.GetValue("Spider", "sExcludeRaces", ""));
			sp.log = ini.GetBoolValue("Spider", "bLog", sp.log);
		}

		{
			auto& cl = d.climb;
			auto  clf = [&](const char* a_key, float& a_v) { a_v = static_cast<float>(ini.GetDoubleValue("Crawl", a_key, a_v)); };
			clf("fSpeed", cl.speed);
			clf("fAccel", cl.accel);
			clf("fTurnDeg", cl.turnDeg);
			clf("fEngage", cl.engage);
			clf("fMinRise", cl.minRise);
			clf("fStuckSec", cl.stuckSec);
			clf("fStopDist", cl.stopDist);
			clf("fHover", cl.hover);
			clf("fStand", cl.stand);
			clf("fMaxAngleDeg", cl.maxAngleDeg);
			clf("fSideFrac", cl.sideFrac);
			clf("fBackFrac", cl.backFrac);
			clf("fSepRadius", cl.sepRadius);
			clf("fMaxSeconds", cl.maxSeconds);
			clf("fCooldown", cl.cooldown);
			cl.climbTrees = ini.GetBoolValue("Crawl", "bClimbTrees", cl.climbTrees);
			cl.noCrawl = SplitList(ini.GetValue("Crawl", "sNoCrawlModels", "cage,grate,grating,bars,portcullis,jail,gate,chain"));
			clf("fPounceDist", cl.pounceDist);
			clf("fFailWait", cl.failWait);
			cl.log = ini.GetBoolValue("Crawl", "bLog", cl.log);
		}

		{
			auto& lu = d.lurk;
			auto  luf = [&](const char* a_key, float& a_v) { a_v = static_cast<float>(ini.GetDoubleValue("Lurk", a_key, a_v)); };
			lu.enabled = ini.GetBoolValue("Lurk", "bEnabled", lu.enabled);
			lu.interiorOnly = ini.GetBoolValue("Lurk", "bInteriorOnly", lu.interiorOnly);
			lu.maxLurkers = std::clamp(static_cast<int>(ini.GetLongValue("Lurk", "iMaxLurkers", lu.maxLurkers)), 0, 12);
			luf("fChance", lu.chance);
			luf("fShare", lu.share);
			lu.stalk = ini.GetBoolValue("Lurk", "bStalk", lu.stalk);
			luf("fStalkRange", lu.stalkRange);
			luf("fStalkStop", lu.stalkStop);
			luf("fStalkSpeed", lu.stalkSpeed);
			luf("fStalkPause", lu.stalkPause);
			luf("fDropGap", lu.dropGap);
			luf("fStalkMove", lu.stalkMove);
			luf("fMemory", lu.memory);
			lu.idle = ini.GetBoolValue("Lurk", "bIdle", lu.idle);
			luf("fIdlePause", lu.idlePause);
			luf("fDangle", lu.dangle);
			luf("fWebs", lu.webShare);
			lu.webs = SplitList(ini.GetValue("Lurk", "sWebs", "spiderweb,cobweb"));
			for (auto& w : lu.webs) {
				std::ranges::transform(w, w.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
			}
			lu.dangleMax = static_cast<int>(ini.GetLongValue("Lurk", "iDangleMax", lu.dangleMax));
			luf("fWallShare", lu.wallShare);
			lu.flee = ini.GetBoolValue("Lurk", "bFlee", lu.flee);
			luf("fFleeChance", lu.fleeChance);
			luf("fFleeSpeed", lu.fleeSpeed);
			luf("fFleeHeight", lu.fleeHeight);
			luf("fFleeRest", lu.fleeRest);
			luf("fFleeCooldown", lu.fleeCooldown);
			lu.maxFlees = static_cast<int>(ini.GetLongValue("Lurk", "iMaxFlees", lu.maxFlees));
			luf("fBoltChance", lu.boltChance);
			lu.bolts = static_cast<int>(ini.GetLongValue("Lurk", "iBolts", lu.bolts));
			luf("fMinStart", lu.minStart);
			luf("fMinHeight", lu.minHeight);
			luf("fMaxHeight", lu.maxHeight);
			luf("fSearchRadius", lu.searchRadius);
			luf("fWallReach", lu.wallReach);
			luf("fTrigger", lu.trigger);
			luf("fPatience", lu.patience);
			luf("fCooldown", lu.cooldown);
			luf("fCeilStand", lu.ceilStand);
			lu.races = SplitList(ini.GetValue("Lurk", "sRaces", "Frostbite"));
			lu.excludeRaces = SplitList(ini.GetValue("Lurk", "sExcludeRaces", "Giant"));
			lu.log = ini.GetBoolValue("Lurk", "bLog", lu.log);
		}

		{
			auto& f = d.fight;
			auto  ff = [&](const char* a_key, float& a_v) { a_v = static_cast<float>(ini.GetDoubleValue("Fight", a_key, a_v)); };
			f.enabled = ini.GetBoolValue("Fight", "bEnabled", f.enabled);
			f.races = SplitList(ini.GetValue("Fight", "sRaces", "Frostbite"));
			f.squeeze = ini.GetBoolValue("Fight", "bSqueeze", f.squeeze);
			f.noLeapRaces = SplitList(ini.GetValue("Fight", "sNoLeapRaces", "Giant"));
			f.rushRaces = SplitList(ini.GetValue("Fight", "sRushRaces", "Giant"));
			f.giantsClimb = ini.GetBoolValue("Fight", "bGiantsClimb", f.giantsClimb);
			f.quickAttacks = ini.GetBoolValue("Fight", "bQuickAttacks", f.quickAttacks);
			ff("fCallEvery", f.callEvery);
			f.callEvery = (std::max)(f.callEvery, 4.0f);
			f.call = static_cast<int>(ini.GetLongValue("Fight", "iCall", f.call));
			ff("fBackOff", f.backOff);
			ff("fRushSpeed", f.rushSpeed);
			ff("fRushWeave", f.rushWeave);
			ff("fRushEvery", f.rushEvery);
			ff("fRushMax", f.rushMax);
			ff("fLeapRange", f.leapRange);
			ff("fPounceEvery", f.pounceEvery);
			ff("fPounceMin", f.pounceMin);
			ff("fPounceMax", f.pounceMax);
			ff("fKnockOff", f.knockOff);
			ff("fAggression", f.aggression);
			ff("fRunSpeed", f.runSpeed);
			f.runSpeed = std::clamp(f.runSpeed, 0.5f, 2.5f);
			ff("fAlert", f.alert);
			f.log = ini.GetBoolValue("Fight", "bLog", f.log);
			auto& fl = d.flank;
			auto  fk = [&](const char* a_key, float& a_v) { a_v = static_cast<float>(ini.GetDoubleValue("Flank", a_key, a_v)); };
			fl.enabled = ini.GetBoolValue("Flank", "bEnabled", fl.enabled);
			fl.minSpiders = (std::max)(2, static_cast<int>(ini.GetLongValue("Flank", "iMinSpiders", fl.minSpiders)));
			fk("fEvery", fl.every);
			fk("fSpeed", fl.speed);
			fl.log = ini.GetBoolValue("Flank", "bLog", fl.log);
			auto& yo = d.young;
			auto  fy = [&](const char* a_key, float& a_v) { a_v = static_cast<float>(ini.GetDoubleValue("Young", a_key, a_v)); };
			yo.enabled = ini.GetBoolValue("Young", "bEnabled", yo.enabled);
			fy("fChance", yo.chance);
			yo.each = static_cast<int>(ini.GetLongValue("Young", "iEach", yo.each));
			yo.giants = static_cast<int>(ini.GetLongValue("Young", "iGiants", yo.giants));
			yo.most = std::clamp(static_cast<int>(ini.GetLongValue("Young", "iMost", yo.most)), 0, 40);
			fy("fSize", yo.size);
			yo.size = std::clamp(yo.size, 0.15f, 1.0f);
			fy("fHealth", yo.health);
			yo.health = (std::max)(yo.health, 1.0f);
			fy("fDamage", yo.damage);
			fy("fWild", yo.wild);
			fy("fSpeed", yo.speed);
			yo.speed = std::clamp(yo.speed, 0.5f, 3.0f);
			yo.log = ini.GetBoolValue("Young", "bLog", yo.log);
			auto& tr = d.trees;
			auto  ft = [&](const char* a_key, float& a_v) { a_v = static_cast<float>(ini.GetDoubleValue("Trees", a_key, a_v)); };
			tr.enabled = ini.GetBoolValue("Trees", "bEnabled", tr.enabled);
			ft("fSize", tr.size);
			tr.size = std::clamp(tr.size, 0.3f, 1.0f);
			tr.most = static_cast<int>(ini.GetLongValue("Trees", "iMost", tr.most));
			ft("fRange", tr.range);
			ft("fMinHeight", tr.minHeight);
			ft("fMaxHeight", tr.maxHeight);
			tr.minHeight = std::clamp(tr.minHeight, 120.0f, 500.0f);
			tr.maxHeight = std::clamp(tr.maxHeight, tr.minHeight, 600.0f);
			ft("fLeap", tr.leap);
			ft("fPatience", tr.patience);
			ft("fIdlePause", tr.idlePause);
			ft("fFalkreath", tr.falkreath);
			tr.calm = ini.GetBoolValue("Trees", "bFalkreathCalm", tr.calm);
			tr.log = ini.GetBoolValue("Trees", "bLog", tr.log);
			auto& am = d.ambush;
			am.enabled = ini.GetBoolValue("Ambush", "bEnabled", am.enabled);
			am.speed = static_cast<float>(ini.GetDoubleValue("Ambush", "fSpeed", am.speed));
			am.log = ini.GetBoolValue("Ambush", "bLog", am.log);
		}

		const auto& now = g_all.emplace_back(std::move(d));
		g_now.store(&now, std::memory_order_release);
		logger::info("Config: spiders {} (max {}, radius {:.0f}, omni {}), {} exclusion pattern(s){}", now.spider.enabled ? "on" : "off", now.spider.maxSpiders, now.spider.radius,
			now.spider.omni, now.spider.excludeRaces.size(), changed ? ", with changes from the menu" : "");
	}
}
