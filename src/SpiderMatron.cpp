#include "SpiderMatron.h"

#include "AnimMath.h"
#include "Config.h"
#include "SpiderAmbush.h"
#include "SpiderAttack.h"
#include "SpiderBrood.h"
#include "SpiderClimb.h"
#include "SpiderLegs.h"
#include "SpiderPath.h"
#include "SpiderSqueeze.h"

namespace SpiderMatron
{
	using namespace AnimMath;

	namespace
	{
		struct Giant
		{
			RE::ActorHandle                     handle;
			RE::FormID                          id = 0;
			float                               wait = 5.0f, hp = -1.0f, hpMax = 1.0f, t = 0;
			bool                                backing = false, calling = false;
			int                                 come = 0;     // young still to come out
			float                               comeT = 0;
			std::unique_ptr<SpiderPath::Search> search;
		};
		std::vector<Giant> g_g;
		float              g_time = 0, g_scanT = 0;
		int                g_logs = 0;

		bool  Log() { return Config::Get().fight.log && g_logs++ < 300; }
		float Roll() { return static_cast<float>(std::rand() % 10000) * 0.0001f; }
		float Side(const V3& a, const V3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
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

		// Somewhere on the ground farther from the target, never past it, with room for all of her.
		std::unique_ptr<SpiderPath::Search> Away(RE::Actor* a, const V3& a_from, const Raycast::Caster& r)
		{
			const float       sc = ScaleOf(a);
			SpiderPath::Query q;
			Raycast::Hit      h;
			const V3          pos = a->GetPosition();
			q.start = pos;
			if (r.CastSolid(pos + V3{ 0, 0, 50.0f }, pos - V3{ 0, 0, 120.0f }, h) && h.normal.z > 0.4f) {
				q.start = h.point;
				q.n = Norm(h.normal, { 0, 0, 1 });
			}
			const V3    foe = a_from;
			const float now = Side(q.start, foe), want = Clamp(now + 420.0f, 620.0f, 950.0f);
			q.walk = true;
			q.scale = (std::min)(sc, 1.5f);
			q.floorLength = q.maxLength = 1000.0f;
			q.maxNodes = 500;
			q.good = 60.0f;
			q.allow = [=](const V3& p) { return Side(p, foe) > now - 30.0f; };
			q.toward = [=](const SpiderPath::Node& n) { return std::fabs(want - Side(n.p, foe)); };
			q.score = [=](const SpiderPath::Node& n) { return n.n.z > 0.8f && Side(n.p, foe) > now + 140.0f ? std::fabs(want - Side(n.p, foe)) : 1e9f; };
			q.valid = [=](const Raycast::Caster& ray, const SpiderPath::Node& n, V3& land) {
				land = n.p;
				const V3 hub = n.p + n.n * (32.0f * sc);
				for (int k = 0; k < 6; ++k) {
					const float ang = static_cast<float>(k) * kPi / 3.0f;
					if (!Clear(ray, hub, hub + V3{ std::sin(ang), std::cos(ang), 0.0f } * (62.0f * sc))) {
						return false;
					}
				}
				return Clear(ray, hub, foe + V3{ 0, 0, 70.0f });  // she keeps an eye on it
			};
			return std::make_unique<SpiderPath::Search>(std::move(q));
		}

		void Rest(Giant& g, float a_share = 1.0f) { g.wait = Config::Get().fight.callEvery * a_share * (0.8f + 0.4f * Roll()); }

		void Call(Giant& g, RE::Actor* a)
		{
			const auto& cfg = Config::Get();
			const int   room = (std::max)(0, cfg.young.most - SpiderBrood::Alive());
			g.come = (std::min)(room, (std::max)(1, cfg.fight.call - static_cast<int>(Roll() * 2.0f)));
			g.comeT = 0.25f;
			g.calling = true;
			g.t = 0.0f;
			if (Log()) {
				logger::info("FIGHT {:08X} '{}' calls {} young", g.id, a->GetName(), g.come);
			}
		}

		// One more from behind her.
		void Next(RE::Actor* a, RE::Actor* a_target)
		{
			Raycast::Caster r;
			Raycast::Hit    h;
			if (!r.Init(a)) {
				return;
			}
			const float sc = ScaleOf(a), yaw = a->data.angle.z;
			const V3    pos = a->GetPosition(), fwd{ std::sin(yaw), std::cos(yaw), 0.0f }, right{ fwd.y, -fwd.x, 0.0f };
			const V3    hub = pos + V3{ 0, 0, 22.0f * sc };
			V3          at = hub - fwd * (42.0f * sc) + right * ((Roll() - 0.5f) * 50.0f * sc);
			if (!Clear(r, hub, at)) {
				at = hub;
			}
			if (r.CastSolid(at, at - V3{ 0, 0, 120.0f }, h) && !Raycast::IsActorRef(h.ref) && h.normal.z > 0.5f) {
				SpiderBrood::Call(a, h.point + V3{ 0, 0, 3.0f }, a_target);
			}
		}

		bool Update(Giant& g, float dt)
		{
			const auto& cfg = Config::Get();
			auto        ptr = g.handle.get();
			auto*       a = ptr.get();
			if (!a || a->IsDead() || !a->Is3DLoaded()) {
				return false;
			}
			const float hp = a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth), lost = g.hp < 0.0f ? 0.0f : g.hp - hp;
			g.hp = hp;
			g.hpMax = (std::max)(g.hpMax, hp);
			g.t += dt;
			auto*      t = TargetOf(a);
			const bool held = SpiderClimb::Active(g.id);
			if (!t || a->IsInKillMove() || t->IsInKillMove() || a->IsInRagdollState()) {
				if (held && (g.backing || g.calling)) {
					SpiderClimb::Stop(g.id);
				}
				g.backing = g.calling = false;
				g.search.reset();
				g.wait = (std::max)(g.wait, 2.0f);
				return t || a->IsInCombat();
			}
			if (g.backing) {
				const auto state = SpiderClimb::PerchState(g.id);
				SpiderClimb::LookAt(g.id, t->GetPosition());
				if (state == SpiderClimb::Perch::kNone || state == SpiderClimb::Perch::kHolding || g.t > 7.0f) {
					g.backing = false;
					Call(g, a);
				}
				return true;
			}
			if (g.calling) {
				SpiderClimb::LookAt(g.id, t->GetPosition());
				if ((g.comeT -= dt) <= 0.0f && g.come > 0) {
					g.comeT = 0.35f;
					--g.come;
					Next(a, t);
				}
				if (g.come <= 0 && g.t > 1.2f) {
					g.calling = false;
					if (held) {
						SpiderClimb::Stop(g.id);
					}
					Rest(g);
				}
				return true;
			}
			// A hard hit makes her want it sooner.
			g.wait -= dt + (lost > 0.08f * g.hpMax ? 2.5f : 0.0f);
			if (g.search) {
				Raycast::Caster r;
				if (held || !r.Init(a)) {
					g.search.reset();
					return true;
				}
				if (!g.search->Run(r, 300)) {
					return true;
				}
				const auto  s = std::move(g.search);
				const float was = Side(a->GetPosition(), t->GetPosition());
				if (s->Found() && SpiderClimb::PerchPath(a, s->Path(), s->landing, cfg.fight.backOff)) {
					SpiderClimb::Backwards(g.id, true);
					g.backing = true;
					g.t = 0.0f;
					if (Log()) {
						logger::info("FIGHT {:08X} '{}' backs off {:.0f}, from {:.0f} to {:.0f} away ({} rays)", g.id, a->GetName(), s->Best().len, was, Side(s->Best().p, t->GetPosition()),
							s->Rays());
					}
				} else {
					Call(g, a);  // no room to back off: call them right here
				}
				return true;
			}
			if (g.wait > 0.0f || held || SpiderAttack::Attacking(a) || !SpiderLegs::Has(g.id) || SpiderSqueeze::Busy(g.id) || SpiderAmbush::Busy(g.id)) {
				return true;
			}
			const float d = Side(a->GetPosition(), t->GetPosition());
			if (!cfg.young.enabled || cfg.fight.call <= 0 || d > 1600.0f || SpiderBrood::Alive() >= cfg.young.most || SpiderBrood::CalledBy(g.id) > 1) {
				g.wait = 1.5f;
				return true;
			}
			Raycast::Caster r;
			if (!r.Init(a)) {
				return true;
			}
			if (d < 700.0f) {
				g.search = Away(a, t->GetPosition(), r);
			} else {
				Call(g, a);  // far enough, or it can't get at its target
			}
			return true;
		}

		void Scan()
		{
			const auto& cfg = Config::Get().fight;
			auto*       lists = RE::ProcessLists::GetSingleton();
			if (!lists) {
				return;
			}
			for (auto& h : lists->highActorHandles) {
				auto  ptr = h.get();
				auto* a = ptr.get();
				if (!a || a->IsDead() || !a->Is3DLoaded() || !SpiderLegs::RaceMatches(a->GetRace(), cfg.races) || !SpiderLegs::RaceMatches(a->GetRace(), cfg.rushRaces) || a->IsPlayerTeammate() ||
					a->IsCommandedActor() || !TargetOf(a) || std::ranges::find(g_g, a->GetFormID(), &Giant::id) != g_g.end()) {
					continue;
				}
				Giant g;
				g.handle = a->GetHandle();
				g.id = a->GetFormID();
				g.wait = 4.0f + 3.0f * Roll();
				g_g.push_back(std::move(g));
			}
		}
	}

	void OnFrame(float a_delta)
	{
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		g_time += a_delta;
		const auto& cfg = Config::Get().fight;
		if (!cfg.enabled || cfg.giantsClimb || !SpiderClimb::Enabled()) {
			for (const auto& g : g_g) {
				if (g.backing || g.calling) {
					SpiderClimb::Stop(g.id);
				}
			}
			g_g.clear();
			return;
		}
		if (g_time - g_scanT > 0.5f) {
			g_scanT = g_time;
			Scan();
		}
		std::erase_if(g_g, [&](Giant& g) { return !Update(g, a_delta); });
	}

	void Reset()
	{
		g_g.clear();
		g_logs = 0;
	}

	bool Busy(RE::FormID a_id)
	{
		const auto it = std::ranges::find(g_g, a_id, &Giant::id);
		return it != g_g.end() && (it->backing || it->calling);
	}
}
