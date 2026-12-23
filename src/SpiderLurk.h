#pragma once

#include "Raycast.h"

// Out of combat, a frostbite spider climbs to a ceiling spot, hangs there, and drops when the player walks under it.
namespace SpiderLurk
{
	struct Plan
	{
		RE::NiPoint3 spot{};     // on the ceiling
		RE::NiPoint3 via{};      // just inside the wall it climbs, at spider height
		RE::NiPoint3 top{};      // just inside the same wall, at the ceiling
		RE::NiPoint3 landing{};  // floor under the spot
		float        height = 0;
		float        wall = 0;   // distance from the spot to that wall
	};

	// a_size: stance compared with the vanilla spider.
	// Looks for a flat piece of ceiling near a_feet with a clear route: floor -> wall -> ceiling.
	bool FindSpot(const Raycast::Caster& a_ray, const RE::NiPoint3& a_feet, float a_scale, float a_size,
		const RE::NiPoint3& a_player, const std::vector<RE::NiPoint3>& a_taken, Plan& a_out);

	void OnFrame(float a_delta);
	void Reset();
}
