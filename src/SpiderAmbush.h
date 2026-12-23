#pragma once

#include "SpiderClimb.h"
#include "SpiderPath.h"

// Spiders the game keeps asleep in holes in the ceiling. Instead of falling out they crawl out of the hole, over the
// ceiling and down a wall, and leap at the player from there.
namespace SpiderAmbush
{
	void OnFrame(float a_delta);
	void Reset();
	bool Busy(RE::FormID a_id);  // asleep in a hole, or just getting out of it

	struct Plan
	{
		SpiderClimb::Way              start;
		std::vector<SpiderClimb::Way> path;
		RE::NiPoint3                  landing{};
	};
	// Places on the walls of the hole to start from, nearest first.
	std::vector<SpiderClimb::Way> Starts(const Raycast::Caster& a_ray, const RE::NiPoint3& a_hole);
	SpiderPath::Query             Route(const Raycast::Caster& a_ray, const RE::NiPoint3& a_hole, const SpiderClimb::Way& a_start, float a_scale);
}
