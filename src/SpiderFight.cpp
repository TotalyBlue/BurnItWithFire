#include "SpiderFight.h"
#include "AnimMath.h"
#include "Config.h"
#include "SpiderClimb.h"
#include "SpiderLegs.h"
#include "SpiderPath.h"

namespace SpiderFight
{
	using namespace AnimMath;

	namespace
	{
		constexpr int kMaxLogs = 600;

		struct Rusher
		{
			RE::ActorHandle handle;
			RE::FormID      id = 0;
			bool            up = false;      // on its way over the walls
			bool            hanging = false; // got to the end of a stretch at least once
			float           wait = 1.0f;     // on the ground: until the next rush
			float           upT = 0;
			float           hp = -1.0f, hpMax = 1.0f;
			float           seen = 0;
			std::unique_ptr<SpiderPath::Search> search;
		};
		std::vector<Rusher> g_r;
		float               g_time = 0, g_scanT = -99.0f;
		int                 g_logs = 0;

		bool  Log() { return Config::Get().fight.log && g_logs++ < kMaxLogs; }
		float Roll() { return static_cast<float>(std::rand() % 10000) * 0.0001f; }
		float Health(RE::Actor* a) { return a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth); }
		float ScaleOf(RE::Actor* a)
		{
			const auto* root = a->Get3D(false);
			return root && root->world.scale > 0.05f ? root->world.scale : 1.0f;
		}
		RE::Actor* TargetOf(RE::Actor* a)
		{
			auto* t = a->IsInCombat() ? a->GetActorRuntimeData().currentCombatTarget.get().get() : nullptr;
			return t && !t->IsDead() && t->Is3DLoaded() ? t : nullptr;
		}
		bool Clear(const Raycast::Caster& r, const V3& a_from, const V3& a_to)
		{
			Raycast::Hit h;
			return !r.CastSolid(a_from, a_to, h) || Raycast::IsActorRef(h.ref);
		}
		float Side(const V3& a, const V3& b) { return std::hypot(a.x - b.x, a.y - b.y); }

		void Rest(Rusher& s, float a_wait)
		{
			s.up = s.hanging = false;
			s.search.reset();
			s.wait = a_wait * (0.7f + 0.6f * Roll());
		}

		// A way over walls and ceilings that ends close to the target, never the same way twice.
		void StartSearch(Rusher& s, RE::Actor* a, RE::Actor* a_target, const Raycast::Caster& r)
		{
			const auto&       cfg = Config::Get().fight;
			const float       sc = ScaleOf(a);
			SpiderPath::Query q;
			q.scale = sc;
			std::vector<V3> walls;
			if (SpiderClimb::Pose p; s.up && SpiderClimb::Get(s.id, p)) {
				q.start = p.anchor;
				q.n = p.normal;
			} else {
				const V3     pos = a->GetPosition();
				Raycast::Hit h;
				if (!r.CastSolid(pos + V3{ 0, 0, 40.0f * sc }, pos - V3{ 0, 0, 80.0f * sc }, h) || h.normal.z < 0.5f) {
					Rest(s, 3.0f);
					return;
				}
				q.start = h.point;
				q.n = Norm(h.normal, { 0, 0, 1 });
				for (int k = 0; k < 16; ++k) {
					const float  ang = static_cast<float>(k) * kPi / 8.0f;
					const V3     eye = q.start + V3{ 0, 0, 40.0f * sc };
					Raycast::Hit w;
					if (r.CastSolid(eye, eye + V3{ std::sin(ang), std::cos(ang), 0.0f } * 1200.0f, w) && SpiderClimb::Crawlable(w) && std::fabs(w.normal.z) < 0.6f) {
						walls.push_back(w.point);
					}
				}
				if (walls.empty()) {
					Rest(s, 4.0f);  // nothing to run on here
					return;
				}
			}
			const V3    goal = a_target->GetPosition(), from = q.start;
			const float now = Side(from, goal), reach = cfg.dropRange;
			const bool  ground = !s.up;
			const float detour = ground && now < 500.0f ? 450.0f * sc : 0.0f;  // right next to it: up and around, not straight back down
			q.floorLength = ground ? 900.0f : 0.0f;
			q.maxLength = 3200.0f;
			q.maxNodes = 600;
			q.good = 45.0f;
			// Ground that costs more in some places than others, different every time, makes the line wander.
			const float p1 = 6.3f * Roll(), p2 = 6.3f * Roll(), p3 = 6.3f * Roll(), wide = 95.0f * sc;
			if (cfg.rushWeave > 0.0f) {
				q.cost = [=](const V3& p) { return 1.0f + 0.9f * (0.5f + 0.5f * std::sin(p.x / wide + p1) * std::sin(p.y / wide + p2 + p.z / wide) + 0.25f * std::sin(p.z / wide + p3)); };
			}
			q.toward = [=](const SpiderPath::Node& n) {
				float h = 0.9f * (std::max)(0.0f, (n.p - goal).Length() - 150.0f);
				if (n.n.z > 0.6f) {
					float d = 1e9f;
					for (const auto& w : walls) {
						d = (std::min)(d, Side(w, n.p));
					}
					h += 1.2f * d + 150.0f;
				}
				return h;
			};
			q.score = [=](const SpiderPath::Node& n) {
				const float up = n.p.z - goal.z, d = Side(n.p, goal);
				if (n.n.z > 0.35f || up < 90.0f || up > 1100.0f || (d > reach && d > now - 150.0f)) {
					return 1e9f;
				}
				return std::fabs(d - 0.5f * reach) + (n.n.z < -0.6f ? 0.0f : 40.0f) + (std::max)(0.0f, detour - n.len);
			};
			q.valid = [sc](const Raycast::Caster& ray, const SpiderPath::Node& n, V3& land) { return SpiderPath::Roomy(ray, n, sc, land); };
			s.search = std::make_unique<SpiderPath::Search>(std::move(q));
		}

		void Go(Rusher& s, RE::Actor* a)
		{
			const auto& cfg = Config::Get().fight;
			const auto  search = std::move(s.search);
			auto        path = search->Found() ? search->Path() : std::vector<V3>{};
			const float speed = cfg.rushSpeed * (0.9f + 0.2f * Roll());
			if (path.empty()) {
				if (Log()) {
					logger::info("FIGHT {:08X} '{}' no way over the walls to its target ({} places, {} rays)", s.id, a->GetName(), search->Nodes(), search->Rays());
				}
				if (s.up) {
					SpiderClimb::Drop(s.id);
				}
				Rest(s, s.up ? cfg.rushEvery : 4.0f);
				return;
			}
			if (s.up) {
				SpiderClimb::Creep(s.id, std::move(path), search->landing, speed);
			} else if (!SpiderClimb::PerchPath(a, std::move(path), search->landing, speed)) {
				Rest(s, 2.0f);
				return;
			}
			SpiderClimb::Weave(s.id, cfg.rushWeave);
			if (Log()) {
				logger::info("FIGHT {:08X} '{}' {} {:.0f} over the {} ({} rays)", s.id, a->GetName(), s.up ? "runs on," : "rushes,", search->Best().len,
					search->Best().n.z < -0.6f ? "ceiling" : "wall", search->Rays());
			}
			if (!s.up) {
				s.up = true;
				s.hanging = false;
				s.upT = 0.0f;
			}
		}

		void LetGo(Rusher& s, RE::Actor* a, const char* a_why)
		{
			if (Log()) {
				logger::info("FIGHT {:08X} '{}' drops: {} after {:.1f}s", s.id, a->GetName(), a_why, s.upT);
			}
			SpiderClimb::Drop(s.id);
			Rest(s, Config::Get().fight.rushEvery);
		}

		bool Update(Rusher& s, float dt)
		{
			const auto& cfg = Config::Get().fight;
			auto        ptr = s.handle.get();
			auto*       a = ptr.get();
			if (!a || a->IsDead() || !a->Is3DLoaded()) {
				return false;
			}
			auto*       t = TargetOf(a);
			const float hp = Health(a), lost = s.hp < 0.0f ? 0.0f : s.hp - hp;
			s.hp = hp;
			s.hpMax = (std::max)(s.hpMax, hp);

			if (s.up) {
				s.upT += dt;
				const auto state = SpiderClimb::PerchState(s.id);
				if (state == SpiderClimb::Perch::kNone) {
					Rest(s, cfg.rushEvery);  // fell, got stuck, was knocked off
					return true;
				}
				if (!t) {
					LetGo(s, a, "target gone");
					return true;
				}
				SpiderClimb::Pose p;
				SpiderClimb::Get(s.id, p);
				const bool off = p.normal.z < 0.35f;  // really on a wall or ceiling
				if (off && cfg.knockOff > 0.0f && lost > cfg.knockOff * 0.01f * s.hpMax) {
					LetGo(s, a, "knocked off by a hard hit");
					return true;
				}
				if (s.upT > cfg.rushMax && off) {
					LetGo(s, a, "long enough");
					return true;
				}
				const V3    tp = t->GetPosition();
				const float d = Side(p.anchor, tp), up = p.anchor.z - tp.z;
				const bool  arrived = state == SpiderClimb::Perch::kHolding && !SpiderClimb::Creeping(s.id);
				if (off && up > 60.0f && d < (arrived ? cfg.dropRange : 0.45f * cfg.dropRange) && s.upT > 0.8f) {
					Raycast::Caster r;
					if (r.Init(a) && Clear(r, V3(p.anchor) + V3(p.normal) * 30.0f, tp + V3{ 0, 0, 60.0f })) {
						LetGo(s, a, "on its target");
						return true;
					}
				}
				if (arrived && !s.search) {
					Raycast::Caster r;
					if (r.Init(a)) {
						StartSearch(s, a, t, r);
					}
				}
			} else {
				if (!t) {
					s.search.reset();
					s.wait = 0.8f;
					return true;
				}
				// A hard hit makes it move again sooner.
				s.wait -= dt + (lost > 0.08f * s.hpMax ? 2.5f : 0.0f);
				if (s.wait <= 0.0f && !s.search && SpiderLegs::Has(s.id) && !SpiderClimb::Active(s.id) && !a->IsInRagdollState()) {
					Raycast::Caster r;
					if (r.Init(a)) {
						StartSearch(s, a, t, r);
					}
				}
			}

			if (s.search) {
				Raycast::Caster r;
				if (r.Init(a) && s.search->Run(r, 300)) {
					Go(s, a);
				}
			}
			return true;
		}

		bool Frostbite(RE::Actor* a)
		{
			return a && !a->IsDead() && a->Is3DLoaded() && SpiderLegs::RaceMatches(a->GetRace(), Config::Get().fight.races);
		}

		void Scan()
		{
			const auto& cfg = Config::Get().fight;
			auto*       lists = RE::ProcessLists::GetSingleton();
			if (!lists) {
				return;
			}
			std::vector<std::pair<RE::Actor*, RE::Actor*>> fighting;
			std::vector<RE::Actor*>                        idle;
			std::vector<RE::NiPointer<RE::Actor>>          keep;
			for (auto& h : lists->highActorHandles) {
				auto  ptr = h.get();
				auto* a = ptr.get();
				if (!Frostbite(a)) {
					continue;
				}
				keep.push_back(ptr);
				if (auto* t = TargetOf(a)) {
					fighting.emplace_back(a, t);
					if (SpiderLegs::RaceMatches(a->GetRace(), cfg.rushRaces) && std::ranges::find(g_r, a->GetFormID(), &Rusher::id) == g_r.end()) {
						Rusher s;
						s.handle = a->GetHandle();
						s.id = a->GetFormID();
						s.wait = (a->GetPosition() - t->GetPosition()).Length() > 350.0f ? 0.6f : 0.5f * cfg.rushEvery;
						g_r.push_back(std::move(s));
					}
				} else if (!a->IsInCombat()) {
					idle.push_back(a);
				}
			}
			// One spider's fight is every spider's fight. (Not those hanging or climbing, they have their own plans.)
			if (cfg.alert <= 0.0f) {
				return;
			}
			for (auto* a : idle) {
				const auto* st = a->AsActorState();
				if (SpiderClimb::Active(a->GetFormID()) || !st || st->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal || a->IsPlayerTeammate() || a->IsCommandedActor() ||
					a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kAggression) < 1.0f) {
					continue;
				}
				for (auto& [f, t] : fighting) {
					const V3 d = f->GetPosition() - a->GetPosition();
					if (d.Length() < cfg.alert && std::fabs(d.z) < 400.0f && !f->IsPlayerTeammate() && !f->IsCommandedActor() && a->IsHostileToActor(t)) {
						if (Log()) {
							logger::info("FIGHT {:08X} '{}' joins the fight of {:08X}, {:.0f} away", a->GetFormID(), a->GetName(), f->GetFormID(), d.Length());
						}
						a->StartCombat(t);
						break;
					}
				}
			}
		}
	}

	void Reset()
	{
		g_r.clear();
		g_logs = 0;
	}

	void OnFrame(float a_delta)
	{
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		g_time += a_delta;
		if (!Config::Get().fight.enabled || !SpiderClimb::Enabled()) {
			for (const auto& s : g_r) {
				if (s.up) {
					SpiderClimb::Drop(s.id);
				}
			}
			g_r.clear();
			return;
		}
		if (g_time - g_scanT > 0.4f) {
			g_scanT = g_time;
			Scan();
		}
		std::erase_if(g_r, [&](Rusher& s) { return !Update(s, a_delta); });
	}
}
