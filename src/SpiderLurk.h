#pragma once

#include "Raycast.h"

// Out of combat, a frostbite spider climbs to a ceiling spot, hangs there, creeps after the player, and
// drops when they walk under it.
namespace SpiderLurk
{
	struct Plan
	{
		RE::NiPoint3 spot{};     // on the ceiling
		RE::NiPoint3 via{};      // just inside the wall it climbs, at spider height
		RE::NiPoint3 top{};      // just inside the same wall, at the ceiling
		RE::NiPoint3 landing{};  // floor under the spot
		RE::NiPoint3 goal{};     // where it is creeping to
		float        height = 0;
		float        wall = 0;   // distance from the spot to that wall
	};

	// Looks for a flat piece of ceiling near a_feet with a clear route: floor -> wall -> ceiling.
	bool FindSpot(const Raycast::Caster& a_ray, const RE::NiPoint3& a_feet, float a_scale, const RE::NiPoint3& a_player,
		const std::vector<RE::NiPoint3>& a_taken, Plan& a_out);

	// Hanging at a_from: the next stretch of ceiling toward a_goal (a spot over the player's level, any height).
	// Only follows ceiling that is unbroken, about level, and has floor below. False if nothing gets it closer.
	bool FindCreep(const Raycast::Caster& a_ray, const RE::NiPoint3& a_from, float a_scale, const RE::NiPoint3& a_goal, float a_playerZ,
		const std::vector<RE::NiPoint3>& a_taken, RE::NiPoint3& a_spot, RE::NiPoint3& a_landing);

	void OnFrame(float a_delta);
	void Reset();
}
