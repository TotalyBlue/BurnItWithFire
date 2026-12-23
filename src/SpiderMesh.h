#pragma once

#include "AnimMath.h"

// Measures the trunk (body, head, abdomen - no legs) of a skinned spider from its .nif files, so the body can be kept
// out of walls and floors whatever a replacer has done to it. Plain bytes in, numbers out; every read is bounds-checked.
namespace SpiderMesh
{
	using namespace AnimMath;

	constexpr int   kSteps = 19;  // pitch 0, 5 ... 90 degrees
	constexpr float kStepDeg = 5.0f;

	// The trunk standing on a surface, tail end lifted by some pitch. Distances from the point it stands on.
	struct Trunk
	{
		bool  measured = false;
		int   verts = 0;
		float front = 30.0f;     // reach ahead
		float back[kSteps]{};    // reach behind, per pitch
		float under[kSteps]{};   // how far it would sink into the surface, per pitch

		void Build(const std::vector<V3>& a_pts)
		{
			verts = static_cast<int>(a_pts.size());
			front = -1e9f;
			for (int k = 0; k < kSteps; ++k) {
				const float a = static_cast<float>(k) * kStepDeg * kPi / 180.0f, c = std::cos(a), s = std::sin(a);
				float       b = -1e9f, u = -1e9f;
				for (const auto& p : a_pts) {
					b = (std::max)(b, -p.y * c - p.z * s);
					u = (std::max)(u, p.y * s - p.z * c);
				}
				back[k] = (std::max)(b, 0.0f);
				under[k] = (std::max)(u, 0.0f);
			}
			for (const auto& p : a_pts) {
				front = (std::max)(front, p.y);
			}
		}
		static float At(const float (&a_t)[kSteps], float a_deg)
		{
			const float x = Clamp(a_deg / kStepDeg, 0.0f, static_cast<float>(kSteps - 1));
			const int   i = (std::min)(static_cast<int>(x), kSteps - 2);
			return a_t[i] + (a_t[i + 1] - a_t[i]) * (x - static_cast<float>(i));
		}
		// Smallest pitch that keeps the tail end within a_room behind.
		float Pitch(float a_room) const
		{
			if (back[0] <= a_room) {
				return 0.0f;
			}
			for (int k = 1; k < kSteps - 2; ++k) {
				if (back[k] <= a_room) {
					const float d = back[k - 1] - back[k];
					return (static_cast<float>(k - 1) + (d > 1e-3f ? (back[k - 1] - a_room) / d : 1.0f)) * kStepDeg;
				}
			}
			return kStepDeg * static_cast<float>(kSteps - 3);  // 80
		}
	};

	// Until a mesh has been read, or if it can't be: about the vanilla spider's body, scaled to the skeleton.
	inline Trunk Guess(float a_size)
	{
		std::vector<V3> p;
		for (int i = 0; i < 12; ++i) {
			const float a = static_cast<float>(i) * kPi / 6.0f;
			p.push_back(V3{ 0, -58.0f + 27.0f * std::cos(a), 42.0f + 25.0f * std::sin(a) } * a_size);
			p.push_back(V3{ 0, 2.0f + 26.0f * std::cos(a), 40.0f + 20.0f * std::sin(a) } * a_size);
		}
		Trunk t;
		t.Build(p);
		t.verts = 0;
		return t;
	}

	class Reader
	{
	public:
		explicit Reader(const std::vector<std::uint8_t>& a_b) :
			b(a_b) {}
		bool ok = true;

		template <class T>
		T At(std::size_t a_o)
		{
			T v{};
			if (a_o > b.size() || sizeof(T) > b.size() - a_o) {
				ok = false;
				return v;
			}
			std::memcpy(&v, b.data() + a_o, sizeof(T));
			return v;
		}
		template <class T>
		T Get()
		{
			const T v = At<T>(o);
			o += sizeof(T);
			return v;
		}
		std::string Str(std::size_t a_n)
		{
			if (o > b.size() || a_n > b.size() - o) {
				ok = false;
				return {};
			}
			std::string s(reinterpret_cast<const char*>(b.data() + o), a_n);
			o += a_n;
			return s;
		}
		std::size_t o = 0;

	private:
		const std::vector<std::uint8_t>& b;
	};

	struct Node
	{
		std::string name;
		M3          r;
		V3          t{};
		float       s = 1.0f;
		int         parent = -1;
	};

	struct Nif
	{
		std::uint32_t              bs = 0;
		std::vector<std::string>   type;
		std::vector<std::size_t>   off;
		std::vector<std::uint32_t> size;
		std::vector<std::string>   str;
		std::unordered_map<int, Node> node;

		bool Load(Reader& r)
		{
			char c = 0;
			while (r.ok && r.o < 128 && (c = r.Get<char>()) != '\n') {}
			if (c != '\n' || r.Get<std::uint32_t>() != 0x14020007u || r.Get<std::uint8_t>() != 1) {
				return false;
			}
			r.Get<std::uint32_t>();
			const auto n = r.Get<std::uint32_t>();
			bs = r.Get<std::uint32_t>();
			if (!r.ok || n > 20000 || (bs != 83 && bs != 100)) {
				return false;
			}
			for (int i = 0; i < 3; ++i) {
				r.Str(r.Get<std::uint8_t>());
			}
			std::vector<std::string> types(r.Get<std::uint16_t>());
			for (auto& t : types) {
				t = r.Str(r.Get<std::uint32_t>());
			}
			for (std::uint32_t i = 0; i < n && r.ok; ++i) {
				const auto k = static_cast<std::size_t>(r.Get<std::uint16_t>() & 0x7FFF);
				type.push_back(k < types.size() ? types[k] : "");
			}
			for (std::uint32_t i = 0; i < n && r.ok; ++i) {
				size.push_back(r.Get<std::uint32_t>());
			}
			const auto ns = r.Get<std::uint32_t>();
			r.Get<std::uint32_t>();
			for (std::uint32_t i = 0; i < ns && r.ok; ++i) {
				str.push_back(r.Str(r.Get<std::uint32_t>()));
			}
			const auto ng = r.Get<std::uint32_t>();
			std::size_t o = r.o + 4ull * ng;
			for (std::size_t i = 0; i < size.size(); ++i) {
				off.push_back(o);
				o += size[i];
			}
			if (!r.ok || off.size() != n || type.size() != n) {
				return false;
			}
			for (int i = 0; i < static_cast<int>(n); ++i) {
				if (type[i] == "NiNode" || type[i] == "BSFadeNode") {
					r.o = off[i];
					Node m;
					m.name = Name(r.Get<std::int32_t>());
					r.o += 4ull * r.Get<std::uint32_t>();
					r.o += 8;
					Xform(r, m.t, m.r);
					m.s = r.Get<float>();
					node.emplace(i, std::move(m));
				}
			}
			for (auto& [i, m] : node) {
				r.o = off[i] + 4;
				r.o += 4ull * r.Get<std::uint32_t>();
				r.o += 8 + 52 + 4;
				const auto nc = r.Get<std::uint32_t>();
				for (std::uint32_t k = 0; k < nc && r.ok; ++k) {
					const auto it = node.find(r.Get<std::int32_t>());
					if (it != node.end() && it->first != i) {
						it->second.parent = i;
					}
				}
			}
			return r.ok;
		}
		std::string Name(std::int32_t a_i) const { return a_i >= 0 && a_i < static_cast<std::int32_t>(str.size()) ? str[a_i] : std::string{}; }

		static void Xform(Reader& r, V3& t, M3& m)
		{
			t = { r.Get<float>(), 0, 0 };
			t.y = r.Get<float>();
			t.z = r.Get<float>();
			Rot(r, m);
		}
		static void Rot(Reader& r, M3& m)
		{
			for (int a = 0; a < 3; ++a) {
				for (int b = 0; b < 3; ++b) {
					m.entry[a][b] = r.Get<float>();
				}
			}
		}
	};

	struct World
	{
		M3    r;
		V3    t{};
		float s = 1.0f;
	};

	inline float Half(std::uint16_t h)
	{
		const int   e = (h >> 10) & 31, m = h & 1023;
		const float v = e == 0 ? std::ldexp(static_cast<float>(m), -24) : std::ldexp(static_cast<float>(m + 1024), e - 25);
		return h & 0x8000 ? -v : v;
	}

	// Points of the trunk with the skeleton at rest. Returns how many were added.
	inline std::size_t Collect(const std::vector<std::uint8_t>& a_skeleton, const std::vector<std::uint8_t>& a_mesh, std::vector<V3>& a_out)
	{
		Reader rs(a_skeleton), r(a_mesh);
		Nif    sk, nif;
		if (!sk.Load(rs) || !nif.Load(r)) {
			return 0;
		}
		std::unordered_map<std::string, std::pair<World, bool>> bones;  // rest place, is trunk
		for (const auto& [i, first] : sk.node) {
			World w;
			bool  limb = false, body = false;
			int   guard = 0;
			for (int k = i; k >= 0 && guard++ < 64; k = sk.node.at(k).parent) {
				const auto& m = sk.node.at(k);
				w.t = m.t + (m.r * w.t) * m.s;
				w.r = m.r * w.r;
				w.s *= m.s;
				std::string l = m.name;
				std::ranges::transform(l, l.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
				limb = limb || l.starts_with("leg") || l.starts_with("arm") || l.starts_with("fang") || l.find("toe") != std::string::npos;
				body = body || l == "[body]";
			}
			bones[first.name] = { w, body && !limb };
		}
		const std::size_t before = a_out.size();
		const int         n = static_cast<int>(nif.type.size());
		auto              valid = [&](std::int32_t i) { return i >= 0 && i < n; };
		for (int i = 0; i < n; ++i) {
			if (nif.type[i] != "NiSkinInstance" && nif.type[i] != "BSDismemberSkinInstance") {
				continue;
			}
			r.ok = true;
			r.o = nif.off[i];
			const auto data = r.Get<std::int32_t>(), part = r.Get<std::int32_t>();
			r.Get<std::int32_t>();
			const auto nb = r.Get<std::uint32_t>();
			if (!r.ok || nb == 0 || nb > 512 || !valid(data) || nif.type[data] != "NiSkinData") {
				continue;
			}
			struct Bone
			{
				World skin, rest;
				bool  known = false, trunk = false;
			};
			std::vector<Bone> bone(nb);
			for (auto& bn : bone) {
				const auto it = nif.node.find(r.Get<std::int32_t>());
				if (it != nif.node.end()) {
					if (const auto k = bones.find(it->second.name); k != bones.end()) {
						bn.rest = k->second.first;
						bn.trunk = k->second.second;
						bn.known = true;
					}
				}
			}
			struct Vert
			{
				V3    p{}, at{};
				float w = 0, best = 0;
				bool  trunk = false;
			};
			std::vector<Vert> v;
			auto              add = [&](std::size_t a_i, std::uint32_t a_b, float a_w) {
				if (a_i >= v.size() || a_b >= bone.size() || !(a_w > 0.0f) || !bone[a_b].known) {
					return;
				}
				const auto& bn = bone[a_b];
				auto&       x = v[a_i];
				const V3    local = (bn.skin.r * x.p) * bn.skin.s + bn.skin.t;
				x.at = x.at + (bn.rest.t + (bn.rest.r * local) * bn.rest.s) * a_w;
				x.w += a_w;
				if (a_w > x.best) {
					x.best = a_w;
					x.trunk = bn.trunk;
				}
			};

			// Skin -> bone transforms, and in older files the weights.
			struct Weights
			{
				std::size_t   at;
				std::uint16_t n;
			};
			std::vector<Weights> ws(nb);
			r.o = nif.off[data] + 52;
			const auto nd = r.Get<std::uint32_t>();
			const bool has = r.Get<std::uint8_t>() != 0;
			for (std::uint32_t k = 0; k < nd && k < nb && r.ok; ++k) {
				Nif::Rot(r, bone[k].skin.r);
				bone[k].skin.t.x = r.Get<float>();
				bone[k].skin.t.y = r.Get<float>();
				bone[k].skin.t.z = r.Get<float>();
				bone[k].skin.s = r.Get<float>();
				r.o += 16;
				const auto c = r.Get<std::uint16_t>();
				ws[k] = { r.o, has ? c : std::uint16_t{ 0 } };
				r.o += has ? 6ull * c : 0;
			}
			if (!r.ok) {
				continue;
			}

			if (nif.bs == 100) {
				// Special Edition: vertices and weights are in the skin partition.
				if (!valid(part) || nif.type[part] != "NiSkinPartition") {
					continue;
				}
				r.o = nif.off[part];
				r.Get<std::uint32_t>();
				const auto bytes = r.Get<std::uint32_t>(), stride = r.Get<std::uint32_t>();
				const auto desc = r.Get<std::uint64_t>();
				const std::size_t base = r.o, skin = static_cast<std::size_t>((desc >> 28) & 15) * 4;
				if (!r.ok || stride < 16 || stride > 256 || skin + 12 > stride || skin == 0 || bytes > nif.size[part] || !((desc >> 44) & 0x40)) {
					continue;
				}
				v.resize(bytes / stride);
				for (std::size_t k = 0; k < v.size() && r.ok; ++k) {
					const std::size_t at = base + k * stride;
					v[k].p = { r.At<float>(at), r.At<float>(at + 4), r.At<float>(at + 8) };
					for (int j = 0; j < 4; ++j) {
						add(k, r.At<std::uint8_t>(at + skin + 8 + j), Half(r.At<std::uint16_t>(at + skin + 2 * j)));
					}
				}
			} else {
				// Older format (many replacers ship it): vertices in the shape's own data block.
				int geo = -1;
				for (int s = 0; s < n && geo < 0; ++s) {
					if (nif.type[s] != "NiTriShape" && nif.type[s] != "NiTriStrips") {
						continue;
					}
					r.o = nif.off[s] + 4;
					r.o += 4ull * r.Get<std::uint32_t>();
					r.o += 8 + 52 + 4;
					const auto g = r.Get<std::int32_t>(), inst = r.Get<std::int32_t>();
					if (inst == i && valid(g)) {
						geo = g;
					}
				}
				if (geo < 0) {
					continue;
				}
				r.o = nif.off[geo] + 4;
				const auto nv = r.Get<std::uint16_t>();
				r.o += 2;
				if (!r.Get<std::uint8_t>()) {
					continue;
				}
				v.resize(nv);
				for (auto& x : v) {
					x.p.x = r.Get<float>();
					x.p.y = r.Get<float>();
					x.p.z = r.Get<float>();
				}
				for (std::uint32_t k = 0; k < nb && r.ok; ++k) {
					for (std::size_t j = 0; j < ws[k].n; ++j) {
						const auto id = r.At<std::uint16_t>(ws[k].at + 6 * j);
						add(id, k, r.At<float>(ws[k].at + 6 * j + 2));
					}
				}
			}
			if (!r.ok) {
				continue;
			}
			for (const auto& x : v) {
				if (x.trunk && x.w > 0.5f && x.w < 1.5f) {
					const V3 p = x.at * (1.0f / x.w);
					if (std::isfinite(p.Length()) && p.Length() < 1500.0f) {
						a_out.push_back(p);
					}
				}
			}
		}
		return a_out.size() - before;
	}

	// Drops stray points (loose hairs, a bad vertex) by ignoring the outermost 0.5% on each side.
	inline Trunk Measure(std::vector<V3> a_pts)
	{
		Trunk t;
		if (a_pts.size() < 50) {
			return t;
		}
		for (int axis = 0; axis < 3; ++axis) {
			std::vector<float> c;
			for (const auto& p : a_pts) {
				c.push_back(p[axis]);
			}
			std::ranges::sort(c);
			const std::size_t cut = c.size() / 200;
			const float       lo = c[cut], hi = c[c.size() - 1 - cut];
			for (auto& p : a_pts) {
				p[axis] = Clamp(p[axis], lo, hi);
			}
		}
		t.Build(a_pts);
		t.measured = t.back[0] > 5.0f && t.back[0] < 1000.0f;
		return t;
	}
}
