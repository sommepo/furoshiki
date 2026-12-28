/* For test_original_parts.py: translates each array of standard input (its length, then its ints)
 * and writes the result (its length, then its ints), or -1 and the reason's length and text. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/original_parts.h"

int main(void)
{
	int32_t n;
	while (fread(&n, 4, 1, stdin) == 1) {
		int32_t *in = malloc(n ? n * 4 : 1); // exact, so that a read past the end is caught
		if (fread(in, 4, n, stdin) != (size_t)n)
			return 1;
		size_t size;
		const char *reason;
		int32_t *out = original_parts_to_xpe(in, n, &size, &reason);
		int32_t head = out ? (int32_t)size : -1;
		fwrite(&head, 4, 1, stdout);
		if (out) {
			fwrite(out, 4, size, stdout);
		} else {
			int32_t length = strlen(reason);
			fwrite(&length, 4, 1, stdout);
			fwrite(reason, 1, length, stdout);
		}
		free(out);
		free(in);
	}
	return 0;
}
