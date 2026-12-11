// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "GuildCard.h"

#include "Counter.h"
#include "Dungeons.h"
#include "Adventurers.h"
#include "Guild.h"
#include "GuildHall.h"
#include "MemberCards.h"

#include <nlohmann/json.hpp>
#include "Loc.h"
#include "PrismaToast.h"
#include "RankCore.h"
#include "UiHost.h"

#include <chrono>
#include <mutex>
#include <thread>

namespace AG::GuildCard
{
	namespace
	{
		constexpr const char* kPlugin = "AdventurersGuild.esp";
		RE::TESObjectBOOK*    g_card{ nullptr };
		std::atomic<bool>     g_opening{ false };
		std::atomic<bool>     g_issued{ false };  // the free first card has been handed over (co-save)
		std::mutex            g_sealLock;
		std::string           g_seal;             // which region's seal the card carries (co-save): "" = Skyrim's
		std::string g_issuedAt;  // the counter city that issued the card in hand; guarded by g_sealLock
		RE::TESGlobal*        g_gMissing{ nullptr };  // AG_CardMissingGlobal: 1 while a member carries no card (SkyrimNet eligibility)
		std::atomic<int>      g_hotkey{ -1 };     // SkyUI key code (DirectInput scan code; mouse 256+, gamepad 266+), <= 0 none

		// The menus a card can be read from. They pause the game or sit over the world; the card opens after them.
		constexpr std::string_view kUnder[]{ RE::BookMenu::MENU_NAME, RE::InventoryMenu::MENU_NAME, RE::ContainerMenu::MENU_NAME,
			RE::TweenMenu::MENU_NAME, RE::FavoritesMenu::MENU_NAME, RE::BarterMenu::MENU_NAME, RE::GiftMenu::MENU_NAME };

		// The card's row in Magelight UI's list of mod pages (1.11.0, its toggle key): there while a member carries the card,
		// and nothing else of the Guild's is ever listed. -1 until set this session.
		std::atomic<int> g_listed{ -1 };
		void OnPicked();

		// game thread
		void UpdateMissing()
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (!g_card || !pc) return;
			const bool member = Guild::Registered() && !Guild::Dormant();
			const bool carried = pc->GetItemCount(g_card) > 0;
			if (g_gMissing) g_gMissing->value = member && !carried ? 1.0f : 0.0f;
			if (const int listed = member && carried ? 1 : 0; g_listed.exchange(listed) != listed)
				UiHost::SetListed(Counter::View(), listed ? Loc::T("$AG_UI_ListCard", "Guild Card").c_str() : nullptr, "tex/emblem_list.png", &OnPicked);
		}

		// the card entering or leaving the player's inventory (dropped, stored, sold, picked up, handed over)
		class CarrySink : public RE::BSTEventSink<RE::TESContainerChangedEvent>
		{
		public:
			static CarrySink* Get()
			{
				static CarrySink s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_e, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
			{
				if (a_e && g_card && a_e->baseObj == g_card->GetFormID() && (a_e->oldContainer == 0x14 || a_e->newContainer == 0x14))
					SKSE::GetTaskInterface()->AddTask(UpdateMissing);
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		bool AnyUnder()
		{
			auto* ui = RE::UI::GetSingleton();
			if (!ui) return false;
			for (auto name : kUnder)
				if (ui->IsMenuOpen(name)) return true;
			return false;
		}

		// Close what the card was read from, then open it: checked every 100 ms for up to 4 s (a menu closes over a
		// few frames, and the VR inventory takes longer). If the menus never go, nothing opens.
		std::mutex     g_memberLock;
		nlohmann::json g_memberToShow;  // set when the book being read is another adventurer's card
		// A card read where it lies is also taken (the Book Menu we close is where "Take" lives). It is taken once
		// the Book Menu has gone, not while it is opening: the menu holds the card's 3D while it shows it.
		// (Changed 2026-10-13 while looking for why a dropped card vanished. That turned out to be the new mesh's
		// collision box, not this; taking it after the menu has let go is kept as the tidier order.)
		RE::ObjectRefHandle g_takeWhenClear;  // guarded by g_memberLock

		void TakeWhenClear(RE::TESObjectREFR* a_ref)
		{
			std::lock_guard l(g_memberLock);
			g_takeWhenClear = a_ref ? a_ref->GetHandle() : RE::ObjectRefHandle();
		}

		void TakeNow()
		{
			RE::ObjectRefHandle h;
			{
				std::lock_guard l(g_memberLock);
				h = g_takeWhenClear;
				g_takeWhenClear = RE::ObjectRefHandle();
			}
			auto  ref = h.get();
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (ref && pc && !ref->IsDisabled() && !ref->IsDeleted()) pc->PickUpObject(ref.get(), 1, false, true);
		}

		void OpenWhenClear()
		{
			if (g_opening.exchange(true)) return;
			SKSE::GetTaskInterface()->AddTask([] {
				if (auto* q = RE::UIMessageQueue::GetSingleton())
					for (auto name : kUnder) q->AddMessage(name, RE::UI_MESSAGE_TYPE::kHide, nullptr);
			});
			std::thread([] {
				for (int i = 0; i < 40; ++i) {
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
					std::atomic<int> state{ 0 };  // 1 clear, 2 still under a menu
					SKSE::GetTaskInterface()->AddTask([&state] { state = AnyUnder() ? 2 : 1; });
					for (int w = 0; w < 50 && state.load() == 0; ++w) std::this_thread::sleep_for(std::chrono::milliseconds(10));
					if (state.load() == 1) {
						SKSE::GetTaskInterface()->AddTask([] {
							TakeNow();   // the Book Menu has let go of it
							nlohmann::json member;
							{
								std::lock_guard l(g_memberLock);
								member = std::move(g_memberToShow);
								g_memberToShow = nullptr;
							}
							if (member.is_null()) Counter::OpenCard();
							else Counter::OpenMemberCard(member);  // someone else's card: the page in its member view
						});
						break;
					}
				}
				SKSE::GetTaskInterface()->AddTask(TakeNow);   // (nothing to do if it was taken above; the menus never cleared otherwise)
				g_opening = false;
			}).detach();
		}

		class Sink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			static Sink* Get()
			{
				static Sink s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (!a_e || !a_e->opening || !g_card || a_e->menuName != RE::BookMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
				// which book: asked on the game thread, where the menu's target is set
				SKSE::GetTaskInterface()->AddTask([] {
					// another adventurer's card: which copy, by its item name (in the world, the reference's; in a menu, the
					// selected row's). A name this save has no record of is left to the book's own text.
					if (MemberCards::IsPersonal(RE::BookMenu::GetTargetForm())) {
						auto        ref = RE::BookMenu::GetTargetReference();
						const char* shown = ref ? ref->GetDisplayFullName() : nullptr;
						const auto  item = ref ? std::string(shown ? shown : "") : MemberCards::SelectedItemName(RE::BookMenu::GetTargetForm());
						auto        member = MemberCards::CardFor(item);
						SKSE::log::info("GuildCard: \"{}\" is being read ({}) - {}", item, ref ? "where it lies" : "from a menu", member.is_null() ? "no record of it" : "shown");
						if (member.is_null()) return;
						if (ref) TakeWhenClear(ref.get());  // as the player's own: read is also how it is taken
						{
							std::lock_guard l(g_memberLock);
							g_memberToShow = std::move(member);
						}
						OpenWhenClear();
						return;
					}
					// a worn card: the same page, as a sheet nothing can be read from
					if (MemberCards::IsWorn(RE::BookMenu::GetTargetForm())) {
						if (auto ref = RE::BookMenu::GetTargetReference(); ref) TakeWhenClear(ref.get());
						{
							std::lock_guard l(g_memberLock);
							g_memberToShow = nlohmann::json{ { "worn", true }, { "name", "nobody (a worn card)" } };
						}
						OpenWhenClear();
						return;
					}
					if (RE::BookMenu::GetTargetForm() != g_card) return;
					if (!Guild::Registered() || Guild::Dormant()) return;  // the note's own text is shown instead
					// Read where it lies in the world: the Book Menu we are about to close is also where "Take" lives, so
					// the card is picked up as it is read (a card on the floor could otherwise be read but never taken).
					if (auto ref = RE::BookMenu::GetTargetReference(); ref) TakeWhenClear(ref.get());
					OpenWhenClear();
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	namespace
	{
		// SKSE's key codes for the gamepad (what SkyUI's key-map option stores)
		int PadKey(std::uint32_t a_id)
		{
			switch (a_id) {
			case 0x0001: return 266;  // D-pad up
			case 0x0002: return 267;
			case 0x0004: return 268;
			case 0x0008: return 269;
			case 0x0010: return 270;  // Start
			case 0x0020: return 271;  // Back
			case 0x0040: return 272;  // left thumb
			case 0x0080: return 273;
			case 0x0100: return 274;  // left shoulder
			case 0x0200: return 275;
			case 0x1000: return 276;  // A
			case 0x2000: return 277;
			case 0x4000: return 278;
			case 0x8000: return 279;
			case 0x0009: return 280;  // left trigger
			case 0x000A: return 281;
			default: return -1;
			}
		}

		// The key opens the card in the world, and closes it again. Never while another menu has the keyboard.
		void OnHotkey()
		{
			auto* ui = RE::UI::GetSingleton();
			if (!ui || !g_card) return;
			if (Counter::IsOpen()) {
				if (Counter::IsCardOnly()) Counter::Close();
				return;
			}
			if (ui->GameIsPaused() || ui->IsItemMenuOpen() || ui->IsApplicationMenuOpen() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) ||
				ui->IsMenuOpen(RE::CraftingMenu::MENU_NAME) || ui->IsMenuOpen(RE::Console::MENU_NAME)) {
				SKSE::log::info("GuildCard: open requested while a menu is up - ignored");
				return;
			}
			if (!Guild::Registered() || Guild::Dormant()) return;
			if (!Has()) {
				RE::SendHUDMessage::ShowHUDMessage(Loc::T("$AG_Card_NotCarried", "You are not carrying your guild card.").c_str());
				return;
			}
			Counter::OpenCard();
		}

		// The card's row picked from Magelight UI's list (game thread; the list has closed, so no menu is up): as the key.
		void OnPicked()
		{
			if (!g_card || Counter::IsOpen() || !Guild::Registered() || Guild::Dormant()) return;
			if (!Has()) {
				RE::SendHUDMessage::ShowHUDMessage(Loc::T("$AG_Card_NotCarried", "You are not carrying your guild card.").c_str());
				return;
			}
			Counter::OpenCard();
		}

		class KeySink : public RE::BSTEventSink<RE::InputEvent*>
		{
		public:
			static KeySink* Get()
			{
				static KeySink s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
			{
				const int key = g_hotkey.load();
				if (key <= 0) return RE::BSEventNotifyControl::kContinue;
				for (auto* e = a_events ? *a_events : nullptr; e; e = e->next) {
					const auto* b = e->AsButtonEvent();
					if (!b || !b->IsDown()) continue;
					int code = -1;
					switch (e->GetDevice()) {
					case RE::INPUT_DEVICE::kKeyboard: code = static_cast<int>(b->GetIDCode()); break;
					case RE::INPUT_DEVICE::kMouse: code = 256 + static_cast<int>(b->GetIDCode()); break;
					case RE::INPUT_DEVICE::kGamepad: code = PadKey(b->GetIDCode()); break;
					default: break;
					}
					if (code == key) SKSE::GetTaskInterface()->AddTask(OnHotkey);
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void SetHotkey(int a_key)
	{
		if (g_hotkey.exchange(a_key) != a_key) SKSE::log::info("GuildCard: hotkey {}", a_key > 0 ? std::to_string(a_key) : "none");
	}
	int Hotkey() { return g_hotkey.load(); }
	void Toggle()
	{
		SKSE::log::info("GuildCard: open/close requested by a mod event");
		SKSE::GetTaskInterface()->AddTask(OnHotkey);
	}

	void Install()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_card = dh ? dh->LookupForm<RE::TESObjectBOOK>(0x81A, kPlugin) : nullptr;
		if (!g_card) {
			SKSE::log::error("GuildCard: AG_GuildCard (0x81A) not found in {} - no physical guild card", kPlugin);
			return;
		}
		if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(Sink::Get());
		if (auto* input = RE::BSInputDeviceManager::GetSingleton()) input->AddEventSink(KeySink::Get());
		g_gMissing = dh->LookupForm<RE::TESGlobal>(0x81E, kPlugin);
		if (auto* src = RE::ScriptEventSourceHolder::GetSingleton()) src->AddEventSink<RE::TESContainerChangedEvent>(CarrySink::Get());
		SKSE::log::info("GuildCard: watching for the card being read");
	}

	namespace
	{
		void SyncCard(bool a_announce);
	}

	void Sync(bool a_announce)
	{
		SyncCard(a_announce);
		UpdateMissing();  // also on every load, registration and promotion
	}

	namespace
	{
	void SyncCard(bool a_announce)
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!g_card || !pc || !Guild::Registered() || Guild::Dormant()) return;
		const int rank = Guild::Rank();
		// The three kinds of card are named alike, so an inventory lists them together: the player's "Adventurers Guild
		// Card - <name>", another's "Adventurers Guild Card (NPC) - <name>", a worn one "... (NPC) - Unreadable".
		// (Until 1.5.0 the player's said its rank instead; the rank is on the card.)
		if (const char* name = pc->GetName(); name && *name) g_card->fullName = Loc::F("$AG_Item_GuildCardOf", "Adventurers Guild Card - {}", name);
		if (g_issued.exchange(true)) return;  // the free one has been given: a missing card is replaced by a liaison, for a fee
		if (pc->GetItemCount(g_card) > 0) return;
		pc->AddObjectToContainer(g_card, nullptr, 1, nullptr);
		SKSE::log::info("GuildCard: first card issued (rank {})", rank >= 0 ? Letter(rank) : '-');
		if (a_announce) RE::SendHUDMessage::ShowHUDMessage(Loc::T("$AG_Hud_CardIssued", "Guild card added. Read it to see your standing with the Guild.").c_str());
	}
	}

	bool Has()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		return g_card && pc && pc->GetItemCount(g_card) > 0;
	}

	// The card in the world wears the wax its page shows: Skyrim's red, or Morrowind's on a card issued at Raven Rock.
	// One item has one mesh, so the mesh of the player's card is set from the seal (a card already lying in a loaded
	// cell keeps the look it was drawn with until it is drawn again).
	void SyncModel()
	{
		if (!g_card) return;
		std::string seal;
		{
			std::lock_guard l(g_sealLock);
			seal = g_seal;
		}
		const bool mw = seal == "morrowind";
		g_card->SetModel(mw ? "AdventurersGuild\\guildcard_morrowind.nif" : "AdventurersGuild\\guildcard.nif");
		// ... and so does what the inventory shows (the card's "inventory art", 0xCE0 Skyrim's wax, 0xCE1 Morrowind's)
		if (auto* dh = RE::TESDataHandler::GetSingleton())
			if (auto* art = dh->LookupForm<RE::TESObjectSTAT>(mw ? 0xCE1 : 0xCE0, kPlugin)) g_card->inventoryModel = art;
	}

	// A book's preview reads the model it asked for without checking one came back, so inventory art that will not load is
	// a crash the moment the card is highlighted (SkyrimSE.exe+08888AF on 1.5.97). The art is a static of ours; one that fails
	// here takes the game's own note instead, and every card using it follows. In memory only, and silent when all is well.
	void CheckArt()
	{
		static bool done = false;
		if (done || !REL::Module::IsSE()) return;  // SE only: every report is from there
		done = true;
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh) return;
		for (const RE::FormID id : { 0xCE0u, 0xCE1u, 0xCE2u, 0xC7Eu, 0xC7Fu }) {
			auto* art = dh->LookupForm<RE::TESObjectSTAT>(id, kPlugin);
			const char* model = art ? art->GetModel() : nullptr;
			if (!model || !*model) continue;
			RE::NiPointer<RE::NiNode>         node;
			RE::BSModelDB::DBTraits::ArgsType args;
			const auto err = RE::BSModelDB::Demand(model, node, args);
			if (node) continue;
			SKSE::log::warn("GuildCard: {} will not load (error {}) - that card shows the game's note in the inventory", model, static_cast<int>(err));
			art->SetModel("Clutter\\Books\\Note01\\Note01.nif");
		}
	}

	void Stamp(const std::string& a_city)
	{
		{
		std::lock_guard l(g_sealLock);
		g_seal = a_city == "Raven Rock" ? "morrowind" : "";
		g_issuedAt = a_city;
		SKSE::log::info("GuildCard: issued at {} - {} seal", a_city.empty() ? "an unnamed counter" : a_city, g_seal.empty() ? "Skyrim's" : "Morrowind's");
		}
		SyncModel();
	}

	std::string IssuedAt()
	{
		std::lock_guard l(g_sealLock);
		return g_issuedAt;
	}

	void SetIssuedAt(const std::string& a_city)
	{
		std::lock_guard l(g_sealLock);
		g_issuedAt = a_city;
	}

	std::string Seal()
	{
		std::lock_guard l(g_sealLock);
		return g_seal;
	}

	void SetSeal(const std::string& a_seal)
	{
		{
			std::lock_guard l(g_sealLock);
			g_seal = a_seal;
		}
		SyncModel();
	}

	std::string Replace(const std::string& a_city)
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!g_card || !pc || !Guild::Registered() || Guild::Dormant()) return {};
		if (Has()) return Loc::T("$AG_Card_HaveOne", "You already carry your guild card.");
		const int fee = Guild::CardFee();
		if (!Guild::PayGold(fee)) return Loc::F("$AG_Card_NoGold", "A replacement guild card costs {} gold.", fee);
		pc->AddObjectToContainer(g_card, nullptr, 1, nullptr);
		g_issued = true;
		Stamp(a_city);   // a card reissued in another region carries that region's seal
		SetHoldStamps({});          // a new card is a blank one: its hold stamps are collected again, counter by counter
		CollectHoldStamp(a_city);   // ... starting with this counter's, if it is earned
		SyncAllStampsGlobal();
		SKSE::log::info("GuildCard: replacement issued for {} gold", fee);
		return Loc::T("$AG_Card_Replaced", "The Guild has issued you a new guild card.");
	}

	namespace
	{
		std::vector<std::string> g_holdStamps;  // guarded by g_sealLock
		std::vector<std::string> g_everStamped; // guarded by g_sealLock
	}

	bool EverStamped(const std::string& a_city)
	{
		std::lock_guard l(g_sealLock);
		return std::find(g_everStamped.begin(), g_everStamped.end(), a_city) != g_everStamped.end();
	}

	std::vector<std::string> EverStampedList()
	{
		std::lock_guard l(g_sealLock);
		return g_everStamped;
	}

	void SetEverStamped(std::vector<std::string> a_cities)
	{
		std::lock_guard l(g_sealLock);
		g_everStamped = std::move(a_cities);
	}

	std::vector<std::string> HoldStamps()
	{
		std::lock_guard l(g_sealLock);
		return g_holdStamps;
	}

	void SetHoldStamps(std::vector<std::string> a_cities)
	{
		std::lock_guard l(g_sealLock);
		g_holdStamps = std::move(a_cities);
	}

	std::string StampFile(const std::string& a_city)
	{
		std::string out;
		for (const char c : a_city)
			if (std::isalnum(static_cast<unsigned char>(c))) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		return out;
	}

	bool CollectHoldStamp(const std::string& a_city, bool a_force)
	{
		if (a_city.empty() || !Guild::Registered() || Guild::Dormant() || !Has()) return false;  // no card in hand, nothing to stamp
		const int cleared = Dungeons::ClearedIn(a_city);
		if (cleared < Guild::StampDungeons() && !a_force) return false;
		bool first = false;
		{
			std::lock_guard l(g_sealLock);
			if (std::find(g_holdStamps.begin(), g_holdStamps.end(), a_city) != g_holdStamps.end()) return false;
			g_holdStamps.push_back(a_city);
			first = std::find(g_everStamped.begin(), g_everStamped.end(), a_city) == g_everStamped.end();
			if (first) g_everStamped.push_back(a_city);
		}
		const auto city = Guild::CityName(a_city);
		Guild::Record(Loc::F("$AG_Log_Stamp", "Your guild card was stamped in {}.", city));
		PrismaToast::Show(Loc::T("$AG_Toast_StampAdded", "GUILD CARD STAMPED"), Loc::F("$AG_Toast_StampAddedSub", "{}'s hold stamp is on your card", city),
			"tex/skin/stamp_" + StampFile(a_city) + ".png", PrismaToast::Priority::kImportant, PrismaToast::Cue::kStamped);
		SKSE::log::info("GuildCard: stamped at {} ({} dungeon reports from the hold handed in, {} needed){}", a_city, cleared, Guild::StampDungeons(), first ? " - the first time for this hold" : "");
		Counter::Stamped(first);
		if (const int hold = HoldIndex(a_city); hold >= 0) Guild::Notify("AG_HoldStamped", a_city, static_cast<float>(hold));
		SyncAllStampsGlobal();
		return true;
	}

	namespace
	{
		// the nine holds' counter cities, in hold order (HoldIndex)
		constexpr std::array<std::string_view, 9> kHoldCities{ "Whiterun", "Solitude", "Windhelm", "Riften", "Markarth", "Falkreath", "Morthal", "Dawnstar",
			"Winterhold" };
		constexpr RE::FormID kAllStampsGlobal = 0x9C01;  // AGHallAllStampsGlobal, the hall plugin's (its npcgen block "Guild Secrets")
	}

	std::string DebugStampAllHolds()
	{
		if (!Guild::Registered() || Guild::Dormant()) return "not registered";
		if (!Has()) return "no guild card in hand";
		std::string done;
		for (const auto city : kHoldCities) {
			if (CollectHoldStamp(std::string(city), true)) done += std::format("{}{}", done.empty() ? "" : ", ", city);
		}
		SKSE::log::info("GuildCard: DebugStampAllHolds stamped {}", done.empty() ? "nothing (all nine on the card)" : done);
		return std::format("stamped: {}; mask now {}", done.empty() ? "none" : done, HoldStampMask());
	}

	int HoldIndex(const std::string& a_city)
	{
		for (std::size_t i = 0; i < kHoldCities.size(); ++i)
			if (a_city == kHoldCities[i]) return static_cast<int>(i);
		return -1;
	}

	int HoldStampMask()
	{
		int mask = 0;
		for (const auto& city : HoldStamps())
			if (const int hold = HoldIndex(city); hold >= 0) mask |= 1 << hold;
		return mask;
	}

	int NoStamperMask()
	{
		int mask = 0;
		for (std::size_t i = 0; i < kHoldCities.size(); ++i)
			if (Adventurers::NoOneToStamp(std::string(kHoldCities[i]))) mask |= 1 << i;
		return mask;
	}

	std::vector<std::string> HallStampsDue()
	{
		std::vector<std::string> due;
		if (!Guild::Registered() || Guild::Dormant() || !Has()) return due;
		const int on = HoldStampMask();
		const int none = NoStamperMask();
		for (std::size_t i = 0; i < kHoldCities.size(); ++i) {
			const std::string city(kHoldCities[i]);
			if ((none & (1 << i)) && !(on & (1 << i)) && Dungeons::ClearedIn(city) >= Guild::StampDungeons()) due.push_back(city);
		}
		return due;
	}

	int StampAtHall()
	{
		int n = 0;
		for (const auto& city : HallStampsDue())
			if (CollectHoldStamp(city)) ++n;
		SKSE::log::info("GuildCard: the Guild Hall's clerk stamped {} card stamp(s) of holds with no one left to stamp it", n);
		return n;
	}

	namespace
	{
		std::atomic<int> g_noStamper{ -1 };  // the last NoStamperMask seen by WatchNoStampers (-1: none yet this session)
		constexpr RE::FormID kStampRestGlobal = 0x9F60;  // AGHallStampRestGlobal, the hall plugin's (its npcgen block "the hall's stamps")
	}

	void WatchNoStampers()
	{
		constexpr const char* kHall = "AdventurersGuild - Guild Hall.esp";
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (auto* g = dh && dh->LookupModByName(kHall) ? dh->LookupForm<RE::TESGlobal>(kStampRestGlobal, kHall) : nullptr) {
			const float due = HallStampsDue().empty() ? 0.0f : 1.0f;
			if (g->value != due) {
				g->value = due;
				SKSE::log::info("GuildCard: the Guild Hall's clerks {} stamps for holds with no one left to stamp the card", due > 0.0f ? "have" : "have no");
			}
		}
		const int mask = NoStamperMask();
		const int was = g_noStamper.exchange(mask);
		if (was == mask) return;
		std::string holds;
		for (std::size_t i = 0; i < kHoldCities.size(); ++i)
			if (mask & (1 << i)) holds += std::format("{}{}", holds.empty() ? "" : ", ", kHoldCities[i]);
		SKSE::log::info("GuildCard: holds with no one left to stamp the card: {}", holds.empty() ? "none" : holds);
		if (was < 0 && mask == 0) return;  // nothing to tell at the first look
		Guild::Notify("AG_HoldNoStamper", holds, static_cast<float>(mask));
		SyncAllStampsGlobal();
	}

	void SyncAllStampsGlobal()
	{
		constexpr const char* kHall = "AdventurersGuild - Guild Hall.esp";
		auto* dh = RE::TESDataHandler::GetSingleton();
		auto* g = dh && dh->LookupModByName(kHall) ? dh->LookupForm<RE::TESGlobal>(kAllStampsGlobal, kHall) : nullptr;
		if (!g) return;
		// a hold with no one left to stamp the card counts as stamped (its stamp is no longer asked for)
		const float all = (HoldStampMask() | NoStamperMask()) == (1 << kHoldCities.size()) - 1 ? 1.0f : 0.0f;
		if (g->value != all) {
			g->value = all;
			SKSE::log::info("GuildCard: all nine hold stamps {} the card in hand (or no one is left to stamp it)", all > 0.0f ? "are on" : "are not on");
		}
		SyncSecretsObjectives();
	}

	namespace
	{
		// each hold's counter, for the journal: the capital's inn (whoever takes the inn over keeps the stamp there)
		constexpr std::array<std::string_view, 9> kHoldInns{ "the Bannered Mare", "the Winking Skeever", "Candlehearth Hall", "the Bee and Barb",
			"the Silver-Blood Inn", "Dead Man's Drink", "the Moorside Inn", "the Windpeak Inn", "the Frozen Hearth" };
		constexpr std::uint16_t kFirstStampObjective = 11;  // Guild Secrets: hold i's objective is 11 + i
	}

	void SyncSecretsObjectives()
	{
		SKSE::GetTaskInterface()->AddTask([] {
			auto* q = GuildHall::GuildSecretsQuest();
			if (!q) return;
			// the plugin's own objective text (already in the player's language), kept before it is first replaced: a
			// stamped hold's objective shows it again. The replaced text lives on the form only, so it is set again each load.
			static std::array<std::string, kHoldCities.size()> plugin;
			static bool kept = false;
			if (!kept) {
				for (auto* o : q->objectives)
					if (o && o->index >= kFirstStampObjective && o->index < kFirstStampObjective + kHoldCities.size() && o->displayText.c_str())
						plugin[o->index - kFirstStampObjective] = o->displayText.c_str();
				kept = true;
			}
			const int mask = HoldStampMask();
			const int none = NoStamperMask();
			const int need = Guild::StampDungeons();
			int changed = 0;
			for (auto* o : q->objectives) {
				if (!o || o->index < kFirstStampObjective || o->index >= kFirstStampObjective + kHoldCities.size()) continue;
				const std::size_t i = o->index - kFirstStampObjective;
				const std::string city(kHoldCities[i]);
				// what still stands between the player and the stamp: reports the Guild has from the hold, then the visit
				const int reported = (mask & (1 << i)) ? -1 : Dungeons::ClearedIn(city);
				std::string text = plugin[i];
				if (reported >= 0 && (none & (1 << i)))
					text = Loc::F("$AG_Obj_StampNoOne", "{}: no one is left in the hold to stamp your card.", Guild::CityName(city));
				else if (reported >= 0) {
					const auto name = Guild::CityName(city);
					const int left = need - reported;
					if (left > 1)
						text = Loc::F("$AG_Obj_StampClear", "{}: clear and report {} more dungeons in the hold.", name, left);
					else if (left == 1)
						text = Loc::F("$AG_Obj_StampClearOne", "{}: clear and report 1 more dungeon in the hold.", name);
					else
						text = Loc::F("$AG_Obj_StampAt", "{}: have your card stamped at {}.", name, Loc::T("$AG_Inn_" + city, kHoldInns[i]));
				}
				if (text.empty() || text == (o->displayText.c_str() ? o->displayText.c_str() : "")) continue;
				o->displayText = text;
				++changed;
			}
			if (changed) SKSE::log::debug("GuildCard: {} Guild Secrets stamp objective(s) reworded", changed);
		});
	}

	bool Issued() { return g_issued.load(); }
	void SetIssued(bool a_issued) { g_issued = a_issued; }
}
