#pragma once

// Combat. Giant spiders rush over walls and ceilings on a winding line and drop next to their target; the others are
// quicker to join in and to press the attack.
namespace SpiderFight
{
	void OnFrame(float a_delta);
	void Reset();
	void Hush(RE::FormID a_id, float a_seconds);  // no leaping bite for this long
	void Adopt(RE::Actor* a_actor);  // it is on a wall already, on its way to its target: leap at it when close
}
