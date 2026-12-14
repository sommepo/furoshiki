/* Copyright (C) 2026 Furoshiki contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Reader fork: the text the engine shows, for Furoshiki's game scripts (XSYS4_LIBRETRO only).
 *
 * The core has no processor whose memory a script could read, so the engine writes what it
 * shows into a block of its own, which the core lets the program read as its memory from
 * LR_TEXT_BASE on (libretro_frontend.h has the layout). The block has two rings; this
 * engine fills only the second (the first, message windows, is for engines with PACT message
 * windows, which this one does not have):
 *
 * - part texts: each Parts_SetText (a name plate, a label, a button), each change of a
 *   part's link to the message window, picture or show, each CharSpriteManager character and
 *   each ADVLogList entry, in order, with its place on the screen filled in at the next frame.
 */

#include <stdlib.h>
#include <string.h>

#include "system4.h"
#include "system4/string.h"
#include "system4/utfsjis.h"
#include "xsystem4.h"
#include "parts_internal.h"
#include "libretro_frontend.h"

static struct lr_text_memory block = {
	.header = {
		.magic = LR_TEXT_MAGIC,
		.version = 1,
		.window_slots = LR_TEXT_WINDOW_SLOTS,
		.window_slot_size = sizeof(struct lr_text_window_slot),
		.window_base = LR_TEXT_BASE + offsetof(struct lr_text_memory, windows),
		.part_slots = LR_TEXT_PART_SLOTS,
		.part_slot_size = sizeof(struct lr_text_part_slot),
		.part_base = LR_TEXT_BASE + offsetof(struct lr_text_memory, parts),
	},
};

/* The part events written since the last frame, whose texts' places are filled in now. */
static uint32_t placed_part_serial;

static void place_part(struct lr_text_part_slot *slot)
{
	slot->box[0] = slot->box[1] = slot->box[2] = slot->box[3] = 0;
	struct parts *p = parts_try_get(slot->part);
	int state = slot->value - 1;
	if (!p || state < 0 || state >= PARTS_NR_STATES)
		return;
	struct parts_common *common = &p->sprites[state].common;
	float sx = p->global.scale.x, sy = p->global.scale.y;
	slot->box[0] = (int32_t)(p->global.pos.x + sx * common->origin_offset.x);
	slot->box[1] = (int32_t)(p->global.pos.y + sy * common->origin_offset.y);
	slot->box[2] = (int32_t)(sx * common->w);
	slot->box[3] = (int32_t)(sy * common->h);
}

void lr_text_publish(void)
{
	block.header.view_width = config.view_width;
	block.header.view_height = config.view_height;
	uint32_t serial = block.header.part_serial;
	uint32_t from = serial - placed_part_serial > LR_TEXT_PART_SLOTS ? serial - LR_TEXT_PART_SLOTS + 1 : placed_part_serial + 1;
	for (uint32_t s = from; s <= serial && s != 0; s++) {
		struct lr_text_part_slot *slot = &block.parts[s % LR_TEXT_PART_SLOTS];
		if (slot->serial == s && slot->kind == LR_TEXT_PART_SET)
			place_part(slot);
		else if (slot->serial == s && slot->kind == LR_TEXT_CHAR_SET && !lr_charsprite_box(slot->part, slot->box))
			slot->box[0] = slot->box[1] = slot->box[2] = slot->box[3] = 0;
	}
	placed_part_serial = serial;
}

static void part_event_at(uint32_t kind, int part_no, int value, const struct string *text, const int32_t box[4])
{
	uint32_t serial = block.header.part_serial + 1;
	struct lr_text_part_slot *slot = &block.parts[serial % LR_TEXT_PART_SLOTS];
	slot->serial = 0;
	slot->kind = kind;
	slot->part = part_no;
	slot->value = value;
	slot->text_bytes = 0;
	slot->text[0] = '\0';
	slot->box[0] = slot->box[1] = slot->box[2] = slot->box[3] = 0;
	if (box)
		memcpy(slot->box, box, sizeof(slot->box));
	if (text && text->size > 0) {
		char *utf = sjis2utf(text->text, text->size);
		const char *s = utf ? utf : text->text;
		size_t length = strlen(s);
		if (length >= sizeof(slot->text))
			length = sizeof(slot->text) - 1;
		memcpy(slot->text, s, length);
		slot->text[length] = '\0';
		slot->text_bytes = (uint32_t)length;
		free(utf);
	}
	__atomic_store_n(&slot->serial, serial, __ATOMIC_RELEASE);
	__atomic_store_n(&block.header.part_serial, serial, __ATOMIC_RELEASE);
}

static void part_event(uint32_t kind, int part_no, int value, const struct string *text)
{
	part_event_at(kind, part_no, value, text, NULL);
}

void lr_text_part_set(int part_no, int state, const struct string *text)
{
	part_event(LR_TEXT_PART_SET, part_no, state, text);
}

void lr_text_window_link(int part_no, bool link)
{
	part_event(LR_TEXT_PART_LINK, part_no, link ? 1 : 0, NULL);
}

void lr_text_part_released(int part_no)
{
	part_event(LR_TEXT_PART_RELEASE, part_no, 0, NULL);
}

void lr_text_part_show(int part_no, bool show)
{
	part_event(LR_TEXT_PART_SHOW, part_no, show ? 1 : 0, NULL);
}

void lr_text_part_cg(int part_no, int state, const struct string *name)
{
	part_event(LR_TEXT_PART_CG, part_no, state, name);
}

void lr_text_char_set(int handle, const struct string *ch)
{
	part_event(LR_TEXT_CHAR_SET, handle, 0, ch);
}

void lr_text_char_show(int handle, bool show)
{
	part_event(LR_TEXT_CHAR_SHOW, handle, show ? 1 : 0, NULL);
}

void lr_text_char_released(int handle)
{
	part_event(LR_TEXT_CHAR_RELEASE, handle, 0, NULL);
}

void lr_text_log(int what, const struct string *text)
{
	part_event(LR_TEXT_LOG, 0, what, text);
}

void lr_text_sprite_text(int sp_no, const struct string *text, const int32_t box[4])
{
	part_event_at(LR_TEXT_SPRITE_TEXT, sp_no, 0, text, box);
}

void lr_text_sprite_clear(int sp_no)
{
	part_event(LR_TEXT_SPRITE_CLEAR, sp_no, 0, NULL);
}

void lr_text_sprite_line(int sp_no)
{
	part_event(LR_TEXT_SPRITE_LINE, sp_no, 0, NULL);
}

void lr_text_msglog_string(int type, const struct string *text)
{
	part_event(LR_TEXT_MSGLOG_STRING, 0, type, text);
}

void lr_text_msglog_int(int type, int value)
{
	const int32_t box[4] = { value, 0, 0, 0 };
	part_event_at(LR_TEXT_MSGLOG_INT, 0, type, NULL, box);
}

size_t lr_text_read(uint64_t address, void *buffer, size_t size)
{
	if (address < LR_TEXT_BASE || address >= LR_TEXT_BASE + sizeof(block))
		return 0;
	size_t offset = (size_t)(address - LR_TEXT_BASE);
	size_t n = sizeof(block) - offset < size ? sizeof(block) - offset : size;
	memcpy(buffer, (const char *)&block + offset, n);
	return n;
}

uint64_t lr_text_size(void)
{
	return sizeof(block);
}
