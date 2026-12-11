// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

namespace AG
{
	// BSSoundHandle::SetPosition as the game takes it: x, y and z as three floats (xmm1-xmm3). CommonLib 9.0.0's
	// SetPosition(NiPoint3) hands it a pointer instead (a 12-byte struct goes by address on x64), so the game read three
	// registers nothing had set and placed the sound wherever they pointed, often out of earshot, and still returned
	// true. CommonLibSSE-NG PR #402 fixed it the same way. True only means the handle is valid.
	inline bool SetSoundPosition(RE::BSSoundHandle& a_handle, const RE::NiPoint3& a_at)
	{
		using func_t = bool (*)(RE::BSSoundHandle*, float, float, float);
		static REL::Relocation<func_t> func{ RELOCATION_ID(66370, 67631) };
		return func(&a_handle, a_at.x, a_at.y, a_at.z);
	}
}
