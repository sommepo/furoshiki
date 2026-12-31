/**
 * @file	opna_ymfm.cpp
 * @brief	The YM2203 and YM2608 (OPN, OPNA) played by ymfm (sound/mamebsd)
 *
 * SPDX-FileCopyrightText: Furoshiki contributors
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "opna_ymfm.h"

#if defined(SUPPORT_FMGEN)

#include <cmath>
#include <cstring>
#include <vector>

#include "mamebsd/ymfm_opn.h"

namespace {

using Sample = ymfm::ym2608::output_data;

/// ymfm's output at full volume in the mixer's scale. Measured: at np2's volume of 64 the FM part is as loud
/// as opngen's within 10%, and the SSG keeps the balance with it that NP2kai's fmgen had.
constexpr double FmGain = 6.39;
constexpr double SsgGain = 3.1;

/// The chip is run three of its samples at a time, which are one of its FM part's.
constexpr UINT Block = 3;
/// The most samples made before they are heard (see KeyOn).
constexpr UINT MaxAhead = 21 * Block;

class Chip : public ymfm::ymfm_interface {
public:
	Chip(UINT clock, UINT rate) : m_chip(*this) {
		m_chip.set_fidelity(ymfm::OPN_FIDELITY_MIN);
		Reset(clock, rate);
	}

	void Reset(UINT clock, UINT rate) {
		m_chip.reset();
		m_source_rate = m_chip.sample_rate(clock);
		m_rate = rate ? rate : 44100;
		StartOver();
		// The level of a silent SSG is followed over about 1/20 s: it is a direct current that no speaker plays.
		m_ssg_follow = 1.0 - std::exp(-2.0 * 3.14159265358979 * 8.0 / m_rate);
	}

	void SetVolumeFm(UINT vol) { m_fm = Gain(vol) * FmGain; }
	void SetVolumeSsg(UINT vol) { m_ssg = Gain(vol) * SsgGain; }

	void SetReg(UINT reg, UINT8 value) {
		if ((reg >= 0x10 && reg < 0x20) || (reg >= 0x100 && reg < 0x130) || reg >= 0x200) {
			return;
		}
		// The timers are NP2's (opntimer.c): only the mode of channel 3 is the sound's.
		if (reg == 0x27) {
			value &= 0xc0;
		}
		if (reg == 0x28) {
			KeyOn(value);
		}
		if (reg < 0x100) {
			m_chip.write_address(static_cast<UINT8>(reg));
			m_chip.write_data(value);
		} else {
			m_chip.write_address_hi(static_cast<UINT8>(reg));
			m_chip.write_data_hi(value);
		}
	}

	void Mix(SINT32* pcm, UINT count) {
		// Each sample is the mean of the chip's samples over its time. Time is counted in units in which one
		// of ours lasts m_source_rate and one of the chip's m_rate.
		for (; count != 0; count--, pcm += 2) {
			SINT64 sum[3] = {};
			UINT need = m_source_rate;
			while (need != 0) {
				if (m_left == 0) {
					Next();
					m_left = m_rate;
				}
				const UINT take = need < m_left ? need : m_left;
				for (int i = 0; i < 3; i++) {
					sum[i] += static_cast<SINT64>(m_now.data[i]) * take;
				}
				need -= take;
				m_left -= take;
			}
			const double ssg = static_cast<double>(sum[2]) / m_source_rate;
			m_ssg_level += (ssg - m_ssg_level) * m_ssg_follow;
			const double tone = (ssg - m_ssg_level) * m_ssg;
			pcm[0] += static_cast<SINT32>(std::lrint(static_cast<double>(sum[0]) / m_source_rate * m_fm + tone));
			pcm[1] += static_cast<SINT32>(std::lrint(static_cast<double>(sum[1]) / m_source_rate * m_fm + tone));
		}
	}

	std::vector<UINT8> Save() {
		std::vector<UINT8> state;
		ymfm::ymfm_saved_state saver(state, true);
		m_chip.save_restore(saver);
		return state;
	}

	bool Load(const void* buffer, UINT size) {
		if (size != Save().size()) {
			return false;
		}
		const UINT8* bytes = static_cast<const UINT8*>(buffer);
		std::vector<UINT8> state(bytes, bytes + size);
		ymfm::ymfm_saved_state loader(state, false);
		m_chip.save_restore(loader);
		StartOver();
		return true;
	}

private:
	/// The curve that np2 gives its volumes: 0 is silence, 128 full.
	static double Gain(UINT vol) {
		return vol ? std::pow(10.0, (std::pow(vol / 128.0, 0.12) - 1.0) * 212.0 / 40.0) : 0.0;
	}

	void StartOver() {
		m_now.clear();
		m_left = 0;
		m_ahead_next = m_ahead_end = 0;
		m_keys_released = 0;
		std::memset(m_keys, 0, sizeof(m_keys));
		m_ssg_level = 0;
	}

	void Generate() {
		m_chip.generate(&m_ahead[m_ahead_end], Block);
		m_ahead_end += Block;
		m_keys_released = 0;
	}

	void Next() {
		if (m_ahead_next == m_ahead_end) {
			m_ahead_next = m_ahead_end = 0;
			Generate();
		}
		m_now = m_ahead[m_ahead_next++];
	}

	/// The chip looks at its keys once an FM sample. A game that releases a key and presses it again within one
	/// sample of ours wants the note struck again, so the release is played first.
	void KeyOn(UINT8 value) {
		const UINT channel = value & 7;
		const UINT8 slots = value >> 4;
		if (channel == 3 || channel == 7) {
			return;
		}
		if ((m_keys_released & (1u << channel)) && (slots & ~m_keys[channel]) && m_ahead_end + Block <= MaxAhead) {
			Generate();
		}
		if (m_keys[channel] & ~slots) {
			m_keys_released |= 1u << channel;
		}
		m_keys[channel] = slots;
	}

	ymfm::ym2608 m_chip;
	UINT m_source_rate = 0;
	UINT m_rate = 0;
	double m_fm = 1.0;
	double m_ssg = 1.0;
	double m_ssg_level = 0;
	double m_ssg_follow = 0;
	Sample m_now{};
	UINT m_left = 0;
	Sample m_ahead[MaxAhead]{};
	UINT m_ahead_next = 0;
	UINT m_ahead_end = 0;
	UINT8 m_keys[8]{};
	UINT m_keys_released = 0;
};

Chip* Of(void* chip) { return static_cast<Chip*>(chip); }

} // namespace

void* opnaymfm_create(UINT clock, UINT rate) { return new Chip(clock, rate); }

void opnaymfm_destroy(void* chip) { delete Of(chip); }

void opnaymfm_reset(void* chip, UINT clock, UINT rate) {
	if (chip) {
		Of(chip)->Reset(clock, rate);
	}
}

void opnaymfm_setvolfm(void* chip, UINT vol) {
	if (chip) {
		Of(chip)->SetVolumeFm(vol);
	}
}

void opnaymfm_setvolssg(void* chip, UINT vol) {
	if (chip) {
		Of(chip)->SetVolumeSsg(vol);
	}
}

void opnaymfm_setreg(void* chip, UINT reg, REG8 value) {
	if (chip) {
		Of(chip)->SetReg(reg, static_cast<UINT8>(value));
	}
}

void SOUNDCALL opnaymfm_getpcm(void* chip, SINT32* pcm, UINT count) {
	if (chip) {
		Of(chip)->Mix(pcm, count);
	}
}

UINT opnaymfm_statesize(void* chip) {
	return chip ? static_cast<UINT>(Of(chip)->Save().size()) : 0;
}

void opnaymfm_savestate(void* chip, void* buffer, UINT size) {
	if (chip) {
		const std::vector<UINT8> state = Of(chip)->Save();
		if (state.size() == size) {
			std::memcpy(buffer, state.data(), size);
		}
	}
}

int opnaymfm_loadstate(void* chip, const void* buffer, UINT size) {
	return chip && Of(chip)->Load(buffer, size) ? 1 : 0;
}

#endif	/* SUPPORT_FMGEN */
