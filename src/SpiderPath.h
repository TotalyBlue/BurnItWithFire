#pragma once

#include "Raycast.h"
#include "SpiderClimb.h"

// Finds a way for a spider over walls, ceilings and around corners: A* over points on the surface, found with rays.
// Work is spread over frames (Run with a ray budget).
namespace SpiderPath
{
	using V3 = RE::NiPoint3;

	struct Node
	{
		V3    p{}, n{ 0, 0, 1 };
		float g = 0;       // cost so far (the distance, unless the query has a cost)
		float len = 0;     // distance crawled
		float f = 0;
		int   parent = -1;
	};

	struct Query
	{
		V3    start{}, n{ 0, 0, 1 };
		float scale = 1.0f;
		float maxLength = 1500.0f;
		int   maxNodes = 450;
		float floorLength = 0.0f;  // how far it may walk on the floor first (0 = never touch the floor)
		float good = -1e9f;        // stop looking once something scores below this
		std::function<bool(const V3&)>                                          allow;   // optional: places it may pass through
		bool                                                                    walk = false;  // ground only, any slope it can walk
		std::function<bool(const Raycast::Caster&, const Node&)>                pass;    // optional: the same with one ray
		std::function<float(const V3&)>                                         cost;    // optional: how dear a place is, 1 = normal
		std::function<float(const Node&)>                                       toward;  // estimate of what is left, guides the search
		std::function<float(const Node&)>                                       score;   // lower is better, 1e9 = not a place to stop
		std::function<bool(const Raycast::Caster&, const Node&, V3& a_landing)> valid;   // costs rays; asked only for a new best
	};

	class Search
	{
	public:
		explicit Search(Query a_q);
		bool Run(const Raycast::Caster& a_ray, int a_rays);  // true when finished
		bool Found() const { return best >= 0; }
		std::vector<SpiderClimb::Way> Path() const;  // without the start
		V3   landing{};
		Node Best() const { return nodes[best]; }
		float BestScore() const { return bestScore; }
		int  Rays() const { return rays; }
		const std::vector<Node>& All() const { return nodes; }  // for tests
		int  Nodes() const { return static_cast<int>(nodes.size()); }

	private:
		bool Step(const Raycast::Caster& r, const Node& a_from, const V3& a_dir, Node& a_to);
		std::uint64_t Key(const V3& p, const V3& n) const;

		Query                         q;
		bool                          asked = false, roofed = false;  // is there anything over the start
		std::vector<Node>             nodes;
		std::vector<std::pair<float, int>> open;  // heap
		std::unordered_set<std::uint64_t>  seen;
		int                           best = -1, rays = 0, expanded = 0;
		float                         bestScore = 1e8f;
	};

	// Floor below, and level enough all round for eight legs.
	bool Roomy(const Raycast::Caster& r, const Node& a_n, float a_scale, V3& a_landing);
}
