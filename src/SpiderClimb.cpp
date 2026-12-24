#include "SpiderClimb.h"
#include "SpiderBrood.h"
#include "SpiderAttack.h"
#include "AnimMath.h"
#include "Config.h"
#include "Host.h"
#include "Raycast.h"
#include "SpiderLegs.h"
#include "SpiderSilk.h"
#include "SpiderSqueeze.h"

namespace SpiderClimb
{
	using namespace AnimMath;

	namespace
	{
		constexpr float kDeg = kPi / 180.0f;

		struct Crawler
		{
			RE::ActorHandle handle, target;
			RE::FormID      id = 0;
			std::string     name;
			V3              goal{};
			bool            pursue = false, hold = false, arrived = false;
			V3              A{}, Av{}, n{ 0, 0, 1 }, nT{ 0, 0, 1 }, fwd{ 0, 1, 0 };
			float           offset = 0, speed = 0, scale = 1, t = 0, stuck = 0, progT = 0, progDist = 1e9f, logT = 0, yaw = 0;
			bool            radiusLogged = false;
			float           slide = 1.0f;
			V3              goodA{}, goodN{ 0, 0, 1 };
			bool            haveGood = false;
			float           flip = 0, goodT = 0, recovT = -9.0f;
			int             recov = 0;
			bool            descending = false;  // v3: gave up on the target, climbing down to the floor
			V3              prevN{ 0, 0, 1 };    // v4: surface it was on before the last big turn, and when that was
			float           flipT = -9.0f;
			V3              via{};               // v4: wall to walk to first when the target is straight overhead
			bool            viaOn = false;
			float           viaT = 0.0f;         // v6: when the wall was picked
			float           seekT = -9.0f;       // v6: last wall search
			float           descT = 0.0f;        // v6: when climbing down started
			int             seeks = 0;
			bool            perch = false;       // lurking: climbs to a ceiling spot and hangs there
			bool            hung = false;        // reached the spot
			bool            topOn = false;       // climbing its wall, aiming for a_top
			V3              top{};
			V3              landing{};
			bool            creep = false;       // hanging, and moving to another spot on the ceiling
			std::vector<Way>   path;             // points along the surface to follow, if any (the first is where it was)
			std::vector<float> pathLen;          // distance to each of them
			float              along = 0.0f, pathSpeed = 0.0f;
			float              weave = 0.0f, weaveAt = 0.0f, lateral = 0.0f;
			bool               leaping = false;
			V3                 leapFrom{}, leapTo{}, leapN{};
			float              leapT = 0.0f, leapTime = 0.5f, hop = 0.0f;
			bool               paused = false;
			V3                 inA{}, inN{ 0, 0, 1 };  // last place that was surely inside the room
			bool               inOk = false, roofed = false;
			int                outside = 0;
			float              insideT = 0.0f;
			bool               silk = false;     // on a thread under the ceiling
			V3                 silkTop{}, silkPos{}, silkFwd{};  // where the thread holds, where the actor is, heading on the ceiling
			float              silkT = 0.0f, silkZ = 0.0f, silkV = 0.0f, silkDepth = 0.0f, silkHold = 0.0f, silkOff = 0.0f, silkTip = 0.0f;
			int                silkGoing = 1;    // 1 down, 0 hanging, -1 up
			bool               silkFast = false;
			bool               pounce = false, bit = false;  // off the floor / its bite has been started
			V3              look{};
			bool            haveLook = false;
			bool            back = false;        // goes tail first
			V3              trunkAt{}, trunkUp{ 0, 0, 1 };  // tree trunk it is climbing
			float           trunk = 0.0f;
			bool            lipOn = false;       // chasing: climbing out and over an overhang
			V3              lipDir{};            // away from the wall below it
			float           lipT = 0.0f, lipScanT = -9.0f;
		};

		std::vector<Crawler>                  g_c;
		struct Other
		{
			V3         pos;
			float      r;
			RE::FormID id;
		};
		std::vector<Other> g_others;
		struct Grace
		{
			RE::FormID id;
			float      until;
		};
		std::vector<Grace>                    g_grace;
		std::unordered_map<RE::FormID, float> g_cool;
		struct Memo
		{
			RE::FormID target = 0;
			float      best = 1e9f, bestT = 0, offT = -1.0f;
			V3         failPos{}, failTgt{};  // v3: where the last crawl failed, and where its target was
			float      failT = -1e9f;
		};
		std::unordered_map<RE::FormID, Memo>  g_memo;
		float                                 g_time = 0, g_scanT = 0, g_statT = 0;
		int                                   g_endLogs = 0;

		// Crawling is part of the spider legs feature (no separate toggle).
		bool On() { return Config::Get().spider.enabled && Host::Enabled(); }

		// While crawling, FluidMotionNPC is told to leave the spider alone (no jumps/routes/climbs).
		constexpr float kClaimSec = 0.5f;

		Crawler* FindC(RE::FormID a_id)
		{
			for (auto& c : g_c) {
				if (c.id == a_id) {
					return &c;
				}
			}
			return nullptr;
		}

		V3 Face(const V3& a_n, const V3& a_toward) { return Norm(a_n.Dot(a_toward) >= 0.0f ? a_n : a_n * -1.0f, a_toward); }

		V3 OnPlane(const V3& a_v, const V3& a_n, const V3& a_fallback)
		{
			const V3 p = a_v - a_n * a_v.Dot(a_n);
			return Norm(p, a_fallback);
		}

		V3 DesiredDir(const V3& a_d, const V3& a_n, const V3& a_fwd)
		{
			const float g = a_d.Dot(a_n);
			const V3    ds = a_d - a_n * g;
			const float dl = ds.Length();
			V3          m = dl > 4.0f ? ds * (1.0f / dl) : OnPlane(a_fwd, a_n, a_fwd);
			const V3    up = OnPlane({ 0, 0, 1 }, a_n, { 0, 0, 0 });
			const float upl = up.Length();
			// Burn It With Fire: not on ceilings. A dip in the ceiling put the target "behind" the surface, which turned the
			// spider back uphill, and it paced back and forth in front of every bump.
			if (upl > 0.3f && a_n.z > -0.7f) {
				const V3 upD = up * (1.0f / upl);
				if (g < 0.0f) {
					const float al = Smooth(-g, 0.0f, 60.0f);
					m = Norm(m * (1.0f - al) + upD * al, m);
				} else if (dl < 6.0f) {
					m = upD * -1.0f;
				}
			}
			return m;
		}

		float Hor(const V3& a_n) { return std::sqrt((std::max)(0.0f, 1.0f - a_n.z * a_n.z)); }

		// v3: cages, cells, grates, gates... (sNoCrawlModels, by model path). Their collision has holes, so a spider
		// on them kept finding "surface" one step and nothing the next and got stuck or fell through.
		bool NoCrawl(RE::TESObjectREFR* a_ref)
		{
			auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
			if (!base) {
				return false;
			}
			static std::unordered_map<RE::TESBoundObject*, bool> cache;
			if (auto it = cache.find(base); it != cache.end()) {
				return it->second;
			}
			bool        no = false;
			auto*       model = base->As<RE::TESModel>();
			const char* path = model ? model->GetModel() : nullptr;
			if (path && *path) {
				std::string lower(path);
				std::ranges::transform(lower, lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
				for (auto pat : Config::Get().climb.noCrawl) {
					std::ranges::transform(pat, pat.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
					if (!pat.empty() && lower.find(pat) != std::string::npos) {
						no = true;
						break;
					}
				}
			}
			return cache[base] = no;
		}

		struct Step
		{
			V3 A, n;
			int kind = 0;
		};

		int g_backface = 0, g_inside = 0, g_hidden = 0, g_probes = 0, g_tunnel = 0;

		bool Advance(const Raycast::Caster& r, const Crawler& c, const V3& a_m, float a_s, Step& a_out)
		{
			const auto& cfg = Config::Get().climb;
			const float sc = c.scale, H = cfg.hover * sc, body = 22.0f * sc;
			const V3&   A = c.A;
			const V3&   n = c.nT;
			// Lurkers may always use ceilings. (-1.01: a flat ceiling normal can be a hair below -1.)
			const float minNz = c.perch || c.lipOn || cfg.maxAngleDeg >= 179.0f ? -1.01f : std::cos(cfg.maxAngleDeg * kDeg);
			auto cast = [&](const V3& from, const V3& to, Raycast::Hit& hit) {
				if (!r.CastSolid(from, to, hit) || Raycast::IsActorRef(hit.ref)) {
					return false;
				}
				// v2: tree trunks are not a surface to crawl on (unless bClimbTrees): with a tree between the spider
				// and its target it went up the trunk and down the other side instead of walking around it. A tree
				// hit fails the step, so the sideways tries below steer it around the trunk on the ground.
				if (!cfg.climbTrees && (hit.layer == RE::COL_LAYER::kTrees ||
										   (hit.ref && hit.ref->GetBaseObject() && hit.ref->GetBaseObject()->Is(RE::FormType::Tree)))) {
					return false;
				}
				if (NoCrawl(hit.ref)) {
					return false;
				}
				++g_probes;
				const V3 dir = Norm(to - from, { 0, 0, -1 });
				if ((hit.point - from).Length() < 1.5f) {
					++g_inside;
					return false;
				}
				if (Norm(hit.normal, dir * -1.0f).Dot(dir) > 0.15f) {
					++g_backface;
					return false;
				}
				return true;
			};
			auto exposed = [&](const V3& P, const V3& N) {
				Raycast::Hit h;
				if (!r.CastSolid(P + N * (120.0f * sc), P - N * 2.0f, h) || Raycast::IsActorRef(h.ref)) {
					return true;
				}
				const bool ok = (h.point - P).Length() < 8.0f;
				g_hidden += ok ? 0 : 1;
				return ok;
			};
			Raycast::Hit hit;

			{
				const V3 o = A + n * (H * 0.5f);
				if (cast(o, o + a_m * (a_s + body), hit)) {
					const V3 n2 = Norm(hit.normal, a_m * -1.0f);
					if (n2.Dot(n) < 0.9f) {
						if (n2.z < minNz) {
							return false;
						}
						// Burn It With Fire: no exposed() here. The spider's own ray reached this point, so it is not hidden, and in
						// a corner of uneven rock that test ran into the floor or ceiling and refused good walls.
						a_out = { hit.point, n2, 1 };
						return true;
					}
				}
			}
			const V3 p1 = A + a_m * a_s;
			{
				const V3 from = p1 + n * H;
				if (cast(from, p1 - n * (20.0f * sc), hit)) {
					const V3 nh = Norm(hit.normal, n);
					// Burn It With Fire: exposed() dropped here too. crosses() already checks the way to this point is clear.
					if (nh.Dot(n) >= 0.5f && nh.z >= minNz) {
						a_out = { hit.point, nh, 2 };
						return true;
					}
				}
			}
			for (float back : { 8.0f, 24.0f }) {
				const V3 from = p1 - n * (back * sc);
				if (cast(from, from - a_m * (H + 24.0f * sc), hit)) {
					const V3 nh = Norm(hit.normal, from - hit.point);
					if (nh.Dot(n) < 0.7f && nh.z >= minNz && exposed(hit.point, nh)) {
						a_out = { hit.point, nh, 3 };
						return true;
					}
				}
			}
			return false;
		}

		void ReleaseController(RE::Actor* a, bool a_air)
		{
			if (auto* cc = a->GetCharController()) {
				const float s = RE::bhkWorld::GetWorldScale();
				cc->context.currentState = a_air ? RE::hkpCharacterStateType::kInAir : RE::hkpCharacterStateType::kOnGround;
				cc->SetLinearVelocityImpl(RE::hkVector4(0, 0, 0, 0));
				(void)s;
				cc->fallStartHeight = a->GetPosition().z;
				cc->fallTime = 0.0f;
			}
		}

		void End(Crawler& c, RE::Actor* a, const char* a_reason)
		{
			if (c.silk) {
				SpiderSilk::Hide(c.id);
			}
			if (a && c.perch && c.n.z < 0.75f && !a->IsDead() && !a->Is3DLoaded()) {
				a->SetPosition(c.landing, true);  // unloaded while hanging: leave it on the floor
			}
			// Letting go behind a wall would leave it there for good.
			if (Raycast::Caster r; a && c.inOk && !c.leaping && c.path.empty() && !a->IsDead() && !a->IsInKillMove() && a->Is3DLoaded() && r.Init(a) && r.indoors) {
				Raycast::Hit over;
				const V3     eye = c.A + c.nT * (6.0f * c.scale);
				const bool   hit = r.CastSolid(eye, eye + c.nT * 5000.0f, over);
				if (hit ? !Raycast::IsActorRef(over.ref) && over.normal.Dot(c.nT) > 0.2f : c.nT.z < 0.5f || c.roofed) {
					a->SetPosition(c.inA + V3{ 0, 0, 4.0f }, true);
					c.n = c.inN;
				}
			}
			if (a && c.n.z < 0.75f && !a->IsDead() && !a->IsInKillMove()) {
				g_grace.push_back({ c.id, g_time + 2.5f });
				ReleaseController(a, true);
			}
			Host::Claim(c.id, 0.0f);
			const bool bad = std::strcmp(a_reason, "arrived") != 0 && std::strcmp(a_reason, "done") != 0 && std::strcmp(a_reason, "pounce") != 0;
			if (bad || c.descending) {
				auto& m = g_memo[c.id];
				if (m.failT < g_time - 0.5f) {
					m.failPos = c.A;
					if (auto tp = c.target.get(); tp.get()) {
						m.failTgt = tp->GetPosition();
					}
					m.failT = g_time;
				}
			}
			g_cool[c.id] = g_time + (bad ? Config::Get().climb.cooldown : 1.5f);
			if (Config::Get().climb.log && g_endLogs++ < 200) {
				logger::info("CLIMB end {:08X} '{}' {} after {:.1f}s n.z={:.2f} pos=({:.0f},{:.0f},{:.0f}) goal=({:.0f},{:.0f},{:.0f})", c.id, c.name, a_reason, c.t, c.n.z,
					c.A.x, c.A.y, c.A.z, c.goal.x, c.goal.y, c.goal.z);
			}
		}

		void Drive(RE::Actor* a, Crawler& c)
		{
			float off = c.offset;
			if (Raycast::Caster r; !c.silk && !c.leaping && off > 8.0f && r.Init(a)) {
				// Under a low ledge there is less room than that: never into the rock on the other side.
				Raycast::Hit h;
				const V3     from = c.Av + c.n * 5.0f;
				if (r.CastSolid(from, from + c.n * (off + 6.0f), h) && !Raycast::IsActorRef(h.ref)) {
					off = (std::max)((h.point - from).Length() - 3.0f, 0.0f);
				}
			}
			const V3 pos = c.silk ? c.silkPos : c.Av + c.n * off;
			if (!std::isfinite(pos.x + pos.y + pos.z)) {
				logger::error("CLIMB {:08X} '{}' bad position, skipped", c.id, c.name);
				return;  // never hand this to the physics engine
			}
			a->SetPosition(pos, true);
			if (Hor(c.fwd) > 0.3f) {
				c.yaw = std::atan2(c.fwd.x, c.fwd.y);
			}
			a->SetHeading(c.yaw);
			if (auto* cc = a->GetCharController()) {
				cc->context.currentState = RE::hkpCharacterStateType::kOnGround;
				cc->SetLinearVelocityImpl(RE::hkVector4(0, 0, 0, 0));
				cc->fallStartHeight = pos.z;
				cc->fallTime = 0.0f;
				if (!c.radiusLogged && Config::Get().climb.log) {
					c.radiusLogged = true;
					logger::info("CLIMB capsule {:08X} radius={:.2f} (x70 = {:.1f}) height={:.1f} scale={:.2f} stand={:.1f}", c.id, cc->radius, cc->radius * 70.0f, cc->actorHeight,
						c.scale, Config::Get().climb.stand * c.scale);
				}
			}
			Host::NoteDriven(c.id, c.speed);
			Host::Claim(c.id, kClaimSec);
		}

		// v3: instead of letting go of a wall it is stuck on (and then trying the same wall again a few seconds later),
		// a stuck spider climbs down to the floor below it first. Only once; if that fails too it lets go.
		bool Descend(Crawler& c, const Raycast::Caster& r, RE::Actor* a)
		{
			if (c.descending || c.n.z > 0.75f) {
				return false;
			}
			Raycast::Hit h;
			const V3     from = c.A + c.nT * (Config::Get().climb.hover * c.scale);
			if (!r.CastSolid(from, from - V3{ 0, 0, 3000.0f }, h) || Raycast::IsActorRef(h.ref) || h.normal.z < 0.6f) {
				return false;
			}
			auto& m = g_memo[c.id];
			m.failPos = c.A;
			if (auto tp = c.target.get(); tp.get()) {
				m.failTgt = tp->GetPosition();
			}
			m.failT = g_time;
			c.descending = true;
			c.viaOn = c.topOn = c.lipOn = false;
			c.path.clear();
			c.descT = c.t;
			c.pursue = false;
			c.hold = false;
			c.goal = h.point;
			c.stuck = 0.0f;
			c.recov = 0;
			c.flip = 0.0f;
			c.progT = 0.0f;
			c.progDist = 1e9f;
			if (Config::Get().climb.log) {
				logger::info("CLIMB {:08X} '{}' stuck at ({:.0f},{:.0f},{:.0f}) n.z={:.2f} - climbing down to the floor ({:.0f} below)", c.id, c.name, c.A.x, c.A.y, c.A.z,
					c.n.z, c.A.z - h.point.z);
			}
			(void)a;
			return true;
		}

		// v4-v6: the target is above the spider and something solid is in between (the deck of a bridge, a ledge):
		// walking "toward" it just moves the spider back and forth underneath. Pick the nearest WIDE steep surface
		// (river bank, cliff, building - three parallel rays 80u apart must all hit it at about the same distance,
		// so thin bridge posts are skipped), walk into it, climb it, and come at the target from there.
		bool SeekWall(Crawler& c, const Raycast::Caster& r, RE::Actor* a_target)
		{
			const auto& cfg = Config::Get().climb;
			const float sc = c.scale;
			if (!a_target || c.descending || c.viaOn || c.n.z < 0.75f || c.seeks >= 3) {
				return false;
			}
			c.seekT = c.t;
			const V3    tp = a_target->GetPosition();
			const V3    td = tp - c.A;
			const float tdh = std::hypot(td.x, td.y);
			if (td.z < 40.0f * sc || tdh > 3.0f * cfg.stopDist * sc) {
				return false;
			}
			Raycast::Hit lh;
			const V3     eye = c.A + V3{ 0, 0, 40.0f * sc };
			if (!r.CastSolid(eye, tp + V3{ 0, 0, 40.0f }, lh) || Raycast::IsActorRef(lh.ref)) {
				return false;  // nothing in between: the normal crawl goes straight at it
			}
			auto wallAt = [&](const V3& a_from, const V3& a_dir, float& a_dist, V3& a_pt) {
				Raycast::Hit wh;
				if (!r.CastSolid(a_from, a_from + a_dir * (1500.0f * sc), wh) || Raycast::IsActorRef(wh.ref) || std::fabs(wh.normal.z) > 0.8f) {
					return false;
				}
				a_dist = (wh.point - a_from).Length();
				a_pt = wh.point;
				return true;
			};
			float best = 1e9f;
			V3    bestDir{}, bestPt{};
			for (int k = 0; k < 16; ++k) {
				const float ang = k * (2.0f * kPi / 16.0f);
				const V3    dir{ std::sin(ang), std::cos(ang), 0.0f };
				const V3    side{ dir.y, -dir.x, 0.0f };
				float       dm, dl, dr;
				V3          pm, pl, pr;
				if (wallAt(eye, dir, dm, pm) && dm < best && wallAt(eye + side * (40.0f * sc), dir, dl, pl) && wallAt(eye - side * (40.0f * sc), dir, dr, pr) &&
					std::fabs(dl - dm) < 60.0f * sc && std::fabs(dr - dm) < 60.0f * sc) {
					best = dm;
					bestDir = dir;
					bestPt = pm;
				}
			}
			++c.seeks;
			if (best > 1e8f) {
				if (cfg.log) {
					logger::info("CLIMB {:08X} target {:.0f} above behind cover, {:.0f} sideways - no wide wall within 1500 to climb", c.id, td.z, tdh);
				}
				return false;
			}
			c.via = bestPt;
			c.viaOn = true;
			c.viaT = c.t;
			if (cfg.log) {
				logger::info("CLIMB {:08X} target {:.0f} above behind cover, {:.0f} sideways - heading for a wall {:.0f} away", c.id, td.z, tdh, best);
			}
			return true;
		}

		// Chasing, and the wall ends at the underside of a ledge: is there an outer edge close by to climb around?
		// (Not if it is just the ceiling of the room, with the target on another floor.)
		void FindLip(Crawler& c, const Raycast::Caster& r, const RE::Actor* a_target)
		{
			const float sc = c.scale;
			if (c.lipOn) {
				if (c.nT.z > 0.6f || c.t - c.lipT > 6.0f) {
					c.lipOn = false;
				}
				return;
			}
			if (std::fabs(c.nT.z) > 0.6f || c.t - c.lipScanT < 0.15f || a_target->GetPosition().z < c.A.z) {
				return;
			}
			c.lipScanT = c.t;
			const V3     out = Norm(V3{ c.nT.x, c.nT.y, 0.0f }, c.nT), up{ 0, 0, 1 };
			const V3     from = c.A + out * (15.0f * sc);
			Raycast::Hit u;
			if (!r.CastSolid(from, from + up * (70.0f * sc), u) || Raycast::IsActorRef(u.ref) || u.normal.z > -0.5f) {
				return;
			}
			const V3 under = u.point - up * (12.0f * sc);
			for (float k = 25.0f; k <= 300.0f; k += 25.0f) {
				Raycast::Hit h;
				const V3     p = under + out * (k * sc);
				if (r.CastSolid(under, p, h) && !Raycast::IsActorRef(h.ref)) {
					return;
				}
				if (!r.CastSolid(p, p + up * (200.0f * sc), h) || Raycast::IsActorRef(h.ref)) {
					c.lipOn = true;
					c.lipDir = out;
					c.lipT = c.t;
					if (Config::Get().climb.log) {
						logger::info("CLIMB {:08X} '{}' overhang above, climbing out over its edge ({:.0f} away)", c.id, c.name, k * sc);
					}
					return;
				}
			}
		}

		// Along a path. The path was found with rays over the real surface, so it is travelled as it is: no steering that
		// could get caught on uneven rock. Every step is put back onto the surface with one ray.
		void Follow(Crawler& c, const Raycast::Caster& r, float dt)
		{
			const auto& cfg = Config::Get().climb;
			const float sc = c.scale, total = c.pathLen.back(), left = total - c.along;
			const bool  fast = c.pathSpeed > 250.0f;
			const float want = c.paused ? 0.0f : (std::max)(c.pathSpeed * Smooth(left, -20.0f, 90.0f * sc), 60.0f);
			c.speed = want > c.speed ? (std::min)(want, c.speed + cfg.accel * (fast ? 2.0f : 1.0f) * dt) : (std::max)(want, c.speed - 3.0f * cfg.accel * dt);
			c.along = (std::min)(c.along + c.speed * dt, total);

			std::size_t i = 1;
			while (i + 1 < c.path.size() && c.pathLen[i] < c.along) {
				++i;
			}
			const auto &w0 = c.path[i - 1], &w1 = c.path[i];
			const float seg = (std::max)(c.pathLen[i] - c.pathLen[i - 1], 0.01f);
			const float u = Clamp((c.along - c.pathLen[i - 1]) / seg, 0.0f, 1.0f);
			const V3    P = w0.p + (w1.p - w0.p) * u;
			const V3    N = Norm(w0.n * (1.0f - u) + w1.n * u, w1.n);
			const V3    T = OnPlane(w1.p - w0.p, N, c.fwd);
			const V3    side = T.Cross(N);

			// Swinging left and right of it, less near either end and where there is no room.
			float lat = 0.0f;
			if (c.weave > 0.0f) {
				constexpr float kRate = 2.7f;
				c.weaveAt += dt * kRate * (1.0f + 0.35f * std::sin(c.t * 0.9f));
				const float wide = (std::min)(std::tan(c.weave * kDeg) * c.pathSpeed / kRate, 85.0f * std::sqrt(sc));
				lat = wide * std::sin(c.weaveAt) * Smooth((std::min)(c.along, left), 0.0f, 160.0f);
				Raycast::Hit h;
				const V3     hub = P + N * (22.0f * sc);
				if (std::fabs(lat) > 1.0f && r.CastSolid(hub, hub + side * (lat * 1.2f), h) && !Raycast::IsActorRef(h.ref)) {
					lat *= (std::max)(0.0f, (h.point - hub).Length() - 25.0f * sc) / (std::fabs(lat) * 1.2f);
				}
			}
			c.lateral += (lat - c.lateral) * (1.0f - std::exp(-dt / 0.12f));

			const V3 before = c.A;
			auto     snap = [&](const V3& q) {
				Raycast::Hit h;
				if (!r.CastSolid(q + N * (30.0f * sc), q - N * (40.0f * sc), h) || Raycast::IsActorRef(h.ref) || h.normal.Dot(N) < 0.3f) {
					return false;
				}
				c.A = h.point;
				c.nT = Norm(h.normal + N, N);
				return true;
			};
			if (!snap(P + side * c.lateral)) {
				c.lateral *= std::exp(-dt / 0.05f);
				if (!snap(P)) {
					c.A = P;
					c.nT = N;
				}
			}
			const V3 way = OnPlane(c.A - before, c.n, T);
			const V3 ahead = (c.A - before).Length() > 0.3f ? OnPlane(way + T, c.n, T) : T;
			const V3 face = !c.back ? ahead : c.haveLook ? OnPlane(c.look - c.A, c.n, ahead * -1.0f) : ahead * -1.0f;
			{
				const float ang = std::atan2(c.n.Dot(c.fwd.Cross(face)), c.fwd.Dot(face));
				const float lim = (fast ? 260.0f : (std::max)(cfg.turnDeg, 140.0f)) * kDeg * dt;
				c.fwd = OnPlane(AxisAngle(c.n, Clamp(ang, -lim, lim)) * c.fwd, c.n, T);
			}
			c.n = Norm(c.n + (c.nT - c.n) * (1.0f - std::exp(-dt / 0.10f)), c.nT);
			c.fwd = OnPlane(c.fwd, c.n, T);
			c.Av = (c.Av - c.A).Length() > 90.0f * sc ? c.A : c.Av + (c.A - c.Av) * (1.0f - std::exp(-dt / 0.05f));
			c.offset = cfg.stand * sc * Hor(c.n) + Config::Get().lurk.ceilStand * sc * (std::max)(0.0f, -c.n.z);
			c.arrived = false;
			if (c.along >= total) {
				c.path.clear();
				c.pathLen.clear();
				c.goal = c.A;
				c.arrived = true;
				c.creep = false;
				c.hung = c.hung || c.perch;
				c.lateral = 0.0f;
			}
		}

		// On a thread. Tips over head first and sinks, hangs there turning slowly, then swings round head up and climbs back.
		// silkTip is how far it is turned about one axis (0 = on the ceiling, 0.5 = head down, -0.5 = head up), so nothing flips.
		bool SilkOn(Crawler& c, RE::Actor* a, float dt)
		{
			const float sc = c.scale, belly = 28.0f * sc;
			c.silkT += dt;
			float tip = 0.5f, rate = 0.42f, want = 0.0f;
			if (c.silkGoing > 0) {
				const float left = c.silkDepth - c.silkZ;
				want = left > 0.5f ? (std::max)(62.0f * Smooth(left, -10.0f, 90.0f), 10.0f) : 0.0f;
				if (left <= 0.5f) {
					c.silkGoing = 0;
					c.silkT = 0.0f;
				}
			} else if (c.silkGoing == 0) {
				if (c.silkT > c.silkHold) {
					c.silkGoing = -1;
				}
			} else {
				const float top = 45.0f * sc;
				rate = c.silkFast ? 1.6f : 0.6f;
				tip = c.silkZ > top ? -0.5f : -0.5f * c.silkZ / top;
				// Climbs once it is the right way up.
				want = c.silkTip < 0.05f || c.silkZ < top ? -(c.silkFast ? 230.0f : 85.0f) : 0.0f;
			}
			c.silkV += Clamp(want - c.silkV, -400.0f * dt, (c.silkGoing > 0 ? 90.0f : 400.0f) * dt);
			c.silkZ = Clamp(c.silkZ + c.silkV * dt, 0.0f, c.silkDepth);
			c.silkTip += Clamp(tip - c.silkTip, -rate * dt, rate * dt);

			// Turns slowly this way and that about the thread.
			if (c.silkZ > 60.0f * sc) {
				c.silkFwd = Norm(AxisAngle({ 0, 0, 1 }, 0.22f * std::sin(c.t * 0.31f) * dt) * c.silkFwd, c.silkFwd);
			}
			const V3 axis = Norm(c.silkFwd.Cross({ 0, 0, -1 }), { 1, 0, 0 });
			const M3 R = AxisAngle(axis, kPi * c.silkTip);
			c.n = c.nT = Norm(R * V3{ 0, 0, -1 }, { 0, 0, -1 });
			c.fwd = OnPlane(R * c.silkFwd, c.n, c.fwd);
			const float deep = Smooth(c.silkZ, 0.0f, 120.0f);
			const V3    hub = c.silkTop - V3{ 0, 0, belly + c.silkZ } + V3{ std::sin(c.t * 0.9f), std::cos(c.t * 0.73f), 0.0f } * (4.0f * deep);
			c.A = c.Av = hub - c.n * belly;
			c.silkPos = c.silkTop - V3{ 0, 0, c.silkOff } + (hub - V3{ 0, 0, belly } - (c.silkTop - V3{ 0, 0, c.silkOff })) * Smooth(c.silkZ, 0.0f, 40.0f);
			c.speed = std::fabs(c.silkV);
			if (c.silkGoing < 0 && c.silkZ <= 0.0f && std::fabs(c.silkTip) < 0.01f) {
				SpiderSilk::Hide(c.id);
				c.silk = false;
				c.speed = 0.0f;
				c.n = c.nT = { 0, 0, -1 };
				c.A = c.Av = c.goal = c.silkTop;
				c.fwd = OnPlane(c.silkFwd, c.n, c.fwd);
				c.arrived = true;
				Drive(a, c);
				return true;
			}
			if (c.silkZ > 2.0f) {
				// It holds the thread with whichever end is up.
				SpiderSilk::Show(a, c.silkTop, hub + V3{ 0, 0, 34.0f * sc * std::fabs(std::sin(kPi * c.silkTip)) });
			}
			Drive(a, c);
			return true;
		}

		// Through the air from the wall to the ground, turning belly down on the way.
		bool LeapOn(Crawler& c, RE::Actor* a, float dt)
		{
			c.leapT += dt;
			// The bite lands 0.7 s after it starts: a little after touching down.
			if (!c.bit && c.leapTime - c.leapT < 0.62f && a->IsInCombat()) {
				c.bit = true;
				SpiderAttack::Lunge(a);
			}
			if (c.pounce && c.leapT < 0.0f && a->AsActorState() && a->AsActorState()->IsStaggered()) {
				End(c, a, "done");  // hit while it crouched
				return false;
			}
			const float u = Clamp(c.leapT / c.leapTime, 0.0f, 1.0f);
			const V3    d = c.leapTo - c.leapFrom;
			const V3    level{ d.x, d.y, 0.0f };
			c.A = c.Av = V3{ c.leapFrom.x + d.x * u, c.leapFrom.y + d.y * u, c.leapFrom.z + d.z * (0.3f * u + 0.7f * u * u) + c.hop * 4.0f * u * (1.0f - u) };
			V3 axis = c.leapN.Cross({ 0, 0, 1 });
			axis = axis.Length() > 0.1f ? Norm(axis, axis) : Norm(level, c.fwd);  // off a ceiling: roll over
			const float turn = std::acos(Clamp(c.leapN.z, -1.0f, 1.0f));
			c.n = c.nT = Norm(AxisAngle(axis, turn * Smooth(u, 0.0f, 0.65f)) * c.leapN, { 0, 0, 1 });
			c.fwd = OnPlane(c.fwd + (Norm(level, c.fwd) - c.fwd) * (1.0f - std::exp(-dt / 0.08f)), c.n, c.fwd);
			c.offset *= std::exp(-dt / 0.06f);
			c.speed = c.leapT < 0.0f ? 0.0f : level.Length() / c.leapTime;
			if (u >= 1.0f) {
				c.n = c.nT = { 0, 0, 1 };
				c.offset = 0.0f;
				Drive(a, c);
				End(c, a, "pounce");
				return false;
			}
			Drive(a, c);
			return true;
		}

		bool UpdateOne(Crawler& c, float dt)
		{
			const auto& cfg = Config::Get().climb;
			auto        ptr = c.handle.get();
			RE::Actor*  a = ptr.get();
			const char* drop = nullptr;
			if (!a || a->IsDead() || !a->Is3DLoaded() || a->IsInRagdollState()) {
				drop = "lost";
			} else if (a->AsActorState() && a->AsActorState()->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal) {
				drop = "knocked";
			} else if (a->IsInKillMove()) {
				drop = "killmove";  // the game is placing it now, don't touch it
			} else if (c.t > cfg.maxSeconds && !c.hung) {
				drop = "timeout";
			} else if (Host::Traversing(c.id)) {
				drop = "other";
			}
			RE::Actor* tgt = nullptr;
			if (!drop) {
				if (auto tp = c.target.get(); tp.get()) {
					tgt = tp.get();
					if (tgt->IsDead() || !tgt->Is3DLoaded()) {
						drop = "targetgone";
					}
				} else if (c.pursue) {
					drop = "targetgone";
				}
				if (!drop && c.pursue && !a->IsInCombat()) {
					drop = "calm";
				}
			}
			Raycast::Caster r;
			if (!drop && !r.Init(a)) {
				drop = "noworld";
			}
			if (drop) {
				End(c, a, drop);
				return false;
			}
			c.t += dt;
			c.scale = (a->Get3D(false) && a->Get3D(false)->world.scale > 0.05f) ? a->Get3D(false)->world.scale : 1.0f;
			const float sc = c.scale;
			if (c.pursue && tgt) {
				c.goal = tgt->GetPosition() + V3{ 0, 0, 0.3f * (std::max)(tgt->GetHeight(), 40.0f) };
			}
			// v6: climbing down a wall - let go once near the floor. The floor point is in the corner at the foot of the
			// wall, which it can't quite reach, so before it hung there motionless until the 40s timeout.
			if (c.descending && ((c.goal - c.A).Length() < 50.0f * sc || c.A.z - c.goal.z < 40.0f * sc || c.t - c.descT > 6.0f)) {
				End(c, a, "down");
				return false;
			}

			if (c.leaping) {
				return LeapOn(c, a, dt);
			}
			if (c.silk) {
				return SilkOn(c, a, dt);
			}
			// Steering by itself (not on a path that was checked beforehand) it could slip behind a wall where something leans on
			// it. Then what lies above it shows its back, or there is nothing at all. Back to where it was fine, and let go.
			if (c.path.empty() && r.indoors && !c.hung && (c.insideT -= dt) <= 0.0f) {
				c.insideT = 0.12f;
				Raycast::Hit over;
				const V3     eye = c.A + c.nT * (6.0f * sc);
				const bool   hit = r.CastSolid(eye, eye + c.nT * 5000.0f, over);
				const bool   in = hit ? Raycast::IsActorRef(over.ref) || over.normal.Dot(c.nT) < 0.2f : c.nT.z > 0.5f && !c.roofed;
				if (in) {
					c.roofed = c.roofed || (hit && c.nT.z > 0.5f);
					c.outside = 0;
					c.inOk = true;
					c.inA = c.A;
					c.inN = c.nT;
				} else if (++c.outside >= 2 && c.inOk) {
					logger::info("CLIMB {:08X} '{}' got behind a wall: put back", c.id, c.name);
					c.A = c.Av = c.inA;
					c.n = c.nT = c.inN;
					c.fwd = OnPlane(c.fwd, c.n, c.fwd);
					c.offset = cfg.stand * sc * Hor(c.n) + Config::Get().lurk.ceilStand * sc * (std::max)(0.0f, -c.n.z);
					Drive(a, c);
					End(c, a, "outside");
					return false;
				}
			}
			if (!c.path.empty() && !c.descending) {
				Follow(c, r, dt);
				Drive(a, c);
				return true;
			}

				// v3: pounce. On a wall or ceiling right next to its target, drop down onto it: the fight happens on the
			// floor, where the spider can be hit (on a wall the game's collision capsule stays upright and doesn't
			// match the body, so it was very hard to hit there).
			if (c.pursue && tgt && !c.descending && cfg.pounceDist > 0.0f && c.n.z < 0.3f) {
				const V3    tp = tgt->GetPosition();
				const float hd = std::hypot(tp.x - c.A.x, tp.y - c.A.y);
				if (hd < cfg.pounceDist * c.scale && c.A.z - tp.z > 50.0f * c.scale) {
					End(c, a, "pounce");
					return false;
				}
			}
			const V3    d = c.goal - c.A;
			const float dist3 = d.Length();
			const float stop = c.pursue ? cfg.stopDist * sc : 18.0f * sc;
			if (c.pursue && tgt && !c.descending) {
				FindLip(c, r, tgt);
			}
			// Close to the target but still on the wall below it is not there yet: it used to stop right under the
			// ledge the target stood on.
			const bool below = c.pursue && tgt && c.nT.z < 0.7f && c.A.z < tgt->GetPosition().z;
			c.arrived = dist3 <= stop && !below;
			c.hung = c.hung || (c.perch && c.arrived);
			if (c.arrived && !c.hold && (!c.pursue || c.n.z > 0.85f)) {
				End(c, a, c.pursue ? "arrived" : "done");
				return false;
			}
			// v4-v6: target overhead - walk into the chosen wall first; once on it steer for the target again.
			// Re-checked while crawling on the floor (v6), not only at the start.
			if (c.viaOn && (c.n.z < 0.75f || c.t - c.viaT > (c.perch ? 15.0f : 8.0f))) {
				c.viaOn = false;
				c.progDist = 1e9f;
			}
			// Lurking: keep going up the chosen wall, over ledges and small overhangs, until it is on the ceiling itself.
			if (c.perch && !c.viaOn && !c.hung) {
				const bool ceiling = c.nT.z < -0.7f && c.A.z > c.top.z - 250.0f * sc;
				const bool up = !c.descending && !ceiling && std::hypot(c.top.x - c.A.x, c.top.y - c.A.y) < 150.0f * sc;
				if (up != c.topOn) {
					c.topOn = up;
					c.progDist = 1e9f;
				}
			}
			if (c.pursue && tgt && !c.viaOn && c.t - c.seekT > 1.5f) {
				SeekWall(c, r, tgt);
			}
			V3       m = DesiredDir(c.viaOn ? c.via - c.A : c.topOn ? c.top - c.A : d, c.nT, c.fwd);
			if (c.lipOn) {
				m = OnPlane(c.nT.z < -0.5f ? c.lipDir : V3{ 0, 0, 1 }, c.nT, m);
			}
			V3 corr{};
			{
				V3          sep{};
				const float myR = cfg.sepRadius * sc;
				for (const auto& o : g_others) {
					if (o.id == c.id) {
						continue;
					}
					const V3    dd = c.A - o.pos;
					const float dist = dd.Length(), minD = (myR + o.r) * 0.9f;
					if (dist >= minD * 1.6f || dist < 0.01f) {
						continue;
					}
					const V3 dir = OnPlane(dd, c.nT, { 0, 0, 0 });
					const V3 dn = dir.Length() > 0.05f ? Norm(dir, dir) : OnPlane(c.fwd, c.nT, c.fwd) * -1.0f;
					const float k = 1.0f - dist / (minD * 1.6f);
					sep = sep + dn * (k * k);
					if (dist < minD) {
						corr = corr + dn * ((minD - dist) * 0.5f);
					}
				}
				if (sep.Length() > 0.01f && !c.arrived) {
					m = Norm(m + sep * 1.5f, m);
				}
			}

			V3 faceDir = m;
			if (tgt && !c.viaOn) {
				faceDir = OnPlane(tgt->GetPosition() - c.A, c.n, m);
			} else if (c.hung && c.arrived && c.haveLook) {
				faceDir = OnPlane(c.look - c.A, c.n, c.fwd);
			}
			{
				const float ang = std::atan2(c.n.Dot(c.fwd.Cross(faceDir)), c.fwd.Dot(faceDir));
				float       rate = cfg.turnDeg;
				if (const float cap = Config::Get().spider.maxTurnDeg; cap > 0.0f) {
					rate = (std::min)(rate, cap);
				}
				const float lim = rate * kDeg * dt;
				c.fwd = OnPlane(AxisAngle(c.n, Clamp(ang, -lim, lim)) * c.fwd, c.n, m);
			}

			const bool  struggling = c.flip > 3.0f || c.stuck > 0.5f;
			c.flip = (std::max)(0.0f, c.flip - 1.5f * dt);
			const float cs = c.fwd.Dot(m);
			const float factor = cs >= 0.0f ? cfg.sideFrac + (1.0f - cfg.sideFrac) * cs : cfg.sideFrac + (cfg.backFrac - cfg.sideFrac) * -cs;
			float       want = c.arrived ? 0.0f : cfg.speed * factor * (c.pursue ? Smooth(dist3, stop, stop + 120.0f * sc) : Smooth(dist3, 18.0f * sc, 120.0f * sc)) * (struggling ? 0.4f : 1.0f);
			// (Chasing too: it used to stand frozen a hair short of its target until the time ran out, big ones most of all.)
			if ((c.perch || c.pursue) && !c.arrived) {
				want = (std::max)(want, 40.0f * sc);  // the slow-down above reaches 0 just short of the spot
			}
			if (below) {
				want = (std::max)(want, 0.5f * cfg.speed);
			}
			c.speed = want > c.speed ? (std::min)(want, c.speed + cfg.accel * dt) : (std::max)(want, c.speed - 2.0f * cfg.accel * dt);

			if (c.speed > 1.0f) {
				Step        st;
				const float s = c.speed * dt;
				auto crosses = [&](const Step& t) {
					const float    hv = cfg.hover * c.scale * 0.7f;
					Raycast::Hit   h;
					auto blocked = [&](const V3& a_from, const V3& a_to) { return r.CastSolid(a_from, a_to, h) && !Raycast::IsActorRef(h.ref); };
					bool x = blocked(c.A + c.nT * hv, t.A + t.n * hv);
					// v3: a step that turns the body by more than ~80 degrees wraps around an edge. It must really go
					// AROUND it: out past the edge along the current surface, then over to the new one. A spider on a
					// ceiling used to find the floor of the room above through a seam and walk on top of it.
					// Burn It With Fire: not for kind 1 (walked into a surface ahead). That is an inside corner, there is no edge to
					// go around, and testing past it always hit the wall itself, so floor -> vertical wall was refused.
					if (!x && t.kind != 1 && t.n.Dot(c.nT) < 0.2f) {
						const V3    p0 = c.A + c.nT * hv;
						const V3    along = OnPlane(t.A - c.A, c.nT, c.fwd);
						const V3    p1 = p0 + along * ((t.A - c.A).Length() + 2.0f * hv);
						x = blocked(p0, p1) || blocked(p1, t.A + t.n * hv);
					}
					g_tunnel += x ? 1 : 0;
					return x;
				};
				// v4: no flip-flopping at an inside corner (floor <-> wall): a step straight back onto the surface it left
				// less than 0.6s ago is refused, so it commits to the wall (or the floor) instead of shaking between them.
				auto backflip = [&](const Step& t) { return t.n.Dot(c.nT) < 0.85f && c.t - c.flipT < 0.6f && t.n.Dot(c.prevN) > 0.95f; };
				bool        ok = Advance(r, c, m, s, st) && !crosses(st) && !backflip(st);
				for (int k = 0; k < 6 && !ok; ++k) {
					const float deg = (k < 2 ? 35.0f : k < 4 ? 70.0f : 105.0f) * ((k & 1) ? -1.0f : 1.0f) * c.slide;
					const V3    m2 = Norm(AxisAngle(c.nT, deg * kDeg) * m, m);
					if (Advance(r, c, m2, s, st) && !crosses(st) && !backflip(st)) {
						ok = true;
						if (deg < 0.0f) {
							c.slide = -c.slide;
						}
					}
				}
				if (ok) {
					if (st.n.Dot(c.nT) < 0.85f) {
						c.prevN = c.nT;
						c.flipT = c.t;
						c.flip += 1.0f;
					}
					c.A = st.A;
					c.nT = st.n;
					c.stuck = (std::max)(0.0f, c.stuck - dt);
					if (!struggling && c.t - c.goodT > 0.3f) {
						c.goodT = c.t;
						c.goodA = c.A;
						c.goodN = c.nT;
						c.haveGood = true;
					}
				} else {
					c.stuck += dt;
					c.speed *= 0.5f;
				}
			}
			if (corr.Length() > 0.01f) {
				const float lim = 150.0f * sc * dt;
				c.A = c.A + corr * ((std::min)(corr.Length(), lim) / corr.Length());
			}
			if (struggling && c.haveGood && c.flip + c.stuck * 4.0f > 5.0f && c.t - c.recovT > 1.0f) {
				c.recovT = c.t;
				if (++c.recov >= 3) {
					if (Descend(c, r, a)) {
						return true;
					}
					End(c, a, "wedged");
					return false;
				}
				c.A = c.goodA;
				c.nT = c.goodN;
				c.n = c.goodN;
				c.flip = 0.0f;
				c.stuck = 0.0f;
				c.slide = -c.slide;
				c.speed = 0.0f;
			}
			c.n = Norm(c.n + (c.nT - c.n) * (1.0f - std::exp(-dt / (struggling ? 0.3f : 0.08f))), c.nT);
			c.fwd = OnPlane(c.fwd, c.n, m);
			const float k = 1.0f - std::exp(-dt / (struggling ? 0.22f : 0.05f));
			c.Av = (c.Av - c.A).Length() > 80.0f * sc ? c.A : c.Av + (c.A - c.Av) * k;
			// The hitbox stays upright. On a ceiling it would be inside the rock, out of reach of arrows and stuck when
			// the spider lets go, so it hangs below. The body is drawn from the anchor and is not affected.
			c.offset = cfg.stand * sc * Hor(c.n) + Config::Get().lurk.ceilStand * sc * (std::max)(0.0f, -c.n.z);

			if (!c.arrived && want > 20.0f) {
				c.progT += dt;
				if (c.progT >= 1.5f) {
					// A lurker walks away from its spot to reach the wall, so measure to the wall first.
					const float left = c.perch && c.viaOn ? (c.via - c.A).Length() : c.topOn ? (c.top - c.A).Length() : dist3;
					if (left > c.progDist - 12.0f * sc) {
						c.stuck += 1.0f;
					}
					c.progDist = left;
					c.progT = 0.0f;
				}
			}
			if (c.stuck > 1.2f) {
				if (Descend(c, r, a)) {
					return true;
				}
				End(c, a, "blocked");
				return false;
			}
			Drive(a, c);
			if (cfg.log && c.t - c.logT > 2.0f) {
				c.logT = c.t;
				logger::info("CLIMB {:08X} '{}' t={:.1f} dist={:.0f} speed={:.0f} n=({:.2f},{:.2f},{:.2f}) fwd.m={:.2f} stuck={:.2f}", c.id, c.name, c.t, dist3, c.speed, c.n.x, c.n.y, c.n.z, cs, c.stuck);
			}
			return true;
		}

		bool Begin(RE::Actor* a, const V3& a_goal, RE::Actor* a_target, bool a_pursue, bool a_hold)
		{
			if (!On() || !a || !a->Is3DLoaded() || a->IsDead() || a->IsInKillMove() || FindC(a->GetFormID()) || !SpiderLegs::Has(a->GetFormID()) ||
				Host::Traversing(a->GetFormID())) {
				return false;
			}
			Raycast::Caster r;
			if (!r.Init(a)) {
				return false;
			}
			Crawler c;
			c.handle = a->GetHandle();
			c.id = a->GetFormID();
			c.name = a->GetName() ? a->GetName() : "";
			c.pursue = a_pursue;
			c.hold = a_hold;
			c.goal = a_goal;
			if (a_target) {
				c.target = a_target->GetHandle();
			}
			c.A = c.Av = a->GetPosition();
			const float yaw = a->data.angle.z;
			c.fwd = { std::sin(yaw), std::cos(yaw), 0.0f };
			c.yaw = yaw;
			c.scale = (a->Get3D(false) && a->Get3D(false)->world.scale > 0.05f) ? a->Get3D(false)->world.scale : 1.0f;
			Raycast::Hit hit;
			if (r.CastSolid(c.A + V3{ 0, 0, 30.0f * c.scale }, c.A - V3{ 0, 0, 60.0f * c.scale }, hit) && !Raycast::IsActorRef(hit.ref) && hit.normal.z > 0.3f) {
				c.n = c.nT = Norm(hit.normal, { 0, 0, 1 });
				c.A = c.Av = hit.point;
			}
			c.fwd = OnPlane(c.fwd, c.n, { 0, 1, 0 });
			// v4-v6: target overhead behind something solid (on a bridge, a ledge): head for a wide wall first.
			if (a_target) {
				SeekWall(c, r, a_target);
			}
			if (Config::Get().climb.log) {
				logger::info("CLIMB start {:08X} '{}' {} goal=({:.0f},{:.0f},{:.0f}) dist={:.0f}", c.id, c.name, a_pursue ? "pursue" : "goto", a_goal.x, a_goal.y, a_goal.z,
					(a_goal - c.A).Length());
			}
			Host::Claim(c.id, kClaimSec);
			g_c.push_back(std::move(c));
			return true;
		}

		void Scan(float a_now)
		{
			const auto& cfg = Config::Get().climb;
			auto*       player = RE::PlayerCharacter::GetSingleton();
			auto*       lists = RE::ProcessLists::GetSingleton();
			if (!player || !lists) {
				return;
			}
			const V3 pp = player->GetPosition();
			for (auto& h : lists->highActorHandles) {
				auto  ptr = h.get();
				auto* a = ptr.get();
				if (!a || a == player || a->IsDead() || !a->Is3DLoaded() || !a->IsInCombat()) {
					continue;
				}
				const RE::FormID id = a->GetFormID();
				if (FindC(id) || !SpiderLegs::Has(id) || SpiderBrood::IsYoung(id) || SpiderSqueeze::Busy(id) || SpiderSqueeze::Handles(a, 1.5f) ||
					(!Config::Get().fight.giantsClimb && SpiderLegs::RaceMatches(a->GetRace(), Config::Get().fight.rushRaces))) {
					continue;
				}
				if (auto it = g_cool.find(id); it != g_cool.end() && a_now < it->second) {
					continue;
				}
				auto* tgt = a->GetActorRuntimeData().currentCombatTarget.get().get();
				if (!tgt || tgt->IsDead() || !tgt->Is3DLoaded() || (a->GetPosition() - pp).Length() > 2500.0f) {
					continue;
				}
				const V3    d = tgt->GetPosition() - a->GetPosition();
				const float d3 = d.Length(), dh = std::hypot(d.x, d.y);
				auto&       memo = g_memo[id];
				if (memo.target != tgt->GetFormID()) {
					memo = { tgt->GetFormID(), d3, a_now };
				}
				if (d3 < memo.best - 40.0f) {
					memo.best = d3;
					memo.bestT = a_now;
				}
				bool        off = false;
				if (d3 > 250.0f && !Host::OnNavmesh(a, tgt)) {
					if (memo.offT < 0.0f) {
						memo.offT = a_now;
					}
					off = a_now - memo.offT > 0.6f;
				} else {
					memo.offT = -1.0f;
				}
				// v3: the last crawl from here toward this target failed: don't start the same one again right away.
				if (g_time - memo.failT < cfg.failWait && (a->GetPosition() - memo.failPos).Length() < 300.0f &&
					(tgt->GetPosition() - memo.failTgt).Length() < 300.0f) {
					continue;
				}
				const bool high = d.z >= cfg.minRise && d3 < cfg.engage;
				const bool stuck = a_now - memo.bestT > cfg.stuckSec && d3 < cfg.engage && dh > cfg.stopDist * 1.5f && !Host::Traversing(id) && !SpiderSqueeze::Handles(a, 0.0f);
				// v4: a target high up right above it counts too (it used to need some sideways distance)
				if ((high || stuck || off) && d3 > cfg.stopDist * 1.2f && (dh > cfg.stopDist * 0.8f || high)) {
					if (cfg.log) {
						logger::info("CLIMB trigger {:08X} '{}' {} dz={:.0f} d3={:.0f} noProgress={:.1f}s", id, a->GetName(), high ? "target above" : off ? "off navmesh" : "stuck", d.z, d3, a_now - memo.bestT);
					}
					Begin(a, tgt->GetPosition(), tgt, true, false);
					memo.bestT = a_now;
				}
			}
		}
	}

	bool Enabled() { return On(); }

	bool Crawlable(const Raycast::Hit& a_hit)
	{
		if (Raycast::IsActorRef(a_hit.ref) || a_hit.layer == RE::COL_LAYER::kTrees || NoCrawl(a_hit.ref)) {
			return false;
		}
		auto* base = a_hit.ref ? a_hit.ref->GetBaseObject() : nullptr;
		if (!base) {
			return true;  // terrain
		}
		// Doors move and loose items get knocked away, so nothing hangs from them.
		return base->Is(RE::FormType::Static) || base->Is(RE::FormType::MovableStatic);
	}

	bool PerchAt(RE::Actor* a_actor, const RE::NiPoint3& a_goal, const RE::NiPoint3& a_via, const RE::NiPoint3& a_top, const RE::NiPoint3& a_landing)
	{
		if (!Begin(a_actor, a_goal, nullptr, false, true)) {
			return false;
		}
		auto& c = g_c.back();
		c.perch = true;
		c.via = a_via;
		c.viaOn = true;
		c.viaT = 0.0f;
		c.top = a_top + V3{ 0, 0, 100.0f };  // aim past the corner so it does not slow down there
		c.landing = a_landing;
		return true;
	}

	Perch PerchState(RE::FormID a_id)
	{
		const Crawler* c = FindC(a_id);
		if (!c || !c->perch || c->descending) {
			return Perch::kNone;
		}
		return c->hung ? Perch::kHolding : Perch::kMoving;
	}

	namespace
	{
		void SetPath(Crawler& c, std::vector<Way> a_path, const RE::NiPoint3& a_landing, float a_speed)
		{
			c.path = std::move(a_path);
			c.path.insert(c.path.begin(), Way{ c.A, c.nT });
			c.pathLen.assign(1, 0.0f);
			for (std::size_t i = 1; i < c.path.size(); ++i) {
				c.pathLen.push_back(c.pathLen.back() + (c.path[i].p - c.path[i - 1].p).Length());
			}
			c.along = c.lateral = c.weave = 0.0f;
			c.paused = false;
			c.goal = c.path.back().p;
			c.landing = a_landing;
			c.pathSpeed = a_speed;
			c.topOn = c.viaOn = c.arrived = false;
			c.stuck = c.flip = c.progT = 0.0f;
			c.recov = 0;
			c.progDist = 1e9f;
		}
	}

	bool PerchPath(RE::Actor* a_actor, std::vector<Way> a_path, const RE::NiPoint3& a_landing, float a_speed)
	{
		if (a_path.empty() || !Begin(a_actor, a_path.back().p, nullptr, false, true)) {
			return false;
		}
		g_c.back().perch = true;
		SetPath(g_c.back(), std::move(a_path), a_landing, a_speed);
		return true;
	}

	void Creep(RE::FormID a_id, std::vector<Way> a_path, const RE::NiPoint3& a_landing, float a_speed)
	{
		if (auto* c = FindC(a_id); c && c->hung && !a_path.empty()) {
			c->creep = true;
			SetPath(*c, std::move(a_path), a_landing, a_speed);
		}
	}

	void Weave(RE::FormID a_id, float a_deg)
	{
		if (auto* c = FindC(a_id)) {
			c->weave = a_deg;
			c->weaveAt = static_cast<float>(std::rand() % 628) * 0.01f;
		}
	}

	void Backwards(RE::FormID a_id, bool a_on)
	{
		if (auto* c = FindC(a_id)) {
			c->back = a_on;
		}
	}

	bool PathEnd(RE::FormID a_id, Way& a_end, float& a_left)
	{
		const Crawler* c = FindC(a_id);
		if (!c || c->path.empty()) {
			return false;
		}
		a_end = c->path.back();
		a_left = c->pathLen.back() - c->along;
		return true;
	}

	bool Extend(RE::FormID a_id, const std::vector<Way>& a_path, const RE::NiPoint3& a_landing)
	{
		auto* c = FindC(a_id);
		if (!c || c->path.empty() || c->leaping) {
			return false;
		}
		for (const auto& w : a_path) {
			c->pathLen.push_back(c->pathLen.back() + (w.p - c->path.back().p).Length());
			c->path.push_back(w);
		}
		c->goal = c->path.back().p;
		c->landing = a_landing;
		return true;
	}

	float Crawled(RE::FormID a_id)
	{
		const Crawler* c = FindC(a_id);
		return c && !c->path.empty() ? c->along : 0.0f;
	}

	void Pause(RE::FormID a_id, bool a_on)
	{
		if (auto* c = FindC(a_id)) {
			c->paused = a_on;
		}
	}

	bool OnSilk(RE::FormID a_id)
	{
		const Crawler* c = FindC(a_id);
		return c && c->silk;
	}

	bool Dangle(RE::FormID a_id, float a_depth, float a_seconds)
	{
		auto*           c = FindC(a_id);
		auto            ptr = c ? c->handle.get() : RE::NiPointer<RE::Actor>{};
		Raycast::Caster r;
		Raycast::Hit    h;
		if (!c || c->leaping || c->silk || c->creep || !c->path.empty() || c->n.z > -0.8f || !ptr.get() || !r.Init(ptr.get()) || !SpiderSilk::Available()) {
			return false;
		}
		// Room all the way down and round it.
		const float sc = c->scale;
		const V3    hub = c->Av - V3{ 0, 0, 45.0f * sc };
		for (int k = 0; k < 5; ++k) {
			const float ang = static_cast<float>(k) * kPi / 2.0f, out = k < 4 ? 60.0f * sc : 0.0f;
			const V3    q = hub + V3{ std::sin(ang) * out, std::cos(ang) * out, 0.0f };
			if (r.CastSolid(q, q - V3{ 0, 0, a_depth + 90.0f * sc }, h)) {
				return false;
			}
		}
		c->silk = c->hung = true;
		c->silkGoing = 1;
		c->silkFast = false;
		c->silkTop = c->Av;
		c->silkOff = c->offset;
		c->silkDepth = a_depth;
		c->silkHold = a_seconds;
		c->silkFwd = Norm(V3{ c->fwd.x, c->fwd.y, 0.0f }, { 0, 1, 0 });
		c->silkT = c->silkZ = c->silkV = c->silkTip = 0.0f;
		c->silkPos = c->Av + c->n * c->offset;
		return true;
	}

	void Reel(RE::FormID a_id)
	{
		if (auto* c = FindC(a_id); c && c->silk) {
			c->silkGoing = -1;
			c->silkFast = true;
		}
	}

	void Leap(RE::FormID a_id, const RE::NiPoint3& a_to, bool a_bite)
	{
		if (auto* c = FindC(a_id)) {
			c->bit = !a_bite;
			c->path.clear();
			c->pathLen.clear();
			c->creep = false;
			c->leaping = true;
			c->leapFrom = c->Av;
			c->leapTo = a_to;
			c->leapN = c->n;
			c->leapT = 0.0f;
			const V3    d = a_to - c->Av;
			const float down = (std::max)(-d.z, 0.0f);
			c->leapTime = Clamp((std::max)(std::hypot(d.x, d.y) / 750.0f, std::sqrt(2.0f * down / 1370.0f)), 0.35f, 1.0f);
		}
	}

	bool Pounce(RE::Actor* a_actor, const RE::NiPoint3& a_to, float a_hop)
	{
		if (!Begin(a_actor, a_to, nullptr, false, true)) {
			return false;
		}
		if (!SpiderAttack::Lunge(a_actor)) {
			Host::Claim(g_c.back().id, 0.0f);
			g_c.pop_back();
			return false;
		}
		// The animation crouches until 0.25 s and bites at 0.7 s.
		auto& c = g_c.back();
		c.leaping = c.pounce = c.bit = true;
		c.viaOn = c.topOn = false;
		c.leapFrom = a_actor->GetPosition();
		c.leapTo = a_to;
		c.leapN = c.n = c.nT = { 0, 0, 1 };
		c.fwd = OnPlane(c.fwd, c.n, { 0, 1, 0 });
		c.leapT = -0.25f;
		c.leapTime = 0.45f;
		c.hop = a_hop;
		c.offset = 0.0f;
		return true;
	}

	bool Pouncing(RE::FormID a_id)
	{
		const Crawler* c = FindC(a_id);
		return c && c->pounce;
	}

	bool Emerge(RE::Actor* a_actor, const Way& a_start, std::vector<Way> a_path, const RE::NiPoint3& a_landing, float a_speed)
	{
		if (a_path.empty() || !Begin(a_actor, a_path.back().p, nullptr, false, true)) {
			return false;
		}
		auto& c = g_c.back();
		c.perch = true;
		c.A = c.Av = a_start.p;
		c.n = c.nT = a_start.n;
		c.fwd = OnPlane({ 0, 0, -1 }, c.n, { 0, 1, 0 });
		c.offset = Config::Get().climb.stand * c.scale * Hor(c.n);
		SetPath(c, std::move(a_path), a_landing, a_speed);
		return true;
	}

	void Trunk(RE::FormID a_id, const RE::NiPoint3& a_base, const RE::NiPoint3& a_up, float a_radius)
	{
		if (auto* c = FindC(a_id)) {
			c->trunkAt = a_base;
			c->trunkUp = a_up;
			c->trunk = a_radius;
		}
	}

	void SoftFall(RE::FormID a_id) { g_grace.push_back({ a_id, g_time + 2.5f }); }

	bool Leaping(RE::FormID a_id)
	{
		const Crawler* c = FindC(a_id);
		return c && c->leaping;
	}

	bool Creeping(RE::FormID a_id)
	{
		const Crawler* c = FindC(a_id);
		return c && c->creep;
	}

	void LookAt(RE::FormID a_id, const RE::NiPoint3& a_at)
	{
		if (auto* c = FindC(a_id)) {
			c->look = a_at;
			c->haveLook = true;
		}
	}

	void Drop(RE::FormID a_id)
	{
		for (auto it = g_c.begin(); it != g_c.end(); ++it) {
			if (it->id == a_id) {
				auto ptr = it->handle.get();
				End(*it, ptr.get(), "pounce");
				g_c.erase(it);
				return;
			}
		}
	}

	// Called just before the game writes a save. A spider saved on a ceiling would load there and fall, so it is put
	// on the floor for the save; Drive() puts it back on the next frame.
	void OnSave()
	{
		for (auto& c : g_c) {
			auto  ptr = c.handle.get();
			auto* a = ptr.get();
			if (!a || a->IsDead() || c.n.z > 0.75f) {
				continue;
			}
			Raycast::Caster r;
			Raycast::Hit    h;
			const V3        from = c.A + c.nT * (Config::Get().climb.hover * c.scale);
			if (r.Init(a) && r.CastSolid(from, from - V3{ 0, 0, 3000.0f }, h) && !Raycast::IsActorRef(h.ref)) {
				a->SetPosition(h.point, true);
			} else if (c.perch) {
				a->SetPosition(c.landing, true);
			}
		}
	}

	bool Active(RE::FormID a_id) { return FindC(a_id) != nullptr; }

	bool Get(RE::FormID a_id, Pose& a_out)
	{
		const Crawler* c = FindC(a_id);
		if (!c) {
			return false;
		}
		a_out.normal = c->n;
		a_out.fwd = c->fwd;
		a_out.anchor = c->Av;
		a_out.offset = c->offset;
		a_out.air = c->silk && c->silkZ > 25.0f * c->scale;
		a_out.busy = c->silk && c->silkGoing < 0;
		a_out.trunk = 0.0f;
		if (c->trunk > 0.0f && !c->leaping && c->n.z < 0.6f) {
			const V3 off = c->A - c->trunkAt;
			if ((off - c->trunkUp * off.Dot(c->trunkUp)).Length() < 1.6f * c->trunk + 12.0f) {
				a_out.trunk = c->trunk;
				a_out.trunkAt = c->trunkAt;
				a_out.trunkUp = c->trunkUp;
			}
		}
		return true;
	}

	bool GoTo(RE::Actor* a_actor, const RE::NiPoint3& a_goal, bool a_hold) { return Begin(a_actor, a_goal, nullptr, false, a_hold); }

	bool Pursue(RE::Actor* a_actor, RE::Actor* a_target) { return a_target && Begin(a_actor, a_target->GetPosition(), a_target, true, false); }

	void Stop(RE::FormID a_id)
	{
		for (auto it = g_c.begin(); it != g_c.end(); ++it) {
			if (it->id == a_id) {
				auto ptr = it->handle.get();
				End(*it, ptr.get(), "stopped");
				g_c.erase(it);
				return;
			}
		}
	}

	void Reset()
	{
		g_c.clear();
		g_grace.clear();
		g_cool.clear();
		g_memo.clear();
		g_endLogs = 0;
	}

	void OnFrame(float a_delta)
	{
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		g_time += a_delta;
		if (!On()) {
			for (auto& c : g_c) {
				auto ptr = c.handle.get();
				End(c, ptr.get(), "disabled");
			}
			g_c.clear();
			return;
		}
		{
			g_others.clear();
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* lists = RE::ProcessLists::GetSingleton();
			if (player && lists && !g_c.empty()) {
				g_others.push_back({ player->GetPosition(), (std::max)(player->GetBoundRadius(), 25.0f), player->GetFormID() });
				for (auto& h : lists->highActorHandles) {
					auto  ptr = h.get();
					auto* o = ptr.get();
					if (!o || o == player || o->IsDead() || !o->Is3DLoaded()) {
						continue;
					}
					g_others.push_back({ o->GetPosition(), (std::max)(o->GetBoundRadius(), 25.0f), o->GetFormID() });
				}
			}
			if (Config::Get().climb.log && !g_c.empty() && g_time - g_statT > 5.0f) {
				g_statT = g_time;
				logger::info("CLIMBSTAT crawlers={} probes={} rejected: backface={} insideStart={} notExposed={} tunnel={}", g_c.size(), g_probes, g_backface, g_inside, g_hidden, g_tunnel);
				g_probes = g_backface = g_inside = g_hidden = g_tunnel = 0;
				for (int l = 0; l < 64; ++l) {
					if (Raycast::g_skipped[l]) {
						logger::info("CLIMBSKIP layer {} ({}) skipped {} ray hits (not a surface)", l, RE::CollisionLayerToString(static_cast<RE::COL_LAYER>(l)), Raycast::g_skipped[l]);
						Raycast::g_skipped[l] = 0;
					}
				}
			}
		}
		for (auto it = g_c.begin(); it != g_c.end();) {
			if (UpdateOne(*it, a_delta)) {
				++it;
			} else {
				it = g_c.erase(it);
			}
		}
		for (auto it = g_grace.begin(); it != g_grace.end();) {
			auto* ref = RE::TESForm::LookupByID<RE::Actor>(it->id);
			if (g_time > it->until || !ref || ref->IsDead() || ref->IsInKillMove()) {
				it = g_grace.erase(it);
				continue;
			}
			if (auto* cc = ref->GetCharController()) {
				cc->fallStartHeight = ref->GetPosition().z;
				cc->fallTime = 0.0f;
			}
			++it;
		}
		if (g_time - g_scanT > 0.3f) {
			g_scanT = g_time;
			Scan(g_time);
		}
	}
}
