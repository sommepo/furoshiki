Furoshiki for the Steam Deck

Install (in Desktop Mode)
1. Unpack this folder into your home folder, for example ~/Applications/Furoshiki.
2. With Steam running, run install.sh in it. It adds Furoshiki to the desktop's menu and to
   Steam's library, with its artwork. It needs no password and changes nothing of SteamOS.
3. Back to Game Mode. Leave Steam's controller layout for Furoshiki as it is: Furoshiki reads
   the back grips and the trackpads itself.

Cores
- The package comes without emulator cores. Setup offers the ones your games need, and
  Settings > Cores lists them all. Downloading one needs an internet connection.

Where things go
- Settings, dictionaries, saves and the log: ~/.local/share/Furoshiki
- BIOS and keys: ~/.local/share/Furoshiki/program/consoles/<console>/system
- Games: anywhere, the SD card too (/run/media/...). Add your game folders in
  Settings > Library > Game folders.

Anki
- In Desktop Mode, install Anki from Discover, open it once, sync your collection and add
  AnkiConnect (Tools > Add-ons > Get Add-ons, code 2055492159).
- In Game Mode, Furoshiki then opens Anki in the background and closes it again when you quit.
  FUROSHIKI_DECK_ANKI=0 %command% in Steam's launch options turns that off. A card made while
  Anki is closed is kept and sent later.

Controls
- The Deck's gamepad works the page and the games. The right trackpad moves the pointer (pressed:
  a click), the left one scrolls.
- L4 pauses the game, L5 pauses stats, R4 opens the Game menu, R5 opens the backlog (Settings >
  Controls > Button mapping changes them).
- Furoshiki's menu over a game: hold View and Menu together, or Escape.

Larger menus and popup: Steam launch options FUROSHIKI_DECK_SCALE=1.25 %command% (none by default;
at 1.25 the settings window is taller than the screen).
Moving the folder: run install.sh again and add it to Steam again. install.sh --remove takes the
menu entry away.
