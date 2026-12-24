#include "SpiderSqueeze.h"

#include "AnimMath.h"
#include "Config.h"
#include "SpiderAttack.h"
#include "SpiderClimb.h"
#include "SpiderLegs.h"
#include "SpiderPath.h"

namespace SpiderSqueeze
{
	using namespace AnimMath;

	namespace
	{
		constexpr float kSmallest = 0.42f;

		struct Big
		{
			RE::ActorHandle                     handle;
			RE::FormID                          id = 0;
			float                               full = 1.0f;    // size of its 3D when it is not tucked in
			float                               set = 1.0f;     // what to give SetScale for that
			float                               now = 1.0f, want = 1.0f;  // share of its full size
			float                               best = 1e9f, still = 0, wait = 0, lookT = 0, checkT = 0;
			bool                                going = false, checked = false;
			std::unique_ptr<SpiderPath::Search> search;
			V3                                  from{};
			bool                                homeward = false;
			float                               meetT = 0;
		};
		// It squeezes through to reach someone for the first time. Once they have met, it does not come after them through
		// tunnels it was not made for; if it is outside its place by then it goes back.
		struct Known
		{
			V3   home{};
			bool met = false;
		};
		std::unordered_map<RE::FormID, Known> g_known;
		std::vector<Big> g_b;
		float            g_time = 0, g_scanT = 0;

		bool Log() { return Config::Get().fight.log; }

		RE::Actor* TargetOf(RE::Actor* a)
		{
			auto* t = a->IsInCombat() ? a->GetActorRuntimeData().currentCombatTarget.get().get() : nullptr;
			return t && !t->IsDead() && t->Is3DLoaded() ? t : nullptr;
		}

		// How much of its full size fits here.
		float Fits(const Raycast::Caster& r, const V3& a_at, const V3& a_up, const V3& a_fwd, float a_full)
		{
			Raycast::Hit h;
			const auto   reach = [&](const V3& a_from, const V3& a_dir, float a_len) {
				return r.CastSolid(a_from, a_from + a_dir * a_len, h) && !Raycast::IsActorRef(h.ref) ? (h.point - a_from).Length() : a_len;
			};
			const V3    right = a_fwd.Cross(a_up);
			const float high = reach(a_at + a_up * 4.0f, a_up, 200.0f * a_full) + 4.0f;
			const V3    hub = a_at + a_up * (std::min)(30.0f * a_full, 0.5f * high);
			const float wide = reach(hub, right, 130.0f * a_full) + reach(hub, right * -1.0f, 130.0f * a_full);
			return Clamp((std::min)(wide / (124.0f * a_full), high / (62.0f * a_full)), kSmallest, 1.0f);
		}

		void Size(Big& b, RE::Actor* a, float a_share)
		{
			b.now = a_share;
			a->SetScale(b.set * a_share);
		}

		SpiderPath::Query Through(RE::Actor* a, const V3& a_goal, const Raycast::Caster& r)
		{
			SpiderPath::Query q;
			const V3          pos = a->GetPosition(), goal = a_goal;
			Raycast::Hit      h;
			q.start = pos;
			if (r.CastSolid(pos + V3{ 0, 0, 50.0f }, pos - V3{ 0, 0, 120.0f }, h) && h.normal.z > 0.4f) {
				q.start = h.point;
				q.n = Norm(h.normal, { 0, 0, 1 });
			}
			q.walk = true;
			q.scale = 1.25f;
			q.floorLength = q.maxLength = 7000.0f;
			q.maxNodes = 7000;
			q.good = 210.0f;
			q.toward = [=](const SpiderPath::Node& n) { return 1.15f * (n.p - goal).Length(); };
			q.score = [=](const SpiderPath::Node& n) { return (n.p - goal).Length(); };
			q.valid = [](const Raycast::Caster&, const SpiderPath::Node& n, V3& land) {
				land = n.p;
				return true;
			};
			return q;
		}

		bool Update(Big& b, float dt)
		{
			const auto& cfg = Config::Get().fight;
			auto        ptr = b.handle.get();
			auto*       a = ptr.get();
			if (!a || !a->Is3DLoaded() || a->IsDead()) {
				if (a && b.now < 0.999f && !a->IsDead()) {
					a->SetScale(b.set);
				}
				return false;
			}
			const auto* root = a->Get3D(false);
			if (!root || a->IsInKillMove()) {
				return true;
			}
			// Some sizes come from the race, some from the actor. If the first small change did not do what it should, SetScale
			// wants the whole size and not a share of it.
			if (!b.checked && b.now < 0.97f && (b.checkT += dt) > 0.15f) {
				b.checked = true;
				const float is = root->world.scale / b.full;
				if (std::fabs(is - b.now) > 0.12f) {
					b.set = b.full;
					Size(b, a, b.now);
				}
				if (Log()) {
					logger::info("SQUEEZE {:08X} size check: wanted {:.2f} of full size, got {:.2f}", b.id, b.now, is);
				}
			}

			Raycast::Caster r;
			if (!r.Init(a)) {
				return true;
			}
			const bool active = SpiderClimb::Active(b.id);
			if (b.going && !active) {
				b.going = false;
				b.best = 1e9f;
				b.still = 0.0f;
			}
			// How tight is it here and just ahead?
			if (b.going || b.now < 0.999f) {
				if ((b.lookT -= dt) <= 0.0f) {
					b.lookT = 0.1f;
					SpiderClimb::Pose p;
					V3                at = a->GetPosition(), up{ 0, 0, 1 }, fwd{ std::sin(a->data.angle.z), std::cos(a->data.angle.z), 0.0f };
					if (SpiderClimb::Get(b.id, p)) {
						at = p.anchor;
						up = p.normal;
						fwd = p.fwd;
					}
					b.want = up.z > 0.3f ? Fits(r, at, up, fwd, b.full) : 1.0f;
					for (const float ahead : { 90.0f, 180.0f }) {
						Raycast::Hit h;
						const V3     q = at + fwd * ahead;
						if (up.z > 0.3f && r.CastSolid(q + up * 45.0f, q - up * 90.0f, h) && h.normal.z > 0.3f) {
							b.want = (std::min)(b.want, Fits(r, h.point, Norm(h.normal, up), fwd, b.full));
						}
					}
				}
				const float to = b.now + Clamp(b.want - b.now, -0.9f * dt, 0.35f * dt);
				if (std::fabs(to - b.now) > 0.0005f) {
					Size(b, a, to > 0.995f ? 1.0f : to);
				}
			}

			auto* t = TargetOf(a);
			auto& known = g_known[b.id];
			if (t && !known.met && (b.meetT -= dt) <= 0.0f) {
				b.meetT = 0.3f;
				Raycast::Hit h;
				const V3     eye = a->GetPosition() + V3{ 0, 0, 45.0f }, there = t->GetPosition() + V3{ 0, 0, 70.0f };
				if ((there - eye).Length() < 450.0f && (!r.CastSolid(eye, there, h) || Raycast::IsActorRef(h.ref))) {
					known.met = true;
					if (Log()) {
						logger::info("SQUEEZE {:08X} '{}' has met its target: no more squeezing after it", b.id, a->GetName());
					}
				}
			}
			if (b.going) {
				if (!t || (t->GetPosition() - a->GetPosition()).Length() < 190.0f * b.full * 0.75f || a->IsInRagdollState() ||
					(b.homeward && SpiderClimb::PerchState(b.id) == SpiderClimb::Perch::kHolding)) {
					SpiderClimb::Stop(b.id);  // there: the game takes over
					b.going = false;
					b.wait = 1.0f;
				}
				return true;
			}
			if (b.search) {
				if (active || !t) {
					b.search.reset();
					return true;
				}
				if (!b.search->Run(r, 1200)) {
					return true;
				}
				const auto  search = std::move(b.search);
				const float was = (a->GetPosition() - (b.homeward ? known.home : V3(t->GetPosition()))).Length();
				auto        path = search->Found() ? search->Path() : std::vector<SpiderClimb::Way>{};
				if (path.empty() || search->BestScore() > was - 120.0f || !SpiderClimb::PerchPath(a, std::move(path), search->landing, 270.0f)) {
					if (Log()) {
						logger::info("SQUEEZE {:08X} '{}' is stuck and sees no way through ({} places, {} rays)", b.id, a->GetName(), search->Nodes(), search->Rays());
					}
					b.wait = 5.0f;
					return true;
				}
				b.going = true;
				if (Log()) {
					logger::info("SQUEEZE {:08X} '{}' was stuck {:.0f} from its {}: makes its own way, {:.0f} long ({} rays)", b.id, a->GetName(), was, b.homeward ? "home" : "target", search->Best().len, search->Rays());
				}
				return true;
			}
			b.wait -= dt;
			if (!t || active || b.wait > 0.0f || SpiderAttack::Attacking(a) || a->IsInRagdollState() || !SpiderLegs::Has(b.id)) {
				b.best = 1e9f;
				b.still = 0.0f;
				return t || b.now < 0.999f;
			}
			// Stuck: far from its target and not getting nearer.
			const float d = (t->GetPosition() - a->GetPosition()).Length();
			if (d < b.best - 30.0f) {
				b.best = d;
				b.still = 0.0f;
			}
			b.still += dt;
			if (b.still > 1.0f && d > 260.0f && d < 4000.0f && (a->GetPosition() - b.from).Length() < 60.0f) {
				b.still = 0.0f;
				b.homeward = known.met;
				if (!known.met) {
					b.search = std::make_unique<SpiderPath::Search>(Through(a, t->GetPosition(), r));
				} else if ((a->GetPosition() - known.home).Length() > 900.0f || (b.now < 0.97f && (a->GetPosition() - known.home).Length() > 250.0f)) {
					b.search = std::make_unique<SpiderPath::Search>(Through(a, known.home, r));
				}
			}
			if (b.still < dt * 1.5f) {
				b.from = a->GetPosition();
			}
			(void)cfg;
			return true;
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
				if (!a || a->IsDead() || !a->Is3DLoaded() || !a->IsInCombat() || !SpiderLegs::RaceMatches(a->GetRace(), Config::Get().fight.races) ||
					std::ranges::find(g_b, a->GetFormID(), &Big::id) != g_b.end()) {
					continue;
				}
				const auto* root = a->Get3D(false);
				if (!root || root->world.scale < 1.1f) {
					continue;
				}
				Big b;
				b.handle = a->GetHandle();
				b.id = a->GetFormID();
				b.full = root->world.scale;
				b.set = static_cast<float>(a->GetReferenceRuntimeData().refScale) / 100.0f;
				b.from = a->GetPosition();
				g_known.try_emplace(b.id, Known{ b.from });
				g_b.push_back(std::move(b));
			}
		}
	}

	void OnFrame(float a_delta)
	{
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		g_time += a_delta;
		if (!Config::Get().fight.enabled || !Config::Get().fight.squeeze || !SpiderClimb::Enabled()) {
			OnSave();
			g_b.clear();
			return;
		}
		if (g_time - g_scanT > 0.5f) {
			g_scanT = g_time;
			Scan();
		}
		std::erase_if(g_b, [&](Big& b) { return !Update(b, a_delta); });
	}

	void OnSave()
	{
		for (auto& b : g_b) {
			auto ptr = b.handle.get();
			if (auto* a = ptr.get(); a && b.now < 0.999f) {
				a->SetScale(b.set);  // tucked in again on the next frame
				b.lookT = 0.0f;
			}
		}
	}

	void Reset()
	{
		g_b.clear();
		g_known.clear();
	}

	bool Handles(RE::Actor* a_actor, float a_scale)
	{
		const auto& cfg = Config::Get().fight;
		if (!cfg.enabled || !cfg.squeeze || !a_actor) {
			return false;
		}
		const auto  it = std::ranges::find(g_b, a_actor->GetFormID(), &Big::id);
		const auto* root = a_actor->Get3D(false);
		const float full = it != g_b.end() ? it->full : root ? root->world.scale : 1.0f;
		return full >= (std::max)(a_scale, 1.1f) && SpiderLegs::RaceMatches(a_actor->GetRace(), cfg.races);
	}

	bool Busy(RE::FormID a_id)
	{
		const auto it = std::ranges::find(g_b, a_id, &Big::id);
		return it != g_b.end() && (it->going || it->search);
	}
}
