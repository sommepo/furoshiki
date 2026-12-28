# The dictionary engine

Furoshiki's own dictionary storage (the plan and its reasons: `docs/dictionary-engine.md`).
Yomitan dictionaries are imported into files of its own, a folder each, and looked up through
one index of the whole library. Plain C++20, zstd and libdeflate: no Qt, so the desktop, Android (through
JNI) and the PS Vita can build the same code.

| File | What |
| --- | --- |
| `library.h/.cpp` | The library: installed dictionaries, display order, enable switches, imports, and lookups |
| `importer.h/.cpp` | Parallel importer: reads zip banks across worker threads and writes dictionary files in order |
| `format.h` | On-disk binary formats and key hashing |
| `zip_reader.h/.cpp` | Memory-mapped zip reader (stored, deflated, and ZIP64) |
| `json.h/.cpp` | Streaming bank row scanner and minimal JSON parser for the engine's metadata files |
| `mapped_file.h/.cpp` | Cross-platform memory-mapped files (reads whole files on PS Vita, where mmap is unavailable) |
| `paged_file.cpp` | The same files read a page at a time through a cache, for the browser add-on (`READER_DICT_PAGED`) |
| `dict.cmake` | Fetches zstd 1.5.7 and libdeflate 1.24 (verified by SHA-256) and builds `reader_zstd`, `reader_libdeflate` and `reader_dict` |

## Testing and verification

- `DictionaryDatabase` (`shared/reader/desktop/dictionary.*`) opens a library when given
  `engine:FOLDER`. Whenever `READER_DICT_ENGINE` is enabled, the full dictionary and popup test
  suite runs against both the engine and SQLite:
  `READER_DICT_BACKEND=engine home/tools/test.sh desktop -- "[dictionary],[popup]"`.
- `[.engine-compare]` (`shared/reader/desktop/tests/dict_engine.cpp`) checks a library against
  a SQLite database of the same dictionaries: every term, definition, frequency, pitch, and
  picture, plus identical lookups, field by field.

## Key differences from SQLite

- Each distinct definition is stored once and compressed with zstd using a dictionary trained on
  a sample of that dictionary's own definitions (skipped when total definition text is under 4 MB).
- Large banks are read in chunks across worker threads with bounded read-ahead (128 MB by default),
  while a single writer appends sequentially.
- Imports are staged in `.import-*` folders and atomically renamed into place when complete;
  abandoned `.import-*` folders older than 24 hours are cleaned up when the library opens.
- Opening a library never deletes a dictionary's folder because `library.json` does not list it.
  Only two things are removed: an abandoned `.import-*` folder, and a folder that `library.json`
  itself records under `"removing"` (written by the same save that stopped listing it, so a
  removal that was interrupted is finished at the next opening). When `library.json` is missing,
  empty, cut short or has no list, the `d<N>` folders that open as dictionaries are listed again
  in import order, all switched on; an unreadable `library.json` is copied to
  `library.json.damaged` before the next save replaces it. A listed dictionary whose files cannot
  be opened is left out of lookups and written back at its place by every save.
- `SetEnabled`, `SetOrder` and `Delete` return false when `library.json` could not be saved. The
  library is then as it was last saved, in memory and on disk, and nothing was removed.
- A zip is refused unless its directory holds the number of records its end record gives: a
  damaged download never replaces an installed dictionary with part of itself. A stored entry is
  refused unless its bytes have the CRC-32 the directory gives. A deflated entry is read when its
  stream ends cleanly at exactly the size the directory gives, **whatever its CRC-32 says**. This
  is on purpose and must stay: published dictionaries carry banks whose recorded CRC is wrong
  while the data is whole (the shoui collection's `[Pitch] NHK 2016` and `[Pitch] 大辞泉`,
  `term_meta_bank_1.json`), Yomitan does not check CRCs (zip.js checks them only when asked) and
  imports them, and 0.6.6 and 0.7.0 refused them as damaged. The test "Zip: a deflated bank whose
  recorded CRC is wrong is still read" holds the rule; change it only with the maintainer's word.
- One shared index (`terms.idx`, `metas.idx`) covers the library. Individual imports and deletions
  do not rebuild it; unindexed dictionaries are queried directly until `Compact()`, which the app
  runs once a batch of imports finishes.

## Benchmark environment variables

- `FUROSHIKI_DICT_EACH=1`: query each dictionary directly instead of using the combined index.
- `FUROSHIKI_DICT_AHEAD_MB`: override the bank read-ahead limit in MB.
- `FUROSHIKI_DICT_LEVEL`: override the zstd compression level (default: 3).
