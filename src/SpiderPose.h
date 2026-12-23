#pragma once

#include "SpiderMesh.h"

// Where the body and feet go on walls, ceilings and in the corners between them.
// a_cast(from, to, point, normal) -> bool: first solid surface on the way.
namespace SpiderPose
{
	using namespace AnimMath;
	using SpiderMesh::Trunk;

	inline V3 Flat(const V3& a_v, const V3& a_n) { return a_v - a_n * a_v.Dot(a_n); }

	struct Body
	{
		V3    up{ 0, 0, 1 };  // where the back should point
		V3    push{};         // moves the body out of whatever it would stick into
		float pitch = 0;      // degrees, tail end away from the surface
		bool  corner = false;
	};

	// Push that keeps the body, as it is tilted right now (a_up), out of the surface it stands on.
	inline V3 Clear(const Trunk& a_t, const V3& a_n, const V3& a_fwd, const V3& a_up, float a_sc)
	{
		const float s = a_up.Dot(a_fwd);  // only nose-into-surface tilt matters
		return s > 0.02f ? a_n * (Trunk::At(a_t.under, std::atan2(s, a_up.Dot(a_n)) * 180.0f / kPi) * a_sc) : V3{};
	}

	// The spider has just come over an inside corner and its rear is still on (or in the way of) the surface it left.
	// Swinging the body flat onto the new surface at once would put a long abdomen through the old one, so the tail
	// end is only let down as far as there is room behind.
	template <class Cast, class Came>
	Body Solve(const Cast& a_cast, const Came& a_cameFrom, const Trunk& a_t, const V3& a_anchor, const V3& a_n, const V3& a_fwd, float a_sc)
	{
		Body b;
		b.up = a_n;
		const V3 hub = a_anchor + a_n * (35.0f * a_sc);
		V3       p, n;
		float    room = 1e9f;
		if (a_cast(hub, hub - a_fwd * (a_t.back[0] * a_sc + 8.0f), p, n) && n.Dot(a_fwd) > 0.4f && a_cameFrom(n)) {
			room = (std::max)(0.0f, (p - hub).Length() - 2.0f);
			b.pitch = a_t.Pitch(room / a_sc);
		}
		b.corner = b.pitch > 2.0f;
		if (b.corner) {
			const float a = b.pitch * kPi / 180.0f;
			b.up = Norm(a_n * std::cos(a) + a_fwd * std::sin(a), a_n);
		} else if (const float reach = a_t.front * a_sc + 6.0f; a_cast(hub, hub + a_fwd * reach, p, n) && n.Dot(a_fwd) < -0.4f) {
			// Walking up to a wall: keep the head out of it.
			b.push = a_fwd * (-(std::min)(reach - (p - hub).Length(), 45.0f * a_sc));
		}
		return b;
	}

	// A place for one foot whose resting place would be a_home. Follows the surface around corners.
	template <class Cast>
	bool Foothold(const Cast& a_cast, const V3& a_center, const V3& a_home, const V3& a_up, float a_h, float a_down, V3& a_pt, V3& a_n)
	{
		const V3    hub = a_center + a_up * a_h, q = a_home + a_up * a_h;
		const V3    out = q - hub;
		const float reach = out.Length();
		V3          p, n;
		if (reach > 1.0f && a_cast(hub, q, p, n)) {
			// Something in the way: continue along it, up or down whichever the leg would.
			n = n.Dot(out) > 0.0f ? n * -1.0f : n;
			const float used = (p - hub).Length();
			const float left = std::sqrt((std::max)(0.0f, reach * reach - used * used));
			const V3    dir = Flat(a_up * -1.0f, n);
			const V3    outward = Flat(out, n);
			// Low on the obstacle if it rises from the surface, otherwise on along the leg's own direction.
			V3 want = p + dir * ((std::min)(a_h, left) * 0.5f) + outward * (0.3f * left / (std::max)(reach, 1.0f));
			V3 p2, n2;
			if (a_cast(want + n * 25.0f, want - n * 25.0f, p2, n2) && n2.Dot(n) > 0.3f) {
				a_pt = p2;
				a_n = n2;
			} else {
				a_pt = p;
				a_n = n;
			}
			return true;
		}
		if (a_cast(q, a_home - a_up * a_down, p, n)) {
			a_pt = p;
			a_n = n.Dot(a_up) > 0.0f ? n : a_up;
			return true;
		}
		// Past an outside edge: feel for the side that falls away.
		for (const float depth : { 12.0f, 35.0f }) {
			const V3 from = a_home - a_up * depth, to = a_center - a_up * depth;
			if (a_cast(from, to, p, n) && n.Dot(to - from) < 0.0f && n.Dot(a_up) > -0.5f) {
				a_pt = p;
				a_n = n;
				return true;
			}
		}
		a_pt = a_home;
		a_n = a_up;
		return false;
	}
}
