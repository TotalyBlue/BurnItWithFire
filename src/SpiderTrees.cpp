#include "SpiderTrees.h"

#include "AnimMath.h"
#include "Config.h"
#include "SpiderAmbush.h"
#include "SpiderBrood.h"
#include "SpiderLegs.h"
#include "SpiderPath.h"

namespace SpiderTrees
{
	using namespace AnimMath;

	namespace
	{
		struct Small
		{
			RE::ActorHandle handle;
			RE::FormID      id = 0;
			float           full = 1.0f;  // size of its 3D as it was
			float           set = 1.0f;   // what to give SetScale for that
			float           now = 1.0f;   // share of its full size
			float           checkT = 0;
			bool            checked = false, again = false;
		};

		struct Dweller
		{
			RE::ActorHandle                     handle;
			RE::FormID                          id = 0;
			std::string                         name;
			Tree                                tree;
			std::unique_ptr<SpiderPath::Search> search;   // the way to the foot of its tree
			bool                                climbing = false, up = false;
			float                               high = 0;  // where it is, above the ground
			float                               moveT = 0, askT = 0, knownT = -99.0f, fightT = 0, tryT = 0;
			float                               health = 0, nearest = 1e9f;
			int                                 hits = 0;
		};

		struct Memo
		{
			float                   nextT = 0;
			std::vector<RE::FormID> bad;  // trees it could not get to
		};

		std::vector<Small>                   g_small;
		std::vector<Dweller>                 g_d;
		std::unordered_map<RE::FormID, Memo> g_memo;
		std::unordered_map<RE::FormID, bool> g_useless;  // trees without a trunk to hold on to
		float                                g_time = 0, g_scanT = 0, g_forgetT = 0, g_leapT = -99.0f;
		V3                                   g_playerPos{}, g_playerVel{};
		bool                                 g_havePlayer = false;
		int                                  g_logs = 0;

		bool  Log() { return Config::Get().trees.log && g_logs++ < 800; }
		float Roll() { return static_cast<float>(std::rand() % 10000) * 0.0001f; }
		float Health(RE::Actor* a) { return a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth); }
		float Side(const V3& a, const V3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
		float ScaleOf(RE::Actor* a)
		{
			const auto* root = a->Get3D(false);
			return root && root->world.scale > 0.05f ? root->world.scale : 1.0f;
		}
		// The short way round from one direction to another.
		float Around(float a_from, float a_to) { return std::remainder(a_to - a_from, 2.0f * kPi); }
		float TurnOf(const Tree& t, const V3& a_p) { return std::atan2(a_p.x - t.base.x, a_p.y - t.base.y); }

		bool OurKind(RE::Actor* a, RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get().lurk;
			if (!a || a == a_player || a->IsDead() || !a->Is3DLoaded() || !SpiderLegs::RaceMatches(a->GetRace(), cfg.races) || SpiderLegs::RaceMatches(a->GetRace(), cfg.excludeRaces) ||
				SpiderAmbush::Busy(a->GetFormID()) || SpiderBrood::IsYoung(a->GetFormID())) {
				return false;
			}
			const auto* st = a->AsActorState();
			if (!st || st->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal || a->IsPlayerTeammate() || a->IsCommandedActor() ||
				(!SpiderBrood::IsGuest(a->GetFormID()) && (a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kAggression) < 1.0f || !a->IsHostileToActor(a_player)))) {
				return false;
			}
			const auto* cell = a->GetParentCell();
			return cell && !cell->IsInteriorCell();
		}

		// ---- size

		void Size(Small& s, RE::Actor* a, float a_share)
		{
			s.now = a_share;
			a->SetScale(s.set * a_share);
		}

		void Shrink(RE::Actor* a)
		{
			if (Config::Get().trees.size > 0.99f || std::ranges::find(g_small, a->GetFormID(), &Small::id) != g_small.end()) {
				return;
			}
			Small s;
			s.handle = a->GetHandle();
			s.id = a->GetFormID();
			s.full = ScaleOf(a);
			s.set = static_cast<float>(a->GetReferenceRuntimeData().refScale) / 100.0f;
			g_small.push_back(s);
		}

		bool Resize(Small& s, float dt)
		{
			auto  ptr = s.handle.get();
			auto* a = ptr.get();
			if (!a || a->IsDead()) {
				return false;
			}
			if (!a->Is3DLoaded()) {
				a->SetScale(s.set);
				return false;
			}
			if (a->IsInKillMove()) {
				return true;
			}
			// See SpiderSqueeze: SetScale means a share of the size for some spiders and the whole size for others.
			if (!s.checked && s.now < 0.9f && (s.checkT += dt) > 0.15f) {
				s.checked = true;
				const float is = ScaleOf(a) / s.full;
				if (std::fabs(is - s.now) > 0.12f) {
					s.set = s.full;
					s.again = true;
				}
				if (Log()) {
					logger::info("TREES {:08X} size check: wanted {:.2f} of full size, got {:.2f}", s.id, s.now, is);
				}
			}
			const bool  hold = s.now < 0.9f && !s.checked;
			const float to = hold ? s.now : s.now + Clamp(Config::Get().trees.size - s.now, -0.35f * dt, 0.35f * dt);
			if (s.again || std::fabs(to - s.now) > 0.0005f) {
				s.again = false;
				Size(s, a, to);
			}
			return true;
		}

		// ---- getting up there

		void Retry(RE::FormID a_id, float a_wait) { g_memo[a_id].nextT = g_time + a_wait; }

		// Along the bark from where it is, round and up or down at the same time.
		std::vector<SpiderClimb::Way> Spiral(const Tree& t, float a_turn0, float a_high0, float a_turn1, float a_high1)
		{
			const float round = Around(a_turn0, a_turn1), rise = a_high1 - a_high0;
			const int   n = (std::max)(1, static_cast<int>(std::ceil((std::max)(std::fabs(round) / 0.3f, std::fabs(rise) / 45.0f))));
			std::vector<SpiderClimb::Way> out;
			for (int i = 1; i <= n; ++i) {
				const float u = static_cast<float>(i) / static_cast<float>(n);
				out.push_back(Bark(t, a_turn0 + round * u, a_high0 + rise * u));
			}
			return out;
		}

		float Perch(const Tree& t)
		{
			const auto& cfg = Config::Get().trees;
			const float top = (std::min)(cfg.maxHeight, t.top - 60.0f), low = (std::min)(cfg.minHeight, top);
			return low + (top - low) * Roll();
		}

		void Climb(Dweller& d, RE::Actor* a, std::vector<SpiderClimb::Way> a_walk, bool a_there)
		{
			const auto& cfg = Config::Get().trees;
			const auto& t = d.tree;
			const float sc = ScaleOf(a), high = Perch(t);
			const V3    land = t.base + V3{ t.radius + 45.0f * sc, 0, 0 };
			bool        ok = false;
			if (a_there) {
				const float turn = 2.0f * kPi * Roll();
				ok = SpiderClimb::Emerge(a, Bark(t, turn, (std::max)(high - 60.0f, 60.0f)), Spiral(t, turn, (std::max)(high - 60.0f, 60.0f), turn + 0.4f, high), land, cfg.speed);
			} else {
				const V3    from = a_walk.empty() ? a->GetPosition() : a_walk.back().p;
				const float turn = TurnOf(t, from), foot = 12.0f * sc;
				// Up on the side it comes from, then partly round it.
				a_walk.push_back(Bark(t, turn, foot));
				for (auto& w : Spiral(t, turn, foot, turn + (Roll() < 0.5f ? -1.0f : 1.0f) * (0.8f + 1.6f * Roll()), high)) {
					a_walk.push_back(w);
				}
				ok = SpiderClimb::PerchPath(a, std::move(a_walk), land, Config::Get().climb.speed);
			}
			if (!ok) {
				d.id = 0;
				Retry(a->GetFormID(), 8.0f);
				return;
			}
			SpiderClimb::Trunk(d.id, t.base, t.up, t.radius);
			d.climbing = true;
			d.health = Health(a);
			if (Log()) {
				logger::info("TREES {:08X} '{}' {} a tree {:.0f} away: trunk {:.0f} thick, {:.0f} high, hides {:.0f} up", d.id, d.name, a_there ? "is in" : "climbs", Side(a->GetPosition(), t.base),
					2.0f * t.radius, t.top, high);
			}
		}

		void Start(RE::Actor* a, const Tree& a_tree, const Raycast::Caster& r)
		{
			Dweller d;
			d.handle = a->GetHandle();
			d.id = a->GetFormID();
			d.name = a->GetName() ? a->GetName() : "";
			d.tree = a_tree;
			const V3 pos = a->GetPosition();
			// Nobody close enough to see it: it has been up there all along.
			if (Side(pos, g_playerPos) > 1400.0f && Side(a_tree.base, g_playerPos) > 1100.0f) {
				Climb(d, a, {}, true);
			} else {
				Raycast::Hit      h;
				SpiderPath::Query q;
				q.start = pos;
				if (r.CastSolid(pos + V3{ 0, 0, 50.0f }, pos - V3{ 0, 0, 120.0f }, h) && h.normal.z > 0.4f) {
					q.start = h.point;
					q.n = Norm(h.normal, { 0, 0, 1 });
				}
				const V3    goal = a_tree.base;
				const float away = (goal - q.start).Length();
				q.walk = true;
				q.scale = 1.0f;
				q.floorLength = q.maxLength = 1.7f * away + 300.0f;
				q.maxNodes = 2500;
				q.good = a_tree.radius + 75.0f;
				q.toward = [=](const SpiderPath::Node& n) { return 1.15f * (n.p - goal).Length(); };
				q.score = [=](const SpiderPath::Node& n) { return (n.p - goal).Length(); };
				q.valid = [](const Raycast::Caster&, const SpiderPath::Node& n, V3& land) {
					land = n.p;
					return true;
				};
				d.search = std::make_unique<SpiderPath::Search>(std::move(q));
			}
			if (d.id) {
				g_d.push_back(std::move(d));
			}
		}

		void Scan(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get().trees;
			auto*       lists = RE::ProcessLists::GetSingleton();
			auto*       tes = RE::TES::GetSingleton();
			if (!lists || !tes) {
				return;
			}
			for (auto& h : lists->highActorHandles) {
				auto  ptr = h.get();
				auto* a = ptr.get();
				if (!OurKind(a, a_player) || a->IsInCombat() || a->IsInRagdollState() || a->IsInKillMove() || !SpiderLegs::Has(a->GetFormID()) || SpiderClimb::Active(a->GetFormID()) ||
					Busy(a->GetFormID()) || static_cast<int>(g_d.size()) >= cfg.most) {
					continue;
				}
				const RE::FormID id = a->GetFormID();
				auto&            m = g_memo[id];
				const V3         pos = a->GetPosition();
				if (g_time < m.nextT || Side(pos, g_playerPos) < 450.0f) {
					continue;
				}
				Raycast::Caster r;
				if (!r.Init(a)) {
					continue;
				}
				std::vector<std::pair<float, RE::TESObjectREFR*>> around;
				tes->ForEachReferenceInRange(a, cfg.range, [&](RE::TESObjectREFR* a_ref) {
					auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
					if (base && base->Is(RE::FormType::Tree) && a_ref->Is3DLoaded() && !g_useless.contains(a_ref->GetFormID()) &&
						std::ranges::find(m.bad, a_ref->GetFormID()) == m.bad.end() && std::ranges::none_of(g_d, [&](const Dweller& d) { return d.tree.id == a_ref->GetFormID(); })) {
						around.push_back({ Side(a_ref->GetPosition(), pos), a_ref });
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
				std::ranges::sort(around, {}, [](const auto& n) { return n.first; });
				// A few at a time. Ferns and bushes are "trees" too; they are looked at once and never again.
				int  looks = 0;
				Tree tree;
				bool found = false;
				for (auto& [dist, ref] : around) {
					if (Side(ref->GetPosition(), g_playerPos) < 350.0f) {
						continue;
					}
					if (++looks > 12) {
						break;
					}
					if (Measure(r, ref, tree)) {
						found = true;
						break;
					}
					g_useless[ref->GetFormID()] = true;
				}
				if (found) {
					Shrink(a);
					Start(a, tree, r);
				} else {
					m.nextT = g_time + (looks > 12 ? 0.5f : 10.0f);
				}
				return;  // one per scan
			}
		}

		// ---- up there

		bool Knows(const Dweller& d) { return g_time - d.knownT < Config::Get().lurk.memory; }

		void Move(Dweller& d, float a_turn0, float a_turn1, float a_high1, float a_speed)
		{
			const float high = Clamp(a_high1, 90.0f, d.tree.top - 40.0f);
			SpiderClimb::Creep(d.id, Spiral(d.tree, a_turn0, d.high, a_turn1, high), d.tree.base + V3{ d.tree.radius + 30.0f, 0, 0 }, a_speed);
		}

		// Off the trunk at the player, or just down.
		bool Jump(Dweller& d, RE::Actor* a, RE::PlayerCharacter* a_player, const V3& a_at, bool a_bite, const char* a_why)
		{
			Raycast::Caster r;
			Raycast::Hit    h;
			if (!r.Init(a)) {
				return false;
			}
			SpiderClimb::Pose p;
			SpiderClimb::Get(d.id, p);
			const V3 out = Norm(V3{ p.normal.x, p.normal.y, 0.0f }, { 0, 1, 0 });
			V3       to = d.tree.base + out * (d.tree.radius + 130.0f);
			if (a_bite) {
				const V3    at = a_at - p.anchor;
				const float away = std::hypot(at.x, at.y), drop = (std::max)(-at.z, 0.0f);
				const float t = Clamp((std::max)(away / 750.0f, std::sqrt(2.0f * drop / 1370.0f)), 0.35f, 1.0f);
				const V3    then = a_at + V3{ g_playerVel.x, g_playerVel.y, 0.0f } * (0.75f * t);
				const V3    dir = Norm(V3{ then.x - p.anchor.x, then.y - p.anchor.y, 0.0f }, out);
				to = then - dir * (std::min)(75.0f, Side(then, p.anchor));
				to.z = a_at.z;
			}
			if (!r.CastSolid(to + V3{ 0, 0, 120.0f }, to - V3{ 0, 0, 400.0f }, h) || Raycast::IsActorRef(h.ref) || h.normal.z < 0.4f) {
				return false;
			}
			to = h.point;
			const V3 eye = p.anchor + p.normal * 25.0f;
			if (r.CastSolid(eye, to + V3{ 0, 0, 35.0f }, h) && !Raycast::IsActorRef(h.ref)) {
				return false;  // something in between
			}
			if (Log()) {
				logger::info("TREES {:08X} '{}' {} from {:.0f} up: {} (player {:.0f} away)", d.id, d.name, a_bite ? "leaps" : "comes down", p.anchor.z - to.z, a_why, Side(p.anchor, g_playerPos));
			}
			if (!a->IsInCombat() && !a_player->IsDead()) {
				a->StartCombat(a_player);
			}
			SpiderClimb::Leap(d.id, to, a_bite);
			Retry(d.id, 25.0f);
			return true;
		}

		bool Update(Dweller& d, RE::PlayerCharacter* a_player, float dt)
		{
			const auto& cfg = Config::Get().trees;
			auto        ptr = d.handle.get();
			auto*       a = ptr.get();
			if (!a || a->IsDead() || !a->Is3DLoaded()) {
				return false;
			}
			if (d.search) {
				Raycast::Caster r;
				if (a->IsInCombat() || !r.Init(a)) {
					Retry(d.id, 15.0f);
					return false;
				}
				if (!d.search->Run(r, 300)) {
					return true;
				}
				const auto s = std::move(d.search);
				if (!s->Found() || s->BestScore() > d.tree.radius + 130.0f) {
					if (Log()) {
						logger::info("TREES {:08X} '{}' can't get to its tree ({} places, {} rays)", d.id, d.name, s->Nodes(), s->Rays());
					}
					g_memo[d.id].bad.push_back(d.tree.id);
					Retry(d.id, 2.0f);
					return false;
				}
				Climb(d, a, s->Path(), false);
				return d.id != 0;
			}
			const auto state = SpiderClimb::PerchState(d.id);
			if (state == SpiderClimb::Perch::kNone) {
				Retry(d.id, 20.0f);
				return false;
			}
			SpiderClimb::Pose p;
			SpiderClimb::Get(d.id, p);
			d.high = (p.anchor - d.tree.base).Dot(d.tree.up);
			if (state == SpiderClimb::Perch::kMoving && !d.up) {
				if (a->IsInCombat() && d.high < 100.0f) {
					SpiderClimb::Drop(d.id);
					Retry(d.id, 25.0f);
					return false;
				}
				return true;
			}
			if (!d.up) {
				d.up = true;
				d.moveT = g_time + 3.0f + 6.0f * Roll();
			}
			auto* const target = a->IsInCombat() ? a->GetActorRuntimeData().currentCombatTarget.get().get() : nullptr;
			const bool  elsewhere = target && target != a_player;  // fighting someone else
			if (g_time > d.askT) {
				d.askT = g_time + 0.4f;
				if (!elsewhere && (a->IsInCombat() || a->RequestDetectionLevel(a_player) > 0)) {
					if (!Knows(d) && Log()) {
						logger::info("TREES {:08X} '{}' notices the player ({:.0f} away)", d.id, d.name, Side(p.anchor, g_playerPos));
					}
					d.knownT = g_time;
				}
			}
			const float hp = Health(a);
			const bool  hurt = hp < d.health - 1.0f, dead = a_player->IsDead(), knows = Knows(d) && !dead && !elsewhere;
			d.health = hp;
			d.hits += hurt ? 1 : 0;
			d.fightT = a->IsInCombat() ? d.fightT + dt : 0.0f;

			// Head down, the way they wait for something to pass.
			SpiderClimb::LookAt(d.id, d.tree.base + V3{ p.normal.x, p.normal.y, 0.0f } * d.tree.radius);

			const float turn = TurnOf(d.tree, p.anchor), toPlayer = TurnOf(d.tree, g_playerPos), dist = Side(d.tree.base, g_playerPos);
			const bool  moving = SpiderClimb::Creeping(d.id);
			const auto  front = [&] { return std::fabs(Around(turn, toPlayer)) < 0.75f; };

			// Shot at too often, or waited long enough: down, and fight.
			if ((d.hits >= 3 || d.fightT > cfg.patience) && !moving && g_time > d.tryT) {
				if (!Jump(d, a, a_player, g_playerPos, false, d.hits >= 3 ? "shot at" : "out of patience")) {
					SpiderClimb::Drop(d.id);
					Retry(d.id, 25.0f);
				}
				return false;
			}
			// A calm one only slips behind the trunk.
			const bool calm = cfg.calm && !a->IsInCombat() && d.hits == 0 && SpiderBrood::IsGuest(d.id);
			if (calm && knows) {
				if (!moving && dist < 1500.0f && std::fabs(Around(turn, toPlayer + kPi)) > 0.7f) {
					Move(d, turn, toPlayer + kPi, d.high, 90.0f);
				}
				return true;
			}
			if (knows || (hurt && !dead && !elsewhere)) {
				const bool level = std::fabs(g_playerPos.z - d.tree.base.z) < 350.0f;
				const bool passed = d.nearest < 1.4f * cfg.leap && dist > d.nearest + 50.0f;
				d.nearest = (std::min)(d.nearest, dist);
				const bool close = level && (dist < cfg.leap || (dist < 1.9f * cfg.leap && (passed || hurt)));
				if (close && g_time - g_leapT > cfg.gap && g_time > d.tryT) {
					if (front()) {
						d.tryT = g_time + 0.3f;
						if (Jump(d, a, a_player, g_playerPos, true, hurt ? "hurt" : passed ? "player walked past" : "player close")) {
							g_leapT = g_time;
							return false;
						}
					} else if (!moving) {
						// Round to the player's side first, a little lower.
						Move(d, turn, toPlayer, (std::max)(d.high - 30.0f, 130.0f), 330.0f);
					}
					return true;
				}
				// Behind the trunk, out of sight.
				const float hide = toPlayer + kPi;
				if (!moving && !close && std::fabs(Around(turn, hide)) > (hurt ? 0.2f : 0.7f)) {
					Move(d, turn, hide, d.high + (hurt ? 60.0f : 0.0f), hurt ? 300.0f : 130.0f);
				}
				return true;
			}
			d.nearest = 1e9f;
			if (!moving && g_time > d.moveT) {
				d.moveT = g_time + cfg.idlePause * (0.5f + Roll());
				Move(d, turn, turn + (Roll() < 0.5f ? -1.0f : 1.0f) * (0.5f + 1.5f * Roll()), Clamp(d.high + 160.0f * (Roll() - 0.5f), cfg.minHeight, cfg.maxHeight), 55.0f);
			}
			return true;
		}
	}

	SpiderClimb::Way Bark(const Tree& t, float a_turn, float a_high)
	{
		const V3 out = Norm(V3{ std::sin(a_turn), std::cos(a_turn), 0.0f } - t.up * V3{ std::sin(a_turn), std::cos(a_turn), 0.0f }.Dot(t.up), { 0, 1, 0 });
		return { t.base + t.up * (a_high / (std::max)(t.up.z, 0.5f)) + out * t.radius, out };
	}

	bool Measure(const Raycast::Caster& r, RE::TESObjectREFR* a_ref, Tree& a_out)
	{
		const V3     at = a_ref->GetPosition();
		Raycast::Hit h;
		const auto   ours = [&](const Raycast::Hit& a_h) { return a_h.ref ? a_h.ref == a_ref : a_h.layer == RE::COL_LAYER::kTrees; };
		// The middle and thickness of the trunk at some height, from four sides.
		const auto slice = [&](const V3& a_mid, V3& a_c, float& a_r) {
			const float reach = 170.0f;
			float       w[2]{};
			a_c = a_mid;
			for (int k = 0; k < 2; ++k) {
				const V3 dir = k ? V3{ 0, 1, 0 } : V3{ 1, 0, 0 };
				float    side[2]{};
				for (int s = 0; s < 2; ++s) {
					const V3 d = dir * (s ? -1.0f : 1.0f);
					if (!r.CastSolid(a_c + d * reach, a_c - d * 40.0f, h) || !ours(h)) {
						return false;
					}
					side[s] = (h.point - a_c).Dot(dir);
				}
				w[k] = 0.5f * (side[0] - side[1]);
				a_c = a_c + dir * (0.5f * (side[0] + side[1]));
			}
			a_r = 0.5f * (w[0] + w[1]);
			return w[0] > 5.0f && w[1] > 5.0f && w[0] < 2.2f * w[1] && w[1] < 2.2f * w[0] && a_r < 95.0f;
		};
		V3    lo, hi, c;
		float r0 = 0, r1 = 0, rc = 0;
		if (!slice(at + V3{ 0, 0, 110.0f }, lo, r0) || !slice(lo + V3{ 0, 0, 170.0f }, hi, r1) || r1 > 1.8f * r0 || r0 > 2.2f * r1) {
			return false;
		}
		a_out = {};
		a_out.id = a_ref->GetFormID();
		a_out.up = Norm(hi - lo, { 0, 0, 1 });
		if (a_out.up.z < 0.93f) {
			return false;  // leaning or fallen
		}
		a_out.radius = 0.5f * (r0 + r1);
		// The ground at its foot.
		float ground = 0.0f;
		int   n = 0;
		for (int k = 0; k < 4; ++k) {
			const float ang = static_cast<float>(k) * 0.5f * kPi;
			const V3    q = lo + V3{ std::sin(ang), std::cos(ang), 0.0f } * (a_out.radius + 25.0f);
			if (r.CastSolid(q, q - V3{ 0, 0, 400.0f }, h) && !Raycast::IsActorRef(h.ref) && !ours(h)) {
				ground += h.point.z;
				++n;
			}
		}
		if (!n) {
			return false;
		}
		ground /= static_cast<float>(n);
		a_out.base = lo + a_out.up * ((ground - lo.z) / a_out.up.z);
		// How far up is it straight, with nothing pressed against it?
		a_out.top = hi.z - ground;
		for (float z = hi.z + 70.0f; z - ground < 640.0f; z += 70.0f) {
			const V3 q = a_out.base + a_out.up * ((z - ground) / a_out.up.z);
			if (!slice(q, c, rc) || (c - q).Length() > 9.0f || rc < 0.5f * a_out.radius) {
				break;
			}
			a_out.top = z - ground;
		}
		return a_out.top > Config::Get().trees.minHeight + 40.0f;
	}

	void OnFrame(float a_delta)
	{
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		g_time += a_delta;
		const auto& cfg = Config::Get().trees;
		auto*       player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded()) {
			g_havePlayer = false;
			return;
		}
		if (!cfg.enabled || !SpiderClimb::Enabled()) {
			for (const auto& d : g_d) {
				SpiderClimb::Drop(d.id);
			}
			OnSave();
			g_d.clear();
			g_small.clear();
			return;
		}
		const V3 pp = player->GetPosition(), moved = pp - g_playerPos;
		g_playerVel = g_havePlayer && moved.Length() < 300.0f ? g_playerVel + (moved * (1.0f / a_delta) - g_playerVel) * (1.0f - std::exp(-a_delta / 0.15f)) : V3{};
		g_playerPos = pp;
		g_havePlayer = true;

		std::erase_if(g_small, [&](Small& s) { return !Resize(s, a_delta); });
		std::erase_if(g_d, [&](Dweller& d) { return !Update(d, player, a_delta); });
		if (g_time - g_forgetT > 60.0f) {
			g_forgetT = g_time;
			g_useless.clear();  // some may just not have been loaded all the way
		}
		if (g_time - g_scanT > 0.5f) {
			g_scanT = g_time;
			const auto* cell = player->GetParentCell();
			if (cell && !cell->IsInteriorCell()) {
				Scan(player);
			}
		}
	}

	void OnSave()
	{
		for (auto& s : g_small) {
			auto ptr = s.handle.get();
			if (auto* a = ptr.get(); a && !a->IsDead()) {
				a->SetScale(s.set);  // small again on the next frame
				s.again = true;
			}
		}
	}

	void Reset()
	{
		g_small.clear();
		g_d.clear();
		g_memo.clear();
		g_useless.clear();
		g_havePlayer = false;
		g_leapT = -99.0f;
		g_logs = 0;
	}

	bool Busy(RE::FormID a_id) { return std::ranges::find(g_d, a_id, &Dweller::id) != g_d.end(); }
}
