#include "SpiderFight.h"
#include "SpiderAttack.h"
#include "AnimMath.h"
#include "Config.h"
#include "SpiderBrood.h"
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
			bool            adopted = false; // came out of a hole: this one trip only
			bool            hanging = false; // got to the end of a stretch at least once
			float           wait = 1.0f;     // on the ground: until the next rush
			float           upT = 0, tryT = 0, minRun = 500.0f, ran = 0;
			int             stretches = 0;
			V3              tPos{}, tVel{};
			bool            haveT = false;
			float           hp = -1.0f, hpMax = 1.0f;
			float           seen = 0;
			std::unique_ptr<SpiderPath::Search> search;
		};
		std::vector<Rusher> g_r;
		std::unordered_map<RE::FormID, float> g_pounce;  // when each may leap again
		float               g_pounceT = 0, g_pounceGap = 0;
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
		bool Leaps(RE::Actor* a) { return !SpiderLegs::RaceMatches(a->GetRace(), Config::Get().fight.noLeapRaces); }

		// Low on a wall: down onto the floor in front of it.
		bool StepOff(Rusher& s, RE::Actor* a, const V3& a_goal)
		{
			SpiderClimb::Pose p;
			Raycast::Caster   r;
			Raycast::Hit      h;
			if (!SpiderClimb::Get(s.id, p) || std::fabs(p.normal.z) > 0.6f || !r.Init(a)) {
				return false;
			}
			const V3 out = Norm(V3{ p.normal.x, p.normal.y, 0.0f }, p.normal), hub = p.anchor + out * (95.0f * ScaleOf(a));
			if (!Clear(r, p.anchor + p.normal * 20.0f, hub) || !r.CastSolid(hub, hub - V3{ 0, 0, 380.0f }, h) || Raycast::IsActorRef(h.ref) || h.normal.z < 0.5f) {
				return false;
			}
			if (Log()) {
				logger::info("FIGHT {:08X} '{}' steps off the wall, {:.0f} up, {:.0f} from its target, after {:.1f}s", s.id, a->GetName(), p.anchor.z - h.point.z, Side(p.anchor, a_goal), s.upT);
			}
			SpiderClimb::Leap(s.id, h.point, false);
			return true;
		}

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
				// Still running: look for the way on from where this one ends, so it never has to stop.
				SpiderClimb::Way end;
				float            left = 0.0f;
				if (SpiderClimb::PathEnd(s.id, end, left)) {
					q.start = end.p;
					q.n = end.n;
				}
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
			const float now = Side(from, goal), reach = cfg.leapRange;
			const bool  ground = !s.up, leaps = Leaps(a);
			const float detour = ground ? (now < 500.0f ? 850.0f : 300.0f) + 500.0f * Roll() : 550.0f + 400.0f * Roll();  // up and around, not straight back down
			q.floorLength = ground ? 900.0f : 0.0f;
			q.maxLength = leaps ? 3200.0f : 3800.0f;
			q.maxNodes = leaps ? 600 : 1000;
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
				if (!leaps) {
					// Low on a wall, as near as that gets.
					if (std::fabs(n.n.z) > 0.45f || up < 60.0f || up > 230.0f || (d > 800.0f && d > now - 150.0f)) {
						return 1e9f;
					}
					return 0.6f * (std::max)(0.0f, d - 200.0f) + (std::max)(0.0f, detour - n.len);
				}
				if (n.n.z > 0.35f || up < 70.0f || up > 1100.0f || (d > reach && d > now - 150.0f)) {
					return 1e9f;
				}
				return 0.5f * std::fabs(d - 0.55f * reach) + (d > reach ? 250.0f : 0.0f) + (std::max)(0.0f, detour - n.len);
			};
			q.valid = [=](const Raycast::Caster& ray, const SpiderPath::Node& n, V3& land) {
				return SpiderPath::Roomy(ray, n, (std::min)(sc, 1.4f), land) && (!leaps || Side(n.p, goal) > reach || Clear(ray, n.p + n.n * 45.0f, goal + V3{ 0, 0, 60.0f }));
			};
			s.search = std::make_unique<SpiderPath::Search>(std::move(q));
		}

		void Go(Rusher& s, RE::Actor* a)
		{
			const auto& cfg = Config::Get().fight;
			const auto  search = std::move(s.search);
			auto        path = search->Found() ? search->Path() : std::vector<SpiderClimb::Way>{};
			const float speed = cfg.rushSpeed * (0.9f + 0.2f * Roll());
			if (path.empty()) {
				if (Log()) {
					logger::info("FIGHT {:08X} '{}' no way over the walls to its target ({} places, {} rays)", s.id, a->GetName(), search->Nodes(), search->Rays());
				}
				SpiderClimb::Way end;
				float            left = 0.0f;
				if (s.up && SpiderClimb::PathEnd(s.id, end, left)) {
					s.ran = 9999.0f;  // finish this stretch, then jump
					return;
				}
				if (s.up) {
					SpiderClimb::Drop(s.id);
				}
				Rest(s, s.up ? cfg.rushEvery : 4.0f);
				return;
			}
			const bool joined = s.up && SpiderClimb::Extend(s.id, path, search->landing);
			if (joined) {
			} else if (s.up) {
				SpiderClimb::Creep(s.id, std::move(path), search->landing, speed);
			} else if (!SpiderClimb::PerchPath(a, std::move(path), search->landing, speed)) {
				Rest(s, 2.0f);
				return;
			}
			if (!joined) {
				SpiderClimb::Weave(s.id, cfg.rushWeave);
			}
			if (Log()) {
				logger::info("FIGHT {:08X} '{}' {} {:.0f} over the {} ({} rays)", s.id, a->GetName(), s.up ? "runs on," : "rushes,", search->Best().len,
					search->Best().n.z < -0.6f ? "ceiling" : "wall", search->Rays());
			}
			if (!s.up) {
				s.up = true;
				s.hanging = false;
				s.upT = s.ran = 0.0f;
				s.stretches = 0;
				s.minRun = 1000.0f + 1100.0f * Roll();
			}
			++s.stretches;
		}

		// Somewhere on the floor beside the target that it can jump to from here.
		bool Landing(const Rusher& s, const Raycast::Caster& r, const V3& a_from, const V3& a_n, const V3& a_goal, float a_sc, V3& a_to)
		{
			const V3    t = a_goal + V3{ s.tVel.x, s.tVel.y, 0.0f } * 0.45f;
			const float d = Side(a_from, t), base = std::atan2(a_from.x - t.x, a_from.y - t.y), gap = 75.0f + 35.0f * a_sc;
			if (d > Config::Get().fight.leapRange || d < 60.0f) {
				return false;
			}
			for (const float off : { 0.0f, 0.6f, -0.6f, 1.2f, -1.2f, 2.0f, -2.0f }) {
				const V3     p = t + V3{ std::sin(base + off), std::cos(base + off), 0.0f } * gap;
				Raycast::Hit h;
				if (!r.CastSolid(p + V3{ 0, 0, 90.0f }, p - V3{ 0, 0, 160.0f }, h) || Raycast::IsActorRef(h.ref) || h.normal.z < 0.6f) {
					continue;
				}
				const V3 to = h.point;
				// It sinks faster and faster, so check the bend as well as the line.
				const V3 out = a_from + a_n * (35.0f * a_sc), mid = out + (to - out) * 0.5f + V3{ 0, 0, 0.17f * (out.z - to.z) }, end = to + V3{ 0, 0, 35.0f * a_sc };
				if (Clear(r, out, mid) && Clear(r, mid, end)) {
					a_to = to;
					return true;
				}
			}
			return false;
		}

		// On the ground: leap at the target with the game's leaping bite, now and then, one spider at a time.
		void Pounces()
		{
			const auto& cfg = Config::Get().fight;
			auto*       lists = RE::ProcessLists::GetSingleton();
			if (cfg.pounceEvery <= 0.0f || !lists || g_time < g_pounceT) {
				return;
			}
			g_pounceT = g_time + 0.1f;
			if (g_time < g_pounceGap) {
				return;
			}
			for (auto& h : lists->highActorHandles) {
				auto  ptr = h.get();
				auto* a = ptr.get();
				if (!a || a->IsDead() || !a->Is3DLoaded() || !SpiderLegs::RaceMatches(a->GetRace(), cfg.races) || !Leaps(a)) {
					continue;
				}
				auto* t = TargetOf(a);
				if (!t || a->IsInKillMove() || t->IsInKillMove() || a->IsInRagdollState()) {
					continue;
				}
				const auto [it, fresh] = g_pounce.try_emplace(a->GetFormID(), g_time + 0.5f + 2.5f * Roll());
				if (fresh || g_time < it->second) {
					continue;
				}
				const auto* st = a->AsActorState();
				auto*       cc = a->GetCharController();
				if (!st || !cc || cc->context.currentState != RE::hkpCharacterStateType::kOnGround || st->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal ||
					st->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || st->IsStaggered() || SpiderClimb::Active(a->GetFormID()) || !SpiderLegs::Has(a->GetFormID()) ||
					SpiderAttack::Attacking(a)) {
					continue;
				}
				const V3    from = a->GetPosition(), goal = t->GetPosition();
				const float sc = ScaleOf(a), d = Side(from, goal), up = goal.z - from.z;
				if (d < cfg.pounceMin * (0.7f + 0.3f * sc) || d > cfg.pounceMax * (0.7f + 0.3f * sc) || up > 120.0f || up < -220.0f) {
					continue;
				}
				const V3    to = goal - from, dir = Norm(V3{ to.x, to.y, 0.0f }, { 0, 1, 0 });
				const float yaw = a->data.angle.z;
				if (std::sin(yaw) * dir.x + std::cos(yaw) * dir.y < 0.77f) {
					continue;  // has to face it
				}
				Raycast::Caster r;
				Raycast::Hit    land;
				const V3        spot = goal - dir * (60.0f + 35.0f * sc);
				if (!r.Init(a) || !r.CastSolid(spot + V3{ 0, 0, 90.0f }, spot - V3{ 0, 0, 120.0f }, land) || Raycast::IsActorRef(land.ref) || land.normal.z < 0.65f) {
					continue;
				}
				const float hop = 35.0f + 0.10f * d;
				const V3    lift{ 0, 0, 40.0f * sc }, mid = from + (land.point - from) * 0.5f + V3{ 0, 0, hop } + lift;
				if (!Clear(r, from + lift, mid) || !Clear(r, mid, land.point + lift)) {
					continue;
				}
				const bool ok = SpiderClimb::Pounce(a, land.point, hop);
				// (The young ones less often: they would take all the turns.)
				it->second = g_time + (ok ? cfg.pounceEvery * (0.6f + 0.8f * Roll()) * (SpiderBrood::IsYoung(a->GetFormID()) ? 2.0f : 1.0f) : 1.5f);
				if (Log()) {
					logger::info("FIGHT {:08X} '{}' {} from {:.0f} away", a->GetFormID(), a->GetName(), ok ? "leaps off the ground" : "could not leap", d);
				}
				if (ok) {
					g_pounceGap = g_time + 0.9f;
					if (const auto s = std::ranges::find(g_r, a->GetFormID(), &Rusher::id); s != g_r.end()) {
						s->search.reset();
						s->wait = (std::max)(s->wait, 1.8f);
					}
					return;
				}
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

			const bool rusher = cfg.giantsClimb && SpiderLegs::RaceMatches(a->GetRace(), cfg.rushRaces);
			if (!s.up && s.adopted) {
				s.adopted = false;
				if (!rusher) {
					return false;
				}
			}
			if (a->IsInKillMove() || (!s.up && t && t->IsInKillMove())) {
				s.search.reset();
				s.up = false;
				s.wait = 1.5f;
				return true;
			}

			if (t) {
				const V3 now = t->GetPosition(), moved = now - s.tPos;
				s.tVel = s.haveT && moved.Length() < 200.0f ? s.tVel + (moved * (1.0f / dt) - s.tVel) * (1.0f - std::exp(-dt / 0.2f)) : V3{};
				s.tPos = now;
				s.haveT = true;
			}

			if (s.up) {
				s.upT += dt;
				if (SpiderClimb::Leaping(s.id)) {
					return true;
				}
				const auto state = SpiderClimb::PerchState(s.id);
				if (state == SpiderClimb::Perch::kNone) {
					Rest(s, cfg.rushEvery);  // fell, got stuck, was knocked off
					return true;
				}
				if (!t && s.adopted && (state == SpiderClimb::Perch::kMoving || s.upT < 8.0f)) {
					return true;  // just out of its hole: it has not picked anyone yet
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
				if (s.upT > (s.adopted || !Leaps(a) ? 25.0f : cfg.rushMax) && off) {
					LetGo(s, a, "long enough");
					return true;
				}
				const bool arrived = state == SpiderClimb::Perch::kHolding && !SpiderClimb::Creeping(s.id);
				s.tryT -= dt;
				if (arrived && !s.search && !Leaps(a) && StepOff(s, a, t->GetPosition())) {
					return true;
				}
				if (Leaps(a) && off && !t->IsInKillMove() && (!s.adopted || p.anchor.z - t->GetPosition().z < 400.0f) && p.anchor.z - t->GetPosition().z > 60.0f && s.tryT <= 0.0f && (arrived || s.ran + SpiderClimb::Crawled(s.id) > s.minRun)) {
					s.tryT = 0.12f;
					Raycast::Caster r;
					V3              to;
					if (r.Init(a) && Landing(s, r, p.anchor, p.normal, t->GetPosition(), ScaleOf(a), to)) {
						if (Log()) {
							logger::info("FIGHT {:08X} '{}' leaps at its target from {:.0f} away, {:.0f} up, after {:.1f}s", s.id, a->GetName(), Side(p.anchor, t->GetPosition()),
								p.anchor.z - to.z, s.upT);
						}
						SpiderClimb::Leap(s.id, to);
						return true;
					}
				}
				if (!arrived && !s.search && s.stretches < 4 && s.ran < 9000.0f) {
					SpiderClimb::Way end;
					float            left = 0.0f;
					if (SpiderClimb::PathEnd(s.id, end, left) && left < 380.0f && SpiderClimb::Crawled(s.id) + left < s.minRun && end.n.z < 0.35f) {
						Raycast::Caster r;
						if (r.Init(a)) {
							StartSearch(s, a, t, r);
						}
					}
				}
				if (arrived && !s.search) {
					if (s.stretches >= 4) {
						LetGo(s, a, "can't get at its target from the walls");
						return true;
					}
					s.ran = 9999.0f;
					Raycast::Caster r;
					if (r.Init(a)) {
						StartSearch(s, a, t, r);
					}
				}
			} else {
				if (!rusher) {
					return false;
				}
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
					if (cfg.giantsClimb && SpiderLegs::RaceMatches(a->GetRace(), cfg.rushRaces) && std::ranges::find(g_r, a->GetFormID(), &Rusher::id) == g_r.end()) {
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
				if (a->IsInKillMove() || SpiderClimb::Active(a->GetFormID()) || !st || st->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal || a->IsPlayerTeammate() || a->IsCommandedActor() ||
					a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kAggression) < 1.0f) {
					continue;
				}
				for (auto& [f, t] : fighting) {
					const V3 d = f->GetPosition() - a->GetPosition();
					Raycast::Caster r;
					if (d.Length() < cfg.alert && !f->IsPlayerTeammate() && !f->IsCommandedActor() && a->IsHostileToActor(t) && r.Init(a) &&
						Clear(r, a->GetPosition() + V3{ 0, 0, 50.0f }, f->GetPosition() + V3{ 0, 0, 50.0f })) {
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

	void Adopt(RE::Actor* a_actor)
	{
		if (!a_actor || !Config::Get().fight.enabled) {
			return;
		}
		std::erase_if(g_r, [&](const Rusher& s) { return s.id == a_actor->GetFormID(); });
		Rusher s;
		s.handle = a_actor->GetHandle();
		s.id = a_actor->GetFormID();
		s.up = s.adopted = true;
		s.stretches = 1;
		s.minRun = 650.0f + 400.0f * Roll();
		g_r.push_back(std::move(s));
	}

	void Hush(RE::FormID a_id, float a_seconds)
	{
		auto& at = g_pounce[a_id];
		at = (std::max)(at, g_time + a_seconds);
	}

	void Reset()
	{
		g_r.clear();
		g_pounce.clear();
		g_pounceT = g_pounceGap = 0.0f;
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
		Pounces();
	}
}
