#include "OwnHooks.h"
#include "PathProbe.h"

#ifndef EXCEPTION_EXECUTE_HANDLER
#	define EXCEPTION_EXECUTE_HANDLER 1
#endif

namespace OwnHooks
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		void (*g_frame)(float) = nullptr;
		void (*g_post)(RE::Actor*, int) = nullptr;

		// Spiders on walls are moved by hand; the game thinks they stand still. Tell their animation how fast they really go.
		std::mutex                                                          g_drivenLock;
		std::unordered_map<RE::FormID, std::pair<float, Clock::time_point>> g_driven;

		bool Id(RE::Actor* a_actor, RE::FormID& a_id)
		{
			if (reinterpret_cast<std::uintptr_t>(a_actor) < 0x10000) {
				return false;
			}
			__try {
				a_id = a_actor->GetFormID();
				return a_id != 0;
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				return false;
			}
		}

		struct SpeedChannel
		{
			static void thunk(void* a_this, bool a_arg)
			{
				func(a_this, a_arg);
				RE::FormID id = 0;
				if (!Id(*reinterpret_cast<RE::Actor**>(static_cast<char*>(a_this) + 0x28), id)) {
					return;
				}
				std::scoped_lock l(g_drivenLock);
				if (const auto it = g_driven.find(id); it != g_driven.end()) {
					if (Clock::now() - it->second.second < 100ms) {
						*reinterpret_cast<float*>(static_cast<char*>(a_this) + 0x18) = it->second.first;
					} else {
						g_driven.erase(it);
					}
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// Which spiders follow which path, ten times a second.
		void Paths(float a_dt)
		{
			static float wait = 0.0f;
			if ((wait -= a_dt) > 0.0f) {
				return;
			}
			wait = 0.1f;
			auto* lists = RE::ProcessLists::GetSingleton();
			if (!lists) {
				return;
			}
			std::vector<RE::NiPointer<RE::Actor>> keep;
			std::vector<RE::Actor*>               actors;
			for (auto& h : lists->highActorHandles) {
				if (auto p = h.get(); p && !p->IsPlayerRef()) {
					actors.push_back(p.get());
					keep.push_back(std::move(p));
				}
			}
			PathProbe::Refresh(actors);
		}

		struct PlayerUpdate
		{
			static void thunk(RE::PlayerCharacter* a_this, float a_delta)
			{
				func(a_this, a_delta);

				// Real time since the last call, but no more than the game's own frame time (slow time). If this ever runs more
				// than once a frame, the calls share the frame's time.
				static Clock::time_point last = Clock::now();
				const auto               now = Clock::now();
				const float              wall = std::chrono::duration<float>(now - last).count();
				last = now;
				float       dt = (std::min)(wall, RE::GetSecondsSinceLastFrame());
				const auto* ui = RE::UI::GetSingleton();
				auto*       main = RE::Main::GetSingleton();
				if ((ui && const_cast<RE::UI*>(ui)->GameIsPaused()) || (main && main->GetRuntimeData().freezeTime) || !(dt > 0.0f)) {
					dt = 0.0f;
				}
				Paths(dt);
				g_frame(dt);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// Animation worked out on the main thread.
		struct UpdateAnim
		{
			static void thunk(RE::Actor* a_this, float a_dt)
			{
				func(a_this, a_dt);
				g_post(a_this, 1);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// The same for most NPCs, as a job on a worker thread.
		using JobFn = void (*)(std::uint32_t);
		JobFn g_job = nullptr;

		void Job(std::uint32_t a_handle)
		{
			RE::ActorHandle h;
			std::memcpy(&h, &a_handle, sizeof(a_handle));
			const auto hold = h.get();
			g_job(a_handle);
			if (hold && !hold->IsPlayerRef()) {
				g_post(hold.get(), 0);
			}
		}

		bool InstallJob()
		{
			// Where the game queues one animation job per NPC: "lea rdx, [job]".
			std::uintptr_t site = 0, orig = 0;
			if (REL::Module::IsVR()) {
				site = REL::Offset{ 0x702c70 }.address() + 0x156;
				orig = REL::Offset{ 0x7087b0 }.address();
			} else if (REL::Module::IsSE()) {
				site = REL::ID{ 40357 }.address() + 0x152;
				orig = REL::ID{ 40436 }.address();
			} else {
				site = REL::ID{ 41370 }.address() + 0x13E;
				orig = REL::ID{ 41453 }.address();
			}
			const auto* p = reinterpret_cast<const std::uint8_t*>(site);
			if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15) {
				logger::error("Hooks: the animation job is not where it should be (unknown game version)");
				return false;
			}
			const auto now = site + 7 + *reinterpret_cast<const std::int32_t*>(p + 3);
			if (now != orig) {
				logger::info("Hooks: another mod already watches the animation job, going through it");
			}
			auto* stub = static_cast<std::uint8_t*>(SKSE::GetTrampoline().allocate(16));
			stub[0] = 0xFF;
			stub[1] = 0x25;
			*reinterpret_cast<std::int32_t*>(stub + 2) = 0;
			*reinterpret_cast<std::uintptr_t*>(stub + 6) = reinterpret_cast<std::uintptr_t>(&Job);
			const auto delta = reinterpret_cast<std::intptr_t>(stub) - static_cast<std::intptr_t>(site + 7);
			if (delta > INT32_MAX || delta < INT32_MIN) {
				logger::error("Hooks: animation job out of reach");
				return false;
			}
			g_job = reinterpret_cast<JobFn>(now);
			REL::safe_write(site + 3, static_cast<std::int32_t>(delta));
			return true;
		}
	}

	bool Install(void (*a_frame)(float), void (*a_post)(RE::Actor*, int))
	{
		if (g_frame) {
			return true;
		}
		g_frame = a_frame;
		g_post = a_post;
		if (!InstallJob()) {
			g_frame = nullptr;
			return false;
		}
		REL::Relocation<std::uintptr_t> chr{ RE::VTABLE_Character[0] };
		UpdateAnim::func = chr.write_vfunc(0x7D, UpdateAnim::thunk);
		REL::Relocation<std::uintptr_t> spd{ RE::VTABLE_BSTAnimationGraphDataChannel_Actor_float_ActorSpeedChannel_[0] };
		SpeedChannel::func = spd.write_vfunc(1, SpeedChannel::thunk);
		PathProbe::Install();
		// Actor::Update is slot 0xAD on SE/AE and 0xAF on VR.
		REL::Relocation<std::uintptr_t> plr{ RE::VTABLE_PlayerCharacter[0] };
		PlayerUpdate::func = plr.write_vfunc(REL::Module::IsVR() ? 0xAF : 0xAD, PlayerUpdate::thunk);
		logger::info("Hooks: installed (frame, animation, speed, paths)");
		return true;
	}

	void Driven(RE::FormID a_id, float a_speed)
	{
		std::scoped_lock l(g_drivenLock);
		g_driven[a_id] = { a_speed, Clock::now() };
	}

	bool OnNavmesh(RE::Actor* a_actor, RE::Actor* a_target)
	{
		static PathProbe::PathGeometry geo;
		const auto pr = a_actor && a_target ? PathProbe::GetPathRef(a_actor) : std::nullopt;
		if (!pr || !pr->path || !(pr->state == 3 || pr->state == 4 || pr->state == 0xd) || !PathProbe::ReadPath(pr->path, geo) || geo.total != geo.count || geo.count < 2) {
			return false;
		}
		const auto d = geo.nodes[geo.count - 1].pos - a_target->GetPosition();
		return std::hypot(d.x, d.y) <= 150.0f && std::fabs(d.z) <= 120.0f;
	}
}
