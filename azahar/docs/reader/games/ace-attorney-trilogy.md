# Phoenix Wright: Ace Attorney Trilogy (3DS)

The Japanese cartridge CTR-P-BHDJ has title ID `0004000000108800`. The profile checks
four instruction words before it reads the dialogue window. It covers dialogue in the
three games. Menus, evidence descriptions and lettering drawn as pictures are outside
its scope.

The message state at `0x003B21AC` has an active bit (`0x800`) and a wait bit (`1`).
Rows start at offsets `0xE0`, `0x2E0` and `0x4E0`. Each 16-byte slot gives the active
bit and glyph index at offset zero and its horizontal position at offset six. The byte
at `0x002B45A0` selects a table from `0x002B85C8`. Each entry points to a UTF-16LE string.

The script emits a page at a wait. Adjacent rows can contain parts of one word, so the
row number positions glyphs without adding a newline. A skipped row, a full-width
indent or sentence-ending punctuation keeps the break. This is a heuristic.

The synthetic `0004000000108800.wrap.rec` checks that 先 and 生 on successive rows form
先生, the break after 。 stays, and all four glyphs retain their positions. This test
uses Furoshiki's replay tool. The change has not been checked in live play.
