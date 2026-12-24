#include "SpiderLurk.h"
#include "SpiderAmbush.h"
#include "AnimMath.h"
#include "Config.h"
#include "SpiderBrood.h"
#include "SpiderClimb.h"
#include "SpiderFlank.h"
#include "SpiderLegs.h"
#include "SpiderPath.h"
#include "SpiderSqueeze.h"
#include "SpiderTrees.h"
#include "SpiderWebs.h"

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
			V3              normal{ 0, 0, -1 };
			float           moveT = 0;       // when it may move again
			bool            fled = false;    // ran up here because it was hurt
			float           askT = 0, knownT = -99.0f;  // last asked whether it notices the player, last time it did
			int             bolts = 0;       // times it has scuttled off after being hit up here
		};

		struct Memo
		{
			bool  rolled = false, willing = false;
			int   fails = 0;
			float nextT = 0;
			float hp = -1.0f, hpMax = 1.0f, fleeT = -99.0f;  // floor spiders: when to run
			int   flees = 0;
			bool  wall = false;                              // likes walls rather than ceilings
		};

		// One path search at a time, a few hundred rays per frame.
		enum class Want
		{
			kPerch,  // from the floor to a place to lurk
			kFlee,   // from the floor, hurt, up the nearest wall
			kStalk,  // hanging: closer to the player
			kIdle,   // hanging: shuffle about
			kBolt,   // hanging and hit: get away from there
		};
		struct Job
		{
			Want                                want;
			RE::ActorHandle                     handle;
			RE::FormID                          id = 0;
			std::unique_ptr<SpiderPath::Search> search;
		};

		std::vector<Lurker>                  g_l;
		std::unordered_map<RE::FormID, Memo> g_memo;
		float                                g_time = 0, g_scanT = 0, g_dropT = -99.0f, g_watchT = 0;
		std::optional<Job>                   g_job;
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
			if (!a || a == a_player || a->IsDead() || !a->Is3DLoaded() || SpiderAmbush::Busy(a->GetFormID()) || SpiderFlank::Busy(a->GetFormID()) || SpiderSqueeze::Busy(a->GetFormID()) ||
				SpiderTrees::Busy(a->GetFormID()) || SpiderBrood::IsYoung(a->GetFormID())) {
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
			if (!OurKind(a, a_player) || a->IsInCombat() || a->IsInRagdollState() || a->IsInKillMove() || !SpiderLegs::Has(a->GetFormID()) || SpiderClimb::Active(a->GetFormID())) {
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

		V3 OnSurface(const V3& a_v, const V3& a_n) { return Norm(a_v - a_n * a_v.Dot(a_n), Norm(a_n.Cross({ 0.3f, 0.5f, 0.8f }), { 1, 0, 0 })); }

		void  Retry(RE::FormID a_id, bool a_failed);
		float Roll() { return static_cast<float>(std::rand() % 10000) * 0.0001f; }

		// One that ran up hurt comes back sooner than one that was never found.
		float Patience(const Lurker& l) { return l.fled ? Config::Get().lurk.fleeRest : Config::Get().lurk.patience; }
		bool  Closing(const Lurker& l) { return l.fightT > Patience(l); }

		// Does it know the player is there? The game's own detection: sight, sound, sneaking. Remembered for a while.
		bool Knows(const Lurker& l) { return g_time - l.knownT < Config::Get().lurk.memory; }
		void Notice(RE::Actor* a, Lurker& l, RE::PlayerCharacter* a_player)
		{
			if (g_time < l.askT) {
				return;
			}
			l.askT = g_time + 0.4f;
			if (a->IsInCombat() || a->RequestDetectionLevel(a_player) > 0) {
				if (!Knows(l) && l.holding && Log()) {
					logger::info("LURK {:08X} '{}' notices the player ({:.0f} away)", l.id, l.name, (g_playerPos - l.plan.spot).Length());
				}
				l.knownT = g_time;
			}
		}

		float ScaleOf(RE::Actor* a)
		{
			const auto* root = a->Get3D(false);
			return root && root->world.scale > 0.05f ? root->world.scale : 1.0f;
		}

		void StartSearch(Want a_want, RE::Actor* a, const Lurker& l);

		// Why it should let go now, or nullptr to keep waiting.
		const char* DropReason(RE::Actor* a, Lurker& l, RE::PlayerCharacter* a_player, float a_dt)
		{
			const auto& cfg = Config::Get().lurk;
			const float hp = Health(a);
			if (hp < l.health - 1.0f) {
				l.health = hp;
				// Hit while hanging: scuttle off somewhere else once or twice, or drop.
				if (l.bolts >= cfg.bolts || Roll() * 100.0f >= cfg.boltChance || a_player->IsDead()) {
					return "hurt";
				}
				if (SpiderClimb::OnSilk(l.id)) {
					return "its thread was cut";
				}
				++l.bolts;
				StartSearch(Want::kBolt, a, l);
			}
			l.health = (std::max)(l.health, hp);
			if (a->IsInCombat()) {
				l.fightT += a_dt;
				// Past its patience it closes in on the ceiling first; this is for when it can't get there.
				if (l.fightT > Patience(l) + (cfg.stalk ? cfg.patience : 0.0f) && g_time - g_dropT > cfg.dropGap) {
					return "out of patience";
				}
			} else {
				l.fightT = 0.0f;
			}

			if (!Knows(l)) {
				l.nearest = l.lastThen = 1e9f;
				return nullptr;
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
			if (SpiderClimb::Creeping(l.id)) {
				l.nearest = 1e9f;  // it is the one moving
			}
			l.nearest = now < cfg.trigger * 4.0f ? (std::min)(l.nearest, now) : 1e9f;
			if (!under && !past) {
				return nullptr;
			}
			const V3 eye = l.plan.spot + l.normal * 40.0f;
			if (!Sees(a, eye, g_playerPos + V3{ 0, 0, 60.0f })) {
				return nullptr;
			}
			return under ? "player underneath" : "player walked past";
		}

		// On the wall or ceiling: come closer to the player, or if it can't or needn't, just move about a little.
		void Roam(RE::Actor* a, Lurker& l, RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get().lurk;
			const V3    to = g_playerPos - l.plan.spot;
			const float now = std::hypot(to.x, to.y);
			const bool  knows = Knows(l) && now < cfg.stalkRange && !a_player->IsDead();
			if (knows) {
				SpiderClimb::LookAt(l.id, g_playerPos);
			}
			if (SpiderClimb::OnSilk(l.id)) {
				if (knows || a->IsInCombat()) {
					SpiderClimb::Reel(l.id);  // seen something: back up to the ceiling
				}
				l.moveT = g_time + cfg.idlePause * (0.5f + Roll());
				return;
			}
			if (SpiderClimb::Creeping(l.id) || g_time < l.moveT || g_job) {
				return;
			}
			// Nobody about: now and then let itself down on a thread and hang there.
			if (!Knows(l) && !a->IsInCombat() && !l.fled && cfg.dangle > 0.0f && l.normal.z < -0.8f && Roll() * 100.0f < cfg.dangle &&
				std::ranges::count_if(g_l, [](const Lurker& o) { return SpiderClimb::OnSilk(o.id); }) < cfg.dangleMax) {
				// Never lower than well above a person's head.
				const float room = l.plan.height - 210.0f, depth = (std::min)(room, 90.0f + 230.0f * Roll());
				if (depth > 70.0f && SpiderClimb::Dangle(l.id, depth, 8.0f + 16.0f * Roll())) {
					if (Log()) {
						logger::info("LURK {:08X} '{}' lets itself down {:.0f} on a thread", l.id, l.name, depth);
					}
					return;
				}
			}
			const float stop = Closing(l) ? 0.0f : cfg.stalkStop;
			const bool  isNear = now < stop + 90.0f;
			const bool  after = cfg.stalk && knows && !isNear;
			if (after) {
				StartSearch(Want::kStalk, a, l);
			} else if (cfg.idle && !Closing(l)) {
				StartSearch(Want::kIdle, a, l);
			}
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
				if (a->IsInCombat() && !l.fled) {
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
				l.plan.height = l.plan.spot.z - l.plan.landing.z;
				if (Log()) {
					logger::info("LURK {:08X} '{}' hanging {:.0f} above the floor, waiting", l.id, l.name, l.plan.height);
				}
			}
			if (SpiderClimb::Pose at; !SpiderClimb::OnSilk(l.id) && SpiderClimb::Get(l.id, at)) {
				l.plan.spot = at.anchor;
				l.normal = at.normal;
			}
			Notice(a, l, a_player);
			const char* why = DropReason(a, l, a_player, a_dt);
			if (!why) {
				Roam(a, l, a_player);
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

		void StartSearch(Want a_want, RE::Actor* a, const Lurker& l)
		{
			const auto&       cfg = Config::Get().lurk;
			const float       sc = ScaleOf(a);
			SpiderPath::Query q;
			q.scale = sc;
			q.start = l.plan.spot;
			q.n = l.normal;
			std::vector<V3> taken;
			for (const auto& o : g_l) {
				if (o.id != l.id) {
					taken.push_back(o.plan.spot);
					taken.push_back(o.plan.goal);
				}
			}
			const V3    player = g_playerPos, from = q.start;
			const float gap = 150.0f * sc;
			const auto  side = [player](const V3& p) { return std::hypot(p.x - player.x, p.y - player.y); };
			const auto  crowded = [taken, gap](const V3& p) { return std::ranges::any_of(taken, [&](const V3& t) { return (t - p).Length() < gap; }); };
			q.valid = [sc](const Raycast::Caster& r, const SpiderPath::Node& n, V3& land) { return SpiderPath::Roomy(r, n, sc, land); };

			if (a_want == Want::kPerch || a_want == Want::kFlee) {
				Raycast::Caster r;
				Raycast::Hit    h;
				const V3        pos = a->GetPosition();
				if (!r.Init(a) || !r.CastSolid(pos + V3{ 0, 0, 40.0f * sc }, pos - V3{ 0, 0, 80.0f * sc }, h) || h.normal.z < 0.5f) {
					Retry(a->GetFormID(), a_want == Want::kPerch);
					return;
				}
				q.start = h.point;
				q.n = Norm(h.normal, { 0, 0, 1 });
				const float floor = q.start.z;
				// Which way to walk: the feet of the nearest walls it can see.
				std::vector<V3> walls;
				for (int k = 0; k < 16; ++k) {
					const float  ang = static_cast<float>(k) * kPi / 8.0f;
					const V3     eye = q.start + V3{ 0, 0, 40.0f * sc };
					Raycast::Hit w;
					if (r.CastSolid(eye, eye + V3{ std::sin(ang), std::cos(ang), 0.0f } * 900.0f, w) && SpiderClimb::Crawlable(w) && std::fabs(w.normal.z) < 0.6f) {
						walls.push_back(w.point);
					}
				}
				if (walls.empty()) {
					Retry(a->GetFormID(), a_want == Want::kPerch);
					return;
				}
				const V3 here = q.start;
				std::ranges::sort(walls, {}, [&](const V3& w) { return (w - here).Length(); });
				walls.resize((std::min)(walls.size(), std::size_t{ 5 }));
				const auto toWall = [walls](const SpiderPath::Node& n) {
					float d = 1e9f;
					for (const auto& w : walls) {
						d = (std::min)(d, std::hypot(w.x - n.p.x, w.y - n.p.y));
					}
					return n.n.z > 0.6f ? 1.3f * d + 60.0f : 0.0f;
				};
				if (a_want == Want::kFlee) {
					// Any wall will do, quickly, and not past the player.
					const float high = cfg.fleeHeight * sc;
					q.floorLength = 500.0f;
					q.maxLength = 1100.0f;
					q.toward = [=](const SpiderPath::Node& n) { return (std::max)(0.0f, high - (n.p.z - floor)) + toWall(n); };
					q.good = 1e7f;  // the first good enough place
					q.score = [=](const SpiderPath::Node& n) { return n.n.z < 0.35f && n.p.z - floor > high * 0.85f && side(n.p) > 120.0f && !crowded(n.p) ? n.g : 1e9f; };
				} else {
					const bool  wall = g_memo[a->GetFormID()].wall;
					const float low = cfg.minHeight * sc, top = cfg.maxHeight, mid = (std::min)(low + 150.0f, top);
					q.floorLength = cfg.searchRadius + 200.0f;
					q.maxLength = 1800.0f;
					q.toward = [=](const SpiderPath::Node& n) { return 1.2f * (std::max)(0.0f, mid - (n.p.z - floor)) + toWall(n); };
					q.maxNodes = 260;
					q.score = [=](const SpiderPath::Node& n) {
						const float up = n.p.z - floor;
						if (n.n.z > 0.35f || up < low || up > top || crowded(n.p) || side(n.p) < 350.0f) {
							return 1e9f;
						}
						return 0.4f * std::fabs(up - mid) + 0.25f * n.g + ((n.n.z < -0.6f) == wall ? 250.0f : 0.0f) + 160.0f * (1.0f - SpiderWebs::Near(n.p));
					};
				}
			} else {
				const float stop = Closing(l) ? 0.0f : cfg.stalkStop;
				// Height above the player if it is after them, otherwise above the floor below it.
				const bool  knows = Knows(l);
				const float ground = knows ? player.z : l.plan.landing.z;
				const float low = ground + (std::max)(120.0f, 0.6f * cfg.minHeight) * sc, top = ground + cfg.maxHeight + 500.0f;
				const auto  place = [=](const SpiderPath::Node& n) { return n.n.z < 0.35f && n.p.z > low && n.p.z < top && !crowded(n.p); };
				if (knows && !Closing(l)) {
					// Not across the player's head on the way: that would set off the drop.
					const float keep = (std::min)(cfg.trigger + 70.0f, side(from) - 5.0f);
					q.allow = [=](const V3& p) { return side(p) >= keep; };
				}
				if (a_want == Want::kStalk) {
					const float now = side(from);
					q.maxLength = cfg.stalkMove;
					q.toward = [=](const SpiderPath::Node& n) { return std::fabs(side(n.p) - stop) + 0.5f * (std::max)(0.0f, low - n.p.z); };
					// Worth it if it gets closer; stop where asked, not on top of the player.
					q.score = [=](const SpiderPath::Node& n) {
						const float left = side(n.p) - stop;
						return place(n) && left > -40.0f && side(n.p) < now - 50.0f ? left + 0.1f * n.g : 1e9f;
					};
					q.good = 25.0f + 0.1f * cfg.stalkMove;
				} else {
					const bool  bolt = a_want == Want::kBolt;
					const float want = bolt ? 280.0f + 200.0f * Roll() : knows ? 60.0f + 160.0f * Roll() : 80.0f + 470.0f * Roll() * Roll();
					const float ang = 2.0f * kPi * Roll();
					V3          to = from + (OnSurface(V3{ std::sin(ang), std::cos(ang), Roll() - 0.5f }, l.normal)) * want;
					bool        web = false;
					if (!knows && !bolt && Roll() * 100.0f < cfg.webShare) {
						web = SpiderWebs::Pick(from, 750.0f, Roll(), to);  // off to one of the cobwebs
					}
					const float keep = knows && side(from) < cfg.stalkRange && !bolt ? stop - 60.0f : 0.0f;  // don't wander onto the player
					q.maxLength = web ? 1300.0f : want * 1.6f;
					q.maxNodes = web ? 300 : 160;
					q.toward = [to](const SpiderPath::Node& n) { return (n.p - to).Length(); };
					q.score = [=](const SpiderPath::Node& n) { return place(n) && side(n.p) > keep && (n.p - from).Length() > (web ? 60.0f : want * 0.4f) ? (n.p - to).Length() : 1e9f; };
					q.good = 50.0f;
				}
			}
			g_job = Job{ a_want, a->GetHandle(), a->GetFormID(), std::make_unique<SpiderPath::Search>(std::move(q)) };
		}

		void Finish(Job& j, RE::Actor* a)
		{
			const auto& cfg = Config::Get().lurk;
			auto&       s = *j.search;
			auto        path = s.Found() ? s.Path() : std::vector<SpiderClimb::Way>{};
			const auto  it = std::ranges::find(g_l, j.id, &Lurker::id);
			const bool  up = j.want == Want::kPerch || j.want == Want::kFlee;
			if (up) {
				if (it != g_l.end() || (j.want == Want::kPerch && a->IsInCombat())) {
					return;
				}
				const float speed = j.want == Want::kFlee ? cfg.fleeSpeed : Config::Get().climb.speed;
				if (path.empty() || !SpiderClimb::PerchPath(a, path, s.landing, speed)) {
					if (Log()) {
						logger::info("LURK {:08X} '{}' found no way up a wall{} ({} places, {} rays)", j.id, a->GetName(), j.want == Want::kFlee ? " to flee to" : "", s.Nodes(), s.Rays());
					}
					if (j.want == Want::kPerch) {
						Retry(j.id, true);
					}
					return;
				}
				Lurker l;
				l.handle = a->GetHandle();
				l.id = j.id;
				l.name = a->GetName() ? a->GetName() : "";
				l.fled = j.want == Want::kFlee;
				l.plan.spot = l.plan.goal = path.back().p;
				l.plan.landing = s.landing;
				l.plan.height = path.back().p.z - s.landing.z;
				if (Log()) {
					logger::info("LURK {:08X} '{}' {} a {} {:.0f} up, {:.0f} to crawl ({} rays)", l.id, l.name, l.fled ? "hurt, runs up" : "heads for", s.Best().n.z < -0.6f ? "ceiling" : "wall",
						l.plan.height, s.Best().g, s.Rays());
				}
				g_l.push_back(std::move(l));
				return;
			}
			if (it == g_l.end() || !it->holding) {
				return;
			}
			auto&       l = *it;
			const bool  closing = Closing(l);
			const float pause = j.want == Want::kIdle ? cfg.idlePause : closing ? 0.2f : cfg.stalkPause;
			l.moveT = g_time + pause * (0.5f + Roll());
			if (path.empty()) {
				if (j.want == Want::kStalk) {
					if (Log()) {
						logger::info("LURK {:08X} '{}' can't get closer from here (player {:.0f} away, {} places, {} rays)", l.id, l.name,
							std::hypot(g_playerPos.x - l.plan.spot.x, g_playerPos.y - l.plan.spot.y), s.Nodes(), s.Rays());
					}
					l.moveT = g_time + 2.0f + 2.0f * Roll();
					if (cfg.idle && !closing) {
						StartSearch(Want::kIdle, a, l);  // move about instead; the next try starts somewhere else
					}
				}
				return;
			}
			const float away = std::hypot(g_playerPos.x - l.plan.spot.x, g_playerPos.y - l.plan.spot.y);
			float       speed = cfg.stalkSpeed;
			if (j.want == Want::kBolt) {
				speed = cfg.fleeSpeed;
			} else if (j.want == Want::kIdle) {
				speed *= 0.6f;
			} else {
				speed *= closing ? 1.8f : 1.0f + 0.7f * Clamp((away - 600.0f) / 600.0f, 0.0f, 1.0f);
			}
			l.plan.goal = path.back().p;
			l.moveT += s.Best().g / speed;
			if (j.want != Want::kIdle && Log()) {
				logger::info("LURK {:08X} '{}' {} {:.0f} along the {} (player {:.0f} away{})", l.id, l.name, j.want == Want::kBolt ? "hit, scuttles" : "creeps", s.Best().g,
					s.Best().n.z < -0.6f ? "ceiling" : "wall", away, closing ? ", closing in" : "");
			}
			SpiderClimb::Creep(l.id, std::move(path), s.landing, speed);
		}

		void RunJob()
		{
			if (!g_job) {
				return;
			}
			auto            ptr = g_job->handle.get();
			auto*           a = ptr.get();
			Raycast::Caster r;
			if (!a || a->IsDead() || !a->Is3DLoaded() || !r.Init(a)) {
				g_job.reset();
				return;
			}
			if (g_job->search->Run(r, g_job->want == Want::kFlee || g_job->want == Want::kBolt ? 400 : 220)) {
				Job done = std::move(*g_job);
				g_job.reset();
				Finish(done, a);
			}
		}

		// Spiders fighting on the floor: badly hurt, some run up a wall to catch their breath.
		void Watch(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get().lurk;
			auto*       lists = RE::ProcessLists::GetSingleton();
			if (!cfg.flee || !lists) {
				return;
			}
			for (auto& h : lists->highActorHandles) {
				auto  ptr = h.get();
				auto* a = ptr.get();
				if (!OurKind(a, a_player)) {
					continue;
				}
				const RE::FormID id = a->GetFormID();
				auto&            m = g_memo[id];
				const float      hp = Health(a), was = m.hp;
				m.hp = hp;
				m.hpMax = (std::max)(m.hpMax, hp);
				if (was < 0.0f || hp >= was - 1.0f || !a->IsInCombat() || m.flees >= cfg.maxFlees || g_time - m.fleeT < cfg.fleeCooldown || SpiderClimb::Active(id) ||
					!SpiderLegs::Has(id) || a->IsInRagdollState() || a->IsInKillMove()) {
					continue;
				}
				// A hard hit, or getting low.
				if (was - hp < 0.2f * m.hpMax && hp > 0.6f * m.hpMax) {
					continue;
				}
				m.fleeT = g_time;
				if (Roll() * 100.0f >= cfg.fleeChance || std::ranges::count_if(g_l, [](const Lurker& l) { return l.fled; }) >= 3) {
					continue;
				}
				if (g_job && (g_job->want == Want::kFlee || g_job->want == Want::kBolt)) {
					m.fleeT = -99.0f;  // someone else is looking; next hit
					continue;
				}
				++m.flees;
				Lurker l;
				l.id = id;
				StartSearch(Want::kFlee, a, l);
				return;
			}
		}

		void Scan(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get().lurk;
			auto*       lists = RE::ProcessLists::GetSingleton();
			if (!lists || g_job) {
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
			if (std::ranges::count_if(g_l, [](const Lurker& l) { return !l.fled; }) >= (std::min)(allowed, cfg.maxLurkers)) {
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
				const float sc = ScaleOf(a);
				Lurker      l;
				m.wall = Roll() * 100.0f < cfg.wallShare;
				const bool quick = !m.wall && FindSpot(r, a->GetPosition(), sc, a->GetPosition(), taken, l.plan) &&
				                   SpiderClimb::PerchAt(a, l.plan.spot, l.plan.via, l.plan.top, l.plan.landing);
				if (!quick) {
					// No plain way up to a plain ceiling: look for any way up to any wall or ceiling.
					l.handle = a->GetHandle();
					l.id = id;
					l.plan = {};
					l.plan.spot = a->GetPosition();
					StartSearch(Want::kPerch, a, l);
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

	void Reset()
	{
		g_dropT = -99.0f;
		g_watchT = g_time;
		g_job.reset();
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
		if (g_time - g_watchT > 0.1f) {
			g_watchT = g_time;
			Watch(player);
		}
		RunJob();
	}
}
