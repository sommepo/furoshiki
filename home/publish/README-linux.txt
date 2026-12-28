Furoshiki @VERSION@ for Linux (x86-64)

To start
  1. Unpack the tarball anywhere you like and run Furoshiki/reader-home
     (from a terminal: ./Furoshiki/reader-home; --window keeps it out of full screen).
  2. Setup asks for your game folders, then offers the cores those games need. The package
     comes without cores: download them there (this needs an internet connection), or later
     in Settings > Cores.
  3. Say yes when it offers recommended dictionaries (JMdict, KANJIDIC and Jiten, free, ~24 MB),
     or choose your own Yomitan dictionaries. Lookups need one.
  4. To add a game later, choose "Add game" and pick a disc image, a folder of games, or a
     game window. Matching game scripts are installed automatically.
  5. For Anki cards: open Anki with the AnkiConnect add-on (code 2055492159), then
     Settings > Anki > Anki setup.

It needs an X11 desktop (or Xwayland), glibc 2.38 or newer, working OpenGL and Vulkan
drivers, PulseAudio or PipeWire for sound, and fontconfig with a Japanese font
(Noto Sans CJK JP, for example). Everything else it needs is in its lib folder.

Your settings, dictionaries, saves and BIOS files are kept in ~/.local/share/Furoshiki
(or $XDG_DATA_HOME/Furoshiki), so a new version can be unpacked over the old one.
A console's BIOS can go in Games/BIOS/<System> beside your games (PS1, PS2, Dreamcast,
3DS, Vita) or in ~/.local/share/Furoshiki/program/consoles/<console>/system.

The guide, the list of supported games and help:
  https://github.com/sommepo/furoshiki

COPYING.txt, NOTICES.txt and the licenses folder say under which licences the program is
published, and NOTICES.txt lists each core's licence. SOURCE.txt says where the source code is.
