#include "SpiderAttack.h"

namespace SpiderAttack
{
	namespace
	{
		constexpr const char* kLunge = "AttackStartLungeBite";

		RE::HighProcessData* High(RE::Actor* a)
		{
			auto* process = a ? a->GetActorRuntimeData().currentProcess : nullptr;
			return process ? process->high : nullptr;
		}
	}

	bool Attacking(RE::Actor* a)
	{
		const auto* st = a ? a->AsActorState() : nullptr;
		const auto  now = st ? st->GetAttackState() : RE::ATTACK_STATE_ENUM::kNone;
		return now >= RE::ATTACK_STATE_ENUM::kDraw && now <= RE::ATTACK_STATE_ENUM::kFollowThrough;
	}

	bool Lunging(RE::Actor* a)
	{
		const auto* high = High(a);
		return high && high->attackData && Attacking(a) && high->attackData->event == kLunge;
	}

	bool Lunge(RE::Actor* a)
	{
		auto*       high = High(a);
		const auto* race = a ? a->GetRace() : nullptr;
		if (!high || !race || !race->attackDataMap || Attacking(a)) {
			return false;
		}
		// The game works out damage, stagger and poison from the attack that is set here.
		auto&      map = race->attackDataMap->attackDataMap;
		const auto it = map.find(kLunge);
		if (it == map.end() || !it->second) {
			return false;
		}
		const auto was = high->attackData;
		high->attackData = it->second;
		if (!a->NotifyAnimationGraph(kLunge)) {
			high->attackData = was;
			return false;
		}
		return true;
	}
}
