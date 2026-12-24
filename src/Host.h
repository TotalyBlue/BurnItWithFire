#pragma once

// What drives Burn It With Fire. With FluidMotionNPC installed the two share the same spiders through its public API; without it
// Burn It With Fire uses its own hooks.
namespace Host
{
	bool        Connect(void (*a_frame)(float), void (*a_post)(RE::Actor*, int));
	bool        Connected();
	bool        Alone();                // without FluidMotionNPC
	const char* Mode();                 // for the log and the menu
	bool Enabled();
	bool Traversing(RE::FormID a_id);  // FluidMotionNPC is jumping / routing / climbing this actor
	void Claim(RE::FormID a_id, float a_seconds);
	bool OnNavmesh(RE::Actor* a_actor, RE::Actor* a_target);
	void NoteDriven(RE::FormID a_id, float a_speed);
	void SetMaxTurn(RE::FormID a_id, float a_degPerSec, float a_seconds);
}
