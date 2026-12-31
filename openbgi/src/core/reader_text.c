/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * reader_text.c - (Reader fork) writes the text block of reader_text.h
 *
 * Everything here runs on the engine's thread: the hooks in the text
 * output (wait_text.c), the picture-slot text (bmptext.c) and the window
 * (window_text.c), and the host's frame.  Without BGI_READER the file is
 * empty but for one declaration.
 */
#include "bgi/reader_text.h"

typedef int BgiReaderUnused_t; /* (keeps the file a translation unit without BGI_READER) */

#ifdef BGI_READER

#include <string.h>

#include "bgi/core.h"
#include "bgi/sjis.h"
#include "bgi/gfx/text.h"
#include "bgi/gfx/window.h"

typedef struct BgiReaderBlock
{
	BgiReaderHeader_t header;
	BgiReaderSlot_t slots[BGI_READER_SLOTS];
} BgiReaderBlock_t;

static BgiReaderBlock_t gBlock;
void (*BgiReader_OnFrame)(int viewW, int viewH);
void (*BgiReader_OnStarting)(void);
void (*BgiReader_RunRows)(BgiReaderRowsFn_t fn, void* arg, int rows);

#define WINDOW_IDS 64
static const void* gWindows[WINDOW_IDS];

void BgiReader_Reset(void)
{
	memset(&gBlock, 0, sizeof gBlock);
	memset(gWindows, 0, sizeof gWindows);
	gBlock.header.magic = BGI_READER_MAGIC;
	gBlock.header.version = BGI_READER_VERSION;
	gBlock.header.slotCount = BGI_READER_SLOTS;
	gBlock.header.slotSize = (uint32_t)sizeof(BgiReaderSlot_t);
}

// a small number for a window, the same while the window lives (the oldest is given up when all are taken)
static int WindowId(const void* win)
{
	static int next;
	int i;
	for(i = 0; i < WINDOW_IDS; i++)
		if(gWindows[i] == win)
			return i + 1;
	for(i = 0; i < WINDOW_IDS; i++)
		if(!gWindows[i])
			break;
	if(i == WINDOW_IDS)
		i = next++ % WINDOW_IDS;
	gWindows[i] = win;
	return i + 1;
}

static void View(OpenBGI_t* o)
{
	gBlock.header.viewW = o->screen.pic.w;
	gBlock.header.viewH = o->screen.pic.h;
}

// the next slot, emptied; its serial is set by Publish once it is filled
static BgiReaderSlot_t* NewSlot(OpenBGI_t* o, uint32_t kind)
{
	uint32_t serial = gBlock.header.serial + 1;
	BgiReaderSlot_t* s = &gBlock.slots[serial % BGI_READER_SLOTS];
	if(gBlock.header.magic != BGI_READER_MAGIC)
		BgiReader_Reset();
	View(o);
	s->serial = 0; // (being written)
	s->kind = kind;
	s->window = 0;
	s->value = 0;
	memset(s->box, 0, sizeof s->box);
	s->glyphCount = 0;
	s->textBytes = 0;
	s->vertical = 0;
	s->text[0] = 0;
	return s;
}

static void Publish(BgiReaderSlot_t* s)
{
	gBlock.header.serial++;
	s->serial = gBlock.header.serial;
}

// the length in bytes of the character at p in the scripts' encoding
static int CharLen(OpenBGI_t* o, const char* p)
{
	if(!*p)
		return 0;
	if(o->enc.textUtf8)
	{ // Utf8_SeqLen is 0 for an ASCII byte and for a byte that starts no sequence: one byte
		int n = Utf8_SeqLen((const uint8_t*)p);
		return n ? n : 1;
	}
	return Sjis_IsLead((uint8_t)p[0]) && p[1] ? 2 : 1;
}

// appends the character at p (n bytes) as UTF-8; 0 when it does not fit
static int AppendChar(OpenBGI_t* o, BgiReaderSlot_t* s, const char* p, int n)
{
	char in[8], out[16];
	size_t len;
	if(n <= 0 || n > 4)
		return 0;
	memcpy(in, p, (size_t)n);
	in[n] = 0;
	len = Sjis_ToUtf8(in, out, sizeof out, o->enc.textUtf8);
	if(len == 0 || s->textBytes + len + 1 > BGI_READER_TEXT)
		return 0;
	memcpy(s->text + s->textBytes, out, len);
	s->textBytes += (uint32_t)len;
	s->text[s->textBytes] = 0;
	return 1;
}

static void AppendNewLine(BgiReaderSlot_t* s)
{
	if(s->textBytes == 0 || s->text[s->textBytes - 1] == '\n' || s->textBytes + 2 > BGI_READER_TEXT)
		return;
	s->text[s->textBytes++] = '\n';
	s->text[s->textBytes] = 0;
}

void BgiReader_Message(OpenBGI_t* o, Window_t* win, const char* str, const RichChar_t* head, int scrollY)
{
	BgiReaderSlot_t* s;
	const RichChar_t* c;
	const RichChar_t* prev = NULL;
	int32_t pos[2];
	Rect_t text;
	size_t strLen;
	int vertical;

	if(!win || !str)
		return;
	// the layout skips one control byte in front of the text and counts the glyphs' offsets
	// after it: 4 .. 8 a hung bracket; across (Text_LayoutCoreH) also 2 underline and 3 (1.529 on) a
	// bracket not measured
	vertical = Window_GetDrawStyle(win) == 1;
	if((str[0] >= 4 && str[0] <= 8) || (!vertical && (str[0] == 2 || (str[0] == 3 && o->engine.profile->gen >= GEN_1_529))))
		str++;
	strLen = strlen(str);
	s = NewSlot(o, BGI_READER_MESSAGE);
	s->window = WindowId(win);
	s->vertical = vertical;
	win->obj.vt->getDrawPos(o, &win->obj, pos);
	Window_TextScreenRect(o, win, &text);
	s->box[0] = text.l;
	s->box[1] = text.t;
	s->box[2] = text.r - text.l + 1;
	s->box[3] = text.b - text.t + 1;
	for(c = head; c; c = c->next)
	{
		int n;
		if(c->kind == 2 || c->srcOfs < 0 || (size_t)c->srcOfs >= strLen)
			continue; // ruby, or a glyph of no character of the string
		if(prev && (s->vertical ? c->x < prev->x - prev->glyph.w / 2 : c->y > prev->y + prev->glyph.h / 2))
			AppendNewLine(s);
		n = CharLen(o, str + c->srcOfs);
		if(s->glyphCount >= BGI_READER_GLYPHS || !AppendChar(o, s, str + c->srcOfs, n))
			break;
		s->glyphs[s->glyphCount][0] = pos[0] + c->x;
		s->glyphs[s->glyphCount][1] = pos[1] + c->y - scrollY;
		s->glyphs[s->glyphCount][2] = c->glyph.w;
		s->glyphs[s->glyphCount][3] = c->glyph.h;
		s->glyphCount++;
		prev = c;
	}
	Publish(s);
}

void BgiReader_Surface(OpenBGI_t* o, int bmp, int x, int y, const char* str)
{
	BgiReaderSlot_t* s;
	const char* p;
	if(!str)
		return;
	s = NewSlot(o, BGI_READER_SURFACE);
	s->value = bmp;
	s->box[0] = x;
	s->box[1] = y;
	for(p = str; *p;)
	{
		int n = CharLen(o, p);
		if(*p == '\r' || *p == '\n')
			AppendNewLine(s);
		else if(!AppendChar(o, s, p, n))
			break;
		p += n > 0 ? n : 1;
	}
	Publish(s);
}

void BgiReader_Clear(OpenBGI_t* o, Window_t* win)
{
	BgiReaderSlot_t* s = NewSlot(o, BGI_READER_CLEAR);
	s->window = WindowId(win);
	Publish(s);
}

unsigned (*BgiReader_FramesDue)(void);

void BgiReader_Frame(void)
{
	if(gBlock.header.magic != BGI_READER_MAGIC)
		BgiReader_Reset();
	gBlock.header.frame++;
	if(BgiReader_OnFrame)
		BgiReader_OnFrame(gBlock.header.viewW, gBlock.header.viewH);
}

size_t BgiReader_Read(uint64_t address, void* buffer, size_t size)
{
	uint64_t at;
	if(address < BGI_READER_BASE || address >= BGI_READER_BASE + sizeof gBlock)
		return 0;
	at = address - BGI_READER_BASE;
	if(size > sizeof gBlock - at)
		size = (size_t)(sizeof gBlock - at);
	memcpy(buffer, (const char*)&gBlock + at, size);
	return size;
}

uint64_t BgiReader_Size(void)
{
	return sizeof gBlock;
}

#endif
