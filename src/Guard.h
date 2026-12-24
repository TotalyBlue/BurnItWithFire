#pragma once

// Tells, after a freeze, whether the game was inside Burn It With Fire's code when it stopped.
namespace Guard
{
	void KeepOldLog();  // BurnItWithFire.log of the last session becomes BurnItWithFire.previous.log. Call before SKSE::Init.
	void Start();
	void Enter(const char* a_what);  // in the frame callback, before each part
	void Leave();

	struct PostScope  // in the per-actor callback, any thread
	{
		PostScope();
		~PostScope();
	};
}
