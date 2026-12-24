#pragma once

// Young spiders around the grown ones: tiny, on foot, and dead after one hit.
namespace SpiderBrood
{
	void OnFrame(float a_delta);
	void Reset();
	bool IsYoung(RE::FormID a_id);
	int  Alive();
	bool IsGuest(RE::FormID a_id);  // a grown one that was put in a tree near Falkreath
	int  CalledBy(RE::FormID a_giant);  // of those, how many she called
	bool Call(RE::Actor* a_giant, const RE::NiPoint3& a_at, RE::Actor* a_target);  // one comes out from under her
	void Listen();  // keeps track of them in the save (SKSE co-save)
}
