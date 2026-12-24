#include "Guard.h"

namespace Guard
{
	namespace
	{
		std::atomic<const char*>   g_in{ nullptr };
		std::atomic<std::uint32_t> g_frames{ 0 };
		std::atomic<int>           g_posts{ 0 };

		void Watch()
		{
			std::uint32_t last = 0;
			int           still = 0;
			while (true) {
				std::this_thread::sleep_for(1s);
				const auto now = g_frames.load();
				if (now != last) {
					if (still >= 8) {
						logger::info("GUARD frames again after {} s", still);
					}
					last = now;
					still = 0;
				} else if (now && ++still == 8) {
					const char* in = g_in.load();
					const int   posts = g_posts.load();
					if (in || posts) {
						logger::warn("GUARD no frames for 8 s, stopped INSIDE Burn It With Fire: {}, {} leg update(s) running", in ? in : "not in the frame code", posts);
					} else {
						logger::info("GUARD no frames for 8 s, Burn It With Fire is not running anything (loading, a menu, or something else froze)");
					}
				}
			}
		}
	}

	void KeepOldLog()
	{
		std::error_code ec;
		if (const auto dir = SKSE::log::log_directory()) {
			std::filesystem::copy_file(*dir / "BurnItWithFire.log", *dir / "BurnItWithFire.previous.log", std::filesystem::copy_options::overwrite_existing, ec);
		}
	}

	void Start()
	{
		static std::once_flag once;
		std::call_once(once, [] { std::thread(Watch).detach(); });
	}

	void Enter(const char* a_what) { g_in.store(a_what); }

	void Leave()
	{
		g_in.store(nullptr);
		g_frames.fetch_add(1);
	}

	PostScope::PostScope() { g_posts.fetch_add(1); }
	PostScope::~PostScope() { g_posts.fetch_sub(1); }
}
