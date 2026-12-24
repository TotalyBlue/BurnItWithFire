#include "SpiderAmbush.h"
#include "AnimMath.h"
#include "Config.h"
#include "Host.h"
#include "SpiderFight.h"
#include "SpiderLegs.h"

namespace SpiderAmbush
{
	using namespace AnimMath;

	namespace
	{
		constexpr RE::FormID kHole = 0x00042D31;       // FrostSpiderAmbush01
		constexpr RE::FormID kIntroSpider = 0x00109C1D;  // the ones in Helgen keep: part of the opening, left as they are

		enum class Stage
		{
			kAsleep,
			kWaking,  // held in place while the game lets go of it
		};

		struct Sleeper
		{
			RE::ActorHandle  handle;
			RE::FormID       id = 0;
			Stage            stage = Stage::kAsleep;
			V3               hole{}, from{};
			std::vector<SpiderClimb::Way> starts;
			std::size_t      tried = 0;
			bool             looked = false;
			std::unique_ptr<SpiderPath::Search> search;
			Plan             plan;
			float            t = 0;
		};
		std::vector<Sleeper> g_s;
		float                g_time = 0, g_scanT = -99.0f;

		bool Log() { return Config::Get().ambush.log; }
		float ScaleOf(RE::Actor* a)
		{
			const auto* root = a->Get3D(false);
			return root && root->world.scale > 0.05f ? root->world.scale : 1.0f;
		}
		bool Asleep(RE::Actor* a)
		{
			const auto* st = a->AsActorState();
			return st && st->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping;
		}

		void Scan()
		{
			auto* lists = RE::ProcessLists::GetSingleton();
			if (!lists) {
				return;
			}
			for (auto& h : lists->highActorHandles) {
				auto  ptr = h.get();
				auto* a = ptr.get();
				if (!a || a->IsDead() || !a->Is3DLoaded() || !Asleep(a) || std::ranges::find(g_s, a->GetFormID(), &Sleeper::id) != g_s.end() ||
					!SpiderLegs::RaceMatches(a->GetRace(), Config::Get().fight.races)) {
					continue;
				}
				const auto* npc = a->GetActorBase();
				const auto  seat = a->GetOccupiedFurniture().get();
				const auto* base = seat ? seat->GetBaseObject() : nullptr;
				if (!base || base->GetFormID() != kHole || (npc && npc->GetFormID() == kIntroSpider)) {
					continue;
				}
				Sleeper s;
				s.handle = a->GetHandle();
				s.id = a->GetFormID();
				s.hole = seat->GetPosition();
				if (Log()) {
					const V3 d = a->GetPosition() - s.hole;
					logger::info("AMBUSH {:08X} '{}' sleeps in a hole at ({:.0f},{:.0f},{:.0f}), itself ({:.0f},{:.0f},{:.0f}) from it", s.id, a->GetName(), s.hole.x, s.hole.y, s.hole.z, d.x,
						d.y, d.z);
				}
				g_s.push_back(std::move(s));
			}
		}

		// Work out the way down while it sleeps, a few rays per frame.
		void Prepare(Sleeper& s, RE::Actor* a)
		{
			Raycast::Caster r;
			if (!s.plan.path.empty() || !r.Init(a)) {
				return;
			}
			if (!s.looked) {
				s.looked = true;
				s.starts = Starts(r, s.hole);
			}
			if (!s.search) {
				if (s.tried >= s.starts.size() || s.tried >= 4) {
					if (s.tried < 99 && Log()) {
						logger::info("AMBUSH {:08X} no way to crawl out ({} places tried): will fall as usual", s.id, s.tried);
					}
					s.tried = 99;
					return;
				}
				s.search = std::make_unique<SpiderPath::Search>(Route(r, s.hole, s.starts[s.tried], ScaleOf(a)));
			}
			if (!s.search->Run(r, 150)) {
				return;
			}
			if (s.search->Found()) {
				s.plan = { s.starts[s.tried], s.search->Path(), s.search->landing };
				if (Log()) {
					logger::info("AMBUSH {:08X} way out found: {:.0f} to crawl, ends {:.0f} above the floor ({} rays)", s.id, s.search->Best().len, s.search->Best().p.z - s.plan.landing.z,
						s.search->Rays());
				}
			}
			s.search.reset();
			++s.tried;
		}

		void Hold(RE::Actor* a, const V3& a_at)
		{
			a->SetPosition(a_at, true);
			if (auto* cc = a->GetCharController()) {
				cc->SetLinearVelocityImpl(RE::hkVector4(0, 0, 0, 0));
				cc->fallStartHeight = a_at.z;
				cc->fallTime = 0.0f;
			}
		}

		bool Update(Sleeper& s, float dt)
		{
			auto  ptr = s.handle.get();
			auto* a = ptr.get();
			if (!a || a->IsDead() || !a->Is3DLoaded() || a->IsInKillMove()) {
				return false;
			}
			if (s.stage == Stage::kAsleep) {
				if (Asleep(a)) {
					Prepare(s, a);
					return true;
				}
				if (s.plan.path.empty() || (a->GetPosition() - s.hole).Length() > 500.0f) {
					return false;  // it falls out, as in the game
				}
				// Out of the bed at once, and straight from the sleeping pose to the normal one: no falling animation.
				a->StopInteractingQuick(true);
				const bool ok = a->NotifyAnimationGraph("idleLeanExitEnd");
				s.from = a->GetPosition();
				s.stage = Stage::kWaking;
				s.t = 0.0f;
				if (Log()) {
					logger::info("AMBUSH {:08X} '{}' wakes up (pose reset {})", s.id, a->GetName(), ok ? "ok" : "refused");
				}
			}
			s.t += dt;
			Host::Claim(s.id, 0.5f);
			const auto* st = a->AsActorState();
			const bool  up = st && st->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal, legs = SpiderLegs::Has(s.id);
			Hold(a, s.from + (s.plan.start.p - s.from) * Smooth(s.t, 0.0f, 0.3f));
			if (s.t < 0.3f || ((!up || !legs) && s.t < 2.0f)) {
				return true;
			}
			// Giants come out no faster than they run the walls.
			const auto& fight = Config::Get().fight;
			const float own = Config::Get().ambush.speed, speed = SpiderLegs::RaceMatches(a->GetRace(), fight.rushRaces) ? (std::min)(own, fight.rushSpeed) : own;
			if (!up || !legs || !SpiderClimb::Emerge(a, s.plan.start, s.plan.path, s.plan.landing, speed)) {
				if (Log()) {
					logger::info("AMBUSH {:08X} can't crawl (awake {}, legs {}): falls", s.id, up, legs);
				}
				SpiderClimb::SoftFall(s.id);
				return false;
			}
			SpiderClimb::Weave(s.id, 15.0f);
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (player && !a->IsInCombat() && !player->IsDead() && a->IsHostileToActor(player)) {
				a->StartCombat(player);
			}
			SpiderFight::Adopt(a);
			if (Log()) {
				logger::info("AMBUSH {:08X} '{}' crawls out", s.id, a->GetName());
			}
			return false;
		}
	}

	std::vector<SpiderClimb::Way> Starts(const Raycast::Caster& r, const V3& a_hole)
	{
		std::vector<std::pair<float, SpiderClimb::Way>> found;
		for (const float dz : { 0.0f, -70.0f, -150.0f }) {
			const V3 eye = a_hole + V3{ 0, 0, dz };
			for (int k = 0; k < 8; ++k) {
				const float  ang = static_cast<float>(k) * kPi / 4.0f;
				const V3     dir{ std::sin(ang), std::cos(ang), 0.0f };
				Raycast::Hit h;
				if (!r.CastSolid(eye, eye + dir * 420.0f, h) || !SpiderClimb::Crawlable(h) || std::fabs(h.normal.z) > 0.6f || h.normal.Dot(dir) > -0.2f) {
					continue;
				}
				found.push_back({ (h.point - a_hole).Length(), { h.point, Norm(h.normal, dir * -1.0f) } });
			}
		}
		std::ranges::sort(found, {}, [](const auto& f) { return f.first; });
		std::vector<SpiderClimb::Way> out;
		for (const auto& [d, w] : found) {
			// Different sides, not four times the same rock.
			if (std::ranges::all_of(out, [&](const auto& o) { return o.n.Dot(w.n) < 0.8f; })) {
				out.push_back(w);
			}
		}
		return out;
	}

	SpiderPath::Query Route(const Raycast::Caster& r, const V3& a_hole, const SpiderClimb::Way& a_start, float a_scale)
	{
		// All of these holes are about 1150 above the floor they were made for.
		float        floor = a_hole.z - 1150.0f;
		Raycast::Hit h;
		if (r.CastSolid(a_hole - V3{ 0, 0, 300.0f }, a_hole - V3{ 0, 0, 2000.0f }, h) && a_hole.z - h.point.z > 600.0f) {
			floor = h.point.z;
		}
		const float       sc = a_scale, want = floor + 130.0f + 40.0f * sc;
		const V3          hole = a_hole;
		SpiderPath::Query q;
		q.start = a_start.p;
		q.n = a_start.n;
		q.scale = sc;
		q.maxLength = 4200.0f;
		q.maxNodes = 1800;
		q.good = 80.0f;
		q.allow = [=](const V3& p) { return p.z < hole.z + 200.0f; };
		q.toward = [=](const SpiderPath::Node& n) { return 1.1f * (std::max)(0.0f, n.p.z - want); };
		q.score = [=](const SpiderPath::Node& n) {
			const float up = n.p.z - floor;
			// Down a wall, low enough to jump from.
			if (n.n.z > 0.45f || up < 70.0f || up > 480.0f) {
				return 1e9f;
			}
			return std::fabs(n.p.z - want);
		};
		q.valid = [=](const Raycast::Caster& ray, const SpiderPath::Node& n, V3& land) { return SpiderPath::Roomy(ray, n, (std::min)(sc, 1.2f), land); };
		return q;
	}

	void OnFrame(float a_delta)
	{
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		g_time += a_delta;
		if (!Config::Get().ambush.enabled || !Config::Get().fight.enabled || !SpiderClimb::Enabled()) {
			g_s.clear();
			return;
		}
		if (g_time - g_scanT > 0.5f) {
			g_scanT = g_time;
			Scan();
		}
		std::erase_if(g_s, [&](Sleeper& s) { return !Update(s, a_delta); });
	}

	void Reset() { g_s.clear(); }

	bool Busy(RE::FormID a_id) { return std::ranges::find(g_s, a_id, &Sleeper::id) != g_s.end(); }
}
