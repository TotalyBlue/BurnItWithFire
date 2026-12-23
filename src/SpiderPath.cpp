#include "SpiderPath.h"
#include "AnimMath.h"
#include "SpiderClimb.h"

namespace SpiderPath
{
	using namespace AnimMath;
	using RE::NiPoint3;

	namespace
	{
		constexpr float kStep = 45.0f;
		constexpr float kHover = 15.0f;

		NiPoint3 Tangent(const NiPoint3& a_v, const NiPoint3& a_n)
		{
			const NiPoint3 t = a_v - a_n * a_v.Dot(a_n);
			if (t.Length() > 0.05f * (std::max)(a_v.Length(), 1.0f)) {
				return Norm(t, t);
			}
			const NiPoint3 any = std::fabs(a_n.z) < 0.9f ? NiPoint3{ 0, 0, 1 } : NiPoint3{ 0, 1, 0 };
			return Norm(any - a_n * any.Dot(a_n), any);
		}
	}

	Search::Search(Query a_q) :
		q(std::move(a_q))
	{
		Node s;
		s.p = q.start;
		s.n = q.n;
		s.f = q.toward(s);
		nodes.push_back(s);
		open.emplace_back(-s.f, 0);
		seen.insert(Key(s.p, s.n));
	}

	std::uint64_t Search::Key(const V3& p, const V3& n) const
	{
		const float cell = 32.0f * (std::max)(1.0f, q.scale);  // steps grow with the spider, so must these
		const auto  c = [cell](float v) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::floor(v / cell)) & 0x7FFFF); };
		const float ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
		const std::uint64_t side = az >= ax && az >= ay ? (n.z > 0 ? 0 : 1) : ax >= ay ? (n.x > 0 ? 2 : 3) : (n.y > 0 ? 4 : 5);
		return c(p.x) | (c(p.y) << 19) | (c(p.z) << 38) | (side << 57);
	}

	bool Search::Step(const Raycast::Caster& r, const Node& a_from, const V3& a_dir, Node& a_to)
	{
		const float  sc = q.scale, len = kStep * sc, hv = kHover * sc;
		const V3     o = a_from.p + a_from.n * hv;
		Raycast::Hit h;
		// -1: nothing there, 0: something it can't use, 1: surface
		const auto cast = [&](const V3& a, const V3& b) {
			++rays;
			if (!r.CastSolid(a, b, h) || Raycast::IsActorRef(h.ref)) {
				return -1;
			}
			const V3 d = Norm(b - a, { 0, 0, -1 });
			if (!SpiderClimb::Crawlable(h) || Norm(h.normal, d * -1.0f).Dot(d) > 0.1f || (h.point - a).Length() < 1.0f) {
				return 0;
			}
			return 1;
		};
		const auto take = [&](const V3& a_ref) {
			a_to.p = h.point;
			a_to.n = Norm(h.normal, a_ref);
			return true;
		};
		if (const int ahead = cast(o, o + a_dir * (len + hv)); ahead >= 0) {
			return ahead == 1 && take(a_dir * -1.0f);  // up against the next surface
		}
		const V3 p1 = a_from.p + a_dir * len;
		if (const int below = cast(p1 + a_from.n * hv, p1 - a_from.n * (30.0f * sc)); below >= 0) {
			return below == 1 && take(a_from.n);
		}
		// Over an outside edge.
		for (const float back : { 10.0f, 28.0f }) {
			const V3 from = p1 - a_from.n * (back * sc);
			if (const int side = cast(from, from - a_dir * (len + 20.0f * sc)); side >= 0) {
				return side == 1 && h.normal.Dot(a_dir) > 0.2f && take(a_dir);
			}
		}
		return false;
	}

	bool Search::Run(const Raycast::Caster& a_ray, int a_rays)
	{
		const int until = rays + a_rays;
		while (rays < until) {
			if (open.empty() || expanded >= q.maxNodes || bestScore < q.good) {
				return true;
			}
			std::pop_heap(open.begin(), open.end());
			const int at = open.back().second;
			open.pop_back();
			++expanded;
			const Node here = nodes[at];

			if (const float s = q.score(here); s < bestScore) {
				V3 land;
				rays += 5;
				if (q.valid(a_ray, here, land)) {
					bestScore = s;
					best = at;
					landing = land;
				}
			}

			// Eight ways, the first one straight along what the estimate likes best: up for a climb, at the goal otherwise.
			V3          lead{};
			const float base = here.f - here.g;
			for (int axis = 0; axis < 3; ++axis) {
				Node probe = here;
				probe.p[axis] += 20.0f;
				lead[axis] = base - q.toward(probe);
			}
			const V3 fwd = Tangent(lead, here.n);
			for (int k = 0; k < 8; ++k) {
				Node next;
				if (!Step(a_ray, here, AxisAngle(here.n, static_cast<float>(k) * kPi / 4.0f) * fwd, next)) {
					continue;
				}
				next.parent = at;
				const float gone = (next.p - here.p).Length();
				next.len = here.len + gone;
				next.g = here.g + gone * (q.cost ? q.cost(next.p) : 1.0f);
				const bool floor = next.n.z > 0.6f;
				if (next.len > q.maxLength || (floor && next.len > q.floorLength) || (floor && here.n.z <= 0.6f) || (q.allow && !q.allow(next.p))) {
					continue;
				}
				if (!seen.insert(Key(next.p, next.n)).second) {
					continue;
				}
				if (q.pass) {
					++rays;
					if (!q.pass(a_ray, next)) {
						continue;
					}
				}
				next.f = next.g + q.toward(next);
				nodes.push_back(next);
				open.emplace_back(-next.f, static_cast<int>(nodes.size()) - 1);
				std::push_heap(open.begin(), open.end());
			}
		}
		return false;
	}

	std::vector<SpiderClimb::Way> Search::Path() const
	{
		std::vector<SpiderClimb::Way> out;
		for (int i = best; i > 0; i = nodes[i].parent) {
			out.push_back({ nodes[i].p, nodes[i].n });
		}
		std::ranges::reverse(out);
		return out;
	}

	bool Roomy(const Raycast::Caster& r, const Node& a_n, float a_scale, V3& a_landing)
	{
		const V3 hub = a_n.p + a_n.n * (30.0f * a_scale), t = Tangent({ 0.3f, 0.2f, 1.0f }, a_n.n);
		for (int k = 0; k < 4; ++k) {
			const V3     to = a_n.p + (AxisAngle(a_n.n, static_cast<float>(k) * 0.5f * kPi) * t) * (40.0f * a_scale);
			Raycast::Hit h;
			if (!r.CastSolid(to + a_n.n * (30.0f * a_scale), to - a_n.n * (35.0f * a_scale), h) || !SpiderClimb::Crawlable(h)) {
				return false;
			}
		}
		Raycast::Hit f;
		if (!r.CastSolid(hub, hub - V3{ 0, 0, 1800.0f }, f) || (!Raycast::IsActorRef(f.ref) && f.normal.z < 0.5f)) {
			return false;
		}
		a_landing = f.point;
		return true;
	}
}
