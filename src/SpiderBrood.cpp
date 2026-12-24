#include "SpiderBrood.h"

#include "AnimMath.h"
#include "Config.h"
#include "Raycast.h"
#include "SpiderAmbush.h"
#include "SpiderClimb.h"
#include "SpiderLegs.h"

namespace SpiderBrood
{
	using namespace AnimMath;

	namespace
	{
		constexpr std::uint32_t kRecord = 'BROD', kVersion = 1, kId = 'SPDP';
		constexpr RE::FormID    kPlain = 0x23AAA, kSnow = 0x23AAC;  // the game's own small frostbite spiders
		constexpr RE::FormID    kIntro = 0x109C1D, kCaged = 0x8E4FC;  // Helgen keep, and the one in a cage
		constexpr float         kAgain = 10.0f;  // days until a spider that is back may have young again

		struct Young
		{
			RE::FormID id = 0, mother = 0;
			float      gone = 0, checkT = 0;  // not saved
			bool       dead = false;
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
		int   Alive() { return static_cast<int>(std::ranges::count_if(g_young, [](const Young& y) { return !y.dead; })); }

		float Today()
		{
			const auto* c = RE::Calendar::GetSingleton();
			return c ? c->GetDaysPassed() : 0.0f;
		}

		bool Grown(RE::Actor* a, RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::Get();
			if (!a || a == a_player || a->IsDead() || !a->Is3DLoaded() || !SpiderLegs::RaceMatches(a->GetRace(), cfg.fight.races) || IsYoung(a->GetFormID()) || a->IsPlayerTeammate() ||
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
			if (auto* own = dh ? dh->LookupForm<RE::TESNPC>(white ? 0x802 : 0x801, "SpiderPack.esp") : nullptr) {
				return own;
			}
			return RE::TESForm::LookupByID<RE::TESNPC>(white ? kSnow : kPlain);
		}

		bool Hatch(RE::Actor* a_mother, const V3& a_at)
		{
			auto* base = Base(a_mother);
			auto  ref = base ? a_mother->PlaceObjectAtMe(base, false) : RE::NiPointer<RE::TESObjectREFR>{};
			auto* a = ref ? ref->As<RE::Actor>() : nullptr;
			if (!a) {
				return false;
			}
			a->SetPosition(a_at, true);
			a->SetHeading(2.0f * kPi * Roll());
			a->SetScale(Config::Get().young.size * (0.85f + 0.3f * Roll()));
			Weaken(a);
			g_young.push_back({ a->GetFormID(), a_mother->GetFormID() });
			return true;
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
				const bool ok = Hatch(a, at);
				if (Log()) {
					logger::info("YOUNG {} by {:08X} '{}', {:.0f} from it, {} more to come", ok ? "one" : "could not place one", id, a->GetName(), (at - a->GetPosition()).Length(), it->second.left);
				}
				return;  // one at a time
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
				if (!y.dead && (y.checkT -= dt) <= 0.0f) {
					y.checkT = 2.0f;
					Weaken(a);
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
				if (type != kRecord || version != kVersion) {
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
					if (s->ResolveFormID(id, a)) {
						g_young.push_back({ a, s->ResolveFormID(mother, b) ? b : 0 });
					}
				}
			}
		}
	}

	bool IsYoung(RE::FormID a_id) { return std::ranges::find(g_young, a_id, &Young::id) != g_young.end(); }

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
		}
	}

	void Reset() { g_logs = 0; }
}
