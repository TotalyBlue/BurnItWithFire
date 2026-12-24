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
		bool         air = false;  // hanging on a thread: nothing to put its feet on
		bool         busy = false; // climbing it
		float        trunk = 0;    // on a tree trunk this thick (radius): the feet go round it
		RE::NiPoint3 trunkAt{}, trunkUp{ 0, 0, 1 };  // where its middle line meets the ground, and which way it goes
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
	// A point on the way and the direction its surface faces.
	struct Way
	{
		RE::NiPoint3 p{}, n{ 0, 0, 1 };
	};

	// Follow a path found by SpiderPath, from the floor, and hang at its end.
	bool  PerchPath(RE::Actor* a_actor, std::vector<Way> a_path, const RE::NiPoint3& a_landing, float a_speed);
	// A hanging spider crawls on along a path, at a_speed, and hangs at its end (or wherever it gets stopped).
	void  Creep(RE::FormID a_id, std::vector<Way> a_path, const RE::NiPoint3& a_landing, float a_speed);
	void  Weave(RE::FormID a_id, float a_deg);  // swing this far left and right of the path it is on, until it ends
	void  Backwards(RE::FormID a_id, bool a_on);  // on its path: goes tail first
	bool  Creeping(RE::FormID a_id);
	bool  PathEnd(RE::FormID a_id, Way& a_end, float& a_left);  // where its present path ends, and how far that is
	bool  Extend(RE::FormID a_id, const std::vector<Way>& a_path, const RE::NiPoint3& a_landing);  // carry on from there
	float Crawled(RE::FormID a_id);                             // how far along its present path
	void  Leap(RE::FormID a_id, const RE::NiPoint3& a_to, bool a_bite = true);  // jump off the wall and land there, on its feet
	void  Pause(RE::FormID a_id, bool a_on);                    // stop on its path, or go on
	// From the ceiling: let itself down a_depth on a thread, hang there for a while, climb back up.
	bool  Dangle(RE::FormID a_id, float a_depth, float a_seconds);
	void  Reel(RE::FormID a_id);    // back up now, and quickly
	bool  OnSilk(RE::FormID a_id);
	bool  Leaping(RE::FormID a_id);
	// From the floor: play the game's leaping bite and fly to a_to while it does.
	bool  Pounce(RE::Actor* a_actor, const RE::NiPoint3& a_to, float a_hop);
	bool  Pouncing(RE::FormID a_id);
	// Start on a wall (out of a hole in the ceiling) and follow a path from there.
	bool  Emerge(RE::Actor* a_actor, const Way& a_start, std::vector<Way> a_path, const RE::NiPoint3& a_landing, float a_speed);
	void  Trunk(RE::FormID a_id, const RE::NiPoint3& a_base, const RE::NiPoint3& a_up, float a_radius);  // its path goes up a tree trunk
	void  SoftFall(RE::FormID a_id);  // no fall damage for a moment
	void  LookAt(RE::FormID a_id, const RE::NiPoint3& a_at);  // a hanging spider turns to face this while it waits
	void  Drop(RE::FormID a_id);  // let go of the wall or ceiling and fall (no fall damage)
	void  OnSave();
	bool  Crawlable(const Raycast::Hit& a_hit);  // static surface a spider may crawl on (not trees, cages, actors)

	bool GoTo(RE::Actor* a_actor, const RE::NiPoint3& a_goal, bool a_hold);
	bool Pursue(RE::Actor* a_actor, RE::Actor* a_target);
	void Stop(RE::FormID a_id);
}
