#pragma once

// Big spiders do not fit into small tunnels and got stuck at the mouth. One that is stuck finds the way through itself,
// tucks itself in while it is tight, and is its full size again as soon as there is room.
namespace SpiderSqueeze
{
	void OnFrame(float a_delta);
	void Reset();
	void OnSave();               // full size in the save
	bool Busy(RE::FormID a_id);  // looking for a way, or on it
	bool Handles(RE::Actor* a_actor, float a_scale);  // getting unstuck is up to this for spiders of at least this size
}
