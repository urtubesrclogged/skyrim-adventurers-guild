// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "NoticeWatch.h"

#include "Counter.h"
#include "Guild.h"
#include "Loc.h"
#include "PrismaToast.h"
#include "QuestBoard.h"
#include "RankCore.h"

#include <atomic>
#include <fstream>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace AG::NoticeWatch
{
	void WithdrawAboveRank();

	namespace
	{
		struct Notice
		{
			char        tier{ 'E' };
			int         done{ -1 };       // the stage that completes the quest
			std::string noteAlias;        // the alias holding the note on the board ("" = this quest posts none)
			bool        gated{ false };   // the rank condition was put on it (only these are ever taken down)
			bool        listed{ false };  // refreshed: in the boards' quest list (a board starts it again) and "refresh" in notices.json
			std::string key;              // its id in notices.json, as the co-save keeps it
			bool        nearBoard{ false };  // an alias is filled from a board nearby: with none loaded it cannot start
		};

		std::mutex                             g_lock;
		std::unordered_map<RE::FormID, Notice> g_watch;  // quest -> what the Guild knows about it
		std::unordered_map<RE::FormID, float>  g_postedDay;  // listed quest -> the day it went up (while it runs)
		RE::FormID                             g_boardBase{ 0 };  // the Notice Board activator
		RE::FormID                             g_boardRef{ 0 };   // the one container every board opens
		RE::FormID                             g_questList{ 0 };  // the quests the boards start each time one loads
		bool                                   g_active{ false };
		std::atomic<int>                       g_refreshDays{ 7 };

		std::uint32_t Hex(const nlohmann::json& a_v) { return static_cast<std::uint32_t>(std::stoul(a_v.get<std::string>(), nullptr, 16)); }

		float Today()
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? cal->GetDaysPassed() : 0.0f;
		}

		// On the board now: running, not yet accepted, and its note is still in the board's container.
		bool Posted(RE::TESQuest* a_q, const Notice& a_n)
		{
			if (a_n.noteAlias.empty() || !QuestBoard::Running(a_q) || a_q->GetCurrentStageID() != 0) return false;
			auto* note = QuestBoard::AliasRef(a_q, a_n.noteAlias);
			auto* board = RE::TESForm::LookupByID<RE::TESObjectREFR>(g_boardRef);
			if (!note || !board || !note->GetBaseObject()) return false;
			auto counts = board->GetInventoryCounts();
			auto it = counts.find(note->GetBaseObject());
			return it != counts.end() && it->second > 0;
		}

		class Sink :
			public RE::BSTEventSink<RE::TESQuestStageEvent>,
			public RE::BSTEventSink<RE::TESActivateEvent>,
			public RE::BSTEventSink<RE::TESQuestStartStopEvent>,
			public RE::BSTEventSink<RE::TESCellAttachDetachEvent>,
			public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			static Sink* Get()
			{
				static Sink s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_event, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
			{
				if (!a_event) return RE::BSEventNotifyControl::kContinue;
				Notice n;
				{
					std::lock_guard l(g_lock);
					auto it = g_watch.find(a_event->formID);
					if (it == g_watch.end()) return RE::BSEventNotifyControl::kContinue;
					n = it->second;
				}
				if (Counter::IsOpen()) Counter::Refresh();  // accepted, failed, done: the counter's list follows
				if (a_event->stage != n.done) return RE::BSEventNotifyControl::kContinue;
				std::string title = Loc::T("$AG_Title_GuildNotice", "Guild Notice");
				if (auto* q = RE::TESForm::LookupByID<RE::TESQuest>(a_event->formID)) title = QuestBoard::StripRank(q->GetFullName());
				PrismaToast::Show(Loc::T("$AG_Toast_Notice", "NOTICE COMPLETE"), Loc::T("$AG_Toast_MissiveSub", "Submit your report at any guild counter"), {},
					PrismaToast::Priority::kImportant, PrismaToast::Cue::kComplete);
				Guild::OnNoticeCompleted(FromLetter(n.tier), title);
				SKSE::log::info("NoticeWatch: quest complete (rank {})", n.tier);
				return RE::BSEventNotifyControl::kContinue;
			}

			// The player uses a Notice Board: an unregistered player is pointed to the Guild, as at a Missives board.
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				if (!a_event || !g_boardBase || !a_event->objectActivated || !a_event->actionRef || !a_event->actionRef->IsPlayerRef())
					return RE::BSEventNotifyControl::kContinue;
				auto* base = a_event->objectActivated->GetBaseObject();
					if (base && base->GetFormID() == g_boardBase)
						SKSE::GetTaskInterface()->AddTask([] {
						WithdrawAboveRank();
						Guild::OnBoardApproached();
					});
				return RE::BSEventNotifyControl::kContinue;
			}

			// A notice the boards start goes up (its day is noted) or comes down (forgotten)
			RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStartStopEvent* a_event, RE::BSTEventSource<RE::TESQuestStartStopEvent>*) override
			{
				if (!a_event) return RE::BSEventNotifyControl::kContinue;
				{
					std::lock_guard l(g_lock);
					auto it = g_watch.find(a_event->formID);
					if (it == g_watch.end()) return RE::BSEventNotifyControl::kContinue;
					if (it->second.listed) {
						if (a_event->started && !a_event->failed)
							g_postedDay[a_event->formID] = Today();
						else if (!a_event->started)
							g_postedDay.erase(a_event->formID);
					}
				}
				if (Counter::IsOpen()) Counter::Refresh();  // a notice went up or came down: the counter's list follows
				return RE::BSEventNotifyControl::kContinue;
			}

			// A board comes into the world: the notices that have been up too long come down
			RE::BSEventNotifyControl ProcessEvent(const RE::TESCellAttachDetachEvent* a_event, RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override
			{
				if (!a_event || !a_event->attached || !a_event->reference || !g_boardBase) return RE::BSEventNotifyControl::kContinue;
				auto* base = a_event->reference->GetBaseObject();
				if (base && base->GetFormID() == g_boardBase)
					SKSE::GetTaskInterface()->AddTask([] { Renew("a board loaded"); });
				return RE::BSEventNotifyControl::kContinue;
			}

			// Waiting or sleeping is over: the notices that came due meanwhile come down before the player reaches a board
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (a_event && !a_event->opening && a_event->menuName == RE::SleepWaitMenu::MENU_NAME)
					SKSE::GetTaskInterface()->AddTask([] { Renew("waited"); });
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// Papyrus has finished starting the quests: the counter, if it is open, lists what went up.
		class Posted_ : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			void operator()(RE::BSScript::Variable) override
			{
				if (Counter::IsOpen()) Counter::Refresh();
			}
			bool CanSave() const override { return false; }
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}
		};

		// A quest with an alias matched by GetIsID on the board activator: it takes its hold from a board nearby.
		bool NeedsBoard(RE::TESQuest* a_quest)
		{
			for (auto* base : a_quest->aliases) {
				if (!base || base->GetVMTypeID() != RE::BGSRefAlias::VMTYPEID) continue;
				auto* alias = static_cast<RE::BGSRefAlias*>(base);
				if (alias->fillType.get() != RE::BGSBaseAlias::FILL_TYPE::kConditions || !alias->conditions) continue;
				for (auto* i = alias->conditions->head; i; i = i->next) {
					if (i->data.functionData.function.get() != RE::FUNCTION_DATA::FunctionID::kGetIsID) continue;
					auto* what = static_cast<RE::TESForm*>(i->data.functionData.params[0]);
					if (what && what->GetFormID() == g_boardBase) return true;
				}
			}
			return false;
		}

		// A refresh's notices are down and the boards' own start (PostNotices) has run. One that did not go up again is
		// named in the log, unless it needs a board nearby (with none loaded it cannot start, and a board loading starts
		// it): it stays down until a board loads and the board mod starts it again.
		class Reposted_ : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit Reposted_(std::vector<RE::FormID> a_due) : _due(std::move(a_due)) {}
			void operator()(RE::BSScript::Variable) override
			{
				std::string down;
				for (auto id : _due) {
					{
						std::lock_guard l(g_lock);
						if (auto it = g_watch.find(id); it != g_watch.end() && it->second.nearBoard) continue;
					}
					if (auto* q = RE::TESForm::LookupByID<RE::TESQuest>(id); q && !QuestBoard::Running(q))
						down += (down.empty() ? "" : ", ") + std::string(q->GetFullName());
				}
				if (!down.empty())
					SKSE::log::info("NoticeWatch: not posted again yet: {} (the boards start them again when one loads)", down);
				if (Counter::IsOpen()) Counter::Refresh();
			}
			bool CanSave() const override { return false; }
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::vector<RE::FormID> _due;
		};

		// The notices of one refresh: when the last is down and done stopping, the boards' own start puts them up again.
		struct Refresh
		{
			std::atomic<int>        left{ 0 };
			std::vector<RE::FormID> due;
		};

		void Repost(const std::shared_ptr<Refresh>& a_r)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto* list = g_questList ? RE::TESForm::LookupByID<RE::BGSListForm>(g_questList) : nullptr;
			if (!vm || !list) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb(new Reposted_(a_r->due));
			vm->DispatchStaticCall("AG_QuestHelper", "PostNotices", RE::MakeFunctionArguments(static_cast<RE::BGSListForm*>(list)), cb);
		}

		void TakenDown(const std::shared_ptr<Refresh>& a_r)
		{
			if (--a_r->left == 0) SKSE::GetTaskInterface()->AddTask([a_r] { Repost(a_r); });
		}

		class TakenDown_ : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit TakenDown_(std::shared_ptr<Refresh> a_r) : _r(std::move(a_r)) {}
			void operator()(RE::BSScript::Variable) override { TakenDown(_r); }
			bool CanSave() const override { return false; }
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::shared_ptr<Refresh> _r;
		};

		RE::TESQuest* Find(const std::string& a_formIdHex, Notice& a_out)
		{
			try {
				const auto id = static_cast<RE::FormID>(std::stoul(a_formIdHex, nullptr, 16));
				std::lock_guard l(g_lock);
				if (auto it = g_watch.find(id); it != g_watch.end()) {
					a_out = it->second;
					return RE::TESForm::LookupByID<RE::TESQuest>(id);
				}
			} catch (...) {}
			return nullptr;
		}
	}

	bool Active() { return g_active; }

	void Register()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/notices.json");
		if (!dh || !f) {
			if (dh) SKSE::log::error("NoticeWatch: SKSE/Plugins/AdventurersGuild/notices.json missing - Notice Board features inactive");
			return;
		}
		try {
			auto       j = nlohmann::json::parse(f, nullptr, true, true);
			const auto plugin = j.value("plugin", std::string("notice board.esp"));
			if (!dh->LookupLoadedModByName(plugin)) {
				SKSE::log::info("NoticeWatch: {} not loaded - watch inactive", plugin);
				return;
			}
			auto* rankGlobal = dh->LookupForm<RE::TESGlobal>(Hex(j.at("rankGlobal")), "AdventurersGuild.esp");
			if (auto* act = dh->LookupForm(Hex(j.at("boardActivator")), plugin)) g_boardBase = act->GetFormID();
			if (auto* ref = dh->LookupForm(Hex(j.at("boardContainerRef")), plugin)) g_boardRef = ref->GetFormID();
			if (j.contains("questList"))
				if (auto* list = dh->LookupForm<RE::BGSListForm>(Hex(j.at("questList")), plugin)) g_questList = list->GetFormID();
			std::unordered_set<RE::FormID> listed;  // what the boards start themselves
			if (auto* list = g_questList ? RE::TESForm::LookupByID<RE::BGSListForm>(g_questList) : nullptr)
				list->ForEachForm([&](RE::TESForm* a_f) {
					if (a_f) listed.insert(a_f->GetFormID());
					return RE::BSContainer::ForEachResult::kContinue;
				});
			int resolved = 0, missing = 0, gated = 0, open = 0, labeled = 0, renewable = 0;
			std::lock_guard l(g_lock);
			for (auto& e : j.value("quests", nlohmann::json::array())) {
				auto*      quest = dh->LookupForm<RE::TESQuest>(Hex(e.at("formId")), plugin);
				const auto tier = e.value("rank", std::string());
				if (!quest || tier.empty()) { ++missing; continue; }
				++resolved;
				auto& entry = g_watch[quest->GetFormID()] = { tier[0], e.value("done", -1), e.value("noteAlias", std::string()) };
				entry.key = std::format("{:06X}", Hex(e.at("formId")));
				entry.listed = listed.contains(quest->GetFormID()) && !entry.noteAlias.empty() && e.value("refresh", false);
				if (entry.listed) ++renewable;
				entry.nearBoard = g_boardBase && NeedsBoard(quest);
				QuestBoard::Label(quest, tier[0]);
				if (e.contains("note"))
					if (auto* book = dh->LookupForm<RE::TESObjectBOOK>(Hex(e.at("note")), plugin)) { QuestBoard::Label(book, tier[0]); ++labeled; }
				// gate only what the boards start themselves and what has somewhere to put the condition (see the header)
				auto* alias = e.value("gate", false) && rankGlobal ? QuestBoard::GateAlias(quest) : nullptr;
				if (alias) {
					QuestBoard::Gate(alias->conditions, rankGlobal, FromLetter(tier[0]));
					entry.gated = true;
					++gated;
				} else {
					++open;
				}
			}
			if (!rankGlobal) SKSE::log::error("NoticeWatch: AG_PlayerRankGlobal not found - notices are NOT rank-gated");
			SKSE::log::info("NoticeWatch: {} quests resolved, {} missing; {} rank-gated, {} open to every rank, {} notes labeled, {} refreshed by time; board {:08X}, container {:08X}",
				resolved, missing, gated, open, labeled, renewable, g_boardBase, g_boardRef);
			if (!resolved) return;
		} catch (const std::exception& e) {
			SKSE::log::error("NoticeWatch: notices.json error: {}", e.what());
			return;
		}
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESQuestStageEvent>(Sink::Get());
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESActivateEvent>(Sink::Get());
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESQuestStartStopEvent>(Sink::Get());
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESCellAttachDetachEvent>(Sink::Get());
		if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(Sink::Get());
		g_active = true;
		SKSE::log::info("NoticeWatch: registered");
	}

	// Notices that went up before the gate applied (a save from before Adventurers Guild, or before registering): a
	// gated notice above the player's rank that is still ON the board - posted, never taken - comes down, and the
	// gate keeps it from going back up. Anything the player took stays theirs; ungated quests are never touched.
	void WithdrawAboveRank()
	{
		if (!g_active) return;
		if (Guild::SaveState() == Guild::SaveData::kBroken) return;  // the rank is not known this session: nothing comes down on a guess
		const int rank = Guild::WorkRank();  // -1 before registering: every gated notice is above it
		std::vector<std::pair<RE::TESQuest*, std::string>> stale;
		{
			std::lock_guard l(g_lock);
			for (auto& [id, n] : g_watch) {
				if (!n.gated || FromLetter(n.tier) <= rank) continue;
				auto* q = RE::TESForm::LookupByID<RE::TESQuest>(id);
				if (q && Posted(q, n)) stale.emplace_back(q, n.noteAlias);
			}
		}
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		auto* board = RE::TESForm::LookupByID<RE::TESObjectREFR>(g_boardRef);
		if (!vm || !board) return;
		for (auto& [q, alias] : stale) {
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			vm->DispatchStaticCall("AG_QuestHelper", "WithdrawNotice",
				RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(q), RE::BSFixedString(alias), static_cast<RE::TESObjectREFR*>(board)), cb);
		}
		if (!stale.empty()) SKSE::log::info("NoticeWatch: took down {} posted notice(s) above work rank {}", stale.size(), rank);
	}

	void SetRefreshDays(int a_days) { g_refreshDays = std::clamp(a_days, 0, 365); }
	int  RefreshDays() { return g_refreshDays.load(); }

	// A notice already up when its day was not known (a save from before this, or one the boards started before the
	// watch was registered) counts from now. Due ones come down as TakeDownNotice takes them (note off the board, quest
	// stopped, and done stopping: a quest still stopping cannot start); once all are, the boards' own start
	// (PostNotices) puts them up again, anew. One that cannot start now goes up when a board next loads. The day is moved
	// on as each goes, so a second call before the stop lands does not send it twice. True if a refresh was sent.
	bool Renew(const char* a_why)
	{
		if (!g_active || Guild::SaveState() == Guild::SaveData::kBroken) return false;
		const int   days = g_refreshDays.load();
		const float today = Today();
		std::vector<std::pair<RE::TESQuest*, std::string>> due;
		{
			std::lock_guard l(g_lock);
			for (auto& [id, n] : g_watch) {
				if (!n.listed) continue;
				auto* q = RE::TESForm::LookupByID<RE::TESQuest>(id);
				if (!q || !Posted(q, n)) continue;
				auto [it, fresh] = g_postedDay.try_emplace(id, today);
				if (!fresh && days > 0 && today - it->second >= static_cast<float>(days)) due.emplace_back(q, n.noteAlias);
			}
		}
		if (due.empty()) return false;
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		auto* board = RE::TESForm::LookupByID<RE::TESObjectREFR>(g_boardRef);
		if (!vm || !board) return false;
		auto refresh = std::make_shared<Refresh>();
		refresh->left = static_cast<int>(due.size());
		{
			std::lock_guard l(g_lock);
			for (auto& [q, alias] : due) {
				g_postedDay[q->GetFormID()] = today;
				refresh->due.push_back(q->GetFormID());
			}
		}
		for (auto& [q, alias] : due) {
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb(new TakenDown_(refresh));
			if (!vm->DispatchStaticCall("AG_QuestHelper", "TakeDownNotice",
					RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(q), RE::BSFixedString(alias), static_cast<RE::TESObjectREFR*>(board)), cb))
				TakenDown(refresh);
		}
		SKSE::log::info("NoticeWatch: {} notice(s) posted {} days or more taken down to be posted again ({})", due.size(), days, a_why);
		return true;
	}

	nlohmann::json Save()
	{
		auto out = nlohmann::json::object();
		std::lock_guard l(g_lock);
		for (auto& [id, day] : g_postedDay)
			if (auto it = g_watch.find(id); it != g_watch.end()) out[it->second.key] = day;
		return out;
	}

	void Load(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_lock);
		g_postedDay.clear();
		if (!a_j.is_object()) return;
		for (auto& [id, n] : g_watch)
			if (auto it = a_j.find(n.key); it != a_j.end() && it->is_number()) g_postedDay[id] = it->get<float>();
	}

	void Revert()
	{
		std::lock_guard l(g_lock);
		g_postedDay.clear();
	}

	// A board only starts its quests when its cell loads, so after a promotion nothing new is posted until the player
	// next walks up to one - and the counter, which lists what is posted, showed nothing new either. The counter is a
	// board too: opening it does what a board does on loading (start every quest of the mod's list that is not
	// running; the rank condition decides which go up), then the list is refreshed.
	void Post()
	{
		if (!g_active || !g_questList || !Guild::Registered()) return;
		if (Renew("the counter opened")) return;  // its repost is this same start, once the notices are down
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		auto* list = RE::TESForm::LookupByID<RE::BGSListForm>(g_questList);
		if (!vm || !list) return;
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb(new Posted_());
		vm->DispatchStaticCall("AG_QuestHelper", "PostNotices", RE::MakeFunctionArguments(static_cast<RE::BGSListForm*>(list)), cb);
	}

	int InProgress()
	{
		if (!g_active) return 0;
		int n = 0;
		std::lock_guard l(g_lock);
		for (auto& [id, notice] : g_watch) {
			auto* q = RE::TESForm::LookupByID<RE::TESQuest>(id);
			if (q && QuestBoard::Running(q) && q->GetCurrentStageID() != 0 && !q->IsCompleted()) ++n;  // stage 0 is "posted on a board"
		}
		return n;
	}

	nlohmann::json Postings()
	{
		auto out = nlohmann::json::array();
		if (!g_active) return out;
		std::vector<std::tuple<RE::TESQuest*, char, std::string>> posted;
		{
			std::lock_guard l(g_lock);
			for (auto& [id, n] : g_watch) {
				auto* q = RE::TESForm::LookupByID<RE::TESQuest>(id);
				if (q && Posted(q, n)) posted.emplace_back(q, n.tier, n.noteAlias);
			}
		}
		std::sort(posted.begin(), posted.end(), [](auto& a, auto& b) {
			return std::get<1>(a) != std::get<1>(b) ? FromLetter(std::get<1>(a)) > FromLetter(std::get<1>(b)) : std::get<0>(a)->GetFormID() < std::get<0>(b)->GetFormID();
		});
		for (auto& [q, tier, alias] : posted)
			out.push_back({ { "id", std::format("{:08X}", q->GetFormID()) }, { "tier", std::string(1, tier) }, { "title", QuestBoard::NoteTitle(q, alias) } });
		return out;
	}

	bool Owns(const std::string& a_formIdHex)
	{
		Notice n;
		return Find(a_formIdHex, n) != nullptr;
	}

	nlohmann::json Details(const std::string& a_formIdHex)
	{
		nlohmann::json out{ { "id", a_formIdHex }, { "kind", "notice" } };
		Notice         n;
		auto*          q = Find(a_formIdHex, n);
		if (!q) return out;
		out["tier"] = std::string(1, n.tier);
		out["title"] = QuestBoard::NoteTitle(q, n.noteAlias);
		out["posted"] = Posted(q, n);
		out["text"] = QuestBoard::NoteText(q, n.noteAlias);
		return out;
	}

	std::string Accept(const std::string& a_formIdHex)
	{
		Notice n;
		auto*  q = Find(a_formIdHex, n);
		if (!q || !Posted(q, n)) return Loc::T("$AG_Notice_Gone", "That notice is no longer posted.");
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) return "";
		const auto title = QuestBoard::NoteTitle(q, n.noteAlias);
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		vm->DispatchStaticCall("AG_QuestHelper", "AcceptNotice",
			RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(q), RE::BSFixedString(n.noteAlias), RE::TESForm::LookupByID<RE::TESObjectREFR>(g_boardRef)), cb);
		SKSE::log::info("NoticeWatch: accepted {:08X} ({}) from the counter", q->GetFormID(), title);
		return Loc::F("$AG_Notice_Taken", "Notice taken: {}", title);
	}
}
