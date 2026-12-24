#pragma once

// Where the cobwebs are. They have no collision, so a spider can't stand on them, but it likes the rock beside them.
namespace SpiderWebs
{
	struct Web
	{
		RE::NiPoint3 at{};
		float        radius = 150.0f;
	};

	void  OnFrame(float a_delta);  // looks round the player now and then
	void  Reset();
	void  Set(std::vector<Web> a_webs);
	bool  Any();
	float Near(const RE::NiPoint3& a_p);  // 1 in the middle of one, 0 outside
	bool  Pick(const RE::NiPoint3& a_from, float a_range, float a_roll, RE::NiPoint3& a_at);  // one of those within range
}
