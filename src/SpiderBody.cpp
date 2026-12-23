#include "SpiderBody.h"

namespace SpiderBody
{
	namespace
	{
		std::mutex                                             g_mutex;
		std::unordered_map<std::string, std::shared_ptr<Info>> g_cache;

		class File : public RE::BSResourceNiBinaryStream
		{
		public:
			explicit File(const std::string& a_path) :
				RE::BSResourceNiBinaryStream(a_path) {}

			// Loose file or BSA, whichever the game itself would load.
			std::vector<std::uint8_t> All()
			{
				constexpr std::size_t     kChunk = 1 << 20, kMax = 200u << 20;
				std::vector<std::uint8_t> out;
				while (good() && out.size() < kMax) {
					const std::size_t at = out.size();
					out.resize(at + kChunk);
					std::uint32_t one = 1;
					const auto    n = (std::min)(static_cast<std::size_t>(binary_read(out.data() + at, static_cast<std::uint32_t>(kChunk), &one)), kChunk);
					out.resize(at + n);
					if (n < kChunk) {
						break;
					}
				}
				return out;
			}
		};

		std::string MeshPath(const char* a_path)
		{
			if (!a_path || !*a_path) {
				return {};
			}
			std::string p(a_path);
			std::ranges::transform(p, p.begin(), [](unsigned char ch) { return ch == '/' ? '\\' : static_cast<char>(std::tolower(ch)); });
			return p.starts_with("meshes\\") ? p : "meshes\\" + p;
		}

		void Work(std::shared_ptr<Info> a_info, std::string a_skeleton, std::vector<std::string> a_meshes)
		{
			try {
				const auto                  skeleton = File(a_skeleton).All();
				std::vector<RE::NiPoint3>   pts;
				for (const auto& m : a_meshes) {
					SpiderMesh::Collect(skeleton, File(m).All(), pts);
				}
				a_info->trunk = SpiderMesh::Measure(std::move(pts));
			} catch (const std::exception&) {
				a_info->trunk = {};
			}
			const auto& t = a_info->trunk;
			if (t.measured) {
				logger::info("SPIDERBODY {}: body reaches {:.0f} ahead and {:.0f} behind", a_info->mesh, t.front, t.back[0]);
			} else {
				logger::info("SPIDERBODY {}: could not be measured, using an estimate", a_info->mesh);
			}
			a_info->ready.store(true, std::memory_order_release);
		}
	}

	std::shared_ptr<Info> Request(RE::Actor* a_actor)
	{
		auto* race = a_actor ? a_actor->GetRace() : nullptr;
		auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
		if (!race || !base) {
			return nullptr;
		}
		const auto               sex = base->GetSex() == RE::SEX::kFemale ? RE::SEXES::kFemale : RE::SEXES::kMale;
		std::string              skeleton = MeshPath(race->skeletonModels[sex].GetModel());
		std::vector<std::string> meshes;
		if (skeleton.empty()) {
			skeleton = MeshPath(race->skeletonModels[RE::SEXES::kMale].GetModel());
		}
		if (auto* skin = a_actor->GetSkin()) {
			for (auto* arma : skin->armorAddons) {
				if (!arma) {
					continue;
				}
				auto p = MeshPath(arma->bipedModels[sex].GetModel());
				if (p.empty()) {
					p = MeshPath(arma->bipedModels[RE::SEXES::kMale].GetModel());
				}
				if (!p.empty() && meshes.size() < 4 && std::ranges::find(meshes, p) == meshes.end()) {
					meshes.push_back(p);
				}
			}
		}
		if (skeleton.empty() || meshes.empty()) {
			return nullptr;
		}
		std::string key = skeleton;
		for (const auto& m : meshes) {
			key += '|' + m;
		}
		std::lock_guard lk(g_mutex);
		auto&           e = g_cache[key];
		if (!e) {
			e = std::make_shared<Info>();
			e->mesh = meshes.front();
			std::thread(Work, e, skeleton, meshes).detach();
		}
		return e;
	}
}
