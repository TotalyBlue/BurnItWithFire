#include "Host.h"
#include "OwnHooks.h"

#include "../include/FluidMotionNPC_API.h"

namespace Host
{
	namespace
	{
		FMNPC::API g_api;
		bool       g_shared = false, g_own = false;
	}

	bool Connect(void (*a_frame)(float), void (*a_post)(RE::Actor*, int))
	{
		if (Connected()) {
			return true;
		}
		if (g_api.Load()) {
			g_shared = g_api.RegisterFrame(a_frame) && g_api.RegisterPostGraph(a_post);
			if (g_shared) {
				logger::info("Host: together with FluidMotionNPC (API v{})", g_api.GetAPIVersion());
				return true;
			}
		}
		g_own = OwnHooks::Install(a_frame, a_post);
		if (g_own) {
			logger::info("Host: on its own");
		} else {
			logger::error("Host: could not hook the game - Burn It With Fire stays inactive");
		}
		return g_own;
	}

	bool        Alone() { return g_own; }
	bool        Connected() { return g_shared || g_own; }
	const char* Mode() { return g_shared ? "Active (FluidMotionNPC)" : g_own ? "Active (standalone)" : "Inactive, see log"; }
	bool        Enabled() { return Connected(); }
	bool        Traversing(RE::FormID a_id) { return g_shared && g_api.IsTraversing(a_id); }

	void Claim(RE::FormID a_id, float a_seconds)
	{
		if (g_shared) {
			g_api.Claim(a_id, a_seconds);
		}
	}

	bool OnNavmesh(RE::Actor* a_actor, RE::Actor* a_target) { return g_shared ? g_api.OnNavmesh(a_actor, a_target) : g_own && OwnHooks::OnNavmesh(a_actor, a_target); }

	void NoteDriven(RE::FormID a_id, float a_speed)
	{
		if (g_shared) {
			g_api.NoteDriven(a_id, a_speed);
		} else if (g_own) {
			OwnHooks::Driven(a_id, a_speed);
		}
	}

	void SetMaxTurn(RE::FormID a_id, float a_degPerSec, float a_seconds)
	{
		if (g_shared) {
			g_api.SetMaxTurnRate(a_id, a_degPerSec, a_seconds);
		}
	}
}
