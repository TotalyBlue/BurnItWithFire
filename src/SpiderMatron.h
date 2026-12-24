#pragma once

// Giants stay off the walls (unless bGiantsClimb): now and then they back away from their target, facing it, and call a few
// young ones out from under them.
namespace SpiderMatron
{
	void OnFrame(float a_delta);
	void Reset();
	bool Busy(RE::FormID a_id);
}
