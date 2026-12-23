#include "SpiderLegs.h"
#include "AnimMath.h"
#include "Config.h"
#include "Host.h"
#include "Raycast.h"
#include "SpiderClimb.h"
#include "SpiderRig.h"
#include "SpiderShape.h"
#include "SpiderBody.h"
#include "SpiderPose.h"

namespace SpiderLegs
{
	using namespace AnimMath;

	namespace
	{
		constexpr int kMaxLegs = 8;
		constexpr const SpiderRig::Rig* kRigs[] = { &SpiderRig::kFrostbite, &SpiderRig::kDwarven };

		// For skeletons the IK does not know: no legs to drive, the whole model is tilted onto walls and ceilings and
		// keeps its own leg animation.
		constexpr SpiderRig::Rig kBodyOnly{ "body only", "", "", 0, -1.0f, 0.0f, 0, {} };

		struct LegState
		{
			float cool = 0, lastStart = -9.0f;
			V3    plant{}, nrm{ 0, 0, 1 };
			bool  swing = false;
			float t = 0, dur = 0.15f, apex = 0;
			V3    from{}, to{}, toN{ 0, 0, 1 };
		};

		struct Pub
		{
			V3            foot[kMaxLegs]{};
			V3            nrm[kMaxLegs]{};
			V3            n{ 0, 0, 1 };
			V3            fwd{ 0, 1, 0 };
			V3            orel{};
			float         w = 0, off = 0;
			std::uint32_t frame = 0;
		};

		struct Spider
		{
			std::mutex                    m;
			RE::FormID                    id = 0;
			const SpiderRig::Rig*         rig = nullptr;     // in use
			const SpiderRig::Rig*         legRig = nullptr;  // named legs found on the skeleton, or null
			SpiderShape::Shape            shape;
			std::shared_ptr<SpiderBody::Info> info;            // measured body, once loaded
			SpiderMesh::Trunk             trunk = SpiderMesh::Guess(1.0f);
			float                         trunkFor = 0.0f;   // size the guess was made for, -1 = measured
			V3                            push{};            // keeps the body out of walls
			RE::NiPointer<RE::NiAVObject> root;
			RE::NiAVObject*               body = nullptr;
			RE::NiAVObject*               bone[kMaxLegs][5]{};
			std::uint32_t                 seen = 0, postFrame = 0;

			bool      init = false, havePrev = false;
			V3        prevPos{}, vel{};
			float     prevHeading = 0, omega = 0, w = 0, offZ = 0, scale = 1.0f, logT = 0, airT = 0;
			V3        prevFoot[kMaxLegs]{};
			bool      havePrevFoot = false, prevOk = true;
			V3        nS{ 0, 0, 1 }, prevFwd{ 0, 1, 0 };
			LegState  leg[kMaxLegs];
			int       steps = 0;
			float     speedMax = 0, turnMax = 0;
			bool      mtLogged = false;
			// Rest-pose fit: 0 = not checked yet, 1 = skeleton matches the rig, the legs may be driven.
			int       fit = 0;
			float     fitT = 0, fitMin = 1e9f;
			bool      fitLogged = false;
			std::atomic<float> errMax{ 0.0f };

			float            wrote[kMaxLegs][5][4]{};
			V3               wroteTip[kMaxLegs]{};
			bool             haveWrote = false;
			std::atomic<int> posts[2]{};
			std::string      seq;
			char             cur[8]{};
			int              ovR = 0, ovRW = 0, renders = 0;
			float            worldMax = 0;
			int              pf = 0, pfPosts[2]{}, ovF = 0, ovP = 0, noPost = 0, multi = 0, recommits = 0, probeLogs = 0;
			float            probeT = 0, diffMax = 0;

			struct Redirect
			{
				RE::BShkbAnimationGraph* graph;
				int                      idx;
				RE::NiNode*              real;
				RE::NiNode*              dummy;
			};
			std::vector<Redirect>                                     redir;
			std::vector<RE::BSTSmartPointer<RE::BShkbAnimationGraph>> graphRefs;
			std::vector<RE::NiPointer<RE::NiNode>>                    dummies;
			RE::NiAVObject*                                           src[kMaxLegs][5]{};
			RE::NiAVObject*                                           srcBody = nullptr;
			bool                                                      hooked = false, hookFailed = false;

			// Body only, when the graph could not be redirected: undo last frame's tilt before adding a new one.
			RE::NiTransform clean, tilted;
			bool            haveTilt = false;

			Pub pub;
		};

		std::mutex                                           g_mutex;
		std::unordered_map<RE::FormID, std::shared_ptr<Spider>> g_table;
		std::atomic<std::uint32_t>                           g_frame{ 0 };
		float                                                g_time = 0;
		int                                                  g_restLogs = 0;

		std::shared_ptr<Spider> Find(RE::FormID a_id)
		{
			std::lock_guard lk(g_mutex);
			const auto      it = g_table.find(a_id);
			return it == g_table.end() ? nullptr : it->second;
		}

		bool Active() { return Config::Get().spider.enabled && Host::Enabled(); }

		std::string Lower(std::string a_s)
		{
			std::ranges::transform(a_s, a_s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
			return a_s;
		}

		bool MatchesAny(const RE::TESRace* a_race, const std::vector<std::string>& a_pats)
		{
			if (!a_race || a_pats.empty()) {
				return false;
			}
			const std::string edid = Lower(a_race->formEditorID.c_str() ? a_race->formEditorID.c_str() : "");
			const std::string name = Lower(a_race->GetName() ? a_race->GetName() : "");
			for (const auto& p : a_pats) {
				const auto lp = Lower(p);
				if (!lp.empty() && (edid.find(lp) != std::string::npos || (!name.empty() && name.find(lp) != std::string::npos))) {
					return true;
				}
			}
			return false;
		}

		float AngleBetween(const float (&a)[4], const float (&b)[4])
		{
			const float d = std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
			return 2.0f * std::acos((std::min)(d, 1.0f)) * 180.0f / kPi;
		}

		float AngleBetweenM(const M3& a, const M3& b)
		{
			float p[4], q[4];
			ToQuat(a, p);
			ToQuat(b, q);
			return AngleBetween(p, q);
		}

		bool Resolve(Spider& s, RE::NiAVObject* a_root, const SpiderRig::Rig& a_rig)
		{
			auto get = [&](const char* a_name) { return a_root->GetObjectByName(RE::BSFixedString(a_name)); };
			if (!get(a_rig.probe)) {
				return false;
			}
			s.body = get(a_rig.body);
			if (!s.body || !s.body->parent) {
				return false;
			}
			for (int i = 0; i < a_rig.count; ++i) {
				const auto& l = a_rig.legs[i];
				for (int k = 0; k < 5; ++k) {
					s.bone[i][k] = l.bone[k] ? get(l.bone[k]) : nullptr;
					if (l.bone[k] && !s.bone[i][k]) {
						return false;
					}
				}
				if (s.bone[i][1]->parent != s.bone[i][0] || s.bone[i][2]->parent != s.bone[i][1]) {
					return false;
				}
				if (s.bone[i][4]->parent != (s.bone[i][3] ? s.bone[i][3] : s.bone[i][2]) || (s.bone[i][3] && s.bone[i][3]->parent != s.bone[i][2])) {
					return false;
				}
			}
			return true;
		}

		// Reads the real bone lengths, scales and in-between nodes. Rotations are not read: they are animated.
		SpiderShape::Shape MeasureShape(const Spider& s, const SpiderRig::Rig& a_rig)
		{
			if (&a_rig != &SpiderRig::kFrostbite) {
				return SpiderShape::Vanilla(a_rig);
			}
			SpiderShape::LegIn in[kMaxLegs];
			for (int i = 0; i < a_rig.count; ++i) {
				// Walk up from the leg to the body bone, collecting nodes a replacer has put in between.
				int depth = 0;
				for (const RE::NiAVObject* n = s.bone[i][0]->parent; n != s.body; n = n->parent) {
					if (!n || ++depth > 8) {
						return SpiderShape::Vanilla(a_rig);
					}
					const auto& l = n->local;
					in[i].baseT = V3(l.translate) + (l.rotate * in[i].baseT) * l.scale;
					in[i].baseR = l.rotate * in[i].baseR;
					in[i].baseS *= l.scale;
				}
				for (int k = 0; k < 5; ++k) {
					in[i].lt[k] = s.bone[i][k]->local.translate;
					in[i].ls[k] = s.bone[i][k]->local.scale;
				}
				if (auto* foot = s.bone[i][4]->AsNode()) {
					for (auto& c : foot->GetChildren()) {
						if (c && c->AsNode()) {
							in[i].toe = c->local.translate;
							in[i].hasToe = true;
							break;
						}
					}
				}
			}
			const float rs = s.root->world.scale > 0.05f ? s.root->world.scale : 1.0f;
			return SpiderShape::Measure(a_rig, in, s.body->parent->world.scale / rs, s.body->local.scale);
		}

		int CountNodes(RE::NiAVObject* a_n)
		{
			int   n = 1;
			auto* node = a_n ? a_n->AsNode() : nullptr;
			if (node) {
				for (auto& c : node->GetChildren()) {
					n += c ? CountNodes(c.get()) : 0;
				}
			}
			return a_n ? n : 0;
		}

		// The animated bone closest to the root that carries most of the model.
		RE::NiAVObject* FindTrunk(RE::Actor* a, RE::NiAVObject* a_root)
		{
			RE::BSTSmartPointer<RE::BSAnimationGraphManager> mgr;
			if (!a->GetAnimationGraphManager(mgr) || !mgr) {
				return nullptr;
			}
			std::vector<const void*> animated;
			for (std::uint32_t gi = 0; gi < mgr->graphs.size(); ++gi) {
				auto* g = mgr->graphs[gi].get();
				if (!g || g->boneNodes.size() == 0 || g->boneNodes.size() > 1024 || !g->boneNodes.data()) {
					continue;
				}
				for (std::uint32_t j = 0; j < g->boneNodes.size(); ++j) {
					animated.push_back(g->boneNodes[j].node);
				}
			}
			RE::NiAVObject* at = a_root;
			for (int depth = 0; at && depth < 6; ++depth) {
				RE::NiAVObject* big = nullptr;
				int             most = 0;
				if (auto* node = at->AsNode()) {
					for (auto& c : node->GetChildren()) {
						const int n = c && c->AsNode() ? CountNodes(c.get()) : 0;
						if (n > most) {
							most = n;
							big = c.get();
						}
					}
				}
				if (!big || most < 5) {
					return nullptr;
				}
				if (std::ranges::find(animated, static_cast<const void*>(big->AsNode())) != animated.end()) {
					return big;
				}
				at = big;
			}
			return nullptr;
		}

		int Eligible(RE::Actor* a)
		{
			auto* cc = a->GetCharController();
			if (!cc) {
				return 2;
			}
			const bool air = !SpiderClimb::Active(a->GetFormID()) && cc->context.currentState != RE::hkpCharacterStateType::kOnGround;
			if (a->IsDead() || a->IsInRagdollState() || a->IsInKillMove() || a->IsOnMount()) {
				return 2;
			}
			const auto* st = a->AsActorState();
			if (!st || st->IsFlying() || st->IsSwimming() || st->IsBleedingOut() || st->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
				return 2;
			}
			if (Host::Traversing(a->GetFormID())) {  // FluidMotionNPC is jumping / routing / climbing it
				return 2;
			}
			return air ? 1 : 0;
		}

		void RestoreTilt(Spider& s)
		{
			if (!s.haveTilt) {
				return;
			}
			s.haveTilt = false;
			auto& l = s.body->local;
			if (AngleBetweenM(l.rotate, s.tilted.rotate) < 0.05f && (l.translate - s.tilted.translate).Length() < 0.01f) {
				l = s.clean;  // the animation has not written this bone since
			}
		}

		void CopyGraphPose(Spider& s)
		{
			if (!s.hooked) {
				if (s.haveTilt) {
					RestoreTilt(s);
					Refresh(s.body);
				}
				return;
			}
			for (const auto& r : s.redir) {
				r.real->local = r.dummy->local;
			}
			Refresh(s.body);
		}

		void Unhook(Spider& s)
		{
			RestoreTilt(s);
			if (!s.hooked) {
				return;
			}
			for (const auto& r : s.redir) {
				auto& arr = r.graph->boneNodes;
				if (static_cast<std::uint32_t>(r.idx) < arr.size() && arr[r.idx].node == r.dummy) {
					r.real->local = r.dummy->local;
					arr[r.idx].node = r.real;
				}
			}
			s.redir.clear();
			s.graphRefs.clear();
			s.dummies.clear();
			s.hooked = false;
			s.srcBody = s.body;
			std::memcpy(s.src, s.bone, sizeof(s.src));
			if (Config::Get().spider.log) {
				logger::info("SPIDERHOOK {:08X} unhooked", s.id);
			}
		}

		void Hook(RE::Actor* a, Spider& s)
		{
			if (s.hooked || s.hookFailed) {
				return;
			}
			RE::BSTSmartPointer<RE::BSAnimationGraphManager> mgr;
			if (!a->GetAnimationGraphManager(mgr) || !mgr) {
				return;
			}
			std::vector<RE::NiAVObject*> want{ s.body };
			for (int i = 0; i < s.rig->count; ++i) {
				for (int k = 0; k < 5; ++k) {
					if (s.bone[i][k]) {
						want.push_back(s.bone[i][k]);
					}
				}
			}
			std::vector<Spider::Redirect> found;
			std::vector<bool>             hit(want.size(), false);
			for (std::uint32_t gi = 0; gi < mgr->graphs.size(); ++gi) {
				auto* g = mgr->graphs[gi].get();
				if (!g) {
					continue;
				}
				auto& arr = g->boneNodes;
				if (arr.size() == 0 || arr.size() > 1024 || !arr.data()) {
					continue;
				}
				for (std::uint32_t j = 0; j < arr.size(); ++j) {
					for (std::size_t w = 0; w < want.size(); ++w) {
						if (arr[j].node && arr[j].node == want[w]) {
							found.push_back({ g, static_cast<int>(j), arr[j].node, nullptr });
							hit[w] = true;
						}
					}
				}
			}
			const auto missing = std::count(hit.begin(), hit.end(), false);
			if (missing) {
				s.hookFailed = true;
				logger::info("SPIDERHOOK {:08X} not redirected: {} of {} bones not in the graph bone table ({} graphs)", s.id, missing, want.size(), mgr->graphs.size());
				return;
			}
			std::unordered_map<RE::NiNode*, RE::NiNode*> made;
			for (auto& r : found) {
				auto& d = made[r.real];
				if (!d) {
					RE::NiPointer<RE::NiNode> n(RE::NiNode::Create(0));
					if (!n) {
						s.hookFailed = true;
						s.dummies.clear();
						return;
					}
					n->local = r.real->local;
					s.dummies.push_back(n);
					d = n.get();
				}
				r.dummy = d;
			}
			for (std::uint32_t gi = 0; gi < mgr->graphs.size(); ++gi) {
				if (mgr->graphs[gi]) {
					s.graphRefs.push_back(mgr->graphs[gi]);
				}
			}
			for (auto& r : found) {
				r.graph->boneNodes[r.idx].node = r.dummy;
			}
			s.redir = std::move(found);
			s.hooked = true;
			auto dummyOf = [&](RE::NiAVObject* a_n) -> RE::NiAVObject* {
				const auto it = made.find(static_cast<RE::NiNode*>(a_n));
				return it == made.end() ? a_n : it->second;
			};
			s.srcBody = dummyOf(s.body);
			for (int i = 0; i < s.rig->count; ++i) {
				for (int k = 0; k < 5; ++k) {
					s.src[i][k] = s.bone[i][k] ? dummyOf(s.bone[i][k]) : nullptr;
				}
			}
			if (Config::Get().spider.log) {
				logger::info("SPIDERHOOK {:08X} redirected {} graph bone entries ({} nodes, {} graphs)", s.id, s.redir.size(), made.size(), s.graphRefs.size());
			}
		}

		struct World
		{
			Raycast::Caster ray;
			float           upR = 45.0f, downR = 110.0f;

			bool Ground(const V3& a_p, const V3& a_up, V3& a_pt, V3& a_n) const
			{
				Raycast::Hit hit;
				if (ray.CastSolid(a_p + a_up * upR, a_p - a_up * downR, hit) && !Raycast::IsActorRef(hit.ref)) {
					const V3 nh = Norm(hit.normal, a_up);
					if (nh.Dot(a_up) < -0.2f) {
						a_pt = a_p;
						a_n = a_up;
						return false;
					}
					a_pt = hit.point;
					a_n = nh.Dot(a_up) > 0.3f ? nh : a_up;
					return true;
				}
				a_pt = a_p;
				a_n = a_up;
				return false;
			}
		};

		bool PatchSpeeds(RE::Movement::MaxSpeeds& a_d)
		{
			using namespace RE::Movement;
			const auto& c = Config::Get().spider;
			const float cap = c.maxTurnDeg * kPi / 180.0f;
			bool        changed = false;
			auto        set = [&](float& a_v, float a_new) {
				if (a_v != a_new) {
					a_v = a_new;
					changed = true;
				}
			};
			auto& sp = a_d.speeds;
			for (int m = 0; m < MaxSpeeds::kTotal; ++m) {
				const float f = sp[SPEED_DIRECTIONS::kForward][m];
				if (f > 0.0f) {
					for (int d : { SPEED_DIRECTIONS::kLeft, SPEED_DIRECTIONS::kRight }) {
						if (!(sp[d][m] > 0.0f)) {
							set(sp[d][m], f * c.sideSpeed);
						}
					}
					if (!(sp[SPEED_DIRECTIONS::kBack][m] > 0.0f)) {
						set(sp[SPEED_DIRECTIONS::kBack][m], f * c.backSpeed);
					}
				}
				if (cap > 0.0f && sp[SPEED_DIRECTIONS::kRotations][m] > cap) {
					set(sp[SPEED_DIRECTIONS::kRotations][m], cap);
				}
			}
			if (cap > 0.0f && a_d.rotateWhileMovingRun > cap) {
				set(a_d.rotateWhileMovingRun, cap);
			}
			return changed;
		}

		void PatchActorMovement(RE::Actor* a, Spider& s)
		{
			auto* proc = a->GetActorRuntimeData().currentProcess;
			auto* hi = proc ? proc->high : nullptr;
			if (!hi) {
				return;
			}
			auto&      d = hi->currentMovementType.defaultData;
			const auto before = d;
			if (PatchSpeeds(d) && Config::Get().spider.log && !s.mtLogged) {
				s.mtLogged = true;
				logger::info("SPIDERMT {:08X} '{}' actor movement data patched: L/R/F/B/Rot walk {:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f} run {:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f} rotMoving {:.2f} "
							 "(now rot {:.2f}/{:.2f} rotMoving {:.2f})",
					s.id, hi->currentMovementType.typeName.c_str(), before.speeds[0][0], before.speeds[1][0], before.speeds[2][0], before.speeds[3][0], before.speeds[4][0],
					before.speeds[0][1], before.speeds[1][1], before.speeds[2][1], before.speeds[3][1], before.speeds[4][1], before.rotateWhileMovingRun, d.speeds[4][0],
					d.speeds[4][1], d.rotateWhileMovingRun);
			}
		}

		V3 HomeWorld(const Spider& s, int i, const V3& a_anchor, const V3& a_right, const V3& a_fwd)
		{
			const V3& hm = s.shape.home[i];
			return a_anchor + (a_right * hm.x + a_fwd * hm.y) * s.scale;
		}

		V3 InPlane(const V3& a_v, const V3& a_up) { return a_v - a_up * a_v.Dot(a_up); }

		int g_fitLogs = 0;

		// Always logged (a few per load): it answers "which replacer skeleton did it see".
		void LogFit(RE::Actor* a, const Spider& s, float a_mean)
		{
			if (g_fitLogs++ >= 12) {
				return;
			}
			const auto& h = s.shape.home;
			logger::info("SPIDERFIT {:08X} '{}' race={} rig={} pose {:.0f} deg from rest, {} proportions, size {:.2f}, front foot ({:.0f},{:.0f}) back foot ({:.0f},{:.0f})", s.id,
				a->GetName(), a->GetRace() ? a->GetRace()->formEditorID.c_str() : "", s.rig->name, a_mean, s.shape.measured ? "replacer" : "vanilla", s.shape.size, h[0].x, h[0].y,
				h[s.rig->count - 2].x, h[s.rig->count - 2].y);
		}

		bool UseBodyOnly(RE::Actor* a, Spider& s)
		{
			if (!Config::Get().spider.anySkeleton) {
				return false;
			}
			auto* trunk = FindTrunk(a, s.root.get());
			if (!trunk || !trunk->parent) {
				return false;
			}
			s.rig = &kBodyOnly;
			s.body = s.srcBody = trunk;
			s.shape = {};
			s.fit = 1;
			if (g_fitLogs++ < 12) {
				logger::info("SPIDERFIT {:08X} '{}' race={} unknown skeleton: climbs by tilting '{}', keeps its own legs", s.id, a->GetName(),
					a->GetRace() ? a->GetRace()->formEditorID.c_str() : "", trunk->name.c_str() ? trunk->name.c_str() : "");
			}
			return true;
		}

		void Update(RE::Actor* a, Spider& s, const World& a_w, float dt, float now, float a_playerDist)
		{
			const auto& c = Config::Get().spider;
			const auto& rig = *s.rig;
			const V3    pos = a->GetPosition();
			s.scale = s.root->world.scale > 0.05f ? s.root->world.scale : 1.0f;
			const float sc = s.scale;

			// Rest-pose fit check: the IK assumes the vanilla skeleton's bone angles. A replacer whose legs are built
			// differently never comes close to the rig's rest pose and only gets its body tilted. Keeps checking.
			if (s.legRig && (s.fit != 1 || !rig.count)) {
				float sum = 0;
				int   cnt = 0;
				for (int i = 0; i < s.legRig->count; ++i) {
					for (int k = 0; k < 5; ++k) {
						if (!s.bone[i][k]) {
							continue;
						}
						float q[4];
						ToQuat(s.bone[i][k]->local.rotate, q);
						sum += AngleBetween(q, s.legRig->legs[i].rest[k]);
						++cnt;
					}
				}
				const float mean = cnt ? sum / static_cast<float>(cnt) : 180.0f;
				s.fitMin = (std::min)(s.fitMin, mean);
				s.fitT += dt;
				if (mean <= c.fitMaxDeg && !SpiderClimb::Active(s.id) && s.w <= 0.0f) {
					std::lock_guard lk(s.m);
					if (!rig.count) {
						Unhook(s);
						Resolve(s, s.root.get(), *s.legRig);
						s.srcBody = s.body;
						s.rig = s.legRig;
						s.hookFailed = false;
						s.init = false;
					}
					s.shape = MeasureShape(s, *s.legRig);
					s.fit = 1;
					LogFit(a, s, mean);
					return;
				}
				if (s.fit != 1 && s.fitT >= c.fitWarnSec) {
					if (!s.fitLogged) {
						s.fitLogged = true;
						logger::info("SPIDERFIT {:08X} '{}' leg angles differ from vanilla (closest {:.0f} deg > fFitMaxDeg {:.0f}): keeps its own leg animation", s.id,
							a->GetName(), s.fitMin, c.fitMaxDeg);
					}
					std::lock_guard lk(s.m);
					UseBodyOnly(a, s);
					return;
				}
			}
			const bool fits = s.fit == 1;
			if (fits) {
				if (c.omni && rig.count) {
					PatchActorMovement(a, s);
				}
				if (c.maxTurnDeg > 0.0f && rig.count) {
					Host::SetMaxTurn(s.id, c.maxTurnDeg, 0.5f);  // FluidMotionNPC route legs turn it no faster than this
				}
			}

			SpiderClimb::Pose cp;
			const bool        crawl = SpiderClimb::Get(s.id, cp);
			const V3          baseUp = crawl ? Norm(cp.normal, { 0, 0, 1 }) : V3{ 0, 0, 1 };
			const V3          anchor = crawl ? V3(cp.anchor) : pos;
			const float       heading = a->data.angle.z;
			const V3          fwdIn = crawl ? V3(cp.fwd) : V3{ std::sin(heading), std::cos(heading), 0.0f };
			const V3          fwdB = Norm(InPlane(fwdIn, baseUp), fwdIn);
			const V3          rightB = fwdB.Cross(baseUp);

			if (s.trunkFor >= 0.0f) {
				if (s.info && s.info->ready.load(std::memory_order_acquire) && s.info->trunk.measured) {
					s.trunk = s.info->trunk;
					s.trunkFor = -1.0f;
				} else if (s.trunkFor != s.shape.size) {
					s.trunkFor = s.shape.size;
					s.trunk = SpiderMesh::Guess(s.shape.size);
				}
			}
			const auto cast = [&](const V3& a_from, const V3& a_to, V3& a_pt, V3& a_nr) {
				Raycast::Hit h;
				if (!a_w.ray.CastSolid(a_from, a_to, h) || Raycast::IsActorRef(h.ref)) {
					return false;
				}
				a_pt = h.point;
				a_nr = Norm(h.normal, a_from - a_to);
				return true;
			};
			SpiderPose::Body bd;
			bd.up = baseUp;
			if (crawl) {
				const float within = s.trunk.back[0] * sc * 1.6f + 40.0f;
				bd = SpiderPose::Solve(cast, [&](const V3& a_nr) { return SpiderClimb::CameFrom(s.id, a_nr, within); }, s.trunk, anchor, baseUp, fwdB, sc);
			}

			const int  el = Eligible(a);
			s.airT = el == 1 ? s.airT + dt : 0.0f;
			// Without IK legs it only needs help on a wall or ceiling, and to roll upright again.
			const bool need = rig.count || crawl || (s.w > 0.0f && s.nS.Dot(baseUp) < 0.98f);
			const bool ok = fits && need && (el == 0 || (el == 1 && (s.airT < 0.3f || !rig.count)));
			if (ok != s.prevOk && c.log) {
				static int fadeLogs = 0;
				if (fadeLogs++ < 40) {
					logger::info("SPIDERFADE {:08X} ok={} reason={} airT={:.2f} w={:.2f}", s.id, ok, el, s.airT, s.w);
				}
			}
			s.prevOk = ok;
			if (!s.init) {
				s.nS = baseUp;
			}
			if (s.havePrev) {
				const V3 d = anchor - s.prevPos;
				if (d.Length() > 150.0f * sc) {
					s.init = false;
					s.vel = {};
					s.nS = baseUp;
				} else {
					s.vel = s.vel + (d * (1.0f / dt) - s.vel) * (1.0f - std::exp(-dt / 0.15f));
					const float om = -std::atan2(baseUp.Dot(s.prevFwd.Cross(fwdB)), s.prevFwd.Dot(fwdB)) / dt;
					s.omega = s.omega + (om - s.omega) * (1.0f - std::exp(-dt / 0.08f));
					s.turnMax = (std::max)(s.turnMax, std::fabs(s.omega));
				}
			}
			// Dropping off a ceiling: "up" just flipped. Blending two opposite directions gets stuck upside down, so
			// push it sideways and the body rolls over as it falls.
			if (s.nS.Dot(baseUp) < -0.5f) {
				s.nS = Norm(s.nS + rightB * 0.5f, baseUp);
			}
			s.prevPos = anchor;
			s.prevFwd = fwdB;
			s.havePrev = true;

			const float step = dt / (std::max)(c.fade, 0.02f);
			s.w = ok ? (std::min)(1.0f, s.w + step) : (std::max)(0.0f, s.w - step);
			{
				std::lock_guard lk(s.m);
				if (a->IsDead() || a->IsInRagdollState() || (!ok && s.w <= 0.0f)) {
					Unhook(s);
				} else if (ok) {
					Hook(a, s);
				}
			}
			if (!ok) {
				if (s.w <= 0.0f) {
					s.init = false;
				}
			} else {
				World w = a_w;
				const float size = s.shape.size;
				w.upR = 30.0f * sc * (std::max)(1.0f, size);
				w.downR = 90.0f * sc * (std::max)(1.0f, size);
				const V3    bodyUp = Norm(s.nS, baseUp);
				const V3    fwdL = crawl ? RotBetween(baseUp, bodyUp) * fwdB : Norm(InPlane(fwdB, bodyUp), fwdB);
				const V3    rightL = fwdL.Cross(bodyUp);
				const V3    velS = InPlane(s.vel, baseUp);
				const float speed = velS.Length();
				s.speedMax = (std::max)(s.speedMax, speed);
				const V3    dir = speed > 8.0f ? velS * (1.0f / speed) : fwdL;
				const float lat = speed > 8.0f ? std::fabs(dir.Dot(rightL)) : 0.0f;
				const float thr = (std::min)(c.stepDist + c.stepDistSpeed * speed, c.stepDistMax) * (1.0f - (1.0f - c.sideStep) * lat) * sc * size;
				const float stride = thr * (1.0f + c.overshoot);
				const float swingFrac = c.swingFracSlow + (c.swingFrac - c.swingFracSlow) * Smooth(speed, 40.0f, 300.0f);
				const float dur = Clamp(swingFrac * stride / (std::max)(speed, c.swingSlow), c.swingMin, c.swingMax);

				// On the floor feet just look down. While climbing they also follow the surface around corners.
				auto hold = [&](const V3& a_center, const V3& a_p, V3& a_pt, V3& a_nr) {
					if (!crawl) {
						return w.Ground(a_p, bodyUp, a_pt, a_nr);
					}
					return SpiderPose::Foothold(cast, a_center + s.push, a_p, bodyUp, w.upR, w.downR, a_pt, a_nr);
				};
				auto target = [&](int i, float tAhead, V3& a_pt, V3& a_n) {
					const V3&   hm = s.shape.home[i];
					const float om = std::fabs(s.omega) > 0.2f ? s.omega : 0.0f, r = (std::max)(std::hypot(hm.x, hm.y) * sc, 1.0f);
					const float lead = Clamp(om * 0.25f, -c.overshoot * thr / r, c.overshoot * thr / r);
					const M3    R = AxisAngle(bodyUp, -(om * tAhead + lead));
					const V3    home = HomeWorld(s, i, anchor + velS * tAhead, R * rightL, R * fwdL);
					const V3    p = home + dir * (c.overshoot * thr * Smooth(speed, 15.0f, 80.0f));
					return hold(anchor + velS * tAhead, p, a_pt, a_n);
				};

				if (!s.init) {
					for (int i = 0; i < rig.count; ++i) {
						auto&       L = s.leg[i];
						const V3    h = HomeWorld(s, i, anchor, rightL, fwdL);
						const float ph = ((rig.legs[i].row + (rig.legs[i].right ? 1 : 0)) & 1) ? -1.0f : 1.0f;
						hold(anchor, h + fwdL * (ph * 0.35f * c.stepDist * sc * size), L.plant, L.nrm);
						L.swing = false;
					}
					s.init = true;
					s.offZ = 0.0f;
				}

				int swinging = 0;
				for (int i = 0; i < rig.count; ++i) {
					auto& L = s.leg[i];
					if (!L.swing) {
						continue;
					}
					L.t += dt / L.dur;
					if (L.t >= 1.0f) {
						L.swing = false;
						L.plant = L.to;
						L.nrm = L.toN;
						L.cool = 0.1f;
						++s.steps;
					} else {
						++swinging;
					}
				}

				struct Want
				{
					int   i;
					float u;
				};
				Want want[kMaxLegs];
				int  nWant = 0;
				for (int i = 0; i < rig.count; ++i) {
					auto& L = s.leg[i];
					L.cool = (std::max)(0.0f, L.cool - dt);
					if (L.swing || L.cool > 0.0f) {
						continue;
					}
					const V3    h = HomeWorld(s, i, anchor, rightL, fwdL);
					const float d = InPlane(L.plant - h, bodyUp).Length();
					if (d > thr) {
						want[nWant++] = { i, d / thr };
					}
				}
				std::sort(want, want + nWant, [](const Want& x, const Want& y) { return x.u > y.u; });
				const bool fast = speed > 250.0f;
				const int  maxSwing = (std::max)(1, rig.count / 2) + (fast ? 1 : 0);
				int       started = 0;
				for (int k = 0; k < nWant && started < c.maxPerFrame; ++k) {
					const int i = want[k].i;
					const bool force = want[k].u > 1.25f;
					if (force) {
						if (swinging >= (want[k].u > 2.0f ? rig.count - 2 : rig.count * 3 / 4)) {
							continue;
						}
					} else {
						if (swinging >= maxSwing || s.leg[i ^ 1].swing || (!fast && ((i >= 2 && s.leg[i - 2].swing) || (i + 2 < rig.count && s.leg[i + 2].swing)))) {
							continue;
						}
					}
					auto& L = s.leg[i];
					V3    pt, pn;
					const bool  hit = target(i, dur, pt, pn);
					const float disp = InPlane(pt - L.plant, bodyUp).Length();
					if (disp < 0.25f * thr || (!hit && !force)) {
						L.cool = 0.3f;
						continue;
					}
					if (c.log && now - L.lastStart < 0.35f && speed < 120.0f) {
						static int rapidLogs = 0;
						if (rapidLogs++ < 40) {
							logger::info("SPIDERRAPID {:08X} leg={} restep after {:.0f}ms speed={:.0f} u={:.2f} thr={:.1f} disp={:.1f} hit={}", s.id, i,
								(now - L.lastStart) * 1000.0f, speed, want[k].u, thr, disp, hit);
						}
					}
					L.lastStart = now;
					L.swing = true;
					L.t = 0.0f;
					L.dur = c.footSpeed > 0.0f ? Clamp(disp / (c.footSpeed * sc + 2.0f * speed), dur, (std::max)(dur, c.swingMax)) : dur;
					L.from = L.plant;
					L.to = pt;
					L.toN = pn;
					L.apex = c.stepHeight * sc * size + (std::max)(0.0f, (L.to - L.from).Dot(bodyUp));
					++swinging;
					++started;
				}
			}

			{
				float wsum = 0, su = 0, sv = 0, sh = 0;
				V3    gp[kMaxLegs];
				float gw[kMaxLegs], gu[kMaxLegs], gv[kMaxLegs], gh[kMaxLegs];
				for (int i = 0; i < rig.count; ++i) {
					const auto& L = s.leg[i];
					gp[i] = L.swing ? L.to : L.plant;
					gw[i] = L.swing ? 0.25f : 1.0f;
					const V3 q = gp[i] - anchor;
					gu[i] = q.Dot(rightB);
					gv[i] = q.Dot(fwdB);
					gh[i] = q.Dot(baseUp);
					wsum += gw[i];
					su += gu[i] * gw[i];
					sv += gv[i] * gw[i];
					sh += gh[i] * gw[i];
				}
				if (crawl && bd.corner) {
					// Tipping over a corner: the feet are on two surfaces, so the body follows the corner, not a plane.
					s.nS = Norm(s.nS + (bd.up - s.nS) * (1.0f - std::exp(-dt / 0.08f)), bd.up);
					s.offZ *= std::exp(-dt / 0.1f);
				} else if (s.init && wsum > 0.1f) {
					const float ub = su / wsum, vb = sv / wsum, hb = sh / wsum;
					float       cuu = 0, cuv = 0, cvv = 0, cuh = 0, cvh = 0;
					for (int i = 0; i < rig.count; ++i) {
						const float x = gu[i] - ub, y = gv[i] - vb, z = gh[i] - hb;
						cuu += gw[i] * x * x;
						cuv += gw[i] * x * y;
						cvv += gw[i] * y * y;
						cuh += gw[i] * x * z;
						cvh += gw[i] * y * z;
					}
					const float det = cuu * cvv - cuv * cuv;
					float       ga = 0, gb = 0;
					if (det > 1.0f) {
						ga = (cuh * cvv - cvh * cuv) / det;
						gb = (cvh * cuu - cuh * cuv) / det;
					}
					const float maxG = std::tan(c.maxTiltDeg * kPi / 180.0f), gl = std::hypot(ga, gb);
					if (gl > maxG) {
						ga *= maxG / gl;
						gb *= maxG / gl;
					}
					const V3    n = Norm(baseUp - rightB * ga - fwdB * gb, baseUp);
					const float h0 = hb - ga * ub - gb * vb;
					const float offT = Clamp(h0, -30.0f * sc, 30.0f * sc);
					const float k = 1.0f - std::exp(-dt / (std::max)(c.bodyTime, 0.01f));
					s.offZ += (offT - s.offZ) * k;
					s.nS = Norm(s.nS + (n - s.nS) * (k * 0.7f), baseUp);
				} else if (!rig.count) {
					s.nS = Norm(s.nS + (baseUp - s.nS) * (1.0f - std::exp(-dt / 0.12f)), baseUp);
				}
			}

			{
				const V3 want = crawl ? bd.push + SpiderPose::Clear(s.trunk, baseUp, fwdB, Norm(s.nS, baseUp), sc) : V3{};
				s.push = s.push + (want - s.push) * (1.0f - std::exp(-dt / 0.03f));
			}

			{
				std::lock_guard lk(s.m);
				auto&           p = s.pub;
				const V3        bodyUp = Norm(s.nS, baseUp);
				p.frame = g_frame.load();
				p.w = s.w;
				p.off = s.offZ;
				p.n = bodyUp;
				p.fwd = crawl ? RotBetween(baseUp, bodyUp) * fwdB : fwdB;
				p.orel = (anchor - pos) + baseUp * s.offZ + s.push;
				for (int i = 0; i < rig.count; ++i) {
					const auto& L = s.leg[i];
					if (L.swing) {
						const float e = Smooth(L.t, 0.0f, 1.0f);
						p.foot[i] = L.from + (L.to - L.from) * e + bodyUp * (L.apex * std::sin(kPi * Clamp(L.t, 0.0f, 1.0f)));
						p.nrm[i] = Norm(bodyUp + (L.toN - bodyUp) * e, bodyUp);
					} else {
						p.foot[i] = L.plant;
						p.nrm[i] = L.nrm;
					}
				}
			}

			if (c.log) {
				static int jumpLogs = 0;
				for (int i = 0; i < rig.count; ++i) {
					const V3 f = s.pub.foot[i];
					if (s.havePrevFoot && s.w > 0.5f && jumpLogs < 60) {
						const float d = (f - s.prevFoot[i]).Length();
						if (d > 40.0f * sc * s.shape.size + 3.5f * s.vel.Length() * dt) {
							++jumpLogs;
							const auto& L = s.leg[i];
							logger::info("SPIDERJUMP {:08X} leg={} moved {:.1f} in {:.0f}ms swing={} t={:.2f} dur={:.2f} speed={:.0f} from=({:.0f},{:.0f},{:.0f}) to=({:.0f},{:.0f},{:.0f}) foot=({:.0f},{:.0f},{:.0f})",
								s.id, i, d, dt * 1000.0f, L.swing, L.t, L.dur, s.vel.Length(), L.from.x, L.from.y, L.from.z, L.to.x, L.to.y, L.to.z, f.x, f.y, f.z);
						}
					}
					s.prevFoot[i] = f;
				}
				s.havePrevFoot = true;
			}

			if (c.log && a_playerDist < 1200.0f && now - s.logT > 5.0f) {
				const float span = s.logT > 0.0f ? now - s.logT : 5.0f;
				s.logT = now;
				int sw = 0;
				for (int i = 0; i < rig.count; ++i) {
					sw += s.leg[i].swing ? 1 : 0;
				}
				logger::info("SPIDER {:08X} {} ok={} w={:.2f} speed={:.0f} (max {:.0f}) swinging={}/{} steps/s={:.1f} offZ={:.1f} tilt={:.1f}deg tipMiss(max)={:.1f}u turnMax={:.0f}deg/s", s.id, rig.name, ok, s.w,
					s.vel.Length(), s.speedMax, sw, rig.count, static_cast<float>(s.steps) / span, s.offZ,
					std::acos(Clamp(s.nS.z, -1.0f, 1.0f)) * 180.0f / kPi, s.errMax.exchange(0.0f), s.turnMax * 180.0f / kPi);
				s.steps = 0;
				s.turnMax = 0;
				s.speedMax = 0;
			}
		}

		std::shared_ptr<Spider> Bind(RE::Actor* a, std::uint32_t a_frame)
		{
			RE::NiAVObject* root = a->Get3D(false);
			if (!root) {
				return nullptr;
			}
			auto s = Find(a->GetFormID());
			if (s && s->root.get() == root) {
				s->seen = a_frame;
				return s->rig ? s : nullptr;
			}
			if (s && s->rig) {
				std::lock_guard lk(s->m);
				Unhook(*s);
			}
			auto n = std::make_shared<Spider>();
			n->id = a->GetFormID();
			n->root.reset(root);
			n->seen = a_frame;
			const bool known = MatchesAny(a->GetRace(), Config::Get().spider.races);
			const bool excluded = MatchesAny(a->GetRace(), Config::Get().spider.excludeRaces);
			for (const auto* r : kRigs) {
				if (!excluded && Resolve(*n, root, *r)) {
					n->rig = n->legRig = r;
					n->shape = SpiderShape::Vanilla(*r);
					n->srcBody = n->body;
					std::memcpy(n->src, n->bone, sizeof(n->src));
					break;
				}
			}
			if (!n->rig) {
				std::memset(n->bone, 0, sizeof(n->bone));
				n->body = nullptr;
				// No legs it knows, but called a spider: climb without IK.
				if (!excluded && MatchesAny(a->GetRace(), Config::Get().spider.races) && !UseBodyOnly(a, *n)) {
					n->rig = nullptr;
				}
			}
			if (n->rig && (known || n->legRig == &SpiderRig::kFrostbite)) {
				n->info = SpiderBody::Request(a);
			}
			{
				std::lock_guard lk(g_mutex);
				g_table[n->id] = n;
			}
			if (n->rig && Config::Get().spider.log) {
				float sum = 0, mx = 0;
				int   cnt = 0;
				for (int i = 0; i < n->rig->count; ++i) {
					for (int k = 0; k < 5; ++k) {
						if (!n->bone[i][k]) {
							continue;
						}
						float q[4];
						ToQuat(n->bone[i][k]->local.rotate, q);
						const float ang = AngleBetween(q, n->rig->legs[i].rest[k]);
						sum += ang;
						mx = (std::max)(mx, ang);
						++cnt;
					}
				}
				if (g_restLogs++ < 6) {
					logger::info("SPIDER bound {:08X} '{}' rig={} legs={} restcheck: mean {:.1f} max {:.1f} deg (graph pose vs skeleton rest; ~0 when idle)",
						n->id, a->GetName(), n->rig->name, n->rig->count, cnt ? sum / static_cast<float>(cnt) : 0.0f, mx);
				}
			}
			return n->rig ? n : nullptr;
		}
	}

	bool Has(RE::FormID a_id)
	{
		if (!Active()) {
			return false;
		}
		const auto s = Find(a_id);
		return s && s->rig && s->fit == 1;
	}

	bool IsFrostbite(RE::FormID a_id)
	{
		const auto s = Find(a_id);
		return s && s->legRig == &SpiderRig::kFrostbite;
	}

	float Size(RE::FormID a_id)
	{
		const auto s = Find(a_id);
		return s ? s->shape.size : 1.0f;
	}

	bool RaceMatches(const RE::TESRace* a_race, const std::vector<std::string>& a_pats) { return MatchesAny(a_race, a_pats); }

	void Reset()
	{
		std::lock_guard lk(g_mutex);
		for (auto& [id, s] : g_table) {
			if (s->rig) {
				std::lock_guard sl(s->m);
				Unhook(*s);
			}
		}
		g_table.clear();
		g_restLogs = 0;
		g_fitLogs = 0;
	}

	namespace
	{
		using SpiderShape::Chain;
		using SpiderShape::Solve2;

		bool Finite(const V3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

		float PoseDiff(const Spider& s)
		{
			float mx = 0;
			for (int i = 0; i < s.rig->count; ++i) {
				int ci = 0;
				for (int k = 0; k < 5; ++k) {
					if (!s.bone[i][k]) {
						continue;
					}
					float q[4];
					ToQuat(s.bone[i][k]->local.rotate, q);
					mx = (std::max)(mx, AngleBetween(q, s.wrote[i][ci++]));
				}
			}
			return mx;
		}

		void ProbeFrame(Spider& s)
		{
			std::lock_guard lk(s.m);
			if (!s.haveWrote) {
				return;
			}
			const int   j = s.posts[0].exchange(0), u = s.posts[1].exchange(0);
			if (g_frame.load() - s.pub.frame > 4) {
				return;
			}
			const float d = PoseDiff(s);
			s.pfPosts[0] += j;
			s.pfPosts[1] += u;
			s.noPost += (j + u) == 0;
			s.multi += (j + u) > 1;
			s.ovF += d > 3.0f;
			s.diffMax = (std::max)(s.diffMax, d);
			s.cur[0] = static_cast<char>('0' + (std::min)(j + u, 9));
			s.cur[1] = d > 3.0f ? 'V' : 'o';
			if (d > 3.0f && Config::Get().spider.recommit && s.pub.w > 0.99f) {
				for (int i = 0; i < s.rig->count; ++i) {
					int ci = 0;
					for (int k = 0; k < 5; ++k) {
						if (s.bone[i][k]) {
							s.bone[i][k]->local.rotate = FromQuat(s.wrote[i][ci++]);
						}
					}
				}
				Refresh(s.body);
				++s.recommits;
			}
		}
	}

	namespace
	{
		struct SavedType
		{
			RE::TESRace*        race;
			int                 slot;
			RE::BGSMovementType* orig;
			RE::BGSMovementType* copy;
		};
		std::vector<SavedType> g_saved;
	}

	void ApplyMovement(bool a_fluid)
	{
		using namespace RE::Movement;
		const auto& c = Config::Get().spider;
		if (!a_fluid) {
			for (auto& sv : g_saved) {
				sv.race->baseMoveTypes[sv.slot] = sv.orig;
			}
			if (!g_saved.empty()) {
				logger::info("SPIDERMOVE restored {} movement types", g_saved.size());
			}
			g_saved.clear();
			return;
		}
		if (!g_saved.empty()) {
			return;
		}
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh) {
			return;
		}
		for (auto* race : dh->GetFormArray<RE::TESRace>()) {
			if (!race) {
				continue;
			}
			if (!MatchesAny(race, c.races) || MatchesAny(race, c.excludeRaces)) {
				continue;
			}
			for (int slot : { RE::TESRace::MovementTypes::kWalk, RE::TESRace::MovementTypes::kRun, RE::TESRace::MovementTypes::kSneak,
					 RE::TESRace::MovementTypes::kSprint }) {
				auto* orig = race->baseMoveTypes[slot];
				if (!orig) {
					continue;
				}
				auto* copy = RE::IFormFactory::Create<RE::BGSMovementType>();
				if (!copy) {
					continue;
				}
				copy->movementTypeData = orig->movementTypeData;
				const auto before = orig->movementTypeData.defaultData;
				PatchSpeeds(copy->movementTypeData.defaultData);
				race->baseMoveTypes[slot] = copy;
				g_saved.push_back({ race, slot, orig, copy });
				if (c.log) {
					const auto& a = copy->movementTypeData.defaultData;
					logger::info("SPIDERMOVE {} slot={} '{}' (shared form {:08X}) L/R/F/B/Rot walk {:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f} run {:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f} "
								 "(was walk {:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f} run {:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f}) rotWhileMoving {:.2f} (was {:.2f})",
						race->formEditorID.c_str(), slot, orig->movementTypeData.typeName.c_str(), orig->GetFormID(), a.speeds[0][0], a.speeds[1][0],
						a.speeds[2][0], a.speeds[3][0], a.speeds[4][0], a.speeds[0][1], a.speeds[1][1], a.speeds[2][1], a.speeds[3][1], a.speeds[4][1],
						before.speeds[0][0], before.speeds[1][0], before.speeds[2][0], before.speeds[3][0], before.speeds[4][0], before.speeds[0][1],
						before.speeds[1][1], before.speeds[2][1], before.speeds[3][1], before.speeds[4][1], a.rotateWhileMovingRun, before.rotateWhileMovingRun);
				}
			}
		}
		logger::info("SPIDERMOVE {} movement types replaced (omni={}, max turn {:.0f} deg/s)", g_saved.size(), c.omni, c.maxTurnDeg);
	}

	void Post(RE::Actor* a, int a_src)
	{
		if (!Active()) {
			return;
		}
		const auto sp = Find(a->GetFormID());
		if (!sp || !sp->rig) {
			return;
		}
		auto&           s = *sp;
		std::lock_guard lk(s.m);
		const auto      frame = g_frame.load();
		RE::NiAVObject* root = a->Get3D(false);
		if (!root || root != s.root.get()) {
			return;
		}
		if (a->IsDead() || a->IsInRagdollState() || frame - s.pub.frame > 30) {
			Unhook(s);
			return;
		}
		if (frame - s.pub.frame > 4 || s.pub.w < 0.003f) {
			CopyGraphPose(s);
			return;
		}
		const auto& rig = *s.rig;
		const auto& p = s.pub;
		const float w = p.w, sc = root->world.scale > 0.05f ? root->world.scale : 1.0f;
		const V3 upB = Norm(p.n, { 0, 0, 1 });
		const V3 fwdB = Norm(p.fwd - upB * p.fwd.Dot(upB), { 0, 1, 0 });
		const V3 rightB = fwdB.Cross(upB);
		M3       Rb;
		for (int r = 0; r < 3; ++r) {
			Rb.entry[r][0] = rightB[r];
			Rb.entry[r][1] = fwdB[r];
			Rb.entry[r][2] = upB[r];
		}
		const M3 R0 = root->world.rotate;
		const M3 Rtilt = Rb * R0.Transpose();

		RE::NiAVObject* body = s.body;
		if (s.srcBody && s.srcBody != body) {
			body->local = s.srcBody->local;
		} else if (!rig.count) {
			RestoreTilt(s);
			Refresh(body);
			s.clean = body->local;
		}
		{
			const RE::NiAVObject* bp = body->parent;
			const M3              PR = bp->world.rotate;
			const float           PS = bp->world.scale > 0.05f ? bp->world.scale : 1.0f;
			const V3              lt = body->local.translate;
			const V3              animW = V3(bp->world.translate) + (PR * lt) * PS;
			const V3              O = V3(root->world.translate) + p.orel;
			const V3              tgt = O + (Rtilt * (PR * V3{ lt.x, lt.y, rig.count ? rig.bodyZ : lt.z })) * PS;
			float                 q[4], r[4], len = 0;
			ToQuat(Rtilt, q);
			const float sg = q[3] < 0.0f ? -1.0f : 1.0f;
			for (int k = 0; k < 4; ++k) {
				r[k] = q[k] * sg * w + (k == 3 ? 1.0f - w : 0.0f);
				len += r[k] * r[k];
			}
			if (std::isfinite(len) && len > 1e-6f) {
				for (float& v : r) {
					v /= std::sqrt(len);
				}
				RotateWorld(body, FromQuat(r));
				MoveWorld(body, animW + (tgt - animW) * w);
				if (!rig.count && !s.hooked) {
					s.tilted = body->local;
					s.haveTilt = true;
				}
			}
			Refresh(body);
		}
		const V3 bodyPos = body->world.translate;

		bool any = false;
		for (int i = 0; i < rig.count; ++i) {
			const auto& L = rig.legs[i];
			auto*       b = s.bone[i];
			Chain       C;
			float       aq[5][4];
			int         tipC = 0;
			for (int k = 0; k < 5; ++k) {
				if (!b[k]) {
					continue;
				}
				const int ci = C.n++;
				const auto* sn = s.src[i][k] ? s.src[i][k] : b[k];
				if (sn != b[k]) {
					b[k]->local.translate = sn->local.translate;
					b[k]->local.scale = sn->local.scale;
				}
				C.node[ci] = b[k];
				C.lt[ci] = sn->local.translate;
				C.ls[ci] = sn->local.scale;
				ToQuat(sn->local.rotate, aq[ci]);
				C.lr[ci] = FromQuat(L.rest[k]);
				tipC = ci;
			}
			const RE::NiAVObject* par = b[0]->parent;
			C.pr = par->world.rotate;
			C.pt = par->world.translate;
			C.sc = par->world.scale > 0.05f ? par->world.scale : 1.0f;
			Chain V = C;
			for (int ci = 0; ci < V.n; ++ci) {
				V.lr[ci] = FromQuat(aq[ci]);
			}
			V.Fk(0);
			const V3 tipAnim = V.wt[tipC];
			const V3 tipT = p.foot[i] + p.nrm[i] * (s.shape.tipH[i] * sc);
			const V3 goal = tipAnim + (tipT - tipAnim) * w;
			C.Fk(0);

			const V3  P = C.wt[0], restTip = C.wt[tipC];
			const V3  vr = restTip - P, vg = goal - P;
			const float az0 = std::atan2(vr.Dot(rightB), vr.Dot(fwdB)), az1 = std::atan2(vg.Dot(rightB), vg.Dot(fwdB));
			C.Rot(0, AxisAngle(upB, Clamp(Wrap(az0 - az1), -1.2f, 1.2f)));
			C.Fk(0);

			const V3 ob = V3(P) - V3(bodyPos);
			const V3 out = Norm(ob - upB * ob.Dot(upB), fwdB);
			const V3 pole = Norm(upB + out * 0.3f, upB);
			if (L.hasLow) {
				const V3    off = (Rtilt * (R0 * s.shape.ankle[i])) * sc;
				V3          ankle = goal + off;
				const V3    P1 = C.wt[1];
				const float reach = ((C.wt[2] - P1).Length() + (C.wt[3] - C.wt[2]).Length()) * 0.97f;
				if ((ankle - P1).Length() > reach) {
					const V3    hz = Norm(InPlane(P1 - goal, upB), fwdB);
					const float len = off.Length();
					for (int deg = 2; deg < 80; deg += 2) {
						const float ph = static_cast<float>(deg) * kPi / 180.0f;
						ankle = goal + (upB * std::cos(ph) + hz * std::sin(ph)) * len;
						if ((ankle - P1).Length() <= reach) {
							break;
						}
					}
				}
				Solve2(C, 1, 2, 3, ankle, pole);
				const V3 lo = C.wt[3];
				C.Rot(3, RotBetween(Norm(C.wt[tipC] - lo, upB * -1.0f), Norm(goal - lo, upB * -1.0f)));
				C.Fk(3);
			} else {
				Solve2(C, 1, 2, tipC, goal, pole);
			}

			bool ok = true;
			for (int ci = 0; ci < C.n && ok; ++ci) {
				ok = Finite(C.wt[ci]) && (C.wt[ci] - C.pt).Length() < 400.0f * sc * (std::max)(1.0f, s.shape.size);
			}
			float fin[5][4];
			for (int ci = 0; ci < C.n && ok; ++ci) {
				float ik[4], len = 0;
				ToQuat(C.lr[ci], ik);
				const float sg = (ik[0] * aq[ci][0] + ik[1] * aq[ci][1] + ik[2] * aq[ci][2] + ik[3] * aq[ci][3]) < 0.0f ? -1.0f : 1.0f;
				for (int c = 0; c < 4; ++c) {
					fin[ci][c] = aq[ci][c] + (ik[c] * sg - aq[ci][c]) * w;
					len += fin[ci][c] * fin[ci][c];
				}
				ok = std::isfinite(len) && len > 1e-6f;
				if (ok) {
					for (float& v : fin[ci]) {
						v /= std::sqrt(len);
					}
				}
			}
			if (!ok) {
				static std::atomic_int badLogs{ 0 };
				if (Config::Get().spider.log && badLogs.fetch_add(1) < 30) {
					logger::info("SPIDERBAD {:08X} leg={} rejected: goal=({:.0f},{:.0f},{:.0f}) tipT=({:.0f},{:.0f},{:.0f}) tipAnim=({:.0f},{:.0f},{:.0f}) w={:.2f}", s.id, i,
						goal.x, goal.y, goal.z, tipT.x, tipT.y, tipT.z, tipAnim.x, tipAnim.y, tipAnim.z, w);
				}
				for (int ci = 0; ci < C.n; ++ci) {
					C.node[ci]->local.rotate = FromQuat(aq[ci]);
				}
				continue;
			}
			if (w > 0.99f) {
				const float e = (C.wt[tipC] - tipT).Length();
				if (e > s.errMax.load(std::memory_order_relaxed)) {
					s.errMax.store(e, std::memory_order_relaxed);
				}
			}
			for (int ci = 0; ci < C.n; ++ci) {
				C.node[ci]->local.rotate = FromQuat(fin[ci]);
				std::memcpy(s.wrote[i][ci], fin[ci], sizeof(fin[ci]));
			}
			s.wroteTip[i] = V3{ 0, 0, 0 };
			any = true;
		}
		if (any) {
			Refresh(body);
			const V3 rp = root->world.translate;
			for (int i = 0; i < rig.count; ++i) {
				s.wroteTip[i] = V3(s.bone[i][4]->world.translate) - rp;
			}
			s.haveWrote = true;
			s.posts[a_src ? 1 : 0].fetch_add(1);
		}
	}

	void OnFrame(float a_delta)
	{
		if (!Active()) {
			std::lock_guard lk(g_mutex);
			for (auto& [id, s] : g_table) {
				if (s->rig && s->hooked) {
					std::lock_guard sl(s->m);
					Unhook(*s);
				}
			}
			return;
		}
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		const auto frame = g_frame.fetch_add(1) + 1;
		g_time += a_delta;
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* lists = RE::ProcessLists::GetSingleton();
		if (!player || !lists || !player->Get3D(false)) {
			return;
		}
		const auto& c = Config::Get().spider;
		struct Cand
		{
			float                   d;
			bool                    crawl;  // on a wall or ceiling: must keep its IK pose or it snaps upright
			std::shared_ptr<Spider> s;
			RE::ActorHandle         h;
		};
		static std::vector<Cand> cands;
		cands.clear();
		const V3    pp = player->GetPosition();
		const float r2 = c.radius * c.radius;
		for (auto& h : lists->highActorHandles) {
			auto  ptr = h.get();
			auto* a = ptr.get();
			if (!a || a == player || !a->Is3DLoaded()) {
				continue;
			}
			const V3    d = a->GetPosition() - pp;
			const float d2 = d.x * d.x + d.y * d.y + d.z * d.z;
			const bool  crawl = SpiderClimb::Active(a->GetFormID());
			if (d2 > r2 && !crawl) {
				continue;
			}
			if (auto s = Bind(a, frame)) {
				cands.push_back({ std::sqrt(d2), crawl, s, h });
			}
		}
		std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) { return x.crawl != y.crawl ? x.crawl : x.d < y.d; });
		if (cands.size() > static_cast<std::size_t>(c.maxSpiders)) {
			for (std::size_t k = c.maxSpiders; k < cands.size(); ++k) {
				auto&           sp = *cands[k].s;
				std::lock_guard lk(sp.m);
				sp.pub.w = 0.0f;
				sp.w = 0.0f;
				sp.init = false;
				sp.haveWrote = false;
				Unhook(sp);
			}
			cands.resize(c.maxSpiders);
		}
		for (auto& cd : cands) {
			auto  ptr = cd.h.get();
			auto* a = ptr.get();
			if (!a) {
				continue;
			}
			World w;
			if (!w.ray.Init(a)) {
				continue;
			}
			ProbeFrame(*cd.s);
			Update(a, *cd.s, w, a_delta, g_time, cd.d);
		}
		if ((frame & 63) == 0) {
			std::lock_guard lk(g_mutex);
			for (auto it = g_table.begin(); it != g_table.end();) {
				if (frame - it->second->seen > 600) {
					if (it->second->rig) {
						std::lock_guard sl(it->second->m);
						Unhook(*it->second);
					}
					it = g_table.erase(it);
				} else {
					++it;
				}
			}
		}
	}
}
