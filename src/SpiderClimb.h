#pragma once

#include "Raycast.h"

namespace SpiderClimb
{
	struct Pose
	{
		RE::NiPoint3 normal{ 0, 0, 1 };
		RE::NiPoint3 fwd{ 0, 1, 0 };
		RE::NiPoint3 anchor{};
		float        offset = 0;
	};

	void OnFrame(float a_delta);
	void Reset();
	bool Enabled();
	bool Active(RE::FormID a_id);
	bool Get(RE::FormID a_id, Pose& a_out);

	enum class Perch
	{
		kNone,     // not crawling
		kMoving,   // on its way up
		kHolding,  // hanging at the spot
	};

	// Crawl to a_goal (a point on a ceiling) by walking into the wall at a_via, up to a_top, then across, and hang there until
	// Drop().
	// a_landing is the floor under the spot: where the spider is put for saves and if it unloads while hanging.
	bool  PerchAt(RE::Actor* a_actor, const RE::NiPoint3& a_goal, const RE::NiPoint3& a_via, const RE::NiPoint3& a_top, const RE::NiPoint3& a_landing);
	Perch PerchState(RE::FormID a_id);
	void  Drop(RE::FormID a_id);  // let go of the wall or ceiling and fall (no fall damage)
	void  OnSave();
	bool  CameFrom(RE::FormID a_id, const RE::NiPoint3& a_n, float a_within);  // crawled on a surface facing a_n just now
	bool  Crawlable(const Raycast::Hit& a_hit);  // static surface a spider may crawl on (not trees, cages, actors)

	bool GoTo(RE::Actor* a_actor, const RE::NiPoint3& a_goal, bool a_hold);
	bool Pursue(RE::Actor* a_actor, RE::Actor* a_target);
	void Stop(RE::FormID a_id);
}
