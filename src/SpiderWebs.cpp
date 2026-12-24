#include "SpiderWebs.h"

#include "Config.h"

namespace SpiderWebs
{
	namespace
	{
		std::vector<Web> g_webs;
		float            g_time = 0, g_next = 0;
		std::size_t      g_logged = 0;
	}

	void Set(std::vector<Web> a_webs) { g_webs = std::move(a_webs); }
	bool Any() { return !g_webs.empty(); }

	float Near(const RE::NiPoint3& a_p)
	{
		float best = 0.0f;
		for (const auto& w : g_webs) {
			const float dx = a_p.x - w.at.x, dy = a_p.y - w.at.y, dz = a_p.z - w.at.z, d2 = dx * dx + dy * dy + dz * dz;
			if (d2 < w.radius * w.radius) {
				best = (std::max)(best, 1.0f - 0.6f * std::sqrt(d2) / w.radius);
			}
		}
		return best;
	}

	bool Pick(const RE::NiPoint3& a_from, float a_range, float a_roll, RE::NiPoint3& a_at)
	{
		std::vector<const Web*> in;
		for (const auto& w : g_webs) {
			const float d = (w.at - a_from).Length();
			if (d < a_range && d > 0.5f * w.radius) {
				in.push_back(&w);
			}
		}
		if (in.empty()) {
			return false;
		}
		a_at = in[(std::min)(static_cast<std::size_t>(a_roll * static_cast<float>(in.size())), in.size() - 1)]->at;
		return true;
	}

	void OnFrame(float a_delta)
	{
		g_time += a_delta;
		if (g_time < g_next) {
			return;
		}
		g_next = g_time + 4.0f;
		const auto& cfg = Config::Get().lurk;
		auto*       tes = RE::TES::GetSingleton();
		auto*       player = RE::PlayerCharacter::GetSingleton();
		if (!tes || !player || !player->GetParentCell() || cfg.webs.empty()) {
			g_webs.clear();
			return;
		}
		std::vector<Web> found;
		tes->ForEachReferenceInRange(player, 4500.0f, [&](RE::TESObjectREFR* a_ref) {
			auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
			if (!base || !(base->Is(RE::FormType::Static) || base->Is(RE::FormType::MovableStatic)) || !a_ref->Is3DLoaded()) {
				return RE::BSContainer::ForEachResult::kContinue;
			}
			const auto* model = base->As<RE::TESModel>();
			const char* path = model ? model->GetModel() : nullptr;
			if (!path || !*path) {
				return RE::BSContainer::ForEachResult::kContinue;
			}
			std::string low(path);
			std::ranges::transform(low, low.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
			if (std::ranges::none_of(cfg.webs, [&](const std::string& w) { return low.find(w) != std::string::npos; })) {
				return RE::BSContainer::ForEachResult::kContinue;
			}
			Web w{ a_ref->GetPosition(), 150.0f };
			if (const auto* o = a_ref->Get3D(); o && o->worldBound.radius > 10.0f) {
				w.at = o->worldBound.center;
				w.radius = std::clamp(0.7f * o->worldBound.radius, 90.0f, 330.0f);
			}
			found.push_back(w);
			return RE::BSContainer::ForEachResult::kContinue;
		});
		g_webs = std::move(found);
		if (cfg.log && g_webs.size() != g_logged && (g_logged == 0 || g_webs.empty())) {
			logger::info("WEBS {} cobwebs around", g_webs.size());
		}
		g_logged = g_webs.size();
	}

	void Reset()
	{
		g_webs.clear();
		g_next = 0.0f;
		g_logged = 0;
	}
}
