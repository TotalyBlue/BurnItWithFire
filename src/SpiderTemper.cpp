#include "SpiderTemper.h"
#include "Config.h"
#include "SpiderLegs.h"

namespace SpiderTemper
{
	namespace
	{
		struct Saved
		{
			RE::CombatStyleGeneralData    general;
			RE::CombatStyleCloseRangeData close;
			RE::CombatStyleLongRangeData  longer;
		};
		std::unordered_map<RE::TESCombatStyle*, Saved> g_saved;
		bool                                           g_found = false;

		// Styles that only frostbite spiders use.
		void Find()
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!dh || g_found) {
				return;
			}
			g_found = true;
			// (Spawn lists use placeholder races, so a few users that don't look like spiders are fine.)
			std::unordered_map<RE::TESCombatStyle*, std::pair<int, int>> users;
			for (auto* npc : dh->GetFormArray<RE::TESNPC>()) {
				if (npc && npc->combatStyle) {
					auto& u = users[npc->combatStyle];
					(npc->race && SpiderLegs::RaceMatches(npc->race, { "Frostbite" }) ? u.first : u.second)++;
				}
			}
			for (auto& [s, u] : users) {
				if (u.first == 0) {
					continue;
				}
				const bool ours = u.first > u.second;
				logger::info("FIGHT combat style {:08X}: {} spiders, {} others - {}", s->GetFormID(), u.first, u.second, ours ? "made aggressive" : "left alone");
				if (ours) {
					g_saved[s] = { s->generalData, s->closeRangeData, s->longRangeData };
				}
			}
		}
	}

	void Apply()
	{
		Find();
		const auto& cfg = Config::Get().fight;
		const float k = cfg.enabled ? std::clamp(cfg.aggression, 0.0f, 1.0f) : 0.0f;
		const auto  to = [k](float a_from, float a_to) { return a_from + (a_to - a_from) * k; };
		for (auto& [s, o] : g_saved) {
			s->generalData = o.general;
			s->closeRangeData = o.close;
			s->longRangeData = o.longer;
			// Attack rather than defend, circle, back off or strafe.
			s->generalData.offensiveMult = to(o.general.offensiveMult, (std::max)(o.general.offensiveMult, 1.0f));
			s->generalData.groupOffensiveMult = to(o.general.groupOffensiveMult, (std::max)(o.general.groupOffensiveMult, 1.0f));
			s->generalData.defensiveMult = to(o.general.defensiveMult, 0.0f);
			s->generalData.avoidThreatChance = to(o.general.avoidThreatChance, 0.0f);
			s->closeRangeData.circleMult = to(o.close.circleMult, (std::min)(o.close.circleMult, 0.1f));
			s->closeRangeData.fallbackMult = to(o.close.fallbackMult, 0.0f);
			s->closeRangeData.stalkTimeMult = to(o.close.stalkTimeMult, 0.0f);
			s->longRangeData.strafeMult = to(o.longer.strafeMult, (std::min)(o.longer.strafeMult, 0.15f));
		}
		logger::info("FIGHT {} spider combat style(s), aggression {:.2f}", g_saved.size(), k);

		// Races that must not leap: the game does not pick its leaping bite for them either.
		static std::unordered_map<RE::BGSAttackData*, float> chances;
		for (auto& [d, chance] : chances) {
			d->data.attackChance = chance;
		}
		if (auto* dh = RE::TESDataHandler::GetSingleton(); dh && cfg.enabled) {
			for (auto* race : dh->GetFormArray<RE::TESRace>()) {
				if (!race || !race->attackDataMap || !SpiderLegs::RaceMatches(race, cfg.races) || !SpiderLegs::RaceMatches(race, cfg.noLeapRaces)) {
					continue;
				}
				auto&      map = race->attackDataMap->attackDataMap;
				const auto it = map.find("AttackStartLungeBite");
				if (it != map.end() && it->second) {
					chances.try_emplace(it->second.get(), it->second->data.attackChance);
					it->second->data.attackChance = 0.0f;
					logger::info("FIGHT {} never leaps", race->GetFormEditorID() ? race->GetFormEditorID() : "?");
				}
			}
		}
	}
}
