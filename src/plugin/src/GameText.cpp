// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "GameText.h"

#include <atomic>
#include <cctype>

namespace AG::GameText
{
	namespace
	{
		UINT CodePage()
		{
			static const UINT cp = [] {
				std::string language;
				if (auto* ini = RE::INISettingCollection::GetSingleton()) {
					if (auto* s = ini->GetSetting("sLanguage:General"); s && s->GetType() == RE::Setting::Type::kString && s->data.s) language = s->data.s;
				}
				for (auto& c : language) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
				if (language == "POLISH" || language == "CZECH") return 1250u;
				if (language == "RUSSIAN") return 1251u;
				return 1252u;
			}();
			return cp;
		}

		std::string FromCodePage(std::string_view a_s)
		{
			const UINT cp = CodePage();
			const int  n = MultiByteToWideChar(cp, 0, a_s.data(), static_cast<int>(a_s.size()), nullptr, 0);
			if (n <= 0) return {};
			std::wstring w(static_cast<std::size_t>(n), L'\0');
			MultiByteToWideChar(cp, 0, a_s.data(), static_cast<int>(a_s.size()), w.data(), n);
			const int m = WideCharToMultiByte(CP_UTF8, 0, w.data(), n, nullptr, 0, nullptr, nullptr);
			if (m <= 0) return {};
			std::string out(static_cast<std::size_t>(m), '\0');
			WideCharToMultiByte(CP_UTF8, 0, w.data(), n, out.data(), m, nullptr, nullptr);
			return out;
		}

		nlohmann::json Converted(const nlohmann::json& a_j)
		{
			if (a_j.is_string()) return Utf8(a_j.get_ref<const std::string&>());
			if (a_j.is_array()) {
				auto out = nlohmann::json::array();
				for (auto& v : a_j) out.push_back(Converted(v));
				return out;
			}
			if (a_j.is_object()) {
				auto out = nlohmann::json::object();
				for (auto it = a_j.begin(); it != a_j.end(); ++it) out[Utf8(it.key())] = Converted(it.value());
				return out;
			}
			return a_j;
		}

		void LogFirst(const nlohmann::json& a_j)
		{
			static std::atomic_bool logged{ false };
			if (logged.exchange(true)) return;
			std::string sample;
			const auto  find = [&](const auto& a_self, const nlohmann::json& a_v) -> void {
				if (!sample.empty()) return;
				if (a_v.is_string()) {
					if (const auto& s = a_v.get_ref<const std::string&>(); !IsUtf8(s)) sample = s;
				} else if (a_v.is_object()) {
					for (auto it = a_v.begin(); it != a_v.end() && sample.empty(); ++it) {
						if (!IsUtf8(it.key())) sample = it.key();
						else a_self(a_self, it.value());
					}
				} else if (a_v.is_array()) {
					for (auto& e : a_v) a_self(a_self, e);
				}
			};
			find(find, a_j);
			SKSE::log::info("GameText: game text that is not UTF-8 (\"{}\") is read as code page {} (logged once)", Utf8(sample), CodePage());
		}
	}

	// Well-formed UTF-8 as Unicode defines it (Table 3-7): no overlong forms, no surrogates, nothing past U+10FFFF -
	// the same rule nlohmann's dump() checks.
	bool IsUtf8(std::string_view a_s)
	{
		const auto* p = reinterpret_cast<const unsigned char*>(a_s.data());
		const auto* end = p + a_s.size();
		while (p < end) {
			const unsigned char c = *p;
			if (c < 0x80) {
				++p;
				continue;
			}
			int           len = 0;
			unsigned char lo = 0x80, hi = 0xBF;
			if (c >= 0xC2 && c <= 0xDF) len = 2;
			else if (c == 0xE0) len = 3, lo = 0xA0;
			else if (c >= 0xE1 && c <= 0xEC) len = 3;
			else if (c == 0xED) len = 3, hi = 0x9F;
			else if (c >= 0xEE && c <= 0xEF) len = 3;
			else if (c == 0xF0) len = 4, lo = 0x90;
			else if (c >= 0xF1 && c <= 0xF3) len = 4;
			else if (c == 0xF4) len = 4, hi = 0x8F;
			else return false;
			if (end - p < len || p[1] < lo || p[1] > hi) return false;
			for (int i = 2; i < len; ++i)
				if (p[i] < 0x80 || p[i] > 0xBF) return false;
			p += len;
		}
		return true;
	}

	std::string Utf8(std::string_view a_s)
	{
		if (IsUtf8(a_s)) return std::string(a_s);
		return FromCodePage(a_s);
	}

	std::string Dump(const nlohmann::json& a_j, int a_indent)
	{
		try {
			return a_j.dump(a_indent);
		} catch (const nlohmann::json::type_error& e) {
			if (e.id != 316) throw;  // 316: a string that is not UTF-8; dump() throws nothing else for text
		}
		LogFirst(a_j);
		return Converted(a_j).dump(a_indent, ' ', false, nlohmann::json::error_handler_t::replace);
	}
}
