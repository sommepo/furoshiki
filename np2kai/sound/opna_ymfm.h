/**
 * @file	opna_ymfm.h
 * @brief	The YM2203 and YM2608 (OPN, OPNA) played by ymfm (sound/mamebsd)
 *
 * SPDX-FileCopyrightText: Furoshiki contributors
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * A second sound generator beside opngen and psggen, used where np2cfg.usefmgen is set. It plays the FM
 * channels and the SSG. Timers, the rhythm and the ADPCM stay with NP2's own code (opntimer.c, rhythmc.c,
 * adpcmc.c).
 */

#pragma once

#include <compiler.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Makes a chip. clock is in Hz (7987200 on a PC-98), rate is that of the sound asked for. */
void* opnaymfm_create(UINT clock, UINT rate);
void opnaymfm_destroy(void* chip);

/** Silences the chip and clears its registers. The volumes stay. */
void opnaymfm_reset(void* chip, UINT clock, UINT rate);

/** The volume, 0 to 128 as in np2cfg (it may be more). */
void opnaymfm_setvolfm(void* chip, UINT vol);
void opnaymfm_setvolssg(void* chip, UINT vol);

/** Writes a register. 0x100 and up are the extended ones. Those of the rhythm and the ADPCM are ignored. */
void opnaymfm_setreg(void* chip, UINT reg, REG8 value);

/** Adds count stereo samples to pcm (a SOUNDCB). */
void SOUNDCALL opnaymfm_getpcm(void* chip, SINT32* pcm, UINT count);

/** The chip's state, for savestates. Loading answers 0 where the state is not one of these. */
UINT opnaymfm_statesize(void* chip);
void opnaymfm_savestate(void* chip, void* buffer, UINT size);
int opnaymfm_loadstate(void* chip, const void* buffer, UINT size);

#ifdef __cplusplus
}
#endif
