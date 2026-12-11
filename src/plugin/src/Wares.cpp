// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Wares.h"

#include "Guild.h"
#include "Loc.h"
#include "RankCore.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <map>
#include <mutex>
#include <numeric>
#include <random>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace AG::Wares
{
	namespace
	{
		constexpr std::string_view kPlugin = "AdventurersGuild.esp";
		constexpr RE::FormID       kCurseAbility = 0xFE0;  // + index in wares.json "curses"
		constexpr RE::FormID       kCurseNote = 0xFF0;     // + 2 * index (weapon), + 1 for the worn one

		struct Kind
		{
			std::string       id;
			RE::TESLevItem*   list{ nullptr };  // a leveled list rolled at the player's level (jewelry) ...
			std::string       pool;             // ... or the gear pool's "weapon" / "armor"
			int               weight{ 0 };
		};

		// The gear pool (2.0, wares.json "gear"): materials by keyword, each at a level on the scale where rank S starts at 60
		enum Cat { kWeapon, kHeavy, kLight, kCats };
		struct Material
		{
			std::string   name;
			RE::BGSKeyword* keyword{ nullptr };
			float         level{ 1.0f };
		};
		// what a weapon is used with: its skill, and so its type's weight
		enum WClass { kOneHanded, kTwoHanded, kRanged, kWClasses };
		struct Gear
		{
			RE::TESBoundObject* item{ nullptr };
			Cat                 cat{ kWeapon };
			int                 material{ -1 };  // index in g_materials[cat]
			std::string         slot;            // body, head, hands, feet, shield; weapon, bow
			WClass              wclass{ kOneHanded };
			std::int32_t        value{ 0 };
		};
		struct GearRules
		{
			float spread{ 0.2f }, above{ 0.35f }, floor{ 0.01f }, valueFloor{ 0.25f }, skillWeight{ 1.0f };
		};

		// one effect of a base enchantment, with the range vanilla's tiers of it span
		struct FamilyFx
		{
			RE::EffectSetting* fx{ nullptr };
			std::uint32_t      area{ 0 };
			float              magMin{ 0.0f }, magMax{ 0.0f };
			std::uint32_t      durMin{ 0 }, durMax{ 0 };
			float              costAtMax{ 0.0f };  // the strongest tier's cost, scaled for what we make
			bool               seen{ false };
			bool               measured{ false };  // found on a tier, not only on the base
		};

		struct Family
		{
			RE::EnchantmentItem*  base{ nullptr };
			bool                  weapon{ false };
			RE::BGSListForm*      worn{ nullptr };  // the slots it fits (armor); nullptr = any
			std::vector<FamilyFx> fx;
			int                   tiers{ 0 };
		};

		struct Tier
		{
			std::string id, name;
			int         rank{ -1 };
			float       strength{ 0.0f }, multiplier{ 1.0f };
			int         effects{ 1 };
			bool        curse{ false };
			int         charge{ 0 };
			int         merit{ 0 }, reputation{ 0 }, gold{ 0 };
			RE::FormID  revealSound{ 0 };  // the moment the card rises
			std::map<RE::FormID, float> held;  // effects with a multiplier of their own (effectMultipliers): what one item would break
			bool        hero{ false };  // offered to Hero of the Guild only
		};

		struct Curse
		{
			std::string        id, name;
			RE::EffectSetting* fx{ nullptr };
			float              magnitude{ 0.0f };
			RE::SpellItem*     ability{ nullptr };
			RE::EffectSetting* noteWeapon{ nullptr };  // nothing but the curse's description, for a weapon's enchantment
			RE::EffectSetting* noteWorn{ nullptr };    // ... and for a worn one whose vanilla effect has no text
		};

		std::mutex                           g_lock;
		std::vector<Kind>                    g_kinds;
		std::vector<Family>                  g_families;
		std::vector<Tier>                    g_tiers;
		std::vector<Curse>                   g_curses;
		std::map<RE::FormID, int>            g_cursedWeapons;  // the created enchantment of a cursed weapon -> its curse
		std::mt19937                         g_rng{ std::random_device{}() };
		float                                g_resistCap{ 100.0f };
		RE::FormID                           g_rattleSound{ 0 }, g_unlockSound{ 0 }, g_openSound{ 0 }, g_drumSound{ 0 };
		std::vector<Material>                g_materials[kCats];
		GearRules                            g_rules;
		std::vector<Gear>                    g_pool;
		bool                                 g_poolBuilt{ false };
		// (2026-11-21: opening every candidate's meshes when the pool was built, thousands of them on a large load order,
		// held the game 4-5 s on the first box of a session) a piece's meshes are checked when it is rolled, once each
		std::unordered_map<std::string, bool> g_meshThere;   // mesh path -> in the game's file system
		std::unordered_map<RE::FormID, bool>  g_gearMeshes;  // gear piece -> all its meshes there
		std::map<std::string, std::vector<RE::EnchantmentItem*>> g_slots;  // slot -> the base enchantments it may carry
		std::vector<RE::EnchantmentItem*>    g_utility;
		float                                g_utilityWeight{ 0.25f };


		// the tier names a translator sees: literal keys, so tools/make_translations.py finds them
		std::string TierName(const Tier& a_t)
		{
			if (a_t.id == "guild") return Loc::T("$AG_WareTier_guild", "Guild");
			if (a_t.id == "blessed") return Loc::T("$AG_WareTier_blessed", "Blessed");
			if (a_t.id == "cursed") return Loc::T("$AG_WareTier_cursed", "Cursed");
			if (a_t.id == "heroic") return Loc::T("$AG_WareTier_heroic", "Heroic");
			return a_t.name;
		}
		std::string TierDesc(const Tier& a_t)
		{
			if (a_t.id == "guild") return Loc::T("$AG_WareDesc_guild", "A strongbox from the Guild's vaults: a piece of gear for your level, with a modest enchantment.");
			if (a_t.id == "blessed") return Loc::T("$AG_WareDesc_blessed", "A strongbox from the Guild's vaults: a piece of gear for your level, with a strong enchantment.");
			if (a_t.id == "cursed") return Loc::T("$AG_WareDesc_cursed", "A sealed tomb chest: an enchantment stronger than any you will find, and a curse that comes with it.");
			if (a_t.id == "heroic") return Loc::T("$AG_WareDesc_heroic", "A great chest from the Guild's vaults: a piece of gear for your level, with two strong enchantments.");
			return {};
		}

		bool IsResist(RE::ActorValue a_av)
		{
			using AV = RE::ActorValue;
			return a_av == AV::kResistFire || a_av == AV::kResistFrost || a_av == AV::kResistShock || a_av == AV::kResistMagic || a_av == AV::kPoisonResist ||
			       a_av == AV::kResistDisease;
		}

		// the stat an effect works on, with a regeneration rate and its multiplier counted as one (vanilla's Fortify
		// Healing Rate and the Necromancer Amulet's slower healing may name either)
		RE::ActorValue Stat(const RE::EffectSetting* a_fx)
		{
			using AV = RE::ActorValue;
			switch (const auto av = a_fx ? a_fx->data.primaryAV : AV::kNone) {
			case AV::kHealRateMult: return AV::kHealRate;
			case AV::kStaminaRateMult: return AV::kStaminaRate;
			case AV::kMagickaRateMult: return AV::kMagickaRate;
			default: return av;
			}
		}

		// a curse that works on the stat a boon raises would cancel it (Resist Fire and a weakness to fire)
		bool Cancels(const Curse& a_c, const Family& a_f)
		{
			const auto stat = Stat(a_c.fx);
			return stat != RE::ActorValue::kNone && std::ranges::any_of(a_f.fx, [&](auto& r) { return Stat(r.fx) == stat; });
		}

		// an effect's line on the item card: its own description with the numbers filled in, as the game shows it
		std::string Text(const RE::Effect& a_e)
		{
			std::string s = a_e.baseEffect ? std::string(a_e.baseEffect->magicItemDescription.c_str()) : std::string();
			const auto  put = [&](std::string_view a_tag, const std::string& a_v) {
				for (auto at = s.find(a_tag); at != std::string::npos; at = s.find(a_tag, at + a_v.size())) s.replace(at, a_tag.size(), a_v);
			};
			put("<mag>", std::format("{:.0f}", a_e.effectItem.magnitude));
			put("<dur>", std::to_string(a_e.effectItem.duration));
			return s;
		}

		template <class T = RE::TESForm>
		T* Resolve(const std::string& a_key)
		{
			const auto bar = a_key.find('|');
			if (bar == std::string::npos) return nullptr;
			auto*      dh = RE::TESDataHandler::GetSingleton();
			const auto id = static_cast<RE::FormID>(std::stoul(a_key.substr(bar + 1), nullptr, 16));
			auto*      form = dh ? dh->LookupForm(id, a_key.substr(0, bar)) : nullptr;
			return form ? form->As<T>() : nullptr;
		}

		RE::FormID SoundId(const std::string& a_key)
		{
			auto* f = a_key.empty() ? nullptr : Resolve<RE::BGSSoundDescriptorForm>(a_key);
			if (!a_key.empty() && !f) SKSE::log::warn("Wares: no sound record {}", a_key);
			return f ? f->GetFormID() : 0;
		}

		std::string Name(const RE::TESForm* a_form)
		{
			const char* n = a_form ? a_form->GetName() : nullptr;
			return n && *n ? n : "?";
		}

		void AddFamily(const std::string& a_key, bool a_weapon)
		{
			auto* base = Resolve<RE::EnchantmentItem>(a_key);
			if (!base) {
				SKSE::log::warn("Wares: no base enchantment {}", a_key);
				return;
			}
			Family f{ base, a_weapon, base->data.wornRestrictions };
			for (auto* e : base->effects) {
				if (!e || !e->baseEffect) continue;
				// conditions belong to the record that owns them: one shared with a made enchantment would be freed twice
				if (e->conditions.head) {
					SKSE::log::info("Wares: {} skipped (its effects carry conditions)", a_key);
					return;
				}
				f.fx.push_back({ e->baseEffect, e->effectItem.area });
			}
			if (!f.fx.empty()) g_families.push_back(std::move(f));
		}

		// the masters a vanilla tier comes from. An enchantment overhaul adds tiers of its own under vanilla's bases (seen:
		// Resist Magic up to 250, Carry Weight 200), and those would stretch "the strongest vanilla tier" far past vanilla;
		// a vanilla record keeps the values the load order gives it, so an overhaul's rebalance of vanilla still counts
		bool FromVanilla(const RE::TESForm* a_form)
		{
			const auto* file = a_form ? a_form->GetFile(0) : nullptr;
			if (!file) return false;
			const auto name = file->GetFilename();
			for (const auto v : { "Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm" }) {
				if (_stricmp(std::string(name).c_str(), v) == 0) return true;
			}
			return false;
		}

		// every vanilla tier of each base enchantment (EnchArmorFortifyHealth01..06 -> its base): the range a ware is placed in
		void MeasureTiers()
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!dh) return;
			for (auto* ench : dh->GetFormArray<RE::EnchantmentItem>()) {
				if (!ench || !ench->data.baseEnchantment || !FromVanilla(ench)) continue;
				for (auto& f : g_families) {
					if (f.base != ench->data.baseEnchantment) continue;
					++f.tiers;
					for (std::size_t i = 0; i < f.fx.size() && i < ench->effects.size(); ++i) {
						auto* e = ench->effects[i];
						if (!e || e->baseEffect != f.fx[i].fx) continue;
						auto&       r = f.fx[i];
						const float m = e->effectItem.magnitude;
						const auto  d = e->effectItem.duration;
						r.measured = true;
						if (!r.seen) {
							r.magMin = r.magMax = m;
							r.durMin = r.durMax = d;
							r.costAtMax = e->cost;
							r.seen = true;
						} else {
							r.magMin = std::min(r.magMin, m);
							r.durMin = std::min(r.durMin, d);
							r.durMax = std::max(r.durMax, d);
							if (m >= r.magMax) {
								r.magMax = m;
								r.costAtMax = e->cost;
							}
						}
					}
				}
			}
			// an effect no tier carries (an overhaul replaced it on the tiers: the robes' Magicka regeneration) is dropped, and
			// so is one with nothing to scale; a family no tier names keeps the base's own numbers, which are all there is
			for (auto& f : g_families) {
				if (f.tiers == 0) continue;
				std::erase_if(f.fx, [](const FamilyFx& r) { return !r.measured || (r.magMax <= 0.0f && r.durMax == 0); });
			}
			std::erase_if(g_families, [](const Family& f) { return f.fx.empty(); });
			for (auto& f : g_families) {
				for (std::size_t i = 0; i < f.fx.size(); ++i) {
					auto& r = f.fx[i];
					if (r.seen || i >= f.base->effects.size()) continue;
					auto* e = f.base->effects[i];
					r.magMin = r.magMax = e->effectItem.magnitude;
					r.durMin = r.durMax = e->effectItem.duration;
					r.costAtMax = e->cost;
					r.seen = true;
				}
			}
		}

		bool Fits(const Family& a_f, RE::TESBoundObject* a_item)
		{
			const bool weapon = a_item->Is(RE::FormType::Weapon);
			if (a_f.weapon != weapon) return false;
			if (weapon || !a_f.worn) return true;
			auto* kw = a_item->As<RE::BGSKeywordForm>();
			if (!kw) return false;
			for (auto* form : a_f.worn->forms) {
				if (auto* k = form ? form->As<RE::BGSKeyword>() : nullptr; k && kw->HasKeyword(k)) return true;
			}
			return false;
		}

		// a gear piece of this kind at the player's level, not enchanted already, with at least a_need families that fit it
		RE::TESBoundObject* RollItem(const Kind& a_kind, int a_need)
		{
			auto*         pc = RE::PlayerCharacter::GetSingleton();
			const auto    level = static_cast<std::uint16_t>(pc ? pc->GetLevel() : 1);
			for (int attempt = 0; attempt < 30; ++attempt) {
				RE::BSScrapArray<RE::CALCED_OBJECT> out;
				a_kind.list->CalculateCurrentFormList(level, 1, out, 0, true);
				if (out.empty()) continue;
				auto* form = out[std::uniform_int_distribution<std::size_t>(0, out.size() - 1)(g_rng)].form;
				auto* item = form ? form->As<RE::TESBoundObject>() : nullptr;
				if (!item || Name(item) == "?") continue;
				if (auto* w = item->As<RE::TESObjectWEAP>()) {
					if (w->formEnchanting || w->IsStaff() || w->IsBound()) continue;
				} else if (auto* a = item->As<RE::TESObjectARMO>()) {
					if (a->formEnchanting) continue;
				} else {
					continue;
				}
				const auto fit = std::ranges::count_if(g_families, [&](const Family& f) { return Fits(f, item); });
				if (fit >= a_need) return item;
			}
			return nullptr;
		}

		std::string Describe(const RE::Effect& a_e)
		{
			const auto name = Name(a_e.baseEffect);
			if (a_e.effectItem.magnitude > 0.0f && a_e.effectItem.duration > 0) return std::format("{} {:.0f} for {}s", name, a_e.effectItem.magnitude, a_e.effectItem.duration);
			if (a_e.effectItem.magnitude > 0.0f) return std::format("{} {:.0f}", name, a_e.effectItem.magnitude);
			if (a_e.effectItem.duration > 0) return std::format("{} for {}s", name, a_e.effectItem.duration);
			return name;
		}

		// ---- the gear pool (2.0) ----

		// the player's base skill, 0..100 (a skill uncapper's 100+ counts as 100)
		float SkillOf(RE::ActorValue a_av)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* avo = pc ? pc->AsActorValueOwner() : nullptr;
			return avo ? std::clamp(avo->GetBaseActorValue(a_av), 0.0f, 100.0f) : 15.0f;
		}

		// how much a skill leans a choice (gear.skillWeight k): 1 at skill 50, (1 + k) / (1 + k/2) at 100, 1 / (1 + k/2) at 0
		float Lean(RE::ActorValue a_av)
		{
			const float k = std::max(0.0f, g_rules.skillWeight);
			return (1.0f + k * SkillOf(a_av) / 100.0f) / (1.0f + k / 2.0f);
		}

		bool IsSkill(RE::ActorValue a_av) { return a_av >= RE::ActorValue::kOneHanded && a_av <= RE::ActorValue::kEnchanting; }

		// the slot an armor piece or jewel is worn in, as the enchantment sets name it; nullptr = none of them (a cloak)
		const char* SlotOf(const RE::TESObjectARMO* a_armor)
		{
			using S = RE::BGSBipedObjectForm::BipedObjectSlot;
			const auto m = a_armor->GetSlotMask();
			if (m.any(S::kShield)) return "shield";
			if (m.any(S::kBody)) return "body";
			if (m.any(S::kHead, S::kHair)) return "head";
			if (m.any(S::kHands)) return "hands";
			if (m.any(S::kFeet)) return "feet";
			if (m.any(S::kRing)) return "ring";
			if (m.any(S::kAmulet)) return "necklace";
			if (m.any(S::kCirclet)) return "circlet";
			return nullptr;
		}

		std::string SlotOf(const RE::TESBoundObject* a_item)
		{
			if (auto* w = a_item->As<RE::TESObjectWEAP>()) return w->IsBow() || w->IsCrossbow() ? "bow" : "weapon";
			auto* a = a_item->As<RE::TESObjectARMO>();
			const char* s = a ? SlotOf(a) : nullptr;
			return s ? s : "";
		}

		// the highest of the category's materials an item carries; -1 = none
		int MaterialOf(const RE::BGSKeywordForm* a_kw, Cat a_cat)
		{
			int best = -1;
			for (int i = 0; i < static_cast<int>(g_materials[a_cat].size()); ++i) {
				auto& m = g_materials[a_cat][i];
				if (m.keyword && a_kw->HasKeyword(m.keyword) && (best < 0 || m.level > g_materials[a_cat][best].level)) best = i;
			}
			return best;
		}

		// Built on the first box (keywords other mods distribute at load are in by then): what the Guild's vaults hold
		void BuildPool()
		{
			const auto t0 = std::chrono::steady_clock::now();
			g_poolBuilt = true;
			g_pool.clear();
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!dh) return;
			auto* forge = Resolve<RE::BGSKeyword>("Skyrim.esm|0x088105");     // CraftingSmithingForge
			auto* noEnchant = Resolve<RE::BGSKeyword>("Skyrim.esm|0x0C27BD");  // MagicDisallowEnchanting
			auto* artifact = Resolve<RE::BGSKeyword>("Skyrim.esm|0x0A8668");   // DaedricArtifact
			// ordinary gear: what the game hands out somewhere, or lets you forge (not a quest's one-off, a museum replica)
			std::unordered_set<RE::FormID> ordinary;
			for (auto* l : dh->GetFormArray<RE::TESLevItem>()) {
				if (!l) continue;
				for (auto& e : l->entries) {
					if (e.form) ordinary.insert(e.form->GetFormID());
				}
			}
			for (auto* c : dh->GetFormArray<RE::BGSConstructibleObject>()) {
				if (c && c->createdItem && forge && c->benchKeyword == forge) ordinary.insert(c->createdItem->GetFormID());
			}
			std::map<std::string, int> dropped;
			g_meshThere.clear();
			g_gearMeshes.clear();
			const auto checks = [&](RE::TESBoundObject* a_item, const RE::BGSKeywordForm* a_kw, const char* a_model) -> const char* {
				if (Name(a_item) == "?") return "no name";
				if (!a_model || !*a_model) return "no model";
				if (a_item->GetGoldValue() <= 0) return "no value";
				if ((noEnchant && a_kw->HasKeyword(noEnchant)) || (artifact && a_kw->HasKeyword(artifact))) return "unique";
				if (!ordinary.contains(a_item->GetFormID())) return "not handed out or forged";
				return nullptr;
			};
			for (auto* w : dh->GetFormArray<RE::TESObjectWEAP>()) {
				if (!w || w->formEnchanting || w->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable) || w->IsStaff() || w->IsBound() || w->IsHandToHandMelee() ||
					w->attackDamage == 0)
					continue;
				const int mat = MaterialOf(w, kWeapon);
				if (mat < 0) {
					++dropped["no material"];
					continue;
				}
				if (const char* why = checks(w, w, static_cast<RE::TESModel*>(w)->GetModel())) {
					++dropped[why];
					continue;
				}
				const WClass c = w->IsBow() || w->IsCrossbow() ? kRanged : w->IsTwoHandedSword() || w->IsTwoHandedAxe() ? kTwoHanded : kOneHanded;
				g_pool.push_back({ w, kWeapon, mat, c == kRanged ? "bow" : "weapon", c, w->GetGoldValue() });
			}
			for (auto* a : dh->GetFormArray<RE::TESObjectARMO>()) {
				if (!a || a->formEnchanting || (a->formFlags & RE::TESObjectARMO::RecordFlags::kNonPlayable) || a->armorRating == 0) continue;
				const Cat cat = a->IsHeavyArmor() ? kHeavy : a->IsLightArmor() ? kLight : kCats;  // the armor's own weight class
				const char* slot = SlotOf(a);
				if (cat == kCats || !slot || std::string_view(slot) == "ring" || std::string_view(slot) == "necklace" || std::string_view(slot) == "circlet") continue;
				const int mat = MaterialOf(a, cat);
				if (mat < 0) {
					++dropped["no material"];
					continue;
				}
				const char* model = a->worldModels[0].GetModel();
				if (!model || !*model) model = a->worldModels[1].GetModel();
				if (const char* why = checks(a, a, model)) {
					++dropped[why];
					continue;
				}
				g_pool.push_back({ a, cat, mat, slot, kOneHanded, a->GetGoldValue() });
			}
			// a piece worth far less than its kind (a Rusty Mace keyed Daedric): the median of its material and slot
			std::map<std::tuple<int, int, std::string>, std::vector<std::int32_t>> values;
			for (auto& g : g_pool) values[{ g.cat, g.material, g.slot }].push_back(g.value);
			for (auto& [k, v] : values) std::ranges::sort(v);
			const auto before = g_pool.size();
			std::erase_if(g_pool, [&](const Gear& g) {
				auto& v = values[{ g.cat, g.material, g.slot }];
				return static_cast<float>(g.value) < g_rules.valueFloor * static_cast<float>(v[v.size() / 2]);
			});
			dropped["worth too little"] += static_cast<int>(before - g_pool.size());
			int n[kCats]{};
			for (auto& g : g_pool) ++n[g.cat];
			std::string why;
			for (auto& [k, v] : dropped) why += std::format("{}{} {}", why.empty() ? "" : ", ", v, k);
			SKSE::log::info("Wares: gear pool of {} weapons, {} heavy and {} light armor pieces ({} ordinary items known), built in {} ms; left out: {}", n[kWeapon], n[kHeavy],
				n[kLight], ordinary.size(), std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(), why.empty() ? "none" : why);
		}

		// The material for one roll: every material the candidates have, weighed by the player's exact level against the
		// material's level (scaled by the save's level for rank S); nothing is locked, a miracle is always possible
		int PickMaterial(const std::vector<const Gear*>& a_cands, std::string& a_why)
		{
			std::vector<int> mats;
			for (auto* g : a_cands) {
				if (std::ranges::find(mats, g->material) == mats.end()) mats.push_back(g->material);
			}
			if (mats.empty()) return -1;
			const Cat   cat = a_cands.front()->cat;
			const float s = static_cast<float>(std::max(1, GetSLevel()));
			auto*       pc = RE::PlayerCharacter::GetSingleton();
			float       level = static_cast<float>(pc ? pc->GetLevel() : 1);
			float       top = 0.0f;
			for (int m : mats) top = std::max(top, g_materials[cat][m].level * s / 60.0f);
			level = std::min(level, top);  // past the best material there is, the best is the most likely
			const float spread = std::max(0.01f, g_rules.spread * s);
			std::vector<float> w;
			for (int m : mats) {
				const float d = (g_materials[cat][m].level * s / 60.0f - level) / spread;
				const float k = d > 0.0f ? d / std::max(0.01f, g_rules.above) : d;
				w.push_back(std::max(std::exp(-k * k / 2.0f), g_rules.floor));
			}
			const float sum = std::accumulate(w.begin(), w.end(), 0.0f);
			const int   pick = std::discrete_distribution<int>(w.begin(), w.end())(g_rng);
			const auto& mat = g_materials[cat][mats[pick]];
			a_why = std::format("{} (level {:.0f} at S {:.0f}; {:.1f}% at level {:.0f})", mat.name, mat.level * s / 60.0f, s, 100.0f * w[pick] / sum,
				static_cast<float>(pc ? pc->GetLevel() : 1));
			return mats[pick];
		}

		// a record can name a mesh nobody installed (Beyond Skyrim's BSAssets.esm holds the gear of provinces still to come):
		// such a piece is invisible in hand or on the body. Through the game's file system: loose or in a BSA
		bool MeshThere(const char* a_path)
		{
			if (!a_path || !*a_path) return false;
			std::string path = a_path;
			if (_strnicmp(path.c_str(), "meshes\\", 7) != 0 && _strnicmp(path.c_str(), "meshes/", 7) != 0) path = "meshes\\" + path;
			std::ranges::transform(path, path.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (auto it = g_meshThere.find(path); it != g_meshThere.end()) return it->second;
			RE::BSResourceNiBinaryStream stream{ path };
			return g_meshThere[path] = stream.good();
		}
		// in hand: the world model and the first-person one (a static) when the record has one; worn: the world model and
		// every model its armor addons name, at least one of them
		bool GearMeshesThere(const Gear& a_gear)
		{
			const auto id = a_gear.item->GetFormID();
			if (auto it = g_gearMeshes.find(id); it != g_gearMeshes.end()) return it->second;
			bool ok = false;
			if (auto* w = a_gear.item->As<RE::TESObjectWEAP>())
				ok = MeshThere(static_cast<RE::TESModel*>(w)->GetModel()) && (!w->firstPersonModelObject || MeshThere(w->firstPersonModelObject->GetModel()));
			else if (auto* a = a_gear.item->As<RE::TESObjectARMO>()) {
				const char* model = a->worldModels[0].GetModel();
				if (!model || !*model) model = a->worldModels[1].GetModel();
				ok = MeshThere(model);
				bool any = false;
				for (auto* addon : a->armorAddons) {
					if (!ok || !addon) continue;
					for (auto& m : addon->bipedModels) {
						const char* path = m.GetModel();
						if (!path || !*path) continue;
						if (!MeshThere(path)) ok = false;
						any = true;
					}
				}
				ok = ok && any;
			}
			if (!ok) SKSE::log::info("Wares: {} left out: mesh not installed", Name(a_gear.item));
			return g_gearMeshes[id] = ok;
		}

		// a gear piece from the pool: its type leaned by the player's skills, its material by level
		const Gear* PickGear(bool a_weapon, std::string& a_why)
		{
			using AV = RE::ActorValue;
			std::vector<const Gear*> cands;
			if (a_weapon) {
				const std::array<float, kWClasses> w{ Lean(AV::kOneHanded), Lean(AV::kTwoHanded), Lean(AV::kArchery) };
				std::array<float, kWClasses>       have{};
				for (auto& g : g_pool) {
					if (g.cat == kWeapon) have[g.wclass] = w[g.wclass];
				}
				if (std::ranges::all_of(have, [](float x) { return x <= 0.0f; })) return nullptr;
				const auto c = static_cast<WClass>(std::discrete_distribution<int>(have.begin(), have.end())(g_rng));
				for (auto& g : g_pool) {
					if (g.cat == kWeapon && g.wclass == c) cands.push_back(&g);
				}
			} else {
				static constexpr std::array<const char*, 5> kSlots{ "body", "head", "hands", "feet", "shield" };
				std::array<float, 5> sw{ 1.0f, 1.0f, 1.0f, 1.0f, Lean(AV::kBlock) };
				const float          heavy = Lean(AV::kHeavyArmor), light = Lean(AV::kLightArmor);
				// a slot or class the pool has nothing for is not rolled
				std::array<float, 10> w{};
				for (auto& g : g_pool) {
					if (g.cat == kWeapon) continue;
					const auto s = std::ranges::find(kSlots, g.slot) - kSlots.begin();
					if (s < 5) w[s * 2 + (g.cat == kHeavy ? 0 : 1)] = sw[s] * (g.cat == kHeavy ? heavy : light);
				}
				if (std::ranges::all_of(w, [](float x) { return x <= 0.0f; })) return nullptr;
				const int  pick = std::discrete_distribution<int>(w.begin(), w.end())(g_rng);
				const Cat  cat = pick % 2 ? kLight : kHeavy;
				const auto slot = kSlots[pick / 2];
				for (auto& g : g_pool) {
					if (g.cat == cat && g.slot == slot) cands.push_back(&g);
				}
			}
			if (cands.empty()) return nullptr;
			std::erase_if(cands, [](const Gear* g) { auto it = g_gearMeshes.find(g->item->GetFormID()); return it != g_gearMeshes.end() && !it->second; });
			if (cands.empty()) return nullptr;
			const int mat = PickMaterial(cands, a_why);
			std::erase_if(cands, [&](const Gear* g) { return g->material != mat; });
			while (!cands.empty()) {
				const auto i = std::uniform_int_distribution<std::size_t>(0, cands.size() - 1)(g_rng);
				if (GearMeshesThere(*cands[i])) return cands[i];
				cands.erase(cands.begin() + static_cast<std::ptrdiff_t>(i));
			}
			return nullptr;
		}

		// the families a piece can carry: its slot's set (vanilla's), what fits it, Fortify Heavy/Light Armor only on its kind
		std::vector<const Family*> Candidates(RE::TESBoundObject* a_item, const std::string& a_slot)
		{
			const auto* set = g_slots.contains(a_slot) ? &g_slots[a_slot] : nullptr;
			auto*       armor = a_item->As<RE::TESObjectARMO>();
			std::vector<const Family*> out;
			for (auto& f : g_families) {
				if (!Fits(f, a_item) || (set && std::ranges::find(*set, f.base) == set->end())) continue;
				const bool wrongKind = armor && std::ranges::any_of(f.fx, [&](const FamilyFx& r) {
					const auto av = r.fx->data.primaryAV;
					return (av == RE::ActorValue::kHeavyArmor && !armor->IsHeavyArmor()) || (av == RE::ActorValue::kLightArmor && !armor->IsLightArmor());
				});
				if (!wrongKind) out.push_back(&f);
			}
			return out;
		}

		// a family's weight: utility ones rare, a skill's Fortify leaned by that skill
		float FamilyWeight(const Family& a_f)
		{
			float w = std::ranges::find(g_utility, a_f.base) != g_utility.end() ? g_utilityWeight : 1.0f;
			for (auto& r : a_f.fx) {
				if (IsSkill(r.fx->data.primaryAV)) return w * Lean(r.fx->data.primaryAV);
			}
			return w;
		}

		// a_n different families, drawn by weight
		std::vector<const Family*> PickFamilies(std::vector<const Family*> a_cands, int a_n)
		{
			std::vector<const Family*> out;
			while (static_cast<int>(out.size()) < a_n && !a_cands.empty()) {
				std::vector<float> w;
				for (auto* f : a_cands) w.push_back(FamilyWeight(*f));
				const int pick = std::discrete_distribution<int>(w.begin(), w.end())(g_rng);
				out.push_back(a_cands[pick]);
				a_cands.erase(a_cands.begin() + pick);
			}
			return out;
		}

		struct Roll
		{
			RE::TESBoundObject*        item{ nullptr };
			std::vector<const Family*> families;
			std::string                why;       // the material's odds, for the log
			std::string                material;  // "Daedric weapon", "Glass light", "jewelry"
			std::string                slot;
		};

		// one ware's item and enchantments (caller holds g_lock)
		std::optional<Roll> RollWare(const Tier& a_tier, std::string& a_err)
		{
			if (!g_poolBuilt) BuildPool();
			std::vector<int> weights;
			for (auto& k : g_kinds) weights.push_back(k.weight);
			for (int attempt = 0; attempt < 30; ++attempt) {
				const auto& kind = g_kinds[std::discrete_distribution<int>(weights.begin(), weights.end())(g_rng)];
				Roll        r;
				if (!kind.pool.empty()) {
					const Gear* g = PickGear(kind.pool == "weapon", r.why);
					r.item = g ? g->item : nullptr;
					if (g) r.material = g_materials[g->cat][g->material].name + (g->cat == kWeapon ? " weapon" : g->cat == kHeavy ? " heavy" : " light");
				} else {
					r.item = RollItem(kind, a_tier.effects);
					r.material = kind.id;
				}
				if (!r.item) continue;
				r.slot = SlotOf(r.item);
				auto cands = Candidates(r.item, r.slot);
				if (static_cast<int>(cands.size()) < a_tier.effects) continue;
				r.families = PickFamilies(std::move(cands), a_tier.effects);
				return r;
			}
			a_err = "no gear could be rolled";
			return {};
		}
	}

	void Load()
	{
		std::lock_guard l(g_lock);
		g_kinds.clear();
		g_families.clear();
		g_tiers.clear();
		g_curses.clear();
		std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/wares.json");
		if (!f) {
			SKSE::log::warn("Wares: wares.json missing");
			return;
		}
		const auto j = nlohmann::json::parse(f, nullptr, false, true);
		if (j.is_discarded() || !j.is_object()) {
			SKSE::log::error("Wares: wares.json is not valid JSON");
			return;
		}
		// an entry of the wrong type (or a bad FormID) throws; at data load that would take the game down, so it only
		// costs the wares
		try {
			for (auto& k : j.value("kinds", nlohmann::json::array())) {
				const auto pool = k.value("pool", std::string());
				auto*      list = pool.empty() ? Resolve<RE::TESLevItem>(k.value("list", "")) : nullptr;
				if (pool != "weapon" && pool != "armor" && !list) {
					SKSE::log::warn("Wares: kind {} has no list or pool", k.value("id", ""));
					continue;
				}
				g_kinds.push_back({ k.value("id", ""), list, pool, std::max(0, k.value("weight", 1)) });
			}
			const auto gear = j.value("gear", nlohmann::json::object());
			g_rules = { gear.value("spread", 0.2f), gear.value("above", 0.35f), gear.value("floor", 0.01f), gear.value("valueFloor", 0.25f), gear.value("skillWeight", 1.0f) };
			for (const auto& [cat, key] : { std::pair{ kWeapon, "weapon" }, { kHeavy, "heavy" }, { kLight, "light" } }) {
				g_materials[cat].clear();
				for (auto& m : gear.value(key, nlohmann::json::array())) {
					auto* kw = Resolve<RE::BGSKeyword>(m.value("keyword", ""));
					if (!kw) continue;  // a DLC's keyword without the DLC (or a typo): that material is simply not there
					g_materials[cat].push_back({ m.value("name", ""), kw, std::max(1.0f, m.value("level", 1.0f)) });
				}
			}
			g_pool.clear();
			g_poolBuilt = false;  // built again on the next box (a reload of this file)
			for (auto& key : j.value("armorFamilies", std::vector<std::string>{})) AddFamily(key, false);
			for (auto& key : j.value("weaponFamilies", std::vector<std::string>{})) AddFamily(key, true);
			MeasureTiers();
			g_slots.clear();
			for (auto& [slot, keys] : j.value("slots", nlohmann::json::object()).items()) {
				auto& set = g_slots[slot];
				for (auto& key : keys.get<std::vector<std::string>>()) {
					if (auto* e = Resolve<RE::EnchantmentItem>(key)) set.push_back(e);
					else SKSE::log::warn("Wares: slot {} names {}, which is not an enchantment", slot, key);
				}
			}
			g_utility.clear();
			for (auto& key : j.value("utility", std::vector<std::string>{})) {
				if (auto* e = Resolve<RE::EnchantmentItem>(key)) g_utility.push_back(e);
			}
			g_utilityWeight = std::max(0.0f, j.value("utilityWeight", 0.25f));
			for (auto& t : j.value("tiers", nlohmann::json::array())) {
				g_tiers.push_back({ t.value("id", ""), t.value("name", ""), t.value("rank", -1), t.value("strength", 0.0f), t.value("multiplier", 1.0f),
					std::max(1, t.value("effects", 1)), t.value("curse", false), std::max(0, t.value("charge", 0)),
					std::max(0, t.value("merit", 0)), std::max(0, t.value("reputation", 0)), std::max(0, t.value("gold", 0)) });
			}
			g_resistCap = j.value("resistCap", 100.0f);
			const auto sounds = j.value("sounds", nlohmann::json::object());
			g_rattleSound = SoundId(sounds.value("rattle", ""));
			g_unlockSound = SoundId(sounds.value("unlock", ""));
			g_openSound = SoundId(sounds.value("open", ""));
			g_drumSound = SoundId(sounds.value("drum", ""));
			for (std::size_t i = 0; i < g_tiers.size(); ++i) {
				const auto& t = j["tiers"][i];
				g_tiers[i].revealSound = SoundId(t.value("revealSound", ""));
				g_tiers[i].hero = t.value("hero", false);
			}
			for (auto& e : j.value("effectMultipliers", nlohmann::json::array())) {
				const auto tier = std::ranges::find(g_tiers, e.value("tier", std::string()), &Tier::id);
				if (tier == g_tiers.end()) continue;
				for (auto& key : e.value("effects", std::vector<std::string>{})) {
					if (auto* fx = Resolve<RE::EffectSetting>(key)) tier->held[fx->GetFormID()] = e.value("multiplier", 1.0f);
					else SKSE::log::warn("Wares: effectMultipliers names {}, which is not a magic effect", key);
				}
			}
			auto*      dh = RE::TESDataHandler::GetSingleton();
			RE::FormID id = kCurseAbility;
			for (auto& c : j.value("curses", nlohmann::json::array())) {
				Curse curse{ c.value("id", ""), c.value("name", ""), Resolve<RE::EffectSetting>(c.value("effect", "")), c.value("magnitude", 0.0f),
					dh ? dh->LookupForm<RE::SpellItem>(id, kPlugin) : nullptr };
				if (dh) {
					const auto n = kCurseNote + 2 * (id - kCurseAbility);
					curse.noteWeapon = dh->LookupForm<RE::EffectSetting>(n, kPlugin);
					curse.noteWorn = dh->LookupForm<RE::EffectSetting>(n + 1, kPlugin);
				}
				++id;
				if (!curse.fx || !curse.ability || !curse.noteWeapon || !curse.noteWorn) SKSE::log::warn("Wares: curse {} is missing its effect, ability or notes", curse.id);
				g_curses.push_back(std::move(curse));
			}
		} catch (const std::exception& e) {
			SKSE::log::error("Wares: wares.json could not be read ({}); no wares are offered", e.what());
			g_pool.clear();
			g_slots.clear();
			g_kinds.clear();
			g_families.clear();
			g_tiers.clear();
			g_curses.clear();
		}
		std::size_t held = 0;
		for (auto& t : g_tiers) held += t.held.size();
		SKSE::log::info("Wares: {} kinds, {} enchantment families, {} tiers, {} curses, {} effects with a multiplier of their own; materials {} weapon, {} heavy, {} light; {} slot sets",
			g_kinds.size(), g_families.size(), g_tiers.size(), g_curses.size(), held, g_materials[kWeapon].size(), g_materials[kHeavy].size(), g_materials[kLight].size(),
			g_slots.size());
		// (the pairs a curse never takes: the Detailed log only, one line)
		std::string never;
		for (auto& c : g_curses)
			for (auto& f : g_families)
				if (Cancels(c, f)) never += fmt::format("{}{} / {}", never.empty() ? "" : ", ", c.id, Name(f.base));
		if (!never.empty()) SKSE::log::debug("Wares: curses never paired: {}", never);

		struct EquipSink : RE::BSTEventSink<RE::TESEquipEvent>
		{
			RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* a_e, RE::BSTEventSource<RE::TESEquipEvent>*) override
			{
				if (a_e && a_e->actor && a_e->actor->IsPlayerRef()) {
					auto* form = RE::TESForm::LookupByID(a_e->baseObject);
					if (form && form->Is(RE::FormType::Weapon)) SKSE::GetTaskInterface()->AddTask([] { SyncCurses(); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
		static EquipSink sink;
		static bool      registered = false;
		if (!registered) {
			if (auto* src = RE::ScriptEventSourceHolder::GetSingleton()) src->AddEventSink<RE::TESEquipEvent>(&sink);
			registered = true;
		}
	}

	void OnGameLoaded() { SyncCurses(); }

	nlohmann::json Saved()
	{
		std::lock_guard l(g_lock);
		auto            cursed = nlohmann::json::array();
		for (auto& [ench, curse] : g_cursedWeapons) cursed.push_back({ ench, curse });
		return { { "cursedWeapons", cursed } };
	}

	void Restore(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_lock);
		g_cursedWeapons.clear();
		// value() throws on anything but an object, and this runs while a save loads: anything else is "no wares"
		if (!a_j.is_object()) return;
		const auto& list = a_j.find("cursedWeapons");
		if (list == a_j.end() || !list->is_array()) return;
		for (auto& p : *list) {
			if (p.is_array() && p.size() == 2 && p[0].is_number_unsigned() && p[1].is_number_integer()) g_cursedWeapons[p[0].get<RE::FormID>()] = p[1].get<int>();
		}
	}

	std::vector<Offer> Offers()
	{
		std::lock_guard    l(g_lock);
		std::vector<Offer> out;
		if (g_kinds.empty() || g_families.empty()) return out;
		const bool hero = Guild::IsHero();
		for (int i = 0; i < static_cast<int>(g_tiers.size()); ++i) {
			auto& t = g_tiers[i];
			if (t.rank < 0 || (t.hero && !hero)) continue;  // not offered (Heroic: to Hero of the Guild only)
			out.push_back({ i, t.id, Loc::F("$AG_Ware_Offer", "{} Box", TierName(t)), TierDesc(t), t.rank, t.merit, t.reputation, t.gold, t.hero });
		}
		return out;
	}

	std::vector<std::tuple<int, RE::FormID, float>> LootBoxSounds(int a_tier, bool a_drums)
	{
		std::lock_guard                                  l(g_lock);
		std::vector<std::tuple<int, RE::FormID, float>> out;
		// The Guild Drums: the drum (made for this timeline, from the start) at every drum's level (PrismaToast.cpp, Play),
		// the game's rattle, lock and lid 1 dB under it, a balance chosen by ear; no reveal sound,
		// the drum's last blow is the reveal. Without the drum's record, the game's sounds as below.
		const bool drums = a_drums && g_drumSound;
		if (drums) out.emplace_back(0, g_drumSound, 3.93f);
		const float foley = drums ? 3.93f + 1.02f : 0.0f;
		// index.html's timeline: the box rattles from 0.5 s, the lock gives at 1.55 s, the lid bursts at 1.7 s, the card at 2.0 s
		for (const auto& [ms, id] : { std::pair{ 550, g_rattleSound }, { 1050, g_rattleSound }, { 1550, g_unlockSound }, { 1700, g_openSound } })
			if (id) out.emplace_back(ms, id, foley);
		if (!drums && a_tier >= 0 && a_tier < static_cast<int>(g_tiers.size()) && g_tiers[a_tier].revealSound)
			out.emplace_back(2000, g_tiers[a_tier].revealSound, 0.0f);
		return out;
	}

	std::optional<Made> Make(int a_tier, std::string& a_err)
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* mgr = RE::BGSCreatedObjectManager::GetSingleton();
		auto* changes = pc ? pc->GetInventoryChanges() : nullptr;
		if (!pc || !mgr || !changes) {
			a_err = "the game is not ready";
			return {};
		}
		std::unique_lock l(g_lock);
		if (a_tier < 0 || a_tier >= static_cast<int>(g_tiers.size()) || g_kinds.empty()) {
			a_err = "no such tier";
			return {};
		}
		const auto tier = g_tiers[a_tier];

		auto roll = RollWare(tier, a_err);
		if (!roll) return {};
		auto*       item = roll->item;
		const bool  weapon = item->Is(RE::FormType::Weapon);
		const auto& fits = roll->families;
		if (!roll->why.empty()) SKSE::log::info("Wares: rolled {} {}", Name(item), roll->why);

		RE::BSTArray<RE::Effect> effects;
		std::vector<std::string> said;
		for (auto* f : fits) {
			for (auto& r : f->fx) {
				RE::Effect e;
				e.baseEffect = r.fx;
				e.effectItem.area = r.area;
				const auto  held = tier.held.find(r.fx->GetFormID());
				const float s = tier.strength, m = held != tier.held.end() ? held->second : tier.multiplier;
				if (r.magMax > 0.0f) {
					e.effectItem.magnitude = std::round((r.magMin + s * (r.magMax - r.magMin)) * m);
					if (IsResist(r.fx->data.primaryAV)) e.effectItem.magnitude = std::min(e.effectItem.magnitude, g_resistCap);  // past it, nothing
					e.effectItem.duration = r.durMax;
					e.cost = r.costAtMax * e.effectItem.magnitude / r.magMax;
				} else {  // no magnitude (paralysis, soul trap): the strength is in the duration
					e.effectItem.duration = static_cast<std::uint32_t>(std::lround((r.durMin + s * static_cast<float>(r.durMax - r.durMin)) * m));
					e.cost = r.costAtMax * (r.durMax ? static_cast<float>(e.effectItem.duration) / static_cast<float>(r.durMax) : 1.0f);
				}
				if (auto d = Describe(e); said.empty() || said.back() != d) said.push_back(std::move(d));  // Chaos: three effects, one line
				effects.push_back(e);
			}
		}
		int curse = -1;
		if (tier.curse && !g_curses.empty()) {
			std::vector<int> open;  // never one that cancels the boon it comes with
			for (int i = 0; i < static_cast<int>(g_curses.size()); ++i) {
				if (std::ranges::none_of(fits, [&](auto* f) { return Cancels(g_curses[i], *f); })) open.push_back(i);
			}
			if (open.empty()) open.push_back(std::uniform_int_distribution<int>(0, static_cast<int>(g_curses.size()) - 1)(g_rng));
			curse = open[std::uniform_int_distribution<std::size_t>(0, open.size() - 1)(g_rng)];
			auto& c = g_curses[curse];
			const auto note = [&](RE::EffectSetting* a_note) {  // the description's line; does nothing
				if (!a_note) return;
				RE::Effect e;
				e.baseEffect = a_note;
				e.effectItem.magnitude = c.magnitude;
				effects.push_back(e);
			};
			if (weapon) {
				note(c.noteWeapon);  // the curse itself is an ability while it is held (SyncCurses)
			} else if (c.fx) {  // worn: part of the enchantment, as on vanilla's Necromancer Amulet
				RE::Effect e;
				e.baseEffect = c.fx;
				e.effectItem.magnitude = c.magnitude;
				effects.push_back(e);
				if (c.fx->magicItemDescription.empty()) note(c.noteWorn);  // four of vanilla's have no text
			}
			said.push_back(std::format("curse {} ({} {:.0f})", c.name, Name(c.fx), c.magnitude));
		}
		if (effects.empty()) {
			a_err = std::format("no enchantment fits {}", Name(item));
			return {};
		}

		auto* ench = weapon ? mgr->AddWeaponEnchantment(effects) : mgr->AddArmorEnchantment(effects);
		if (!ench) {
			a_err = "the game made no enchantment";
			return {};
		}
		if (weapon && curse >= 0) g_cursedWeapons[ench->GetFormID()] = curse;
		const auto tierName = TierName(tier);
		const auto name = Loc::F("$AG_Ware_Name", "{} {}", tierName, Name(item));
		Made       made{ tierName, name };
		for (auto& e : effects) {
			const Curse* c = curse >= 0 ? &g_curses[curse] : nullptr;
			const bool  isCurse = c && (e.baseEffect == c->fx || e.baseEffect == c->noteWeapon || e.baseEffect == c->noteWorn);
			auto        text = Text(e);
			if (text.empty()) {
				if (isCurse) continue;  // a vanilla curse effect with no text: its note says it
				text = Describe(e);
			}
			if (!made.lines.empty() && made.lines.back().text == text) continue;  // Chaos Damage: three effects that read alike
			made.lines.push_back({ std::move(text), isCurse });
		}
		l.unlock();

		pc->AddObjectToContainer(item, nullptr, 1, nullptr);
		auto* xl = changes->EnchantObject(item, nullptr, ench, static_cast<std::uint16_t>(weapon ? std::min(tier.charge, 0xFFFF) : 0));
		if (xl) xl->SetOverrideName(name.c_str());
		if (weapon && curse >= 0) SyncCurses();

		made.log = std::format("{} ({:08X}, enchantment {:08X}{}): ", name, item->GetFormID(), ench->GetFormID(), xl ? "" : ", NOT named: no extra list");
		for (std::size_t i = 0; i < said.size(); ++i) made.log += (i ? "; " : "") + said[i];
		SKSE::log::info("Wares: made {}", made.log);
		return made;
	}

	void SyncCurses()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return;
		std::vector<bool> want;
		std::vector<RE::SpellItem*> abilities;
		{
			std::lock_guard l(g_lock);
			want.assign(g_curses.size(), false);
			for (auto& c : g_curses) abilities.push_back(c.ability);
			if (!Guild::Dormant()) {
				for (const bool left : { false, true }) {
					auto* entry = pc->GetEquippedEntryData(left);
					auto* ench = entry ? entry->GetEnchantment() : nullptr;
					if (!ench) continue;
					if (auto it = g_cursedWeapons.find(ench->GetFormID()); it != g_cursedWeapons.end() && it->second >= 0 && it->second < static_cast<int>(want.size()))
						want[it->second] = true;
				}
			}
		}
		for (std::size_t i = 0; i < abilities.size(); ++i) {
			if (!abilities[i]) continue;
			const bool has = pc->HasSpell(abilities[i]);
			if (want[i] && !has) pc->AddSpell(abilities[i]);
			else if (!want[i] && has) pc->RemoveSpell(abilities[i]);
		}
	}

	std::string DebugRoll(int a_count)
	{
		std::lock_guard l(g_lock);
		if (g_tiers.empty() || g_kinds.empty()) return "no wares";
		std::map<std::string, int> mats, slots, fams;
		int                        made = 0;
		std::string                err;
		for (int i = 0; i < std::clamp(a_count, 1, 100000); ++i) {
			auto r = RollWare(g_tiers[0], err);
			if (!r) continue;
			++made;
			++mats[r->material];
			++slots[r->slot];
			for (auto* f : r->families) ++fams[Name(f->base)];
		}
		auto* pc = RE::PlayerCharacter::GetSingleton();
		std::string out = std::format("{} rolls ({} failed) at level {}, S at {}, pool {}\n", made, std::clamp(a_count, 1, 100000) - made, pc ? pc->GetLevel() : 0, GetSLevel(),
			g_pool.size());
		const auto list = [&](const char* a_title, const std::map<std::string, int>& a_m) {
			std::vector<std::pair<int, std::string>> v;
			for (auto& [k, n] : a_m) v.push_back({ n, k });
			std::ranges::sort(v, std::greater{});
			out += a_title;
			for (auto& [n, k] : v) out += std::format(" {} {:.1f}%;", k, 100.0 * n / std::max(1, made));
			out += "\n";
		};
		list("materials:", mats);
		list("slots:", slots);
		list("enchantments:", fams);
		SKSE::log::info("Wares: DebugRoll {}", out);
		return out;
	}

	std::string DebugDump()
	{
		std::lock_guard l(g_lock);
		std::string     out = std::format("kinds={} families={} tiers={} curses={} cursedWeapons={}\n", g_kinds.size(), g_families.size(), g_tiers.size(), g_curses.size(), g_cursedWeapons.size());
		for (auto& f : g_families) {
			out += std::format("{:08X} {} {} tiers={}:", f.base->GetFormID(), f.weapon ? "weapon" : "armor", Name(f.base), f.tiers);
			for (auto& r : f.fx) out += std::format(" [{} mag {:.0f}-{:.0f} dur {}-{} cost {:.1f}]", Name(r.fx), r.magMin, r.magMax, r.durMin, r.durMax, r.costAtMax);
			out += "\n";
		}
		for (auto& [ench, curse] : g_cursedWeapons) out += std::format("cursed weapon enchantment {:08X} -> curse {}\n", ench, curse);
		return out;
	}
}
