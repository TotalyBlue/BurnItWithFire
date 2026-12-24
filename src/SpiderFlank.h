#pragma once

// When the spiders outnumber the player, one of them goes round behind over the walls or the ceiling. It sets off and
// climbs where the player can see it, and never passes behind anything that would hide it. It comes down a wall and steps
// off; it never drops from the ceiling.
namespace SpiderFlank
{
	void OnFrame(float a_delta);
	void Reset();
	bool Busy(RE::FormID a_id);   // chosen, or on its way
	bool Going(RE::FormID a_id);  // on its way
}
