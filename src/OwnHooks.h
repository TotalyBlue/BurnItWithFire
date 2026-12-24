#pragma once

// The three things Burn It With Fire needs from the game: a call every frame, a call after an actor's animation has been worked
// out, and whether an actor's path reaches its target. Used when FluidMotionNPC is not there to provide them.
// From FluidMotionNPC by tonycubed2 (GPL-3.0), itself from Fluid Motion: Pathfinding Overhaul by megakuutti.
namespace OwnHooks
{
	bool Install(void (*a_frame)(float), void (*a_post)(RE::Actor*, int));
	void Driven(RE::FormID a_id, float a_speed);  // moved by hand at this speed: its animation keeps up
	bool OnNavmesh(RE::Actor* a_actor, RE::Actor* a_target);
}
