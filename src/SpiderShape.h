#pragma once

#include "AnimMath.h"
#include "SpiderRig.h"

// Leg chain math and the measured proportions of one spider. Replacers keep the vanilla bone names and angles (they
// play the vanilla animations) but resize bones and slip extra nodes in between, so nothing here may assume vanilla
// lengths. Lengths are in the frame of the 3D root at scale 1.
namespace SpiderShape
{
	using namespace AnimMath;

	struct Chain
	{
		int             n = 0;
		RE::NiAVObject* node[5]{};
		M3              lr[5], wr[5];
		V3              lt[5], wt[5];
		float           ls[5]{ 1, 1, 1, 1, 1 };  // local scale of each bone
		M3              pr;
		V3              pt{};
		float           sc = 1.0f;

		void Fk(int from)
		{
			float s = sc;
			for (int k = 0; k < from; ++k) {
				s *= ls[k];
			}
			for (int k = from; k < n; ++k) {
				const M3& Mp = k ? wr[k - 1] : pr;
				const V3& tp = k ? wt[k - 1] : pt;
				wr[k] = Mp * lr[k];
				wt[k] = tp + (Mp * lt[k]) * s;
				s *= ls[k];
			}
		}
		void Rot(int k, const M3& a_dR)
		{
			const M3& P = k ? wr[k - 1] : pr;
			lr[k] = P.Transpose() * a_dR * P * lr[k];
		}
		float EndScale() const
		{
			float s = sc;
			for (int k = 0; k < n; ++k) {
				s *= ls[k];
			}
			return s;
		}
	};

	inline void Solve2(Chain& C, int a, int b, int c, const V3& a_target, const V3& a_pole)
	{
		const V3    A = C.wt[a], B = C.wt[b], Cc = C.wt[c];
		const float l1 = (B - A).Length(), l2 = (Cc - B).Length();
		const V3    AT = a_target - A;
		const float d = AT.Length();
		if (l1 < 1e-3f || l2 < 1e-3f || d < 1e-3f) {
			return;
		}
		const V3    dir = AT * (1.0f / d);
		const float dc = Clamp(d, std::fabs(l1 - l2) + 0.5f, l1 + l2 - 0.2f);
		const float along = (l1 * l1 - l2 * l2 + dc * dc) / (2.0f * dc);
		const float h = std::sqrt((std::max)(l1 * l1 - along * along, 0.0f));
		const V3    pole = Norm(a_pole - dir * a_pole.Dot(dir), Norm((B - A) - dir * (B - A).Dot(dir), { 0, 0, 1 }));
		const V3    newB = A + dir * along + pole * h;
		C.Rot(a, RotBetween(Norm(B - A, dir), Norm(newB - A, dir)));
		C.Fk(a);
		const V3 B2 = C.wt[b], C2 = C.wt[c];
		C.Rot(b, RotBetween(Norm(C2 - B2, dir), Norm(A + dir * dc - B2, dir)));
		C.Fk(b);
	}

	struct Shape
	{
		V3    home[8]{};    // where each foot stands (z = height of the foot joint)
		V3    ankle[8]{};   // foot joint -> joint above it, at rest
		float tipH[8]{};    // height of the foot joint above the ground when the foot touches it
		float size = 1.0f;  // stance compared with the vanilla spider
		bool  measured = false;
	};

	// One leg as found on the actor: the frame it hangs from, relative to the body bone, and its bones.
	struct LegIn
	{
		M3    baseR;
		V3    baseT{};
		float baseS = 1.0f;
		V3    lt[5]{};
		float ls[5]{ 1, 1, 1, 1, 1 };
		V3    toe{};
		bool  hasToe = false;
	};

	inline Shape Vanilla(const SpiderRig::Rig& a_rig)
	{
		Shape s;
		for (int i = 0; i < a_rig.count; ++i) {
			const auto& l = a_rig.legs[i];
			s.home[i] = { l.home[0], l.home[1], l.home[2] };
			s.ankle[i] = { l.ankle[0], l.ankle[1], l.ankle[2] };
			s.tipH[i] = a_rig.tipH;
		}
		return s;
	}

	// Frostbite skeleton only. a_parentScale / a_bodyScale: scale of the body bone's parent, and of the body bone.
	inline Shape Measure(const SpiderRig::Rig& a_rig, const LegIn* a_legs, float a_parentScale, float a_bodyScale)
	{
		const Shape van = Vanilla(a_rig);
		Shape       s = van;
		M3          bodyR;  // rest pose of [body]
		bodyR.entry[0][0] = 0, bodyR.entry[0][1] = 0, bodyR.entry[0][2] = -1;
		bodyR.entry[1][0] = 0, bodyR.entry[1][1] = 1, bodyR.entry[1][2] = 0;
		bodyR.entry[2][0] = 1, bodyR.entry[2][1] = 0, bodyR.entry[2][2] = 0;
		const V3    bodyT = V3{ -0.592f, 1.167f, a_rig.bodyZ } * a_parentScale;
		const float bodyS = a_parentScale * a_bodyScale;
		float       sum = 0, vsum = 0, off = 0;
		for (int i = 0; i < a_rig.count; ++i) {
			const auto& in = a_legs[i];
			Chain       C;
			C.n = 5;
			C.pr = bodyR * in.baseR;
			C.pt = bodyT + (bodyR * in.baseT) * bodyS;
			C.sc = bodyS * in.baseS;
			for (int k = 0; k < 5; ++k) {
				C.lt[k] = in.lt[k];
				C.ls[k] = in.ls[k];
				C.lr[k] = FromQuat(a_rig.legs[i].rest[k]);
			}
			C.Fk(0);
			const V3    tip = C.wt[4];
			const float es = C.EndScale();
			const bool  sane = std::isfinite(tip.Length()) && tip.Length() < 600.0f && std::hypot(tip.x, tip.y) > 5.0f && es > 0.05f && es < 10.0f;
			if (!sane) {
				return van;
			}
			s.home[i] = tip;
			s.ankle[i] = C.wt[3] - tip;
			// The mesh reaches a little past the toe bone (checked against the vanilla and Spider SE meshes).
			const float drop = in.hasToe ? -(C.wr[4] * in.toe).z * es : 0.0f;
			s.tipH[i] = drop > 0.0f ? drop + 2.5f * es : a_rig.tipH * es;
			off = (std::max)(off, (tip - van.home[i]).Length());
			sum += std::hypot(tip.x, tip.y);
			vsum += std::hypot(van.home[i].x, van.home[i].y);
		}
		if (off < 2.0f) {
			return van;  // vanilla proportions: keep the tuned numbers
		}
		s.size = Clamp(sum / vsum, 0.4f, 3.0f);
		s.measured = true;
		return s;
	}
}
