#pragma once

// The visible thread a spider lets itself down on.
namespace SpiderSilk
{
	bool Available();  // the model reached the game (some mod managers miss new files)
	void Show(RE::Actor* a_actor, const RE::NiPoint3& a_top, const RE::NiPoint3& a_bottom);  // every frame, from the ceiling to the spider
	void Hide(RE::FormID a_id);
	void Reset();
}
