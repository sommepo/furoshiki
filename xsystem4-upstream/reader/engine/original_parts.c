/* See original_parts.h. The layout is that of GUIEngine in Rance 01 (record version 1); the notes
 * are in reader/engine/original_parts.md. A value whose meaning is not known, or that this engine
 * cannot show, makes the whole record fail. */
#include "original_parts.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

enum {
	RECORD_VERSION = 1,
	XPE_VERSION = 10,
	MAX_UNPACKED = 64 * 1024 * 1024,
	MAX_PARTS = 100000,
	MODEL_PARTS = 11,
	NR_FILE_STATES = 4, // The first is not a display state and stays empty.
	NR_STATES = 3,
	// Sprite and part types in this engine's data (parts_internal.h).
	XPE_SPRITE_NONE = 0,
	XPE_SPRITE_CG = 1,
	XPE_SPRITE_CONSTRUCTION = 7,
	XPE_TYPE_SPRITE = 10,
};

struct reader {
	const uint8_t *data;
	size_t size, pos;
	const char *error;
};

struct writer {
	int32_t *data;
	size_t size, allocated;
	bool failed;
};

struct state {
	int32_t type; // the file's
	int32_t area[4];
	const char *cg; // type 1
	size_t steps_begin, steps_end; // type 8: a range of the writer that keeps the steps
	int32_t nr_steps;
};

struct part {
	int32_t no, parent, cursor_link, clipper;
	int32_t x, y, z, alpha, add[3], mul[3], filter, origin;
	bool show, clickable, pass_cursor, drag, message_window;
	int32_t cursor_sound, click_sound;
	float mag[2], rotation[3];
	struct state states[NR_FILE_STATES];
};

static void fail(struct reader *r, const char *why)
{
	if (!r->error)
		r->error = why;
}

static bool take(struct reader *r, size_t n)
{
	if (r->error)
		return false;
	if (r->size - r->pos < n) {
		fail(r, "the data ends early");
		return false;
	}
	return true;
}

static int32_t read_int(struct reader *r)
{
	if (!take(r, 4))
		return 0;
	const uint8_t *p = r->data + r->pos;
	r->pos += 4;
	return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16
			| (uint32_t)p[3] << 24);
}

static float read_float(struct reader *r)
{
	int32_t i = read_int(r);
	float f;
	memcpy(&f, &i, 4);
	if (!isfinite(f)) {
		fail(r, "a number is not finite");
		return 0;
	}
	return f;
}

static bool read_bool(struct reader *r)
{
	if (!take(r, 1))
		return false;
	uint8_t b = r->data[r->pos++];
	if (b > 1)
		fail(r, "a yes/no value is neither");
	return b;
}

static bool two_bytes(uint8_t c)
{
	return (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc);
}

static const char *read_string(struct reader *r)
{
	if (r->error)
		return "";
	const uint8_t *begin = r->data + r->pos;
	const uint8_t *end = memchr(begin, 0, r->size - r->pos);
	if (!end) {
		fail(r, "a text does not end");
		return "";
	}
	for (const uint8_t *p = begin; p < end; p++) {
		if (*p == 0x80 || *p == 0xa0 || *p > 0xfc || (two_bytes(*p) && ++p == end)) {
			fail(r, "a text that is not Shift-JIS");
			return "";
		}
	}
	r->pos = end - r->data + 1;
	return (const char *)begin;
}

static int32_t read_range(struct reader *r, int32_t min, int32_t max, const char *why)
{
	int32_t v = read_int(r);
	if (v < min || v > max) {
		fail(r, why);
		return min;
	}
	return v;
}

static void read_zeros(struct reader *r, int n, const char *why)
{
	while (n--) {
		if (read_int(r))
			fail(r, why);
	}
}

static void put(struct writer *w, int32_t v)
{
	if (w->failed)
		return;
	if (w->size == w->allocated) {
		size_t allocated = w->allocated ? w->allocated * 2 : 1024;
		int32_t *data = realloc(w->data, allocated * sizeof(int32_t));
		if (!data) {
			w->failed = true;
			return;
		}
		w->data = data;
		w->allocated = allocated;
	}
	w->data[w->size++] = v;
}

static void put_float(struct writer *w, float f)
{
	int32_t i;
	memcpy(&i, &f, 4);
	put(w, i);
}

static void put_string(struct writer *w, const char *s)
{
	for (const uint8_t *p = (const uint8_t *)s; *p; p++) {
		if (two_bytes(*p)) {
			put(w, p[0] | p[1] << 8);
			p++;
		} else {
			put(w, *p);
		}
	}
	put(w, 0);
}

static void put_zeros(struct writer *w, int n)
{
	while (n--)
		put(w, 0);
}

/* One step of a picture that the game draws itself, written in this engine's form. */
static void read_step(struct reader *r, struct writer *w)
{
	static const struct {
		int type;  // in this engine
		int ints;  // whole numbers in the file
		int alpha; // appended where this engine keeps one and the file does not; -1: none
	} plain[] = {
		[0] = { 0, 2, -1 },   // create w h
		[1] = { 1, 2, -1 },   // create without an alpha map
		[3] = { 3, 7, 255 },  // fill x y w h r g b
		[4] = { 4, 8, -1 },   // fill colour and alpha
		[6] = { 12, 8, -1 },  // fill with alpha
		[10] = { 6, 7, 255 }, // rectangle's outline
	};
	int32_t type = read_int(r);
	switch (type) {
	case 0: case 1: case 3: case 4: case 6: case 10:
		put(w, plain[type].type);
		for (int i = 0; i < plain[type].ints; i++) {
			if (type < 2)
				put(w, read_range(r, 1, 16384, "a drawn picture's size"));
			else if (i < 4)
				put(w, read_int(r));
			else
				put(w, read_range(r, 0, 255, "a drawing step's colour"));
		}
		if (plain[type].alpha >= 0)
			put(w, plain[type].alpha);
		break;
	case 2: // a picture file
		put(w, 2);
		put_string(w, read_string(r));
		break;
	case 5: // fill the alpha map: x y w h, alpha
		put(w, 5);
		for (int i = 0; i < 4; i++)
			put(w, read_int(r));
		put_zeros(w, 3);
		put(w, read_range(r, 0, 255, "a drawing step's alpha"));
		break;
	case 7: // text drawn over the picture
	case 8: { // text copied into it
		int32_t x = read_int(r), y = read_int(r);
		const char *text = read_string(r);
		int32_t face = read_int(r);
		int32_t size = read_range(r, 1, 1024, "a drawn text's size");
		int32_t color[3], edge_color[3];
		for (int i = 0; i < 3; i++)
			color[i] = read_range(r, 0, 255, "a drawn text's colour");
		float bold = read_float(r);
		for (int i = 0; i < 3; i++)
			edge_color[i] = read_range(r, 0, 255, "a drawn text's edge colour");
		float edge = read_float(r);
		int32_t char_space = read_int(r), line_space = read_int(r);
		put(w, type == 7 ? 9 : 10);
		put_string(w, text);
		put(w, x);
		put(w, y);
		put(w, line_space);
		put(w, face);
		put_float(w, size);
		put_float(w, bold);
		put(w, 0); // weight
		for (int i = 0; i < 4; i++)
			put_float(w, edge);
		for (int i = 0; i < 3; i++)
			put(w, color[i]);
		put(w, 255);
		for (int i = 0; i < 3; i++)
			put(w, edge_color[i]);
		put(w, 255);
		put_float(w, 1); // scale
		put_float(w, 1); // scale of spaces
		put_float(w, char_space);
		break;
	}
	default:
		fail(r, "a drawing step of an unsupported kind");
	}
}

static void read_state(struct reader *r, struct state *s, struct writer *steps, bool display)
{
	s->type = read_int(r);
	s->cg = "";
	if (s->type == 1) {
		s->cg = read_string(r);
		read_zeros(r, 1, "a picture's unknown value");
	} else if (s->type == 8 && display) {
		s->nr_steps = read_range(r, 0, 10000, "a drawn picture's step count");
		s->steps_begin = steps->size;
		for (int i = 0; i < s->nr_steps && !r->error; i++)
			read_step(r, steps);
		s->steps_end = steps->size;
	} else {
		fail(r, "a state of an unsupported kind");
	}
	for (int i = 0; i < 4; i++)
		s->area[i] = read_range(r, 0, 16384, "a surface area");
	if (!display && (*s->cg || s->area[0] || s->area[1] || s->area[2] || s->area[3]))
		fail(r, "the state before the first is in use");
}

static void read_part(struct reader *r, struct part *p, struct writer *steps)
{
	p->no = read_range(r, 1, INT32_MAX, "a part's number");
	if (!read_bool(r))
		fail(r, "a part without a model");
	if (read_int(r) != -1)
		fail(r, "a part's delegate");
	if (read_int(r) != MODEL_PARTS)
		fail(r, "a part of an unsupported kind");
	p->parent = read_range(r, 0, INT32_MAX, "a parent's number");
	p->cursor_link = read_range(r, 0, INT32_MAX, "a linked part's number");
	p->clipper = read_range(r, 0, INT32_MAX, "a clipping part's number");
	p->x = read_int(r);
	p->y = read_int(r);
	p->z = read_int(r);
	p->show = read_bool(r);
	p->alpha = read_range(r, 0, 255, "a part's alpha");
	for (int i = 0; i < 3; i++)
		p->add[i] = read_range(r, 0, 255, "a part's added colour");
	for (int i = 0; i < 3; i++)
		p->mul[i] = read_range(r, 0, 255, "a part's multiplied colour");
	p->filter = read_range(r, 0, 2, "a part's draw filter");
	p->origin = read_range(r, 1, 9, "a part's origin");
	p->clickable = read_bool(r);
	p->pass_cursor = read_bool(r);
	p->drag = read_bool(r);
	read_zeros(r, 16, "a part's motion");
	read_zeros(r, 2, "a part's shake");
	read_zeros(r, 2, "a part's unknown pair");
	p->cursor_sound = read_range(r, 0, INT32_MAX, "a part's cursor sound");
	p->click_sound = read_range(r, 0, INT32_MAX, "a part's click sound");
	p->mag[0] = read_float(r);
	p->mag[1] = read_float(r);
	for (int i = 0; i < 3; i++)
		p->rotation[i] = read_float(r);
	p->message_window = read_bool(r);
	if (read_bool(r))
		fail(r, "a part that finds the cursor by its pixels");
	read_range(r, NR_FILE_STATES, NR_FILE_STATES, "a part's state count");
	read_zeros(r, 6, "a part's picture motion");
	read_zeros(r, 2, "a part's second unknown pair");
	read_range(r, NR_FILE_STATES, NR_FILE_STATES, "a part's picture count");
	for (int i = 0; i < NR_FILE_STATES && !r->error; i++)
		read_state(r, &p->states[i], steps, i > 0);
}

static int compare_parts(const void *a, const void *b)
{
	int32_t x = ((const struct part *)a)->no, y = ((const struct part *)b)->no;
	return (x > y) - (x < y);
}

static struct part *find_part(struct part *parts, int nr_parts, int32_t no)
{
	struct part key = { .no = no };
	return bsearch(&key, parts, nr_parts, sizeof(struct part), compare_parts);
}

/* The parts that others name must exist, and no part may be inside itself. */
static void check_links(struct reader *r, struct part *parts, int nr_parts)
{
	for (int i = 0; i < nr_parts; i++) {
		struct part *p = &parts[i];
		if (i && parts[i - 1].no == p->no)
			fail(r, "two parts with one number");
		if ((p->cursor_link && !find_part(parts, nr_parts, p->cursor_link))
				|| (p->clipper && !find_part(parts, nr_parts, p->clipper)))
			fail(r, "a link to a part that is not there");
		int depth = 0;
		for (int32_t no = p->parent; no; ) {
			struct part *parent = find_part(parts, nr_parts, no);
			if (!parent) {
				fail(r, "a parent that is not there");
				break;
			}
			if (++depth > 64) {
				fail(r, "parts inside themselves");
				break;
			}
			no = parent->parent;
		}
		if (r->error)
			return;
	}
}

static struct part *read_record(struct reader *r, struct writer *steps, int *nr_parts)
{
	read_range(r, RECORD_VERSION, RECORD_VERSION, "a record of another version");
	read_zeros(r, 2, "the record's unknown pair");
	read_zeros(r, 3, "a waiting event");
	read_zeros(r, 1, "the record's unknown value");
	// Which numbers from 1000001000 are taken. This engine looks for a free one by itself.
	int32_t n = read_range(r, 0, MAX_PARTS, "the count of taken numbers");
	while (n-- > 0 && !r->error)
		read_range(r, 0, 1, "a taken number's mark");
	read_range(r, 1, 1, "more than one controller");
	read_int(r); // The controller's own number, from the same range. Nothing here uses it.
	if (read_bool(r) || read_bool(r))
		fail(r, "a controller's setting");
	read_zeros(r, 2, "a controller's unknown pair");

	int32_t slots = read_range(r, 0, MAX_PARTS, "the count of parts");
	// An empty place takes 4 bytes, so the count cannot be more than the data has room for.
	if (r->error || (size_t)slots > (r->size - r->pos) / 4) {
		fail(r, "the data ends early");
		return NULL;
	}
	struct part *parts = calloc(slots ? slots : 1, sizeof(struct part));
	if (!parts) {
		fail(r, "no memory");
		return NULL;
	}
	int count = 0;
	for (int i = 0; i < slots && !r->error; i++) {
		if (read_range(r, 0, 1, "a part's mark"))
			read_part(r, &parts[count++], steps);
	}
	read_zeros(r, 1, "a waiting message");
	if (!r->error && r->pos != r->size)
		fail(r, "data after the end");
	if (!r->error) {
		qsort(parts, count, sizeof(struct part), compare_parts);
		check_links(r, parts, count);
	}
	*nr_parts = count;
	return parts;
}

static void put_params(struct writer *w, const struct part *p)
{
	put(w, p->z);
	put(w, p->x);
	put(w, p->y);
	put(w, p->show);
	put(w, p->alpha);
	put_float(w, p->mag[0]);
	put_float(w, p->mag[1]);
	for (int i = 0; i < 3; i++)
		put_float(w, p->rotation[i]);
	for (int i = 0; i < 3; i++)
		put(w, p->add[i]);
	put(w, 0);
	for (int i = 0; i < 3; i++)
		put(w, p->mul[i]);
	put(w, 255);
	put(w, p->clipper);
}

static void put_state(struct writer *w, const struct state *s, const struct writer *steps)
{
	bool area = s->area[0] || s->area[1] || s->area[2] || s->area[3];
	int type = s->type == 8 ? XPE_SPRITE_CONSTRUCTION
		: *s->cg || area ? XPE_SPRITE_CG : XPE_SPRITE_NONE;
	put(w, type);
	// Width, height, offset and hitbox: the loader works them out from the picture.
	put_zeros(w, 8);
	for (int i = 0; i < 4; i++)
		put(w, s->area[i]);
	if (type == XPE_SPRITE_CG) {
		put(w, 0); // number: the picture is found by its name
		put_string(w, s->cg);
	} else if (type == XPE_SPRITE_CONSTRUCTION) {
		put(w, s->nr_steps);
		for (size_t i = s->steps_begin; i < s->steps_end; i++)
			put(w, steps->data[i]);
	}
}

static void put_part(struct writer *w, const struct part *p, int32_t linked_from,
		const struct writer *steps)
{
	put(w, p->no);
	put(w, 0); // display state: the default one
	for (int i = 1; i < NR_FILE_STATES; i++)
		put_state(w, &p->states[i], steps);
	put_params(w, p);
	put_params(w, p); // with the parents' values, which the engine works out after loading
	put(w, p->parent ? p->parent : -1);
	put(w, -1); // delegate
	put(w, 0); // flipped picture
	put(w, p->clickable);
	put(w, p->cursor_sound ? p->cursor_sound : -1);
	put(w, p->click_sound ? p->click_sound : -1);
	put(w, p->origin);
	put(w, p->cursor_link ? p->cursor_link : -1);
	put(w, linked_from);
	put(w, p->filter);
	put(w, p->message_window);
	put(w, 0); // controller
	put(w, p->pass_cursor);
	put(w, 0); // locked input state
	put_zeros(w, 4); // margins
	put(w, p->drag);
	put_zeros(w, NR_STATES); // sound names
	put(w, 1); // part of a save
	put(w, 0); // motions
	put(w, 0); // checkbox that shows the part
	put(w, XPE_TYPE_SPRITE);
}

bool original_parts_match(const int32_t *data, size_t size)
{
	// The length, then a zlib header with a 32 KB window, whose first two bytes divide by 31.
	if (!data || size < 3 || data[0] <= 0 || data[0] > MAX_UNPACKED)
		return false;
	uint32_t head = (uint32_t)data[1];
	return (head & 0xff) == 0x78 && ((head & 0xff) << 8 | (head >> 8 & 0xff)) % 31 == 0;
}

static uint8_t *unpack(const int32_t *data, size_t size, const char **reason)
{
	size_t packed_size = (size - 1) * 4;
	uint8_t *packed = malloc(packed_size);
	uint8_t *out = malloc((size_t)data[0]);
	z_stream z = { 0 };
	bool ok = false;
	if (packed && out && packed_size <= MAX_UNPACKED && inflateInit(&z) == Z_OK) {
		for (size_t i = 0; i < packed_size; i++)
			packed[i] = (uint32_t)data[1 + i / 4] >> (i % 4 * 8);
		z.next_in = packed;
		z.avail_in = packed_size;
		z.next_out = out;
		z.avail_out = data[0];
		// The stream ends with the array, except for the zeros that fill its last int.
		ok = inflate(&z, Z_FINISH) == Z_STREAM_END && z.avail_out == 0 && z.avail_in < 4;
		for (size_t i = packed_size - z.avail_in; ok && i < packed_size; i++)
			ok = !packed[i];
		inflateEnd(&z);
	}
	free(packed);
	if (!ok) {
		free(out);
		*reason = "the packed data is damaged";
		return NULL;
	}
	return out;
}

int32_t *original_parts_to_xpe(const int32_t *data, size_t size, size_t *size_out,
		const char **reason)
{
	const char *ignored;
	if (!reason)
		reason = &ignored;
	*reason = NULL;
	*size_out = 0;
	if (!original_parts_match(data, size)) {
		*reason = "not the Windows program's data";
		return NULL;
	}
	uint8_t *record = unpack(data, size, reason);
	if (!record)
		return NULL;

	struct reader r = { .data = record, .size = data[0] };
	struct writer steps = { 0 }, w = { 0 };
	int nr_parts = 0;
	struct part *parts = read_record(&r, &steps, &nr_parts);
	if (!r.error && steps.failed)
		fail(&r, "no memory");
	int32_t *linked_from = r.error ? NULL : malloc((nr_parts + 1) * sizeof(int32_t));
	if (!r.error && !linked_from)
		fail(&r, "no memory");
	if (!r.error) {
		for (int i = 0; i < nr_parts; i++)
			linked_from[i] = -1;
		for (int i = 0; i < nr_parts; i++) {
			if (parts[i].cursor_link)
				linked_from[find_part(parts, nr_parts, parts[i].cursor_link) - parts] = parts[i].no;
		}
		put_string(&w, "XPE");
		put(&w, XPE_VERSION);
		put(&w, 0); // numeral fonts
		put(&w, 0); // active controller
		put(&w, 1); // controllers
		put(&w, nr_parts);
		for (int i = 0; i < nr_parts; i++)
			put_part(&w, &parts[i], linked_from[i], &steps);
		if (w.failed)
			fail(&r, "no memory");
	}
	free(linked_from);
	free(parts);
	free(steps.data);
	free(record);
	if (r.error) {
		free(w.data);
		*reason = r.error;
		return NULL;
	}
	*size_out = w.size;
	return w.data;
}
