#pragma once

namespace SpiderLegs
{
	void OnFrame(float a_delta);
	void Reset();
	bool Has(RE::FormID a_id);                   // may climb right now (known skeleton with IK legs, or body only)
	bool IsFrostbite(RE::FormID a_id);           // has the frostbite spider's bones, whatever its race is called
	float Size(RE::FormID a_id);                 // stance compared with the vanilla spider (replacers differ)
	bool RaceMatches(const RE::TESRace* a_race, const std::vector<std::string>& a_pats);  // part of editor ID or name
	void Post(RE::Actor* a_actor, int a_src);    // after the actor's animation graph update
	void ApplyMovement(bool a_on);               // omni movement: patched copies of the spider races' movement types
}
