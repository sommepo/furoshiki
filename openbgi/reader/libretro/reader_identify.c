/*
 * SPDX-FileCopyrightText: Furoshiki contributors
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * reader_identify.c - which BGI game a folder holds, for Furoshiki's
 * library, before it is played: an engine of its own (OpenBGI_New) reads
 * the folder's programs as the engine's start does (detect.h) and gives
 * the product name the scripts check for, and the programs' hash.
 */
#include <stdio.h>
#include <string.h>

#include "openbgi.h"
#include "bgi/core.h"
#include "bgi/detect.h"
#include "host/os.h"
#include "host/os_common.h"

/* The engine is only asked about the folder: it runs nothing, so its clocks
 * stand still. */
static uint32_t NoTicks(void* user)
{
	(void)user;
	return 0;
}

static int NoPerf(void* user, int64_t* out)
{
	(void)user;
	*out = 0;
	return 0;
}

static void NoTime(void* user, OpenBGI_DateTime_t* out)
{
	(void)user;
	memset(out, 0, sizeof *out);
}

/* `dir` a native path of the game's folder with its separator at the
 * end.  1 with `product` (UTF-8, may be "") and `hash` (16 hex digits)
 * filled, 0 when the folder holds no BGI programs. */
int bgi_reader_identify(const char* dir, char* product, size_t productSize, char* hash, size_t hashSize)
{
	OpenBGI_Host_t host;
	OpenBGI_t* o;
	DetectSet_t set;
	DetectResult_t r;
	int found = 0;

	memset(&host, 0, sizeof host);
	host.size = sizeof host;
	host.api = OPENBGI_API_VERSION;
	host.ticksMs = NoTicks;
	host.perfNs = NoPerf;
	host.localTime = NoTime;
	host.files = OsCommon_Files();
	o = OpenBGI_New(&host);
	if(!o)
		return 0;
	DetectSet_Init(&set);
	if(DetectSet_LoadDirectory(o, &set, dir) > 0 && Detect_Game(o, &set, NULL, "", &r) != DETECT_NONE)
	{
		snprintf(product, productSize, "%s", r.product);
		snprintf(hash, hashSize, "%s", r.hash);
		found = 1;
	}
	DetectSet_Free(&set);
	OpenBGI_Delete(o);
	return found;
}
