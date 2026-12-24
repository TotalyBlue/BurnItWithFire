#include "SpiderBrood.h"

#include "AnimMath.h"
#include "Config.h"
#include "Raycast.h"
#include "SpiderAmbush.h"
#include "SpiderClimb.h"
#include "SpiderLegs.h"
#include "SpiderTrees.h"

namespace SpiderBrood
{
	using namespace AnimMath;

	namespace
	{
		constexpr std::uint32_t kRecord = 'BROD', kVersion = 2, kId = 'BIWF';
		constexpr RE::FormID    kPlain = 0x23AAA, kSnow = 0x23AAC;  // the game's own small frostbite spiders
		constexpr RE::FormID    kIntro = 0x109C1D, kCaged = 0x8E4FC;  // Helgen keep, and the one in a cage
		constexpr float         kAgain = 10.0f;  // days until a spider that is back may have young again

		struct Young
		{
			RE::FormID id = 0, mother = 0;
			float      gone = 0, checkT = 0;  // not saved
			bool       dead = false;
			bool       guest = false;  // a grown spider in the woods, not a young one
			RE::FormID caller = 0;
			float      grown = 1.0f, size = 0.0f;  // called ones grow in a moment
		};
		struct Mother
		{
			float day = 0;
			int   left = 0;  // still to come
		};
		std::vector<Young>                     g_young;
		std::unordered_map<RE::FormID, Mother> g_mothers;
		float                                  g_time = 0, g_scanT = 0;
		int                                    g_logs = 0;

		bool  Log() { return Config::Get().young.log && g_logs++ < 300; }
		float Roll() { return static_cast<float>(std::rand() % 10000) * 0.0001f; }

		float Today()
		{
			const auto* c = RE::Calendar::GetSingleton();
			return c ? c->GetDaysPassed() : 0.0f;
		}

		bool Grown(RE::Actor* a, RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get();
			if (!a || a == a_player || a->IsDead() || !a->Is3DLoaded() || !SpiderLegs::RaceMatches(a->GetRace(), cfg.fight.races) || IsYoung(a->GetFormID()) || IsGuest(a->GetFormID()) || a->IsPlayerTeammate() ||
				a->IsCommandedActor() || !a->IsHostileToActor(a_player) || a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kAggression) < 1.0f) {
				return false;
			}
			const auto* st = a->AsActorState();
			const auto* npc = a->GetActorBase();
			const auto  base = npc ? npc->GetFormID() : 0;
			return st && st->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal && !SpiderAmbush::Busy(a->GetFormID()) && base != kIntro && base != kCaged;
		}

		bool Clear(const Raycast::Caster& r, const V3& a_from, const V3& a_to)
		{
			Raycast::Hit h;
			return !r.CastSolid(a_from, a_to, h) || Raycast::IsActorRef(h.ref);
		}

		// A free bit of floor near its mother, where the player does not see it appear.
		bool Spot(const Raycast::Caster& r, const V3& a_mother, float a_scale, RE::PlayerCharacter* a_player, V3& a_out)
		{
			Raycast::Hit h;
			const V3     pp = a_player->GetPosition(), head = pp + V3{ 0, 0, 115.0f };
			V3           floor = a_mother;
			if (!r.CastSolid(a_mother + V3{ 0, 0, 40.0f }, a_mother - V3{ 0, 0, 1000.0f }, h) || Raycast::IsActorRef(h.ref) || h.normal.z < 0.6f) {
				return false;
			}
			floor = h.point;
			const V3 eye = floor + V3{ 0, 0, 35.0f };
			for (int k = 0; k < 8; ++k) {
				const float ang = 2.0f * kPi * Roll(), away = 60.0f * a_scale + 45.0f + 170.0f * Roll();
				const V3    q = eye + V3{ std::sin(ang), std::cos(ang), 0.0f } * away;
				if (!Clear(r, eye, q) || !r.CastSolid(q, q - V3{ 0, 0, 110.0f }, h) || Raycast::IsActorRef(h.ref) || h.normal.z < 0.75f) {
					continue;
				}
				const V3 to = h.point - pp;
				if (to.Length() < 450.0f) {
					continue;
				}
				if (to.Length() < 2500.0f) {
					const float yaw = a_player->data.angle.z;
					const bool  ahead = std::sin(yaw) * to.x + std::cos(yaw) * to.y > 0.2f * to.Length();
					if (ahead && Clear(r, head, h.point + V3{ 0, 0, 25.0f })) {
						continue;
					}
				}
				a_out = h.point + V3{ 0, 0, 3.0f };
				return true;
			}
			return false;
		}

		// Leaves everyone alone until it is hurt.
		void Calm(RE::Actor* a)
		{
			auto* av = a->AsActorValueOwner();
			if (!a->IsInCombat() && Config::Get().trees.calm && av->GetBaseActorValue(RE::ActorValue::kAggression) > 0.0f) {
				av->SetBaseActorValue(RE::ActorValue::kAggression, 0.0f);
			}
		}

		// Tiny, and one hit is enough. Checked again now and then: other mods may level them.
		void Weaken(RE::Actor* a)
		{
			const auto& cfg = Config::Get().young;
			auto*       av = a->AsActorValueOwner();
			if (av->GetBaseActorValue(RE::ActorValue::kHealth) > cfg.health + 0.5f || av->GetActorValue(RE::ActorValue::kHealth) > cfg.health + 0.5f) {
				av->SetBaseActorValue(RE::ActorValue::kHealth, cfg.health);
				const float over = av->GetActorValue(RE::ActorValue::kHealth) - cfg.health;
				if (over > 0.5f) {
					av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kHealth, -over);
				}
			}
			// No magicka, no poison spit: that is a spell all of their race have.
			if (av->GetBaseActorValue(RE::ActorValue::kMagicka) > 0.5f || av->GetActorValue(RE::ActorValue::kMagicka) > 0.5f) {
				av->SetBaseActorValue(RE::ActorValue::kMagicka, 0.0f);
				if (const float over = av->GetActorValue(RE::ActorValue::kMagicka); over > 0.5f) {
					av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kMagicka, -over);
				}
			}
			if (std::fabs(av->GetBaseActorValue(RE::ActorValue::kSpeedMult) - 100.0f * cfg.speed) > 0.5f) {
				av->SetBaseActorValue(RE::ActorValue::kSpeedMult, 100.0f * cfg.speed);
			}
			if (std::fabs(av->GetBaseActorValue(RE::ActorValue::kAttackDamageMult) - cfg.damage) > 0.01f) {
				av->SetBaseActorValue(RE::ActorValue::kAttackDamageMult, cfg.damage);
			}
		}

		RE::TESBoundObject* Base(RE::Actor* a_mother)
		{
			// White ones among white ones.
			auto*      snow = RE::TESForm::LookupByID<RE::TESNPC>(kSnow);
			const auto skin = a_mother->GetSkin();
			const bool white = snow && skin && skin == snow->skin;
			auto*      dh = RE::TESDataHandler::GetSingleton();
			if (auto* own = dh ? dh->LookupForm<RE::TESNPC>(white ? 0x802 : 0x801, "Blu3_BurnItWithFire.esp") : nullptr) {
				return own;
			}
			return RE::TESForm::LookupByID<RE::TESNPC>(white ? kSnow : kPlain);
		}

		RE::Actor* Place(RE::TESObjectREFR* a_near, RE::TESBoundObject* a_base, const V3& a_at, RE::FormID a_mother, bool a_guest = false)
		{
			auto  ref = a_base ? a_near->PlaceObjectAtMe(a_base, false) : RE::NiPointer<RE::TESObjectREFR>{};
			auto* a = ref ? ref->As<RE::Actor>() : nullptr;
			if (!a) {
				return nullptr;
			}
			a->SetPosition(a_at, true);
			a->SetHeading(2.0f * kPi * Roll());
			if (a_guest) {
				Calm(a);
				g_young.push_back({ a->GetFormID() });
				g_young.back().guest = true;
				return a;
			}
			const float size = Config::Get().young.size * (0.85f + 0.3f * Roll());
			a->SetScale(size);
			Weaken(a);
			g_young.push_back({ a->GetFormID(), a_mother });
			g_young.back().size = size;
			return a;
		}

		void Scan(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get().young;
			auto*       lists = RE::ProcessLists::GetSingleton();
			if (!lists) {
				return;
			}
			const float                           today = Today();
			std::vector<RE::NiPointer<RE::Actor>> all;
			for (auto& h : lists->highActorHandles) {
				all.push_back(h.get());
			}
			for (auto& ptr : all) {
				auto* a = ptr.get();
				if (!Grown(a, a_player)) {
					continue;
				}
				const auto id = a->GetFormID();
				const bool giant = SpiderLegs::RaceMatches(a->GetRace(), Config::Get().fight.rushRaces);
				auto       it = g_mothers.find(id);
				if (it == g_mothers.end() || today - it->second.day > kAgain) {
					const int most = giant ? cfg.giants : cfg.each;
					const int n = most > 0 && Roll() * 100.0f < cfg.chance ? 1 + static_cast<int>(Roll() * static_cast<float>(most)) : 0;
					it = g_mothers.insert_or_assign(id, Mother{ today, n }).first;
				}
				Raycast::Caster r;
				const auto*     root = a->Get3D(false);
				if (it->second.left <= 0 || Alive() >= cfg.most || a->IsInCombat() || a->IsInKillMove() || !root || !r.Init(a)) {
					continue;
				}
				V3 at;
				if (!Spot(r, a->GetPosition(), root->world.scale, a_player, at)) {
					continue;
				}
				--it->second.left;
				const bool ok = Place(a, Base(a), at, id) != nullptr;
				if (Log()) {
					logger::info("YOUNG {} by {:08X} '{}', {:.0f} from it, {} more to come", ok ? "one" : "could not place one", id, a->GetName(), (at - a->GetPosition()).Length(), it->second.left);
				}
				return;  // one at a time
			}
		}

		// They come all at once: when one of them, or their mother, is after someone, so are the others nearby.
		void Pack()
		{
			struct Hunt
			{
				V3                        at;
				RE::NiPointer<RE::Actor> target;
			};
			std::vector<Hunt>       hunts;
			std::vector<RE::Actor*> idle;
			std::vector<RE::FormID> asked;
			const auto              look = [&](RE::FormID a_id, bool a_young) {
				auto* a = a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr;
				if (!a || a->IsDead() || !a->Is3DLoaded()) {
					return;
				}
				if (a->IsInCombat()) {
					if (auto t = a->GetActorRuntimeData().currentCombatTarget.get(); t && !t->IsDead()) {
						hunts.push_back({ a->GetPosition(), t });
					}
				} else if (a_young) {
					idle.push_back(a);
				}
			};
			for (const auto& y : g_young) {
				if (y.dead || y.guest) {
					continue;
				}
				look(y.id, true);
				for (const auto m : { y.mother, y.caller }) {
					if (m && std::ranges::find(asked, m) == asked.end()) {
						asked.push_back(m);
						look(m, false);
					}
				}
			}
			for (auto* a : idle) {
				for (const auto& h : hunts) {
					if ((h.at - a->GetPosition()).Length() < 1200.0f && a->IsHostileToActor(h.target.get())) {
						a->StartCombat(h.target.get());
						break;
					}
				}
			}
		}

		// The forests around Falkreath, far enough away not to be seen coming: very rarely a grown spider that sits in a pine (it
		// is put at the foot of it and SpiderTrees does the rest), and if wanted a few young ones under one.
		void Wild(RE::PlayerCharacter* a_player)
		{
			static V3    last{};
			static float when = -99.0f;
			const auto&  cfg = Config::Get().young;
			const V3     pp = a_player->GetPosition();
			auto*        cell = a_player->GetParentCell();
			auto*        world = a_player->GetWorldspace();
			auto*        tes = RE::TES::GetSingleton();
			const float  lone = Config::Get().trees.enabled ? Config::Get().trees.falkreath : 0.0f;
			if (cfg.wild + lone <= 0.0f || cell->IsInteriorCell() || !world || world->GetFormID() != 0x3C || !tes || pp.x < -92000.0f || pp.x > 46500.0f || pp.y < -108000.0f || pp.y > -42000.0f ||
				std::hypot(pp.x - last.x, pp.y - last.y) < 1800.0f) {
				return;
			}
			last = pp;
			const float today = Today();
			const float dice = Roll() * 100.0f;
			const bool  alone = dice < lone;
			if (dice >= lone + cfg.wild || (today >= when && today - when < 0.17f) || a_player->IsInCombat() || (!alone && Alive() + 4 > cfg.most)) {
				return;
			}
			for (const auto* l = a_player->GetCurrentLocation(); l; l = l->parentLoc) {
				if (l->HasKeywordString("LocTypeHabitation") || l->HasKeywordString("LocTypeTown") || l->HasKeywordString("LocTypeSettlement") || l->HasKeywordString("LocTypeDwelling")) {
					return;
				}
			}
			std::vector<RE::TESObjectREFR*> pines;
			int                             all = 0;
			tes->ForEachReferenceInRange(a_player, 2300.0f, [&](RE::TESObjectREFR* a_ref) {
				auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
				if (base && base->Is(RE::FormType::Tree) && a_ref->Is3DLoaded()) {
					const auto* model = base->As<RE::TESModel>();
					std::string low(model && model->GetModel() ? model->GetModel() : "");
					std::ranges::transform(low, low.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
					if (low.find("treepineforest") != std::string::npos) {
						++all;
						const V3 d = a_ref->GetPosition() - pp;
						if (const float away = std::hypot(d.x, d.y); away > 1300.0f && away < 2200.0f) {
							pines.push_back(a_ref);
						}
					}
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			Raycast::Caster r;
			if (all < 6 || pines.empty() || !r.Init(a_player)) {
				return;
			}
			auto* lists = RE::ProcessLists::GetSingleton();
			for (int tries = 0; tries < 6; ++tries) {
				auto*    pine = pines[static_cast<std::size_t>(Roll() * static_cast<float>(pines.size())) % pines.size()];
				const V3 at = pine->GetPosition();
				bool     free = true;
				for (auto& h : lists->highActorHandles) {
					const auto o = h.get();
					free = free && (!o || o.get() == a_player || o->IsDead() || (o->GetPosition() - at).Length() > 1100.0f);
				}
				V3 spot;
				if (!free || !Spot(r, at + V3{ 70.0f, 0, 20.0f }, 1.0f, a_player, spot)) {
					continue;
				}
				if (alone) {
					SpiderTrees::Tree trunk;
					if (!SpiderTrees::Measure(r, pine, trunk)) {
						continue;
					}
					when = today;
					const bool ok = Place(pine, RE::TESForm::LookupByID<RE::TESNPC>(kPlain), spot, 0, true) != nullptr;
					if (Log()) {
						logger::info("YOUNG {} grown spider at a pine near Falkreath, {:.0f} away", ok ? "one" : "could not place a", (at - pp).Length());
					}
					return;
				}
				auto*     dh = RE::TESDataHandler::GetSingleton();
				auto*     own = dh ? dh->LookupForm<RE::TESNPC>(0x801, "Blu3_BurnItWithFire.esp") : nullptr;
				const int n = 2 + static_cast<int>(Roll() * 3.0f);
				int       placed = 0;
				for (int k = 0; k < n; ++k) {
					V3 to = spot;
					if (k == 0 || Spot(r, at + V3{ 70.0f, 0, 20.0f }, 1.0f, a_player, to)) {
						placed += Place(pine, own ? own : RE::TESForm::LookupByID<RE::TESNPC>(kPlain), to, 0) ? 1 : 0;
					}
				}
				when = today;
				if (Log()) {
					logger::info("YOUNG {} wild ones under a pine, {:.0f} away", placed, (at - pp).Length());
				}
				return;
			}
		}

		bool Update(Young& y, float dt)
		{
			auto* a = RE::TESForm::LookupByID<RE::Actor>(y.id);
			if (!a || a->IsDeleted()) {
				return false;
			}
			y.dead = y.dead || a->IsDead();
			if (a->Is3DLoaded()) {
				y.gone = 0.0f;
				if (!y.dead && y.grown < 1.0f) {
					y.grown = (std::min)(1.0f, y.grown + dt / 0.7f);
					a->SetScale(y.size * (0.3f + 0.7f * y.grown));
				}
				if (!y.dead && (y.checkT -= dt) <= 0.0f) {
					y.checkT = 2.0f;
					y.guest ? Calm(a) : Weaken(a);
				}
				return true;
			}
			// Out of sight for good: gone from the world, so none are left lying around in the save. The living ones come
			// back with their mother.
			if ((y.gone += dt) < 6.0f) {
				return true;
			}
			if (!y.dead) {
				if (auto it = g_mothers.find(y.mother); it != g_mothers.end()) {
					++it->second.left;
				}
			}
			a->Disable();
			a->SetDelete(true);
			return false;
		}

		void OnSave(SKSE::SerializationInterface* s)
		{
			if (!s->OpenRecord(kRecord, kVersion)) {
				return;
			}
			s->WriteRecordData(static_cast<std::uint32_t>(g_mothers.size()));
			for (const auto& [id, m] : g_mothers) {
				s->WriteRecordData(id);
				s->WriteRecordData(m.day);
				s->WriteRecordData(static_cast<std::int32_t>(m.left));
			}
			s->WriteRecordData(static_cast<std::uint32_t>(g_young.size()));
			for (const auto& y : g_young) {
				s->WriteRecordData(y.id);
				s->WriteRecordData(y.mother);
				s->WriteRecordData(static_cast<std::uint8_t>(y.guest));
			}
		}

		void OnRevert(SKSE::SerializationInterface*)
		{
			g_young.clear();
			g_mothers.clear();
		}

		void OnLoad(SKSE::SerializationInterface* s)
		{
			std::uint32_t type = 0, version = 0, length = 0;
			while (s->GetNextRecordInfo(type, version, length)) {
				if (type != kRecord || version < 1 || version > kVersion) {
					continue;
				}
				std::uint32_t n = 0;
				s->ReadRecordData(n);
				for (std::uint32_t i = 0; i < n && i < 100000; ++i) {
					RE::FormID   id = 0, now = 0;
					Mother       m;
					std::int32_t left = 0;
					if (!s->ReadRecordData(id) || !s->ReadRecordData(m.day) || !s->ReadRecordData(left)) {
						return;
					}
					m.left = left;
					if (s->ResolveFormID(id, now)) {
						g_mothers[now] = m;
					}
				}
				n = 0;
				s->ReadRecordData(n);
				for (std::uint32_t i = 0; i < n && i < 1000; ++i) {
					RE::FormID id = 0, mother = 0, a = 0, b = 0;
					if (!s->ReadRecordData(id) || !s->ReadRecordData(mother)) {
						return;
					}
					std::uint8_t guest = 0;
					if (version > 1) {
						s->ReadRecordData(guest);
					}
					if (s->ResolveFormID(id, a)) {
						g_young.push_back({ a, s->ResolveFormID(mother, b) ? b : 0 });
						g_young.back().guest = guest != 0;
					}
				}
			}
		}
	}

	int Alive() { return static_cast<int>(std::ranges::count_if(g_young, [](const Young& y) { return !y.dead && !y.guest; })); }
	int CalledBy(RE::FormID a_giant)
	{
		return static_cast<int>(std::ranges::count_if(g_young, [&](const Young& y) { return !y.dead && y.caller == a_giant; }));
	}

	bool Call(RE::Actor* a_giant, const RE::NiPoint3& a_at, RE::Actor* a_target)
	{
		auto* a = Place(a_giant, Base(a_giant), a_at, 0);
		if (!a) {
			return false;
		}
		auto& y = g_young.back();
		y.caller = a_giant->GetFormID();
		y.grown = 0.0f;
		a->SetScale(y.size * 0.3f);
		a->SetHeading(a_giant->data.angle.z);
		if (a_target) {
			a->StartCombat(a_target);
		}
		return true;
	}

	bool IsYoung(RE::FormID a_id)
	{
		const auto it = std::ranges::find(g_young, a_id, &Young::id);
		return it != g_young.end() && !it->guest;
	}
	bool IsGuest(RE::FormID a_id)
	{
		const auto it = std::ranges::find(g_young, a_id, &Young::id);
		return it != g_young.end() && it->guest;
	}

	void Listen()
	{
		const auto* s = SKSE::GetSerializationInterface();
		s->SetUniqueID(kId);
		s->SetSaveCallback(&OnSave);
		s->SetRevertCallback(&OnRevert);
		s->SetLoadCallback(&OnLoad);
	}

	void OnFrame(float a_delta)
	{
		if (a_delta <= 0.0f || a_delta > 0.5f) {
			return;
		}
		g_time += a_delta;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded() || !player->GetParentCell()) {
			return;
		}
		std::erase_if(g_young, [&](Young& y) { return !Update(y, a_delta); });
		if (Config::Get().young.enabled && SpiderClimb::Enabled() && g_time - g_scanT > 0.25f) {
			g_scanT = g_time;
			Scan(player);
			Wild(player);
			Pack();
		}
	}

	void Reset() { g_logs = 0; }
}
