#pragma once

namespace SpiderLegs
{
	void OnFrame(float a_delta);
	void Reset();
	bool RaceMatches(const RE::TESRace* a_race, const std::vector<std::string>& a_pats);  // part of editor ID or name
	bool Has(RE::FormID a_id);                   // has IK legs right now (rig found, skeleton fits, feature on)
	void Post(RE::Actor* a_actor, int a_src);    // after the actor's animation graph update
	void ApplyMovement(bool a_on);               // omni movement: patched copies of the spider races' movement types
}
