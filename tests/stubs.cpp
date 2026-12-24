#include "../src/SpiderAttack.h"
// Counts the leaping bites instead of playing them.
int g_lunges = 0;
namespace SpiderAttack
{
	bool Lunge(RE::Actor*) { ++g_lunges; return true; }
	bool Lunging(RE::Actor*) { return false; }
	bool Attacking(RE::Actor*) { return false; }
}
#include "../src/SpiderSilk.h"
int g_threads = 0; RE::NiPoint3 g_top, g_bottom;
namespace SpiderSilk
{
	bool g_ok = true;
	bool Available() { return g_ok; }
	void Show(RE::Actor*, const RE::NiPoint3& a, const RE::NiPoint3& b) { g_threads = 1; g_top = a; g_bottom = b; }
	void Hide(RE::FormID) { g_threads = 0; }
	void Reset() {}
}
