// Burn It With Fire - frostbite spiders that lurk on ceilings and drop on the player.
// Fork of FluidMotionSpiders by tonycubed2, itself split out of "Fluid Motion: Pathfinding Overhaul"
// by megakuutti (GPL-3.0). Stands on its own; shares spiders with FluidMotionNPC if that is installed. Replaces FluidMotionSpiders.

#include "Config.h"
#include "Guard.h"
#include "Host.h"
#include "Settings.h"
#include "SpiderAmbush.h"
#include "SpiderBrood.h"
#include "SpiderClimb.h"
#include "SpiderFight.h"
#include "SpiderFlank.h"
#include "SpiderLegs.h"
#include "SpiderLurk.h"
#include "SpiderMatron.h"
#include "SpiderSilk.h"
#include "SpiderSqueeze.h"
#include "SpiderTemper.h"
#include "SpiderTrees.h"
#include "SpiderWebs.h"

namespace
{
	void OnFrame(float a_dt)
	{
		Guard::Enter("ambushing");
		SpiderAmbush::OnFrame(a_dt);
		Guard::Enter("raising young");
		SpiderBrood::OnFrame(a_dt);
		Guard::Enter("lurking");
		SpiderLurk::OnFrame(a_dt);
		Guard::Enter("hiding in trees");
		SpiderTrees::OnFrame(a_dt);
		Guard::Enter("fighting");
		SpiderFight::OnFrame(a_dt);
		Guard::Enter("calling young");
		SpiderMatron::OnFrame(a_dt);
		Guard::Enter("flanking");
		SpiderFlank::OnFrame(a_dt);
		Guard::Enter("squeezing");
		SpiderWebs::OnFrame(a_dt);
		SpiderSqueeze::OnFrame(a_dt);
		Guard::Enter("climbing");
		SpiderClimb::OnFrame(a_dt);
		Guard::Enter("legs");
		SpiderLegs::OnFrame(a_dt);
		Guard::Leave();
	}

	void OnPostGraph(RE::Actor* a_actor, int a_src)
	{
		Guard::PostScope in;
		SpiderLegs::Post(a_actor, a_src);
	}

	void Movement()
	{
		// Only rebuild the patched movement types when that is really wanted. (The menu does it when a speed changes.)
		static bool done = false;
		const auto& c = Config::Get().spider;
		if (!done && Host::Connected() && c.enabled && c.omni) {
			done = true;
			SpiderLegs::ApplyMovement(true);
		}
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kDataLoaded:
			Config::Load();
			if (REX::W32::GetModuleHandleW(L"FluidMotionSpiders.dll")) {
				logger::error("Burn It With Fire: FluidMotionSpiders is installed too. Burn It With Fire replaces it - disable one. Burn It With Fire stays inactive.");
				break;
			}
			if (REX::W32::GetModuleHandleW(L"SpiderPack.dll")) {
				logger::error("SpiderPack, the test version of this mod, is still installed. Remove it. Burn It With Fire stays inactive.");
				break;
			}
			if (Host::Connect(&OnFrame, &OnPostGraph)) {
				Guard::Start();
			}
			Movement();
			Settings::Pause();
			SpiderTemper::Apply();
			SpiderSilk::Available();  // says in the log if the thread's model is missing
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			Config::Load();
			SpiderAmbush::Reset();
			SpiderLurk::Reset();
			SpiderFight::Reset();
			SpiderFlank::Reset();
			SpiderSqueeze::Reset();
			SpiderTrees::Reset();
			SpiderBrood::Reset();
			SpiderMatron::Reset();
			SpiderWebs::Reset();
			SpiderSilk::Reset();
			SpiderClimb::Reset();
			SpiderLegs::Reset();
			Movement();
			Settings::Pause();
			SpiderTemper::Apply();
			break;
		case SKSE::MessagingInterface::kSaveGame:
			SpiderClimb::OnSave();
			SpiderSqueeze::OnSave();
			SpiderTrees::OnSave();
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	Guard::KeepOldLog();
	SKSE::Init(a_skse, { .logPattern = "[%H:%M:%S.%e] [%l] %v", .trampoline = true, .trampolineSize = 64 });

	const auto ver = a_skse->RuntimeVersion();
	logger::info("Burn It With Fire loaded, game runtime {}", ver.string());
	const bool checked = ver == SKSE::RUNTIME_SSE_1_5_97 || ver == SKSE::RUNTIME_SSE_1_6_1170 || ver == SKSE::RUNTIME_SSE_1_7_99 ||
	                     ver == SKSE::RUNTIME_SSE_1_7_104 || ver == SKSE::RUNTIME_VR_1_4_15;
	if (!checked) {
		logger::warn("Burn It With Fire was checked against 1.5.97, 1.6.1170, 1.7.99, 1.7.104 and VR 1.4.15");
	}

	SpiderBrood::Listen();
	Settings::Register();
	SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
	return true;
}
