// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "PetitionWatch.h"
#include "GameText.h"

#include "Adventurers.h"
#include "BountyWatch.h"
#include "Counter.h"
#include "Dungeons.h"
#include "Guild.h"
#include "GuildHall.h"
#include "Loc.h"
#include "PetitionText.h"
#include "PrismaToast.h"

// SkyrimNet's plugin API (MIT, see THIRD_PARTY_NOTICES.md): function pointers resolved from SkyrimNet.dll at run time.
#include "../external/skyrimnet/PublicAPI.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <mutex>
#include <optional>
#include <random>
#include <unordered_map>
#include <unordered_set>

namespace AG::PetitionWatch
{
	namespace
	{
		constexpr const char* kPlugin = "AdventurersGuild.esp";
		constexpr RE::FormID  kQuestId = 0xCDF;  // AG_PetitionQuest
		constexpr const char* kPrompt = "adventurersguild_petition";
		constexpr int         kSlots = 6;        // aliases Petitioner0..5, objectives 10..15
		constexpr int         kPerHold = 3;      // posted at a time in one hold
		constexpr float       kRotateDays = 2.0f;   // an untaken request gives its place to another after this long
		constexpr float       kScanDays = 1.0f;     // the hold is read again after this long
		constexpr float       kWatchDays = 0.25f;   // ... or this long, while a request taken there is followed
		constexpr int         kStrikeAfter = 2;     // fresh reads in a row without a taken request's work: it is struck
		constexpr int         kAsksPerDay = 8;      // language-model calls for one hold in a game day
		constexpr auto        kPoll = std::chrono::seconds(6);       // while SkyrimNet reads the hold
		constexpr auto        kBackOff = std::chrono::minutes(10);   // nothing to post, or the model did not answer
		constexpr auto        kRetry = std::chrono::minutes(1);      // SkyrimNet could not read the hold just now
		constexpr auto        kWriteTimeout = std::chrono::minutes(3);  // a notice with no answer by then is given up
		// SkyrimNet cannot read a hold until its quest dialogue is built after a load, and never with its Dialogue Actions
		// off; the two look the same from here. Unreadable for this long, the tab goes (it comes back with the first read).
		constexpr auto        kUnavailableAfter = std::chrono::minutes(5);

		using Clock = std::chrono::steady_clock;

		enum class State { kPosted = 0, kTaken = 1, kBegun = 2 };

		struct Petition
		{
			std::string id;        // "pet-<quest FormID>", as the page names it
			RE::FormID  npc{ 0 }, quest{ 0 };
			std::string city;      // the counter city of the hold it is posted in
			std::string who, place, title, text;
			float       postedDay{ 0.0f };
			State       state{ State::kPosted };
			int         slot{ -1 };       // kTaken: the pointer quest's alias
			int         rank{ -1 };       // kBegun: the most dangerous place seen so far
			int         lastStage{ -1 };  // kBegun: the quest's stage at the last beat
			bool        objectivesDone{ false };  // kBegun: at the last beat, every objective shown was completed
			int         misses{ 0 };      // kTaken: fresh reads of the hold in a row that did not find the work (not saved)
		};

		struct Hold
		{
			float             scanDay{ -100.0f };  // the day SkyrimNet was last asked to read it
			float             askDay{ -100.0f };   // the day the asks below were counted in
			int               asks{ 0 };
			Clock::time_point nextTry{};
			bool              reading{ false };    // SkyrimNet is reading it for us: the other holds wait
			bool              fresh{ false };      // that read is not yet checked against what is posted and taken
		};

		std::mutex                             g_lock;
		std::vector<Petition>                  g_petitions;
		std::unordered_set<RE::FormID>         g_declined;  // quests the model said are no request
		std::unordered_set<RE::FormID>         g_shown;     // quests rotated off the board: not posted again until the rest have had a turn
		std::unordered_map<std::string, Hold>  g_holds;     // by counter city; not saved
		bool                                   g_api{ false };
		bool                                   g_writing{ false };  // one notice is being written
		std::uint64_t                          g_writeId{ 0 };      // which: only its own answer ends the wait
		Clock::time_point                      g_writeSince{};
		std::uint64_t                          g_epoch{ 0 };        // bumped at a load: an answer from before is dropped
		bool                                   g_unavailable{ false };     // SkyrimNet has not read a hold for kUnavailableAfter
		std::optional<Clock::time_point>       g_unreadableSince;          // the first refused read since the last good one
		bool                                   g_sweep{ false };    // after a load: clear pointers no taken request owns
		RE::TESQuest*                          g_quest{ nullptr };

		float Today()
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? cal->GetDaysPassed() : 0.0f;
		}

		std::string IdOf(RE::FormID a_quest) { return std::format("pet-{:08X}", a_quest); }

		// The journal has it: an objective shown, completed or failed, or the quest done.
		bool Begun(RE::TESQuest* a_q)
		{
			if (!a_q) return false;
			if (a_q->IsCompleted()) return true;
			for (auto* obj : a_q->objectives)
				if (obj && obj->state.get() != RE::QUEST_OBJECTIVE_STATE::kDormant) return true;
			return false;
		}

		// Every objective the journal showed was completed, and none failed or is still open. Many favours end this way:
		// their objectives completed and the quest stopped, never marked completed itself. Empty when no objective has
		// a state (none shown, or all cleared).
		std::optional<bool> ObjectivesDone(RE::TESQuest* a_q)
		{
			if (!a_q) return std::nullopt;
			bool any = false;
			for (auto* obj : a_q->objectives) {
				if (!obj) continue;
				switch (obj->state.get()) {
				case RE::QUEST_OBJECTIVE_STATE::kCompleted:
				case RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed:
					any = true;
					break;
				case RE::QUEST_OBJECTIVE_STATE::kDormant:
					break;
				default:
					return false;  // still shown, or failed
				}
			}
			return any ? std::optional<bool>(true) : std::nullopt;
		}

		// The pointer quest's objective of a slot is in the journal.
		bool Shown(int a_slot)
		{
			if (!g_quest) return false;
			for (auto* obj : g_quest->objectives) {
				if (!obj || obj->index != 10 + a_slot) continue;
				const auto s = obj->state.get();
				return s == RE::QUEST_OBJECTIVE_STATE::kDisplayed || s == RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed ||
				       s == RE::QUEST_OBJECTIVE_STATE::kFailedDisplayed;
			}
			return false;
		}

		bool Alive(RE::FormID a_npc)
		{
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_npc);
			return actor && !actor->IsDead() && !actor->IsDisabled();
		}

		void Papyrus(const char* a_fn, RE::BSScript::IFunctionArguments* a_args)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			vm->DispatchStaticCall("AG_QuestHelper", a_fn, a_args, cb);
		}

		// The journal line of a taken request, written here: the request's title and who to see. The plugin's own text
		// names the alias, which the journal does not fill in for a person put there by script (it reads "[...]").
		// Not kept by the save: set when the request is taken and again at each load.
		void Label(const Petition& a_p)
		{
			if (!g_quest || a_p.slot < 0) return;
			for (auto* obj : g_quest->objectives)
				if (obj && obj->index == 10 + a_p.slot) obj->displayText = Loc::F("$AG_Petition_Objective", "{} (speak with {})", a_p.title, a_p.who);
		}

		void Point(const Petition& a_p)
		{
			Label(a_p);
			if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_p.npc))
				Papyrus("ShowPetition", RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(g_quest), static_cast<std::int32_t>(a_p.slot), static_cast<RE::Actor*>(actor)));
		}

		void Unpoint(int a_slot, bool a_done)
		{
			if (a_slot >= 0) Papyrus("ClosePetition", RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(g_quest), static_cast<std::int32_t>(a_slot), static_cast<bool>(a_done)));
		}

		void Hud(const std::string& a_msg)
		{
			if (!a_msg.empty()) RE::SendHUDMessage::ShowHUDMessage(a_msg.c_str());
		}

		int PlaceRank()
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			return pc ? Dungeons::RankOf(pc->GetCurrentLocation()) : -1;
		}

		// g_lock held. The first alias no taken request points with, -1 when all six do.
		int FreeSlot()
		{
			for (int s = 0; s < kSlots; ++s) {
				if (std::none_of(g_petitions.begin(), g_petitions.end(), [s](const Petition& p) { return p.state == State::kTaken && p.slot == s; })) return s;
			}
			return -1;
		}

		// Follow what is posted and taken. Game thread.
		void Follow()
		{
			struct Done { int rank; std::string title; };
			std::vector<Done>        done;
			std::vector<std::string> said;
			bool                     changed = false;
			{
				std::lock_guard l(g_lock);
				if (g_sweep) {
					// a pointer the save kept for a request it no longer has (its person's or quest's mod gone): cleared
					g_sweep = false;
					for (int s = 0; s < kSlots; ++s) {
						const bool owned = std::any_of(g_petitions.begin(), g_petitions.end(), [s](const Petition& p) { return p.state == State::kTaken && p.slot == s; });
						if (!owned && Shown(s)) {
							SKSE::log::info("PetitionWatch: slot {} pointed at a request this save no longer has: cleared", s);
							Unpoint(s, false);
						}
					}
				}
				for (auto it = g_petitions.begin(); it != g_petitions.end();) {
					auto& p = *it;
					auto* q = RE::TESForm::LookupByID<RE::TESQuest>(p.quest);
					bool  drop = !q;
					if (q && p.state == State::kPosted) {
						// taken up without the Guild, or the person gone: it comes down (an old one is rotated out by Supply)
						drop = Begun(q) || !Alive(p.npc);
					} else if (q && p.state == State::kTaken) {
						if (Begun(q)) {
							Unpoint(p.slot, true);
							p.slot = -1;
							p.state = State::kBegun;
							p.lastStage = q->GetCurrentStageID();
							p.rank = PlaceRank();
							p.objectivesDone = ObjectivesDone(q).value_or(false);
							changed = true;
						} else if (!Alive(p.npc)) {
							Unpoint(p.slot, false);
							p.slot = -1;
							said.push_back(Loc::F("$AG_Petition_Lost", "{} can no longer be helped. The Guild has struck the request.", p.who));
							drop = true;
						}
					} else if (q) {
						if (const int stage = q->GetCurrentStageID(); stage != p.lastStage) {
							p.lastStage = stage;
							p.rank = std::max(p.rank, PlaceRank());
						}
						// done: marked completed, or stopped with every objective it showed completed (as they stand, or as
						// they stood at the last beat if the stop cleared them). Stopped any other way (failed, abandoned): no report.
						const bool stopped = !q->IsCompleted() && q->IsStopped();
						const auto ended = ObjectivesDone(q);
						if (q->IsCompleted() || (stopped && ended.value_or(p.objectivesDone))) {
							done.push_back({ std::max(0, std::max(p.rank, PlaceRank())), p.title });
							drop = true;
						} else if (stopped) {
							SKSE::log::info("PetitionWatch: {} ({}) stopped without its objectives completed: no report", p.id, p.who);
							drop = true;
						} else {
							p.objectivesDone = ended.value_or(false);
						}
					}
					if (drop) {
						if (p.state == State::kTaken) Unpoint(p.slot, false);
						it = g_petitions.erase(it);
						changed = true;
					} else {
						++it;
					}
				}
			}
			for (auto& d : done) {
				PrismaToast::Show(Loc::T("$AG_Toast_Petition", "REQUEST COMPLETE"), Loc::T("$AG_Toast_MissiveSub", "Submit your report at any guild counter"), {},
					PrismaToast::Priority::kImportant, PrismaToast::Cue::kComplete);
				Guild::OnPetitionCompleted(d.rank, d.title);
				SKSE::log::info("PetitionWatch: request seen through (rank {}): {}", d.rank, d.title);
			}
			for (auto& s : said) Hud(s);
			if (changed && Counter::IsOpen()) Counter::Refresh();
		}

		struct Lead
		{
			RE::FormID  npc{ 0 }, quest{ 0 };
			std::string who, place;
			nlohmann::json context;  // what the prompt reads
		};

		// The model's answer, on the game thread.
		void OnWritten(std::uint64_t a_epoch, std::uint64_t a_write, const std::string& a_city, Lead a_lead, std::string a_response, bool a_ok)
		{
			bool posted = false;
			{
				std::lock_guard l(g_lock);
				if (a_write == g_writeId) g_writing = false;  // a late answer, given up on, does not end a newer wait
				if (a_epoch != g_epoch) return;  // another save since
				auto& hold = g_holds[a_city];
				const auto notice = a_ok ? PetitionText::Parse(a_response) : PetitionText::Notice{};
				if (!a_ok || notice.verdict == PetitionText::Verdict::kUnreadable) {
					SKSE::log::warn("PetitionWatch: no usable notice for {:08X} ({}): {}", a_lead.quest, a_lead.who, a_ok ? "the answer could not be read" : a_response);
					hold.nextTry = Clock::now() + kBackOff;
					return;
				}
				if (notice.verdict == PetitionText::Verdict::kNo) {
					g_declined.insert(a_lead.quest);
					SKSE::log::debug("PetitionWatch: {:08X} ({}) is no request for help", a_lead.quest, a_lead.who);
					return;
				}
				auto* q = RE::TESForm::LookupByID<RE::TESQuest>(a_lead.quest);
				const bool have = std::any_of(g_petitions.begin(), g_petitions.end(), [&](const Petition& p) { return p.quest == a_lead.quest; });
				if (!q || have || Begun(q) || !Alive(a_lead.npc)) return;
				// a full board: the new request takes the place of the one that has been up longest, if that one is old enough
				const auto isPosted = [&](const Petition& p) { return p.city == a_city && p.state == State::kPosted; };
				if (std::count_if(g_petitions.begin(), g_petitions.end(), isPosted) >= kPerHold) {
					auto oldest = g_petitions.end();
					for (auto it = g_petitions.begin(); it != g_petitions.end(); ++it)
						if (isPosted(*it) && (oldest == g_petitions.end() || it->postedDay < oldest->postedDay)) oldest = it;
					if (oldest == g_petitions.end() || Today() - oldest->postedDay < kRotateDays) return;
					SKSE::log::info("PetitionWatch: {} ({}) comes down for a new request", oldest->id, oldest->who);
					g_shown.insert(oldest->quest);
					g_petitions.erase(oldest);
				}
				Petition p;
				p.id = IdOf(a_lead.quest);
				p.npc = a_lead.npc;
				p.quest = a_lead.quest;
				p.city = a_city;
				p.who = a_lead.who;
				p.place = a_lead.place;
				p.title = notice.title.empty() ? Loc::F("$AG_Petition_Title", "A request from {}", a_lead.who) : notice.title;
				p.text = notice.text;
				p.postedDay = Today();
				SKSE::log::info("PetitionWatch: posted {} for {} ({}): {}", p.id, a_city, p.who, p.title);
				g_petitions.push_back(std::move(p));
				posted = true;
			}
			if (posted && Counter::IsOpen()) Counter::Refresh();
		}

		// g_lock held. Ask the model about one lead. False when the call could not be made.
		bool Write(const std::string& a_city, Lead a_lead)
		{
			// the one lead asked about: SkyrimNet registers whoever it is asked the UUID of, so only this one
			a_lead.context["npcUUID"] = PublicFormIDToUUID ? PublicFormIDToUUID(a_lead.npc) : 0ull;
			const auto context = GameText::Dump(a_lead.context);
			const auto epoch = g_epoch;
			const auto write = ++g_writeId;
			g_writing = true;
			g_writeSince = Clock::now();
			const bool queued = PublicSendCustomPromptToLLM(kPrompt, "", context.c_str(),
				[epoch, write, a_city, lead = std::move(a_lead)](const char* a_response, int a_success) {
					// a SkyrimNet worker: only copy and hand over
					SKSE::GetTaskInterface()->AddTask([epoch, write, a_city, lead, response = std::string(a_response ? a_response : ""), ok = a_success == 1] {
						OnWritten(epoch, write, a_city, lead, response, ok);
					});
				});
			if (!queued) g_writing = false;
			return queued;
		}

		// g_lock held. SkyrimNet read a hold (a_ok), or refused to. Refused for kUnavailableAfter, the tab goes.
		void Readable(bool a_ok)
		{
			if (a_ok) {
				g_unreadableSince.reset();
				if (g_unavailable) SKSE::log::info("PetitionWatch: SkyrimNet reads the holds again: townsfolk requests are back");
				g_unavailable = false;
				return;
			}
			const auto now = Clock::now();
			if (!g_unreadableSince) g_unreadableSince = now;
			if (!g_unavailable && now - *g_unreadableSince >= kUnavailableAfter) {
				g_unavailable = true;
				SKSE::log::warn("PetitionWatch: SkyrimNet has read no hold for {} minutes (are its Dialogue Actions off?): the Townsfolk Requests tab is hidden until it does",
					std::chrono::duration_cast<std::chrono::minutes>(kUnavailableAfter).count());
			}
		}

		// One person offering one quest. SkyrimNet lists one lead per quest; others who offer it are under "alsoFrom".
		std::uint64_t LeadKey(RE::FormID a_quest, RE::FormID a_npc) { return (static_cast<std::uint64_t>(a_quest) << 32) | a_npc; }

		// Who offers what in an answer of PublicGetQuestLeads that is "ready".
		std::unordered_set<std::uint64_t> Offered(const nlohmann::json& a_answer)
		{
			std::unordered_set<std::uint64_t> out;
			for (auto& j : a_answer.value("leads", nlohmann::json::array())) {
				if (!j.is_object()) continue;
				const auto quest = j.value("questFormId", 0u);
				out.insert(LeadKey(quest, j.value("npcFormId", 0u)));
				for (auto& o : j.value("alsoFrom", nlohmann::json::array()))
					if (o.is_object()) out.insert(LeadKey(quest, o.value("npcFormId", 0u)));
			}
			return out;
		}

		// g_lock held. A fresh read of a hold against what is posted and taken there: a lead is as of its read, and the
		// person's line can stop being offered (another mod's condition, timer or roll) while the Guild still points at
		// them. Posted, it comes down at the first read without it. Taken, the pointer is cleared and the player told at
		// the kStrikeAfter-th read in a row without it (a person in a scene or a fight may miss one). HUD lines out.
		std::vector<std::string> Recheck(const std::string& a_city, const std::unordered_set<std::uint64_t>& a_offered, bool& a_changed)
		{
			std::vector<std::string> said;
			for (auto it = g_petitions.begin(); it != g_petitions.end();) {
				auto& p = *it;
				bool  drop = false;
				if (p.city == a_city && p.state != State::kBegun) {
					if (a_offered.contains(LeadKey(p.quest, p.npc))) {
						p.misses = 0;
					} else if (p.state == State::kPosted) {
						SKSE::log::info("PetitionWatch: {} ({}) is no longer offered: taken down", p.id, p.who);
						drop = true;
					} else if (++p.misses >= kStrikeAfter) {
						SKSE::log::info("PetitionWatch: {} ({}) not offered in {} reads of the hold: struck", p.id, p.who, p.misses);
						Unpoint(p.slot, false);
						said.push_back(Loc::F("$AG_Petition_Withdrawn", "{} has cancelled the request they posted with the Guild.", p.who));
						drop = true;
					}
				}
				if (drop) {
					it = g_petitions.erase(it);
					a_changed = true;
				} else {
					++it;
				}
			}
			return said;
		}

		enum class Turn { kIdle, kReading, kWriting };

		// One hold's turn: a place free on its board, a request up long enough to give its place to another, or a request
		// taken there whose person is due to be checked on. kIdle when the hold wants nothing now, kReading while SkyrimNet
		// reads it, kWriting when a notice was asked for. Game thread.
		Turn SupplyHold(const std::string& a_city, RE::FormID a_hold)
		{
			const auto  now = Clock::now();
			const float today = Today();
			std::unordered_set<RE::FormID> skip;
			bool post = true;  // the board wants a notice: the leads are read for one
			{
				std::lock_guard l(g_lock);
				auto& hold = g_holds[a_city];
				if (now < hold.nextTry) return hold.reading ? Turn::kReading : Turn::kIdle;
				int  posted = 0;
				bool stale = false;     // one has been up long enough to give its place to another
				bool watching = false;  // a request taken here: its person is checked on, the board full or not
				for (auto& p : g_petitions) {
					skip.insert(p.quest);
					if (p.city != a_city) continue;
					watching = watching || p.state == State::kTaken;
					if (p.state != State::kPosted) continue;
					++posted;
					stale = stale || today - p.postedDay >= kRotateDays;
				}
				if (today - hold.askDay >= 1.0f) {
					hold.askDay = today;
					hold.asks = 0;
				}
				post = !((posted >= kPerHold && !stale) || hold.asks >= kAsksPerDay);
				const bool due = today - hold.scanDay >= (watching ? kWatchDays : kScanDays);
				if (!post && !hold.reading && !(watching && due)) {
					hold.nextTry = now + kBackOff;
					return Turn::kIdle;
				}
				skip.insert(g_declined.begin(), g_declined.end());
				hold.nextTry = now + kPoll;  // whatever happens below, not before the next poll
				if (due) {
					// SkyrimNet reads the hold in the background, wherever the player is
					hold.reading = PublicRefreshQuestLeads(a_hold);
					if (hold.reading) {
						hold.scanDay = today;
						hold.fresh = true;
						return Turn::kReading;
					}
					// its quest dialogue is not ready yet, or its Dialogue Actions are off
					Readable(false);
					hold.nextTry = now + (g_unavailable ? kBackOff : kRetry);
					return Turn::kIdle;
				}
			}

			const auto answer = nlohmann::json::parse(PublicGetQuestLeads(a_hold, 0), nullptr, false);
			const auto state = answer.is_object() ? answer.value("state", "") : std::string();
			if (state == "scanning") return Turn::kReading;  // asked again at the next poll
			std::vector<Lead> leads;
			if (state == "ready") {
				// the first answer of a read this hold asked for: what is posted and taken here is checked against it, once
				std::vector<std::string> said;
				bool                     changed = false;
				{
					std::lock_guard l(g_lock);
					if (auto& hold = g_holds[a_city]; hold.fresh) {
						hold.fresh = false;
						said = Recheck(a_city, Offered(answer), changed);
					}
				}
				for (auto& s : said) Hud(s);
				if (changed && Counter::IsOpen()) Counter::Refresh();
			}
			if (state == "ready" && post) {
				for (auto& j : answer.value("leads", nlohmann::json::array())) {
					Lead lead;
					lead.npc = j.value("npcFormId", 0u);
					lead.quest = j.value("questFormId", 0u);
					auto* q = RE::TESForm::LookupByID<RE::TESQuest>(lead.quest);
					if (!q || skip.contains(lead.quest) || Begun(q) || !Alive(lead.npc)) continue;
					// the Guild's own work and the Jarls' bounties are on their own tabs
					if (BountyWatch::Owns(std::format("{:08X}", lead.quest))) continue;
					if (const auto* file = q->GetFile(0); file && std::string_view(file->GetFilename()).starts_with("AdventurersGuild")) continue;
					lead.who = j.value("npcName", "");
					lead.place = j.value("locationName", "");
					if (lead.who.empty()) continue;
					lead.context = {
						{ "npcName", lead.who },
						{ "place", lead.place },
						{ "questName", j.value("questName", "") },
						{ "playerLine", j.value("line", "") },
						{ "menuLine", j.value("via", "") },
						{ "pitch", j.value("pitch", nlohmann::json::array()) },
						{ "reply", j.value("reply", nlohmann::json::array()) },
					};
					leads.push_back(std::move(lead));
				}
			}

			std::lock_guard l(g_lock);
			auto& hold = g_holds[a_city];
			hold.reading = false;
			if (state != "ready") {
				// the read did not run (a load, a game that did not answer): asked for again
				Readable(false);
				hold.scanDay = -100.0f;
				hold.nextTry = Clock::now() + (g_unavailable ? kBackOff : kRetry);
				return Turn::kIdle;
			}
			Readable(true);
			if (!post) {
				hold.nextTry = Clock::now() + kBackOff;  // read to check on a taken request only
				return Turn::kIdle;
			}
			if (g_writing) return Turn::kWriting;
			if (leads.empty()) {
				hold.nextTry = Clock::now() + kBackOff;  // nobody in this hold has work the Guild has not seen
				return Turn::kIdle;
			}
			// those not yet rotated off the board go first; when every one has had its turn, the round starts again
			if (std::any_of(leads.begin(), leads.end(), [](const Lead& a) { return !g_shown.contains(a.quest); }))
				std::erase_if(leads, [](const Lead& a) { return g_shown.contains(a.quest); });
			else
				for (auto& a : leads) g_shown.erase(a.quest);
			static std::mt19937 rng{ std::random_device{}() };
			auto pick = leads[std::uniform_int_distribution<std::size_t>(0, leads.size() - 1)(rng)];
			++hold.asks;
			if (!Write(a_city, std::move(pick))) {
				hold.nextTry = Clock::now() + kBackOff;
				return Turn::kIdle;
			}
			return Turn::kWriting;
		}

		// Keep the boards supplied. The hold the player is in comes first. With the Guild Hall, whose counter lists every
		// hold's requests, the other holds follow: one is read at a time, and they take turns at a notice, so the hall's
		// list fills evenly. Game thread.
		void Supply()
		{
			if (!Guild::Registered() || Guild::Dormant()) return;
			{
				std::lock_guard l(g_lock);
				if (g_writing && Clock::now() - g_writeSince >= kWriteTimeout) {
					SKSE::log::warn("PetitionWatch: no answer to notice {} after {} minutes: given up", g_writeId,
						std::chrono::duration_cast<std::chrono::minutes>(kWriteTimeout).count());
					g_writing = false;
				}
				if (g_writing) return;  // one notice at a time
			}
			const auto& holds = Dungeons::CounterHolds();
			const auto  here = Dungeons::CityHere();
			for (auto& [city, id] : holds)
				if (city == here && SupplyHold(city, id) != Turn::kIdle) return;
			if (!GuildHall::Loaded() || holds.empty()) return;
			static std::size_t next = 0;
			for (std::size_t i = 0; i < holds.size(); ++i) {
				const auto at = (next + i) % holds.size();
				if (holds[at].first == here) continue;
				const auto turn = SupplyHold(holds[at].first, holds[at].second);
				if (turn == Turn::kIdle) continue;
				next = turn == Turn::kWriting ? at + 1 : at;  // a hold being read keeps its turn; after a notice the next has it
				return;
			}
		}

		const Petition* Find(const std::string& a_id)
		{
			for (auto& p : g_petitions)
				if (p.id == a_id) return &p;
			return nullptr;
		}
	}

	void Register()
	{
		// the pointer quest even without SkyrimNet: requests taken in a game that had it are still followed, reported
		// and, on Prepare to Uninstall, cleared
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_quest = dh ? dh->LookupForm<RE::TESQuest>(kQuestId, kPlugin) : nullptr;
		if (!g_quest) {
			SKSE::log::error("PetitionWatch: AG_PetitionQuest (0xCDF) is missing - is AdventurersGuild.esp from this version?");
			return;
		}
		if (!GetModuleHandleW(L"SkyrimNet.dll")) return;
		FindFunctions();
		g_api = PublicGetQuestLeads && PublicRefreshQuestLeads && PublicSendCustomPromptToLLM;
		SKSE::log::info("PetitionWatch: SkyrimNet plugin API v{}: townsfolk requests {}", PublicGetVersion ? PublicGetVersion() : 0,
			g_api ? "on" : "off (quest leads need v19)");
	}

	bool On() { return g_api && g_quest; }

	bool Active()
	{
		if (!g_api || !g_quest) return false;
		std::lock_guard l(g_lock);
		return !g_unavailable || std::any_of(g_petitions.begin(), g_petitions.end(), [](const Petition& p) { return p.state == State::kPosted; });
	}

	void Tick()
	{
		if (!g_quest || !RE::PlayerCharacter::GetSingleton()) return;
		Follow();  // what was taken is followed with or without SkyrimNet
		if (g_api) Supply();
	}

	nlohmann::json Save()
	{
		std::lock_guard l(g_lock);
		auto            posted = nlohmann::json::array();
		for (auto& p : g_petitions) {
			posted.push_back({ { "npc", Adventurers::StableKey(RE::TESForm::LookupByID(p.npc)) }, { "quest", Adventurers::StableKey(RE::TESForm::LookupByID(p.quest)) },
				{ "city", p.city }, { "who", p.who }, { "place", p.place }, { "title", p.title }, { "text", p.text }, { "day", p.postedDay },
				{ "state", static_cast<int>(p.state) }, { "slot", p.slot }, { "rank", p.rank }, { "stage", p.lastStage }, { "done", p.objectivesDone } });
		}
		auto declined = nlohmann::json::array();
		for (auto id : g_declined)
			if (auto* f = RE::TESForm::LookupByID(id)) declined.push_back(Adventurers::StableKey(f));
		auto shown = nlohmann::json::array();
		for (auto id : g_shown)
			if (auto* f = RE::TESForm::LookupByID(id)) shown.push_back(Adventurers::StableKey(f));
		return { { "posted", std::move(posted) }, { "declined", std::move(declined) }, { "shown", std::move(shown) } };
	}

	void Load(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_lock);
		++g_epoch;
		g_writing = false;
		g_unreadableSince.reset();
		g_sweep = true;
		g_petitions.clear();
		g_declined.clear();
		g_shown.clear();
		g_holds.clear();
		if (!a_j.is_object()) return;
		for (auto& j : a_j.value("posted", nlohmann::json::array())) {
			auto* npc = Adventurers::FormOfKey(j.value("npc", ""));
			auto* quest = Adventurers::FormOfKey(j.value("quest", ""));
			if (!npc || !quest || !quest->As<RE::TESQuest>()) continue;  // its mod is gone
			Petition p;
			p.npc = npc->GetFormID();
			p.quest = quest->GetFormID();
			p.id = IdOf(p.quest);
			p.city = j.value("city", "");
			p.who = j.value("who", "");
			p.place = j.value("place", "");
			p.title = j.value("title", "");
			p.text = j.value("text", "");
			p.postedDay = j.value("day", 0.0f);
			p.state = static_cast<State>(std::clamp(j.value("state", 0), 0, 2));
			p.slot = std::clamp(j.value("slot", -1), -1, kSlots - 1);
			p.rank = j.value("rank", -1);
			p.lastStage = j.value("stage", -1);
			p.objectivesDone = j.value("done", false);
			if (p.state == State::kTaken) Label(p);
			g_petitions.push_back(std::move(p));
		}
		for (auto& j : a_j.value("declined", nlohmann::json::array()))
			if (auto* f = Adventurers::FormOfKey(j.get<std::string>())) g_declined.insert(f->GetFormID());
		for (auto& j : a_j.value("shown", nlohmann::json::array()))
			if (auto* f = Adventurers::FormOfKey(j.get<std::string>())) g_shown.insert(f->GetFormID());
	}

	void Revert()
	{
		std::lock_guard l(g_lock);
		++g_epoch;
		g_writing = false;
		g_unreadableSince.reset();
		g_sweep = true;
		g_petitions.clear();
		g_declined.clear();
		g_shown.clear();
		g_holds.clear();
	}

	void PrepareUninstall()
	{
		if (!g_quest) return;
		Revert();
		Papyrus("StopPetitions", RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(g_quest)));
	}

	nlohmann::json Postings(const std::string& a_city)
	{
		auto out = nlohmann::json::array();
		if (!g_api || !g_quest) return out;
		std::lock_guard l(g_lock);
		for (auto& p : g_petitions) {
			if (p.state != State::kPosted || (!a_city.empty() && p.city != a_city)) continue;
			nlohmann::json row{ { "id", p.id }, { "title", p.title }, { "who", p.who }, { "place", p.place }, { "city", p.city } };
			GuildHall::NameHold(row);  // its hold, for the hall's list of every hold
			out.push_back(std::move(row));
		}
		return out;
	}

	int InProgress()
	{
		std::lock_guard l(g_lock);
		return static_cast<int>(std::count_if(g_petitions.begin(), g_petitions.end(), [](const Petition& p) { return p.state != State::kPosted; }));
	}

	bool Owns(const std::string& a_id) { return a_id.starts_with("pet-"); }

	nlohmann::json Details(const std::string& a_id)
	{
		nlohmann::json  out{ { "id", a_id }, { "kind", "petition" } };
		std::lock_guard l(g_lock);
		const auto*     p = Find(a_id);
		if (!p) return out;
		out["title"] = p->title;
		out["who"] = p->who;
		out["place"] = p->place;
		out["posted"] = p->state == State::kPosted;
		out["text"] = p->text;
		return out;
	}

	std::string Accept(const std::string& a_id)
	{
		std::string title;
		{
			std::lock_guard l(g_lock);
			auto it = std::find_if(g_petitions.begin(), g_petitions.end(), [&](const Petition& p) { return p.id == a_id; });
			if (!g_api || !g_quest || it == g_petitions.end() || it->state != State::kPosted) return Loc::T("$AG_Petition_Gone", "That request is no longer posted.");
			auto* q = RE::TESForm::LookupByID<RE::TESQuest>(it->quest);
			if (!q || Begun(q) || !Alive(it->npc)) {
				g_petitions.erase(it);
				return Loc::T("$AG_Petition_Gone", "That request is no longer posted.");
			}
			const int slot = FreeSlot();
			if (slot < 0) return Loc::F("$AG_Petition_Full", "You already carry {} requests. See one through first.", kSlots);
			it->slot = slot;
			it->state = State::kTaken;
			it->misses = 0;
			Point(*it);
			// the hold is read again soon, so a request whose person stopped offering the work since its notice was
			// written is caught early (Recheck)
			if (auto& hold = g_holds[it->city]; !hold.reading) {
				hold.scanDay = -100.0f;
				hold.nextTry = {};
			}
			title = it->title;
			SKSE::log::info("PetitionWatch: took {} ({}) from the counter, slot {}", it->id, it->who, slot);
		}
		return Loc::F("$AG_Petition_Taken", "Request taken: {}", title);
	}
}
