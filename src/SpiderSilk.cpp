#include "SpiderSilk.h"

#include "AnimMath.h"

namespace SpiderSilk
{
	using namespace AnimMath;

	namespace
	{
		constexpr const char* kModel = "BurnItWithFire\\silk.nif";
		constexpr float       kLength = 1024.0f;  // of the strand in the model, along its +Z
		std::unordered_map<RE::FormID, RE::NiPointer<RE::BSTempEffectParticle>> g_silk;
	}

	bool Available()
	{
		static const bool there = [] {
			RE::BSResourceNiBinaryStream model("meshes\\BurnItWithFire\\silk.nif"), texture("textures\\BurnItWithFire\\silk.dds");
			const bool ok = model.good() && texture.good();
			if (ok) {
				logger::info("SILK thread model found");
			} else {
				logger::warn("SILK thread model {} or texture {}: spiders will not hang from threads. The files are in Burn It With Fire's meshes and textures folders; the mod manager did not pass them on",
					model.good() ? "found" : "MISSING", texture.good() ? "found" : "MISSING");
			}
			return ok;
		}();
		return there;
	}

	void Show(RE::Actor* a_actor, const V3& a_top, const V3& a_bottom)
	{
		auto*       cell = a_actor ? a_actor->GetParentCell() : nullptr;
		const V3    d = a_top - a_bottom;
		const float len = d.Length();
		if (!cell || len < 2.0f) {
			return;
		}
		const V3 z = d * (1.0f / len), x = Norm(V3{ 0, 1, 0 }.Cross(z), { 1, 0, 0 }), y = z.Cross(x);
		M3       R;
		for (int r = 0; r < 3; ++r) {
			R.entry[r][0] = x[r];
			R.entry[r][1] = y[r];
			R.entry[r][2] = z[r] * (len / kLength);  // only shorter, not thinner
		}
		auto& fx = g_silk[a_actor->GetFormID()];
		if (!fx) {
			fx.reset(RE::BSTempEffectParticle::Spawn(cell, 60.0f, kModel, V3{}, a_bottom, 1.0f, 7, nullptr));
			if (!fx) {
				return;
			}
		}
		fx->age = 0.0f;  // for as long as it hangs
		fx->particleEffectTransform.rotate = R;
		fx->particleEffectTransform.translate = a_bottom;
		fx->particleEffectTransform.scale = 1.0f;
		if (auto* o = fx->particleObject.get()) {  // loads in the background, so not there at first
			// Its parent (the cell's node) sits at the origin, unturned.
			o->local.rotate = R;
			o->local.translate = a_bottom;
			o->local.scale = 1.0f;
			RE::NiUpdateData up;
			o->Update(up);
		}
	}

	void Hide(RE::FormID a_id)
	{
		const auto it = g_silk.find(a_id);
		if (it == g_silk.end()) {
			return;
		}
		if (it->second) {
			it->second->age = it->second->lifetime;  // the game clears it away
			if (auto* o = it->second->particleObject.get()) {
				o->SetAppCulled(true);
			}
		}
		g_silk.erase(it);
	}

	void Reset() { g_silk.clear(); }
}
