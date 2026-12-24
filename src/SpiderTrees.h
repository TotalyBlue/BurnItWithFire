#pragma once

#include "Raycast.h"
#include "SpiderClimb.h"

// Outdoors the smaller frostbite spiders are smaller still, and hide up in the trees: on the trunk among the branches,
// head down. One that has noticed the player keeps the trunk between them, and leaps when they come close.
namespace SpiderTrees
{
	struct Tree
	{
		RE::FormID   id = 0;
		RE::NiPoint3 base{};         // where the trunk's middle line meets the ground
		RE::NiPoint3 up{ 0, 0, 1 };  // along the trunk
		float        radius = 0;
		float        top = 0;        // how far up it can be climbed
	};

	// Finds the trunk of a tree with rays. False if there is none that a spider could hold on to.
	bool Measure(const Raycast::Caster& a_ray, RE::TESObjectREFR* a_ref, Tree& a_out);
	// A point on the bark, a_turn around the trunk (0 = north) and a_high above the ground.
	SpiderClimb::Way Bark(const Tree& a_tree, float a_turn, float a_high);

	void OnFrame(float a_delta);
	void Reset();
	void OnSave();               // full size in the save
	bool Busy(RE::FormID a_id);  // in a tree, or on its way there
}
