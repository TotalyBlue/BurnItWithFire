#include "SpiderFlank.h"

#include "AnimMath.h"
#include "Config.h"
#include "SpiderAttack.h"
#include "SpiderBrood.h"
#include "SpiderClimb.h"
#include "SpiderFight.h"
#include "SpiderLegs.h"
#include "SpiderPath.h"

namespace SpiderFlank
{
	using namespace AnimMath;

	namespace
	{
		// What the player sees: from where, which way, and how wide.
		struct View
		{
			V3    eye{}, fwd{ 0, 1, 0 }, right{ 1, 0, 0 }, up{ 0, 0, 1 };
			float w = 0.9f, h = 0.55f;  // half width and height at distance 1
		};

		enum class Stage
		{
			kPlan,   // still fighting on the floor while a way is worked out
			kGo,     // on its way round
			kBack,   // looking for a way down from where it is
			kDown,   // on its way to that place
			kStep,   // stepping off the wall
		};

		struct Flanker
		{
			RE::ActorHandle                     handle;
			RE::FormID                          id = 0;
			Stage                               stage = Stage::kPlan;
			std::unique_ptr<SpiderPath::Search> search;
			float                               seenTo = 0;  // this far along its path it has to be on screen
			float                               hidden = 0, waited = 0, behind = 0, t = 0;
			float                               hp = 0, hpMax = 1;
			bool                                paused = false;
		};
		std::optional<Flanker>                 g_f;
		std::unordered_map<RE::FormID, float>  g_again;
		float                                  g_time = 0, g_next = 4.0f, g_scanT = 0;

		bool  Log() { return Config::Get().flank.log; }
		float Roll() { return static_cast<float>(std::rand() % 10000) * 0.0001f; }
		float Side(const V3& a, const V3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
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

		bool Look(RE::PlayerCharacter* a_player, View& v)
		{
			if (auto* cam = RE::Main::WorldRootCamera()) {
				// A camera looks along its own X; Y is up and Z is right.
				const auto& R = cam->world.rotate;
				v.eye = cam->world.translate;
				v.fwd = { R.entry[0][0], R.entry[1][0], R.entry[2][0] };
				v.up = { R.entry[0][1], R.entry[1][1], R.entry[2][1] };
				v.right = { R.entry[0][2], R.entry[1][2], R.entry[2][2] };
				const auto& f = cam->GetRuntimeData2().viewFrustum;
				if (f.fRight > 0.2f && f.fRight < 5.0f && f.fTop > 0.1f && f.fTop < 5.0f) {
					v.w = f.fRight;
					v.h = f.fTop;
				}
				return true;
			}
			const float yaw = a_player->data.angle.z;
			v.eye = a_player->GetPosition() + V3{ 0, 0, 110.0f };
			v.fwd = { std::sin(yaw), std::cos(yaw), 0.0f };
			v.right = { std::cos(yaw), -std::sin(yaw), 0.0f };
			return true;
		}
		View Level(const View& v)
		{
			View o = v;
			o.fwd = Norm(V3{ v.fwd.x, v.fwd.y, 0.0f }, { 0, 1, 0 });
			o.up = { 0, 0, 1 };
			o.right = o.fwd.Cross(o.up);
			return o;
		}
		// a_down, a_up: how much further than the picture's edge still counts, as a player glances up and down in a fight.
		bool InView(const View& v, const V3& p, float a_loose = 0.92f, float a_down = 1.0f, float a_up = 1.0f)
		{
			const V3    d = p - v.eye;
			const float z = d.Dot(v.fwd), up = d.Dot(v.up);
			return z > 40.0f && std::fabs(d.Dot(v.right)) < z * v.w * a_loose && up < z * v.h * a_loose * a_up && up > -z * v.h * a_loose * a_down;
		}
		bool Clear(const Raycast::Caster& r, const V3& a_from, const V3& a_to)
		{
			Raycast::Hit h;
			return !r.CastSolid(a_from, a_to, h) || Raycast::IsActorRef(h.ref);
		}

		// How many spiders are at it, and how many they are up against.
		bool Outnumbered(RE::PlayerCharacter* a_player, std::vector<RE::NiPointer<RE::Actor>>& a_spiders)
		{
			const auto& cfg = Config::Get();
			auto*       lists = RE::ProcessLists::GetSingleton();
			if (!lists) {
				return false;
			}
			int against = 1;
			for (auto& h : lists->highActorHandles) {
				auto  ptr = h.get();
				auto* a = ptr.get();
				if (!a || a->IsDead() || !a->Is3DLoaded() || (a->GetPosition() - a_player->GetPosition()).Length() > 1800.0f || !a->IsInCombat()) {
					continue;
				}
				if (a->IsPlayerTeammate() || a->IsCommandedActor()) {
					++against;
				} else if (SpiderLegs::RaceMatches(a->GetRace(), cfg.fight.races) && !SpiderBrood::IsYoung(a->GetFormID()) && TargetOf(a)) {
					a_spiders.push_back(ptr);
				}
			}
			const int n = static_cast<int>(a_spiders.size());
			return n >= cfg.flank.minSpiders && n > against;
		}

		// Can this one set off now? On its feet, in plain sight, not too close.
		bool Fit(RE::Actor* a, RE::PlayerCharacter* a_player, const View& v, const Raycast::Caster& r, bool a_held = false)
		{
			const auto* st = a->AsActorState();
			auto*       cc = a->GetCharController();
			if (!st || !cc || cc->context.currentState != RE::hkpCharacterStateType::kOnGround || st->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal ||
				st->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || st->IsStaggered() || a->IsInKillMove() || a->IsInRagdollState() || a->IsPlayerTeammate() ||
				(!Config::Get().fight.giantsClimb && SpiderLegs::RaceMatches(a->GetRace(), Config::Get().fight.rushRaces)) || SpiderClimb::Active(a->GetFormID()) != a_held || !SpiderLegs::Has(a->GetFormID()) || SpiderAttack::Attacking(a) || TargetOf(a) != a_player) {
				return false;
			}
			const V3    p = a->GetPosition() + V3{ 0, 0, 40.0f };
			const float d = Side(p, a_player->GetPosition());
			return d > 90.0f && d < 1300.0f && InView(v, p, 1.0f, 1.8f) && Clear(r, v.eye, p);
		}

		SpiderPath::Query Round(RE::Actor* a, RE::PlayerCharacter* a_player, const View& a_view, const Raycast::Caster& r)
		{
			const float       sc = ScaleOf(a);
			const View        v = Level(a_view);
			const V3          me = a_player->GetPosition(), pos = a->GetPosition();
			std::vector<V3>   walls;
			SpiderPath::Query q;
			q.start = pos;
			Raycast::Hit h;
			if (r.CastSolid(pos + V3{ 0, 0, 40.0f * sc }, pos - V3{ 0, 0, 80.0f * sc }, h) && h.normal.z > 0.5f) {
				q.start = h.point;
				q.n = Norm(h.normal, { 0, 0, 1 });
			}
			for (int k = 0; k < 16; ++k) {
				const float  ang = static_cast<float>(k) * kPi / 8.0f;
				const V3     eye = q.start + V3{ 0, 0, 40.0f * sc };
				Raycast::Hit w;
				if (r.CastSolid(eye, eye + V3{ std::sin(ang), std::cos(ang), 0.0f } * 1000.0f, w) && SpiderClimb::Crawlable(w) && std::fabs(w.normal.z) < 0.6f && InView(v, w.point, 0.92f, 2.2f)) {
					walls.push_back(w.point);
				}
			}
			// Walls behind the player, in plain sight of them: where it can come down.
			std::vector<V3> exits;
			for (int k = -4; k <= 4; ++k) {
				const float  ang = kPi + static_cast<float>(k) * kPi / 10.0f;
				const V3     dir = v.fwd * std::cos(ang) + v.right * std::sin(ang), eye{ v.eye.x, v.eye.y, me.z + 110.0f };
				Raycast::Hit w;
				if (r.CastSolid(eye, eye + dir * 1300.0f, w) && SpiderClimb::Crawlable(w) && std::fabs(w.normal.z) < 0.5f && -(w.point - me).Dot(v.fwd) > 150.0f && Side(w.point, me) > 170.0f) {
					exits.push_back(w.point);
				}
			}
			q.scale = sc;
			q.floorLength = walls.empty() || exits.empty() ? 0.0f : 900.0f;
			q.maxLength = 4200.0f;
			q.maxNodes = 2600;
			q.good = 1e6f;  // the first one it gets to
			// Not within reach of the player's sword on the way, or not nearer than it is already.
			const float room = (std::min)(170.0f, 0.9f * Side(q.start, me));
			q.allow = [=](const V3& p) { return Side(p, me) > room || p.z - me.z > 230.0f; };
			// Always where the player can see it by looking; up to and including the climb, without even turning.
			q.pass = [=](const Raycast::Caster& ray, const SpiderPath::Node& n) {
				const V3 at = n.p + n.n * (30.0f * sc);
				if ((n.n.z > 0.6f || n.p.z - me.z < 110.0f) && (at - v.eye).Dot(v.fwd) > -60.0f && !InView(v, at, 0.92f, 2.2f)) {
					return false;
				}
				return Clear(ray, v.eye, at);
			};
			const auto home = [=](const V3& p) {
				float t = 1e6f;
				for (const auto& e : exits) {
					t = (std::min)(t, 3.0f * (p - e).Length() + 1.5f * Side(e, me));
				}
				return t;
			};
			// Leans hard towards the goal: any good way will do, and the shortest takes too long to prove.
			std::vector<std::pair<V3, float>> climbs;
			for (const auto& w : walls) {
				climbs.emplace_back(w, home(w + V3{ 0, 0, 200.0f }));
			}
			q.toward = [=](const SpiderPath::Node& n) {
				if (n.n.z <= 0.6f) {
					return home(n.p);
				}
				float t = 1e7f;
				for (const auto& [w, rest] : climbs) {
					t = (std::min)(t, 3.0f * Side(w, n.p) + rest + 600.0f);
				}
				return t;
			};
			q.score = [=](const SpiderPath::Node& n) {
				const V3    d = n.p - me;
				const float back = -d.Dot(v.fwd), up = d.z;
				// Over the ceiling is fine, but it has to end low on a wall, where it can step off.
				if (back < 150.0f || back > 1100.0f || std::fabs(n.n.z) > 0.4f || up < 50.0f || up > 175.0f || Side(n.p, me) > 1000.0f) {
					return 1e9f;
				}
				return 0.2f * Side(n.p, me);
			};
			q.valid = [=](const Raycast::Caster& ray, const SpiderPath::Node& n, V3& land) {
				if (!SpiderPath::Roomy(ray, n, sc, land)) {
					return false;
				}
				// The way down has to be in the open too, not behind a rock.
				const V3 off = n.p + n.n * 45.0f;
				return Clear(ray, v.eye, off) && Clear(ray, v.eye, { off.x, off.y, land.z + 45.0f });
			};
			return q;
		}

		// The nearest place it can come down from.
		SpiderPath::Query Down(const SpiderClimb::Pose& p, float sc, float a_floor)
		{
			SpiderPath::Query q;
			q.start = p.anchor;
			q.n = p.normal;
			q.scale = sc;
			q.maxLength = 3000.0f;
			q.maxNodes = 1200;
			q.good = 1e8f;
			q.toward = [=](const SpiderPath::Node& n) { return 0.5f * (std::max)(0.0f, n.p.z - a_floor - 110.0f); };
			q.score = [=](const SpiderPath::Node& n) {
				const float up = n.p.z - a_floor;
				return std::fabs(n.n.z) < 0.4f && up < 180.0f ? n.len : 1e9f;
			};
			q.valid = [=](const Raycast::Caster& ray, const SpiderPath::Node& n, V3& land) { return SpiderPath::Roomy(ray, n, sc, land); };
			return q;
		}

		void Finish(const Flanker& f)
		{
			const auto& cfg = Config::Get().flank;
			g_next = g_time + cfg.every * (0.7f + 0.6f * Roll());
			g_again[f.id] = g_time + 2.5f * cfg.every;
			SpiderFight::Hush(f.id, 2.0f);  // it does not leap at your back the moment it lands
		}

		void TurnBack(Flanker& f, RE::Actor* a, const char* a_why, float a_floor)
		{
			if (Log()) {
				logger::info("FLANK {:08X} '{}' comes down: {}", f.id, a->GetName(), a_why);
			}
			SpiderClimb::Pose p;
			SpiderClimb::Get(f.id, p);
			SpiderClimb::Pause(f.id, true);
			f.search = std::make_unique<SpiderPath::Search>(Down(p, ScaleOf(a), a_floor));
			f.stage = Stage::kBack;
		}

		// At the end of its way: off the wall onto the floor.
		bool Descend(Flanker& f, RE::Actor* a, const V3& a_player, const Raycast::Caster& r)
		{
			SpiderClimb::Pose p;
			if (!SpiderClimb::Get(f.id, p)) {
				return false;
			}
			f.stage = Stage::kStep;
			const V3     out = Norm(V3{ p.normal.x, p.normal.y, 0.0f }, p.normal), hub = p.anchor + out * (95.0f * ScaleOf(a));
			Raycast::Hit h;
			if (!Clear(r, p.anchor + p.normal * 20.0f, hub) || !r.CastSolid(hub, hub - V3{ 0, 0, 500.0f }, h) || Raycast::IsActorRef(h.ref) || h.normal.z < 0.5f) {
				return false;
			}
			if (Log()) {
				logger::info("FLANK {:08X} '{}' steps off the wall, {:.0f} from the player", f.id, a->GetName(), Side(p.anchor, a_player));
			}
			SpiderClimb::Leap(f.id, h.point, false);
			return true;
		}

		bool Update(Flanker& f, RE::PlayerCharacter* a_player, float dt)
		{
			const auto& cfg = Config::Get().flank;
			auto        ptr = f.handle.get();
			auto*       a = ptr.get();
			if (!a || a->IsDead() || !a->Is3DLoaded() || a->IsInKillMove()) {
				return false;
			}
			f.t += dt;
			const float hp = Health(a), lost = f.hp - hp;
			f.hp = hp;
			f.hpMax = (std::max)(f.hpMax, hp);
			Raycast::Caster r;
			View            v;
			if (!r.Init(a) || !Look(a_player, v)) {
				return true;
			}
			const V3 me = a_player->GetPosition();

			if (f.stage == Stage::kPlan) {
				// It breaks off and stands still, eyeing the player, while it works out the way.
				if (f.t > 4.0f || !SpiderClimb::Active(f.id) || TargetOf(a) != a_player || lost > 0.03f * f.hpMax) {
					SpiderClimb::Stop(f.id);
					g_next = g_time + 1.5f;
					return false;
				}
				if (!f.search->Run(r, 600)) {
					return true;
				}
				const bool fit = Fit(a, a_player, v, r, true);
				SpiderClimb::Stop(f.id);
				const auto search = std::move(f.search);
				if (!search->Found()) {
					if (Log()) {
						logger::info("FLANK {:08X} '{}' sees no way round ({} places, {} rays)", f.id, a->GetName(), search->Nodes(), search->Rays());
					}
					g_next = g_time + 2.5f;
					g_again[f.id] = g_time + 8.0f;
					return false;
				}
				if (!fit) {
					g_next = g_time + 0.5f;
					return false;
				}
				auto path = search->Path();
				// Up to where it leaves the picture, as the player looks now.
				const View level = Level(v);
				float      along = 0.0f;
				const bool roof = std::ranges::any_of(path, [](const auto& w) { return w.n.z < -0.6f; });
				V3         last = a->GetPosition();
				for (const auto& w : path) {
					if (!InView(level, w.p + w.n * 30.0f, 1.0f, 2.2f, 1.6f)) {
						break;
					}
					along += (w.p - last).Length();
					last = w.p;
				}
				if (along < 220.0f || !SpiderClimb::PerchPath(a, std::move(path), search->landing, cfg.speed)) {
					g_next = g_time + 1.5f;
					return false;
				}
				f.seenTo = along - 40.0f;
				f.stage = Stage::kGo;
				f.t = 0.0f;
				if (Log()) {
					logger::info("FLANK {:08X} '{}' goes round over the {}: {:.0f} to crawl, the first {:.0f} in view ({} rays)", f.id, a->GetName(), roof ? "ceiling" : "walls", search->Best().len, along,
						search->Rays());
				}
				return true;
			}

			const auto state = SpiderClimb::PerchState(f.id);
			if (state == SpiderClimb::Perch::kNone) {
				if (Log()) {
					logger::info("FLANK {:08X} '{}' is on the floor again, {:.0f} from the player", f.id, a->GetName(), Side(a->GetPosition(), me));
				}
				return false;
			}
			SpiderClimb::Pose p;
			SpiderClimb::Get(f.id, p);
			const float limit = Config::Get().fight.knockOff;
			if (p.normal.z < 0.35f && limit > 0.0f && lost > limit * 0.01f * f.hpMax) {
				if (Log()) {
					logger::info("FLANK {:08X} '{}' is knocked off by a hard hit", f.id, a->GetName());
				}
				SpiderClimb::Drop(f.id);
				return false;
			}
			const bool arrived = state == SpiderClimb::Perch::kHolding && !SpiderClimb::Creeping(f.id);

			switch (f.stage) {
			case Stage::kGo:
				if (arrived) {
					if (!Descend(f, a, me, r)) {
						TurnBack(f, a, "no room here", me.z);
					}
					return true;
				}
				{
					// The player looks elsewhere before it has gone past: wait.
					const V3   at = p.anchor + p.normal * 40.0f;
					const bool seen = SpiderClimb::Crawled(f.id) > f.seenTo || InView(v, at, 1.1f, 2.0f, 1.6f);
					// Every place on its way could be seen when it set off, so if something is in between now the player moved.
					f.behind = Clear(r, v.eye, at) ? 0.0f : f.behind + dt;
					f.hidden = seen ? 0.0f : f.hidden + dt;
					const bool wait = f.hidden > 0.35f;
					if (wait != f.paused) {
						f.paused = wait;
						SpiderClimb::Pause(f.id, wait);
					}
					f.waited += wait ? dt : 0.0f;
					if (!TargetOf(a) || f.waited > 6.0f || f.behind > 2.5f || f.t > 25.0f || Side(p.anchor, me) > 1500.0f) {
						TurnBack(f, a, !TargetOf(a) ? "nobody to go round" : f.waited > 6.0f || f.behind > 2.5f ? "out of sight too long" : "took too long", me.z);
					}
				}
				return true;
			case Stage::kBack:
				if (f.search->Run(r, 300)) {
					const auto search = std::move(f.search);
					SpiderClimb::Pause(f.id, false);
					if (!search->Found()) {
						SpiderClimb::Drop(f.id);
						return false;
					}
					auto path = search->Path();
					f.stage = Stage::kDown;
					SpiderClimb::Creep(f.id, path.empty() ? std::vector<SpiderClimb::Way>{ { p.anchor, p.normal } } : std::move(path), search->landing, cfg.speed);
				}
				return true;
			case Stage::kDown:
				if (arrived && !Descend(f, a, me, r)) {
					SpiderClimb::Drop(f.id);
					return false;
				}
				return true;
			default:
				return true;
			}
		}

		void Pick(RE::PlayerCharacter* a_player)
		{
			std::vector<RE::NiPointer<RE::Actor>> spiders;
			View                                  v;
			if (!Outnumbered(a_player, spiders) || !Look(a_player, v)) {
				return;
			}
			std::vector<std::pair<float, RE::Actor*>> fit;
			for (auto& s : spiders) {
				auto*           a = s.get();
				Raycast::Caster r;
				const auto      it = g_again.find(a->GetFormID());
				if ((it != g_again.end() && g_time < it->second) || SpiderLegs::RaceMatches(a->GetRace(), Config::Get().fight.rushRaces) || !r.Init(a) || !Fit(a, a_player, v, r)) {
					continue;
				}
				// The rest have to keep the player busy: someone else on the floor, close.
				if (std::ranges::none_of(spiders, [&](const auto& o) {
						return o.get() != a && !SpiderClimb::Active(o->GetFormID()) && Side(o->GetPosition(), a_player->GetPosition()) < 900.0f;
					})) {
					continue;
				}
				fit.emplace_back(-Side(a->GetPosition(), a_player->GetPosition()) + 200.0f * Roll(), a);  // rather one at the back
			}
			if (fit.empty()) {
				return;
			}
			auto*           a = std::ranges::min_element(fit, {}, [](const auto& e) { return e.first; })->second;
			Raycast::Caster r;
			if (!r.Init(a)) {
				return;
			}
			Flanker f;
			f.handle = a->GetHandle();
			f.id = a->GetFormID();
			f.hp = f.hpMax = Health(a);
			f.search = std::make_unique<SpiderPath::Search>(Round(a, a_player, v, r));
			if (!SpiderClimb::GoTo(a, a->GetPosition(), true)) {
				return;
			}
			g_f = std::move(f);
		}
	}

	void OnFrame(float a_delta)
	{
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		g_time += a_delta;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player || !Config::Get().flank.enabled || !Config::Get().fight.enabled || !SpiderClimb::Enabled()) {
			if (g_f) {
				SpiderClimb::Drop(g_f->id);
			}
			g_f.reset();
			return;
		}
		if (g_f) {
			if (!Update(*g_f, player, a_delta)) {
				if (g_f->stage != Stage::kPlan) {
					Finish(*g_f);
				}
				g_f.reset();
			}
		} else if (g_time > g_next && g_time - g_scanT > 0.5f && !player->IsDead() && !player->IsInKillMove()) {
			g_scanT = g_time;
			Pick(player);
		}
	}

	void Reset()
	{
		g_f.reset();
		g_again.clear();
		g_next = g_time + 4.0f;
	}

	bool Going(RE::FormID a_id) { return g_f && g_f->id == a_id && g_f->stage != Stage::kPlan; }
	bool Busy(RE::FormID a_id) { return g_f && g_f->id == a_id; }
}
