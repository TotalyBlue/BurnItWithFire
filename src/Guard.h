#pragma once

// Tells, after a freeze, whether the game was inside SpiderPack's code when it stopped.
namespace Guard
{
	void KeepOldLog();  // SpiderPack.log of the last session becomes SpiderPack.previous.log. Call before SKSE::Init.
	void Start();
	void Enter(const char* a_what);  // in the frame callback, before each part
	void Leave();

	struct PostScope  // in the per-actor callback, any thread
	{
		PostScope();
		~PostScope();
	};
}
