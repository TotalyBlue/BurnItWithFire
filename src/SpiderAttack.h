#pragma once

// The game's own spider attacks: start its leaping bite, and tell when an attack is playing.
namespace SpiderAttack
{
	bool Lunge(RE::Actor* a_actor);          // play the leaping bite; it hits 0.7 s later. False = can't now
	bool Lunging(RE::Actor* a_actor);        // the game is playing that attack on it
	bool Attacking(RE::Actor* a_actor);      // any melee attack
}
