#include "SpiderLurk.h"
#include "AnimMath.h"
#include "Config.h"
#include "SpiderClimb.h"
#include "SpiderLegs.h"

namespace SpiderLurk
{
	using namespace AnimMath;

	namespace
	{
		constexpr float kScanEvery = 0.5f;
		constexpr float kGravity = 1370.0f;  // game units / s^2, only used to lead a moving player
		constexpr int   kMaxFails = 3;
		constexpr int   kMaxLogs = 1500;

		struct Lurker
		{
			RE::ActorHandle handle;
			RE::FormID      id = 0;
			std::string     name;
			Plan            plan;
			bool            holding = false;
			float           health = 0, fightT = 0, nearest = 1e9f, lastThen = 1e9f;
			float           moveT = 0;  // when it may creep on
			int             moves = 0;
		};

		struct Memo
		{
			bool  rolled = false, willing = false;
			int   fails = 0;
			float nextT = 0;
		};

		std::vector<Lurker>                  g_l;
		std::unordered_map<RE::FormID, Memo> g_memo;
		float                                g_time = 0, g_scanT = 0, g_dropT = -99.0f, g_creepT = -99.0f;
		V3                                   g_playerPos{}, g_playerVel{};
		bool                                 g_havePlayer = false;
		int                                  g_logs = 0;

		bool Log() { return Config::Get().lurk.log && g_logs++ < kMaxLogs; }

		bool Matches(const RE::TESRace* a_race, const std::vector<std::string>& a_pats)
		{
			const auto lower = [](std::string a_s) {
				std::ranges::transform(a_s, a_s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
				return a_s;
			};
			const char*       id = a_race ? a_race->formEditorID.c_str() : nullptr;
			const std::string edid = lower(id ? id : "");
			return std::ranges::any_of(a_pats, [&](const std::string& p) { return !p.empty() && edid.find(lower(p)) != std::string::npos; });
		}

		float Health(RE::Actor* a) { return a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth); }

		// The kind of spider that lurks, whatever it is doing right now. Also used to count the group.
		bool OurKind(RE::Actor* a, RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get().lurk;
			if (!a || a == a_player || a->IsDead() || !a->Is3DLoaded()) {
				return false;
			}
			if (!Matches(a->GetRace(), cfg.races) || Matches(a->GetRace(), cfg.excludeRaces)) {
				return false;
			}
			// Leave alone: pets, summons, and spiders waiting in one of the game's own scripted ambushes.
			const auto* st = a->AsActorState();
			if (!st || st->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal || a->IsPlayerTeammate() || a->IsCommandedActor() ||
				a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kAggression) < 1.0f || !a->IsHostileToActor(a_player)) {
				return false;
			}
			const auto* cell = a->GetParentCell();
			if (!cell || (cfg.interiorOnly && !cell->IsInteriorCell())) {
				return false;
			}
			return true;
		}

		bool Eligible(RE::Actor* a, RE::PlayerCharacter* a_player)
		{
			if (!OurKind(a, a_player) || a->IsInCombat() || a->IsInRagdollState() || !SpiderLegs::Has(a->GetFormID()) || SpiderClimb::Active(a->GetFormID())) {
				return false;
			}
			const V3 d = a->GetPosition() - g_playerPos;
			return std::hypot(d.x, d.y) >= Config::Get().lurk.minStart;
		}

		bool Sees(RE::Actor* a, const V3& a_from, const V3& a_to)
		{
			Raycast::Caster r;
			Raycast::Hit    h;
			return r.Init(a) && (!r.CastSolid(a_from, a_to, h) || Raycast::IsActorRef(h.ref));
		}

		// Why it should let go now, or nullptr to keep waiting.
		const char* DropReason(RE::Actor* a, Lurker& l, RE::PlayerCharacter* a_player, float a_dt)
		{
			const auto& cfg = Config::Get().lurk;
			const float hp = Health(a);
			if (hp < l.health - 1.0f) {
				return "hurt";
			}
			l.health = (std::max)(l.health, hp);
			if (a->IsInCombat()) {
				l.fightT += a_dt;
				// Past its patience it closes in on the ceiling first; this is for when it can't get there.
				if (l.fightT > cfg.patience * (cfg.stalk ? 2.0f : 1.0f) && g_time - g_dropT > cfg.dropGap) {
					return "out of patience";
				}
			} else {
				l.fightT = 0.0f;
			}

			const float drop = l.plan.spot.z - g_playerPos.z;
			if (drop < 0.5f * cfg.minHeight || a_player->IsDead() || g_time - g_dropT < cfg.dropGap) {
				return nullptr;
			}
			const V3    to = g_playerPos - l.plan.spot;
			const float now = std::hypot(to.x, to.y);
			// Lead the player by the time the fall takes.
			const float fall = (std::min)(std::sqrt(2.0f * drop / kGravity), 0.9f);
			const float then = std::hypot(to.x + g_playerVel.x * fall, to.y + g_playerVel.y * fall);

			// Inside the trigger circle: wait for the best moment, which is dead on target or when it stops improving.
			const bool under = then < cfg.trigger && (then < cfg.trigger * 0.3f || then > l.lastThen - 0.5f);
			l.lastThen = then;
			// Walked past without quite passing underneath: drop behind them.
			const bool past = l.nearest < cfg.trigger * 1.25f && now > l.nearest + 60.0f && now < cfg.trigger * 2.5f;
			l.nearest = now < cfg.trigger * 4.0f ? (std::min)(l.nearest, now) : 1e9f;
			if (!under && !past) {
				return nullptr;
			}
			const V3 eye = l.plan.spot - V3{ 0, 0, 40.0f };
			if (!Sees(a, eye, g_playerPos + V3{ 0, 0, 60.0f })) {
				return nullptr;
			}
			return under ? "player underneath" : "player walked past";
		}

		// Creeps toward the player in short moves and stops a little way off, without dropping. Once a fight has gone on
		// long enough it comes all the way.
		void Stalk(RE::Actor* a, Lurker& l, RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get().lurk;
			if (!cfg.stalk || a_player->IsDead()) {
				return;
			}
			SpiderClimb::LookAt(l.id, g_playerPos);
			if (SpiderClimb::Creeping(l.id) || g_time < l.moveT || g_time == g_creepT) {
				return;
			}
			const bool  closing = l.fightT > cfg.patience;
			const V3    to = g_playerPos - l.plan.spot;
			const float now = std::hypot(to.x, to.y), stop = closing ? 0.0f : cfg.stalkStop;
			const float height = -to.z;
			if (now > cfg.stalkRange || now < stop + 60.0f || height < 0.5f * cfg.minHeight || height > cfg.maxHeight + 300.0f) {
				return;
			}
			g_creepT = g_time;  // one search per frame
			l.moveT = g_time + (closing ? 0.3f : cfg.stalkPause * (0.5f + static_cast<float>(std::rand() % 1000) * 0.001f));
			Raycast::Caster r;
			if (!r.Init(a)) {
				return;
			}
			std::vector<V3> taken;
			for (const auto& o : g_l) {
				if (o.id != l.id) {
					taken.push_back(o.plan.spot);
					taken.push_back(o.plan.goal);
				}
			}
			const auto* root = a->Get3D(false);
			const float sc = root && root->world.scale > 0.05f ? root->world.scale : 1.0f;
			const V3    side{ -to.x / now, -to.y / now, 0.0f };
			V3          spot, landing;
			if (!FindCreep(r, l.plan.spot, sc, g_playerPos + side * stop, g_playerPos.z, taken, spot, landing)) {
				l.moveT += 1.5f;
				return;
			}
			l.plan.goal = spot;
			if (Log()) {
				logger::info("LURK {:08X} '{}' creeps {:.0f} closer along the ceiling (player {:.0f} away{})", l.id, l.name, (spot - l.plan.spot).Length(), now, closing ? ", closing in" : "");
			}
			SpiderClimb::Creep(l.id, spot, landing, cfg.stalkSpeed * (closing ? 2.0f : 1.0f));
			++l.moves;
		}

		void Retry(RE::FormID a_id, bool a_failed)
		{
			auto& m = g_memo[a_id];
			m.nextT = g_time + Config::Get().lurk.cooldown;
			m.fails += a_failed ? 1 : 0;
		}

		bool Update(Lurker& l, RE::PlayerCharacter* a_player, float a_dt)
		{
			auto  ptr = l.handle.get();
			auto* a = ptr.get();
			if (!a || a->IsDead()) {
				return false;
			}
			const auto state = SpiderClimb::PerchState(l.id);
			if (state == SpiderClimb::Perch::kNone) {
				if (Log()) {
					logger::info("LURK {:08X} '{}' {}", l.id, l.name, l.holding ? "lost its spot" : "did not make it up");
				}
				Retry(l.id, !l.holding);
				return false;
			}
			if (state == SpiderClimb::Perch::kMoving && !l.holding) {
				if (a->IsInCombat()) {
					if (Log()) {
						logger::info("LURK {:08X} '{}' spotted on the way up, joins the fight", l.id, l.name);
					}
					SpiderClimb::Drop(l.id);
					Retry(l.id, false);
					return false;
				}
				return true;
			}
			if (!l.holding) {
				l.holding = true;
				l.health = Health(a);
				l.plan.goal = l.plan.spot;
				l.moveT = g_time + Config::Get().lurk.stalkPause;
				if (Log()) {
					logger::info("LURK {:08X} '{}' hanging {:.0f} above the floor, waiting", l.id, l.name, l.plan.height);
				}
			}
			if (SpiderClimb::Pose at; SpiderClimb::Get(l.id, at)) {
				l.plan.spot = at.anchor;
			}
			const char* why = DropReason(a, l, a_player, a_dt);
			if (!why) {
				Stalk(a, l, a_player);
				return true;
			}
			g_dropT = g_time;
			if (Log()) {
				logger::info("LURK {:08X} '{}' drops: {} (player {:.0f} away sideways)", l.id, l.name, why,
					std::hypot(g_playerPos.x - l.plan.spot.x, g_playerPos.y - l.plan.spot.y));
			}
			SpiderClimb::Drop(l.id);
			if (!a->IsInCombat() && !a_player->IsDead()) {
				a->StartCombat(a_player);
			}
			Retry(l.id, false);
			return false;
		}

		void Scan(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get().lurk;
			auto*       lists = RE::ProcessLists::GetSingleton();
			if (!lists) {
				return;
			}
			// Some hang, some stay: never the whole group (a lone spider may).
			int group = 0;
			for (auto& h : lists->highActorHandles) {
				auto ptr = h.get();
				group += OurKind(ptr.get(), a_player) ? 1 : 0;
			}
			int allowed = static_cast<int>(std::lround(static_cast<float>(group) * Clamp(cfg.share, 0.0f, 100.0f) * 0.01f));
			allowed = group == 1 ? (cfg.share > 0.0f ? 1 : 0) : (std::min)(allowed, group - 1);
			if (static_cast<int>(g_l.size()) >= (std::min)(allowed, cfg.maxLurkers)) {
				return;
			}
			for (auto& h : lists->highActorHandles) {
				auto  ptr = h.get();
				auto* a = ptr.get();
				if (!Eligible(a, a_player)) {
					continue;
				}
				const RE::FormID id = a->GetFormID();
				auto&            m = g_memo[id];
				if (!m.rolled) {
					m.rolled = true;
					m.willing = static_cast<float>(std::rand() % 10000) * 0.01f < cfg.chance;
				}
				if (!m.willing || m.fails >= kMaxFails || g_time < m.nextT) {
					continue;
				}
				Raycast::Caster r;
				if (!r.Init(a)) {
					continue;
				}
				std::vector<V3> taken;
				for (const auto& o : g_l) {
					taken.push_back(o.plan.spot);
				}
				const auto* root = a->Get3D(false);
				const float sc = root && root->world.scale > 0.05f ? root->world.scale : 1.0f;
				Lurker      l;
				if (!FindSpot(r, a->GetPosition(), sc, g_playerPos, taken, l.plan)) {
					if (Log()) {
						logger::info("LURK {:08X} '{}' found no ceiling spot it can climb to ({} rays)", id, a->GetName(), r.used);
					}
					Retry(id, true);
					return;  // one search per scan keeps the frame cost down
				}
				if (!SpiderClimb::PerchAt(a, l.plan.spot, l.plan.via, l.plan.top, l.plan.landing)) {
					Retry(id, true);
					return;
				}
				l.handle = a->GetHandle();
				l.id = id;
				l.name = a->GetName() ? a->GetName() : "";
				if (Log()) {
					logger::info("LURK {:08X} '{}' heading for a spot {:.0f} up, {:.0f} from its wall ({} rays)", id, l.name, l.plan.height, l.plan.wall, r.used);
				}
				g_l.push_back(std::move(l));
				return;
			}
		}
	}

	bool FindSpot(const Raycast::Caster& a_ray, const RE::NiPoint3& a_feet, float a_scale, const RE::NiPoint3& a_player,
		const std::vector<RE::NiPoint3>& a_taken, Plan& a_out)
	{
		const auto& cfg = Config::Get().lurk;
		const float sc = a_scale;
		const V3    up{ 0, 0, 1 };
		const V3    eye = a_feet + up * (40.0f * sc);
		const auto  clear = [&](const V3& a, const V3& b) {
			Raycast::Hit h;
			return !a_ray.CastSolid(a, b, h) || Raycast::IsActorRef(h.ref);
		};
		const auto surface = [&](const V3& a, const V3& b, Raycast::Hit& h) { return a_ray.CastSolid(a, b, h) && SpiderClimb::Crawlable(h); };
		const auto dirAt = [](int k, int n) {
			const float ang = static_cast<float>(k) * (2.0f * kPi / static_cast<float>(n));
			return V3{ std::sin(ang), std::cos(ang), 0.0f };
		};
		const auto ceilingAt = [&](const V3& a_from, Raycast::Hit& h) {
			return surface(a_from, a_from + up * (cfg.maxHeight + 100.0f), h) && h.normal.z < -0.8f;
		};

		struct Cand
		{
			V3    p, floor;
			float score;
		};
		std::vector<Cand> cands;
		for (int ring = 0; ring <= 4; ++ring) {
			const float rad = cfg.searchRadius * static_cast<float>(ring) / 4.0f;
			for (int k = 0; k < (ring ? 8 : 1); ++k) {
				const V3     q = eye + dirAt(k, 8) * rad;
				Raycast::Hit top, floor;
				if (ring && !clear(eye, q)) {
					continue;
				}
				if (!ceilingAt(q, top)) {
					continue;
				}
				const float height = top.point.z - a_feet.z;
				if (height < cfg.minHeight * sc || height > cfg.maxHeight) {
					continue;
				}
				// Room for the legs: the ceiling must be about level all round.
				bool flat = true;
				for (int j = 0; j < 4 && flat; ++j) {
					const V3     o = dirAt(j, 4) * (45.0f * sc);
					Raycast::Hit e;
					flat = surface(top.point + o - up * (50.0f * sc), top.point + o + up * (50.0f * sc), e) && std::fabs(e.point.z - top.point.z) < 25.0f * sc;
				}
				if (!flat || !a_ray.CastSolid(q, q - up * 150.0f, floor) || floor.normal.z < 0.6f || std::fabs(floor.point.z - a_feet.z) > 80.0f) {
					continue;
				}
				if (std::ranges::any_of(a_taken, [&](const V3& t) { return (t - top.point).Length() < 180.0f * sc; })) {
					continue;
				}
				// Not too high, not too far to walk, and rather on the player's side of the spider.
				const float pd = std::hypot(top.point.x - a_player.x, top.point.y - a_player.y);
				cands.push_back({ top.point, floor.point, 0.5f * std::fabs(height - 400.0f) + 0.4f * rad + 0.2f * pd });
			}
		}
		std::ranges::sort(cands, {}, &Cand::score);

		// Sets a_via if the spider can go straight up the wall in this direction and across the ceiling to a_c.
		const auto route = [&](const Cand& a_c, const V3& a_dir, V3& a_via, V3& a_top, float& a_len) {
			const V3     high = a_c.p - up * (45.0f * sc);
			Raycast::Hit w;
			if (!surface(high, high + a_dir * cfg.wallReach, w) || std::fabs(w.normal.z) > 0.5f) {
				return false;
			}
			const float across = (w.point - high).Length();
			for (int j = 1; j <= 3; ++j) {
				Raycast::Hit c;
				const V3     m = high + a_dir * (across * static_cast<float>(j) / 4.0f);
				if (!surface(m, m + up * (90.0f * sc), c) || c.normal.z > -0.6f) {
					return false;
				}
			}
			const V3    col = w.point - a_dir * (60.0f * sc);
			const V3    low{ col.x, col.y, eye.z };
			const V3    side{ a_dir.y, -a_dir.x, 0.0f };
			const float tall = col.z - low.z;
			if (tall < 0.0f || !clear(low, col) || !clear(eye, low)) {
				return false;
			}
			const int steps = (std::max)(2, static_cast<int>(std::ceil(tall / 70.0f)));
			for (int j = 0; j <= steps; ++j) {
				Raycast::Hit s;
				const V3     m = low + up * (tall * static_cast<float>(j) / static_cast<float>(steps));
				if (!surface(m, m + a_dir * (150.0f * sc), s) || std::fabs(s.normal.z) > 0.75f) {
					return false;
				}
				if (j == 0) {
					a_via = s.point + a_dir * (30.0f * sc);
				}
			}
			for (const float off : { -40.0f, 40.0f }) {  // skip posts
				Raycast::Hit s;
				const V3     m = low + side * (off * sc);
				if (!surface(m, m + a_dir * (150.0f * sc), s)) {
					return false;
				}
			}
			a_top = w.point + a_dir * (30.0f * sc) + up * (45.0f * sc);
			a_len = across + tall + std::hypot(low.x - eye.x, low.y - eye.y);
			return true;
		};

		int tries = 0;
		for (const auto& c : cands) {
			if (++tries > 6) {
				break;
			}
			float best = 1e9f;
			for (int k = 0; k < 16; ++k) {
				V3    via, top;
				float len = 0;
				if (route(c, dirAt(k, 16), via, top, len) && len < best) {
					best = len;
					a_out = { c.p, via, top, c.floor, c.p, c.p.z - c.floor.z, std::hypot(via.x - c.p.x, via.y - c.p.y) };
				}
			}
			if (best < 1e8f) {
				return true;
			}
		}
		return false;
	}

	bool FindCreep(const Raycast::Caster& a_ray, const RE::NiPoint3& a_from, float a_scale, const RE::NiPoint3& a_goal, float a_playerZ,
		const std::vector<RE::NiPoint3>& a_taken, RE::NiPoint3& a_spot, RE::NiPoint3& a_landing)
	{
		const auto& cfg = Config::Get().lurk;
		const float sc = a_scale, step = 35.0f;
		const V3    up{ 0, 0, 1 };
		const auto  flatDist = [](const V3& a, const V3& b) { return std::hypot(a.x - b.x, a.y - b.y); };
		const auto  ceilingAt = [&](const V3& a_p, float a_reach, Raycast::Hit& h) {
			return a_ray.CastSolid(a_p, a_p + up * (a_reach * sc), h) && SpiderClimb::Crawlable(h) && h.normal.z < -0.7f;
		};
		const float start = flatDist(a_from, a_goal);
		const V3    dir{ (a_goal.x - a_from.x) / (std::max)(start, 1.0f), (a_goal.y - a_from.y) / (std::max)(start, 1.0f), 0.0f };
		float       best = start - 50.0f;  // must be worth the move
		bool        found = false;
		// Straight at the goal, or veering off to get around a pillar, a beam or another spider.
		for (const float deg : { 0.0f, 25.0f, -25.0f, 50.0f, -50.0f, 75.0f, -75.0f }) {
			const V3 d = AxisAngle(up, deg * kPi / 180.0f) * dir;
			V3       at = a_from - up * (40.0f * sc);  // travels just under the ceiling
			float    z = a_from.z;
			for (int k = 1; k <= 8; ++k) {
				const float len = (std::min)(step, flatDist(at, a_goal));
				const V3    next = at + d * len;
				Raycast::Hit h;
				if (len < 1.0f || (a_ray.CastSolid(at, next + d * (25.0f * sc), h) && !Raycast::IsActorRef(h.ref))) {
					break;
				}
				if (!ceilingAt(next, 90.0f, h) || std::fabs(h.point.z - z) > 30.0f * sc) {
					break;
				}
				z = h.point.z;
				const V3 spot = h.point;
				at = spot - up * (40.0f * sc);
				const float left = flatDist(spot, a_goal);
				if (left >= best) {
					continue;
				}
				if (std::ranges::any_of(a_taken, [&](const V3& t) { return (t - spot).Length() < 150.0f * sc; })) {
					continue;
				}
				// Room for the legs, and floor on the player's level to land on.
				bool flat = true;
				for (int j = 0; j < 4 && flat; ++j) {
					const float  a = static_cast<float>(j) * 0.5f * kPi;
					const V3     o = V3{ std::sin(a), std::cos(a), 0.0f } * (40.0f * sc);
					Raycast::Hit e;
					flat = ceilingAt(at + o, 90.0f, e) && std::fabs(e.point.z - spot.z) < 30.0f * sc;
				}
				Raycast::Hit f;
				if (!flat || !a_ray.CastSolid(at, at - up * (cfg.maxHeight + 300.0f), f) || (!Raycast::IsActorRef(f.ref) && f.normal.z < 0.6f) ||
					std::fabs(f.point.z - a_playerZ) > 200.0f) {
					continue;
				}
				best = left;
				a_spot = spot;
				a_landing = f.point;
				found = true;
			}
			if (found && best < start - 150.0f) {
				break;
			}
		}
		return found;
	}

	void Reset()
	{
		g_dropT = g_creepT = -99.0f;
		g_l.clear();
		g_memo.clear();
		g_havePlayer = false;
		g_logs = 0;
	}

	void OnFrame(float a_delta)
	{
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		g_time += a_delta;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded()) {
			g_havePlayer = false;
			return;
		}
		if (!Config::Get().lurk.enabled || !SpiderClimb::Enabled()) {
			for (const auto& l : g_l) {
				SpiderClimb::Drop(l.id);
			}
			g_l.clear();
			return;
		}
		const V3 pp = player->GetPosition();
		const V3 moved = pp - g_playerPos;
		if (g_havePlayer && moved.Length() < 300.0f) {
			g_playerVel = g_playerVel + (moved * (1.0f / a_delta) - g_playerVel) * (1.0f - std::exp(-a_delta / 0.15f));
		} else {
			g_playerVel = {};
		}
		g_playerPos = pp;
		g_havePlayer = true;

		std::erase_if(g_l, [&](Lurker& l) { return !Update(l, player, a_delta); });
		if (g_time - g_scanT > kScanEvery) {
			g_scanT = g_time;
			Scan(player);
		}
	}
}
