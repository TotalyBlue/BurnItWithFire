#include "../src/SpiderAttack.h"
// Counts the leaping bites instead of playing them.
int g_lunges = 0;
namespace SpiderAttack
{
	bool Lunge(RE::Actor*) { ++g_lunges; return true; }
	bool Lunging(RE::Actor*) { return false; }
	bool Attacking(RE::Actor*) { return false; }
}
