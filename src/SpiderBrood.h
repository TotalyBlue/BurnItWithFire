#pragma once

// Young spiders around the grown ones: tiny, on foot, and dead after one hit.
namespace SpiderBrood
{
	void OnFrame(float a_delta);
	void Reset();
	bool IsYoung(RE::FormID a_id);
	void Listen();  // keeps track of them in the save (SKSE co-save)
}
