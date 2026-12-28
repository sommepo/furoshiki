/* Reads the parts that a Windows System 4 game keeps in its own saves.
 *
 * GUIEngine.Save of the Windows program gives the game's script an array of ints: the length of the
 * data, then the data as a zlib stream. This engine writes an array of another form ("XPE"), and
 * reads only that. original_parts_to_xpe() translates the first form into the second in memory.
 */
#ifndef READER_ORIGINAL_PARTS_H
#define READER_ORIGINAL_PARTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* True if the array has the outer form of the Windows program's data. */
bool original_parts_match(const int32_t *data, size_t size);

/* Returns a new array ("XPE", version 10; free() it) and its length, or NULL with a reason if any
 * of the data is not understood. Nothing outside the function changes. */
int32_t *original_parts_to_xpe(const int32_t *data, size_t size, size_t *size_out,
		const char **reason);

#endif
