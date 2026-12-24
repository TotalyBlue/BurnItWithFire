#pragma once

// The settings that the in-game menu (MCM) shows, and what its script calls.
namespace Settings
{
	void Register();  // the script's functions
	void Pause();     // the pause before an attack (bQuickAttacks)
	void Apply();     // read the settings again and put them to use
}
