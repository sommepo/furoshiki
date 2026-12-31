// Made by tools/popup.py from shared/popup/. Do not edit.
static const char* const PopupPage = R"popup(<!doctype html>
<!-- SPDX-FileCopyrightText: Readers contributors
     SPDX-License-Identifier: GPL-2.0-or-later
     The dictionary popup as a page: README.md here says how it is drawn and what each class is.
     tools/popup.py puts base.css and the scripts into this page for the desktop (popup_page.inc);
     the Android app loads the files from its assets. -->
<html lang="ja">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Base popup layout and default "console" theme using the console's palette passed via CSS custom
   properties (Style:: on desktop, ReaderStyle on Android). A theme (themes/*.css) loads after
   this, followed by custom user CSS. */
:root {
  --text: #ffffff;
  --dim: #b4b4c0;
  --accent: #9fd0ff;
  --ground: rgba(20, 20, 28, 0.94);
  --edge: #8888a0;
  --box: #2f5bc8;
  --box-pressed: #1e3c8a;
  --sign: #ffffff;
  --book: #ffffff;
  --scale: 1;
  /* Appearance settings (Reader.show's model.look): background opacity (1 uses the theme's
     default) and corner radius. Themes set --ground and --radius; .popup reads them through
     these variables so appearance sliders work across all themes. */
  --opacity: 1;
  --radius: 4px;
  --font: "Noto Sans JP", "Noto Sans CJK JP", "Yu Gothic UI", "Meiryo", sans-serif;
}
html, body { margin: 0; padding: 0; background: transparent; overflow: hidden; }
/* The popup above its word (Reader.anchor("bottom")): the box keeps to the window's bottom edge,
   next to the word, while its height eases (Reader.easeInPage). */
html.anchor-bottom body { display: flex; flex-direction: column; justify-content: flex-end; height: 100vh; }
/* The page in a window that covers the game and never moves (Reader.stage): the box is placed in it
   by the page, cut at its edges as a window would cut it. */
.stage { position: absolute; left: 0; top: 0; overflow: clip; }
.stage-box { position: absolute; overflow: clip; isolation: isolate; }
.staged .popup { max-height: var(--room, 100vh); }
.behind { position: absolute; inset: 0; z-index: -1; }
.closed .stage { display: none; }
body { font-family: var(--font); color: var(--text); -webkit-user-select: none; user-select: none; }
.popup {
  box-sizing: border-box;
  max-height: 100vh;
  overflow-y: auto;
  background: color-mix(in srgb, var(--ground) calc(var(--opacity) * 100%), transparent);
  border: 1px solid var(--edge);
  border-radius: var(--radius);
  padding: calc(5px * var(--scale)) calc(5px * var(--scale)) calc(4px * var(--scale)) calc(7px * var(--scale));
  font-size: calc(13px * var(--scale));
  line-height: 1.35;
}
/* No mouse pointer over the popup until the mouse moves (Reader.setPointerHidden). */
.pointer-hidden, .pointer-hidden * { cursor: none !important; }
/* The controller is in the popup, no longer on the game's text (Reader.setInside). Inside the edge,
   because the popup fills its window. */
.popup.pad.inside {
  outline: calc(2px * var(--scale)) solid color-mix(in srgb, var(--accent) 55%, transparent);
  outline-offset: calc(-2px * var(--scale));
}
/* A one-pixel outline in the look's own ground round all the popup's text, as subtitles have: on a
   see-through popup over a light scene the text keeps its contrast. Invisible on a solid popup.
   --halo is the ground without its alpha (popup.js, seeThroughGround). */
.popup { text-shadow: 1px 0 var(--halo, transparent), -1px 0 var(--halo, transparent),
  0 1px var(--halo, transparent), 0 -1px var(--halo, transparent); }
.key-mark, .tab.inked, .card, .own-ground { text-shadow: none; }
.popup.translucent {
  -webkit-backdrop-filter: blur(8px);
  backdrop-filter: blur(8px);
}
/* Disable CSS backdrop-filter by default: in the apps, the game runs in a separate window or
   surface behind the WebView so CSS backdrop-filter has nothing to blur (hosts paint blurred game
   content behind the popup directly), and software backdrop blur severely drops animation frame
   rates. Browser previews that composite over background content set html.blur-behind to keep it. */
html:not(.blur-behind) .popup, html:not(.blur-behind) .popup.translucent {
  -webkit-backdrop-filter: none; backdrop-filter: none;
}
/* The scroll bar is part of the popup, not a thing beside it: no track, no buttons, hidden at
   rest and shown only while actively scrolling. (No scrollbar-width or scrollbar-color here: with
   either, Chromium draws its own bar with a track and passes these rules over.) */
.popup::-webkit-scrollbar { width: 7px; height: 7px; background: transparent; }
.popup::-webkit-scrollbar-track, .popup::-webkit-scrollbar-corner { background: transparent; }
.popup::-webkit-scrollbar-button { display: none; width: 0; height: 0; }
.popup::-webkit-scrollbar-thumb {
  background: transparent;
  background-clip: padding-box;
  border: 2px solid transparent;
  border-radius: 4px;
}
.popup.scrolling::-webkit-scrollbar-thumb { background-color: color-mix(in srgb, var(--text) 34%, transparent); }
.popup::-webkit-scrollbar-thumb:active { background-color: color-mix(in srgb, var(--text) 52%, transparent); }
.entry { position: relative; padding: 3px 0 4px; }
.entry + .entry { border-top: 1px solid var(--edge); }
.head { display: flex; flex-wrap: wrap; align-items: baseline; gap: 0 0.6em; }
/* An entry taller than the popup keeps its headline in sight: it stays at the top (under the tab
   row where that stays too) while the meanings go on under it. What has gone under it is cut
   away by the script (pin(), a clip-path on each part), so that nothing shows through a popup
   that is not solid, whatever the theme's ground is. */
.entry > .head { position: sticky; top: var(--pin, 0px); z-index: 2; }
.headword { font-size: calc(17px * var(--scale)); font-weight: 600; ruby-position: over; ruby-align: center; }
/* The reading in the text's own colour, as the headword: small kana in a muted colour fades into
   the scene behind a see-through popup. */
.headword rt { display: none; font-size: 0.62em; font-weight: 400; color: var(--text); }
.reading, .frequency, .lookups, .number, .notes, .dictionary-name, .pitch { color: var(--dim); font-size: calc(11px * var(--scale)); }
.reasons, .pitch { color: var(--accent); font-size: calc(11px * var(--scale)); }
/* An inflected word's label opens into the word's parts (popup.js, breakdown). */
button.reasons {
  font: inherit; font-size: calc(11px * var(--scale)); letter-spacing: inherit; text-transform: inherit; text-align: left;
  background: none; border: 0; margin: calc(-6px * var(--scale)) 0; padding: calc(6px * var(--scale)) 0; cursor: pointer;
}
.reasons-said { text-decoration: underline dotted color-mix(in srgb, currentColor 65%, transparent); text-underline-offset: 0.3em; }
.breakdown { margin: calc(6px * var(--scale)) 0 calc(8px * var(--scale)); }
/* Closed: out of the layout, still drawn where it was while the meanings go back over it. */
.breakdown.leaving { position: absolute; left: 0; right: 0; margin: 0; pointer-events: none; }
.parts { display: flex; flex-wrap: wrap; align-items: stretch; gap: calc(3px * var(--scale)) calc(4px * var(--scale)); }
.part {
  display: flex; flex-direction: column; font: inherit; color: var(--text); text-align: left;
  background: none; border: 0; border-bottom: calc(2px * var(--scale)) solid var(--edge);
  padding: 0 calc(5px * var(--scale)) calc(3px * var(--scale)); cursor: pointer;
}
.part.stem { cursor: default; border-color: transparent; color: var(--dim); padding-left: 0; }
.part.on { border-color: var(--accent); }
.part-text { font-size: calc(16px * var(--scale)); font-weight: 500; line-height: 1.4; }
.part-means { font-size: calc(11px * var(--scale)); line-height: 1.35; min-height: 1.35em; color: var(--dim); white-space: nowrap; }
.part.on .part-means { color: var(--text); }
.part-says { margin-top: calc(6px * var(--scale)); font-size: calc(12.5px * var(--scale)); line-height: 1.5; }
.part-says b { font-weight: 600; margin-right: 0.6em; }
html.android .popup:not(.pad) .part { min-width: calc(40px * var(--scale)); padding-block: calc(4px * var(--scale)); }
html.android .popup:not(.pad) .part.stem { min-width: 0; }
.entry.unknown .headword {
  background: color-mix(in srgb, var(--accent) 19%, transparent);
  box-shadow: inset 0 -2px 0 color-mix(in srgb, var(--accent) 63%, transparent);
  border-radius: 4px;
  padding: 0 3px;
}
.popup.no-mark .entry.unknown .headword { background: none; box-shadow: none; padding: 0; text-decoration: none; border-bottom: none; color: inherit; }
.tags { display: inline-flex; flex-wrap: wrap; gap: 4px; }
.tag { font-size: calc(11px * var(--scale)); color: var(--dim); }
.tag-name::after { content: " "; }
/* A name in the running game (its names dictionary): the accent's colour, in every theme. */
.tag.name { color: var(--accent); border: 1px solid color-mix(in srgb, var(--accent) 55%, transparent); border-radius: 3px; padding: 0 4px; }
.senses { list-style: none; margin: 0; padding: 0; }
/* How often the word was looked up: one line under the definition, cut with an ellipsis. */
.lookups { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; margin-top: calc(3px * var(--scale)); }
/* Where the app can say in which lines the word was read before (model.earlier), that line opens
   them under it, as an inflected word's label opens its parts. */
button.lookups {
  display: flex; align-items: center; max-width: 100%; box-sizing: border-box; font-family: inherit; text-align: left;
  background: none; border: 0; padding: calc(4px * var(--scale)) 0; margin-bottom: calc(-4px * var(--scale)); cursor: pointer;
}
.lookups-said {
  overflow: hidden; text-overflow: ellipsis;
  text-decoration: underline dotted color-mix(in srgb, currentColor 65%, transparent); text-underline-offset: 0.3em;
  padding-bottom: 0.25em; margin-bottom: -0.25em;
}
button.lookups:hover, button.lookups.open { color: var(--text); }
.earlier {
  margin: calc(7px * var(--scale)) 0 calc(4px * var(--scale));
  border-left: 1px solid var(--edge); padding-left: calc(3px * var(--scale));
}
.earlier-line { padding: calc(4px * var(--scale)) calc(6px * var(--scale)) calc(5px * var(--scale)) calc(8px * var(--scale)); border-radius: 3px; }
.earlier-line + .earlier-line { margin-top: calc(2px * var(--scale)); }
.earlier-line.leads { cursor: pointer; }
.earlier-line.leads:hover, .earlier-line.pad-at { background: color-mix(in srgb, var(--text) 9%, transparent); }
.earlier-head {
  display: flex; align-items: center; gap: calc(9px * var(--scale)); color: var(--dim);
  font-size: calc(10.5px * var(--scale)); line-height: 1.4; letter-spacing: 0.03em; white-space: nowrap;
}
.earlier-who { color: var(--text); flex: none; max-width: 40%; overflow: hidden; text-overflow: ellipsis; }
.earlier-where { flex: 0 1 auto; min-width: 0; overflow: hidden; text-overflow: ellipsis; }
.earlier-when { flex: none; font-feature-settings: "tnum" 1; }
.earlier-text { font-size: calc(14px * var(--scale)); line-height: 1.6; color: var(--text); overflow-wrap: anywhere; }
.earlier-word { font-weight: 700; text-decoration: underline var(--accent); text-decoration-thickness: calc(2px * var(--scale)); text-underline-offset: 0.24em; }
.earlier-said { padding: 0 calc(8px * var(--scale)) calc(1px * var(--scale)); color: var(--dim); font-size: calc(11px * var(--scale)); }
.earlier-play {
  flex: none; margin: calc(-4px * var(--scale)) 0 calc(-4px * var(--scale)) auto; padding: 0; position: relative;
  width: calc(22px * var(--scale)); height: calc(22px * var(--scale)); display: grid; place-items: center;
  background: none; border: 0; color: var(--dim); cursor: pointer;
}
.earlier-play:hover, .earlier-play.on, .earlier-line.pad-at .earlier-play { color: var(--text); }
.earlier-play svg { width: 60%; height: 60%; }
/* A dictionary's name: a slim label with its rule running on to the right. */
.dictionary-name { display: flex; align-items: center; gap: 0.7em; }
.dictionary-name::after { content: ""; flex: 1; height: 1px; background: var(--edge); opacity: 0.8; }
.sense .tag { margin-right: 0.3em; }
/* A sense's tags: one quiet run, small, the ones past the second behind a count. */
.sense-tags { display: inline; margin-right: 0.15em; }
.sense-tags .tag { font-size: calc(9.5px * var(--scale)); opacity: 0.85; vertical-align: 0.08em; }
.sense-tags .tag.extra { display: none; }
.sense-tags.all .tag.extra { display: inline; }
.sense-tags.all .more-tags { display: none; }
.sense-tags .more-tags { cursor: pointer; }
.popup.no-tags .sense-tags { display: none; }
.number { margin-right: 0.3em; }
.glosses .gloss + .gloss::before { content: " | "; color: var(--dim); }
.forms .form + .form::before { content: "、"; color: var(--dim); }
.forms .tag { margin-right: 0.4em; }
.card-buttons {
  display: flex; gap: calc(6px * var(--scale)); justify-content: flex-start;
  margin-top: 2px;
  pointer-events: none;
}
.popup[data-corner$="right"] .card-buttons { justify-content: flex-end; }
/* A top corner (the default): the buttons in the headline, pinned with it (popup.js, placeButtons);
   left just after the word, right at the line's end. */
.head > .card-buttons.in-head { margin: 0; align-self: center; }
.popup[data-corner$="right"] .entry > .head:has(> .card-buttons.in-head) { padding-right: calc(64px * var(--scale)); }
.popup[data-corner$="right"] .head > .card-buttons.in-head { position: absolute; top: 0; right: 0; }
.card {
  pointer-events: auto;
  width: calc(24px * var(--scale)); height: calc(24px * var(--scale));
  padding: 0; border-radius: 4px; cursor: pointer;
  border: 1px solid color-mix(in srgb, var(--sign) 63%, transparent);
  background: var(--box); color: var(--sign);
  display: grid; place-items: center; position: relative;
}
.card.book { color: var(--book); border-color: color-mix(in srgb, var(--book) 63%, transparent); }
.card:active, .card.pressed { background: var(--box-pressed); }
.card svg { width: 60%; height: 60%; display: block; }
/* The card with the line's audio: the same button and the same plus, with a small speaker in its
   upper corner, clear of the plus's arms. */
.card .with-audio {
  position: absolute; top: 5%; right: 5%; width: 38%; height: 38%; display: block; opacity: 0.9;
  animation: none !important;
}
.card[data-state="working"] { opacity: 0.4; }
.card[data-state="done"] { opacity: 0.35; pointer-events: none; cursor: default; }
.card.making { opacity: 1; }
.card.making svg { animation: reader-turn 0.7s linear infinite; width: 52%; height: 52%; }
/* A press: the button gives and springs back, and a ring goes out from it. */
.card.pressing { animation: reader-press 0.26s cubic-bezier(0.2, 0.9, 0.3, 1.2); }
.card.pressing::before, .card.landing::before {
  content: ""; position: absolute; inset: -1px; border-radius: inherit; pointer-events: none;
  border: 1px solid var(--accent, currentColor); animation: reader-ring 0.36s ease-out forwards;
}
/* The card made: the book lands where the plus was. */
.card.landing { animation: reader-land 0.42s cubic-bezier(0.2, 0.9, 0.25, 1.25); }
.card.landing svg { animation: reader-land-sign 0.42s cubic-bezier(0.2, 0.9, 0.25, 1.25); }
@keyframes reader-press { 0% { transform: scale(1); } 35% { transform: scale(0.86); } 100% { transform: scale(1); } }
@keyframes reader-ring { from { opacity: 0.9; transform: scale(1); } to { opacity: 0; transform: scale(1.55); } }
@keyframes reader-land { 0% { transform: scale(0.8); } 100% { transform: scale(1); } }
@keyframes reader-land-sign { 0% { transform: scale(0.4) rotate(-12deg); opacity: 0; } 60% { opacity: 1; } 100% { transform: none; } }
/* The d-pad's step to another entry: it arrives from the side it came from, very quickly. */
.entry.arriving { animation: reader-arrive 0.13s cubic-bezier(0.2, 0.8, 0.2, 1); }
.entry.arriving::before { animation: reader-mark 0.16s cubic-bezier(0.2, 0.8, 0.2, 1); transform-origin: 50% 50%; }
@keyframes reader-arrive { from { transform: translateY(var(--from, 6px)); opacity: 0.45; } to { transform: none; opacity: 1; } }
@keyframes reader-mark { from { transform: scaleY(0.2); opacity: 0.2; } to { transform: none; opacity: 1; } }
.card[data-state="checking"] svg { animation: reader-turn 0.9s linear infinite; }
.card[data-state="away"] svg { opacity: 0.6; }
.card[data-state="away"]::after {
  content: ""; position: absolute; right: -3px; top: -3px; width: 30%; height: 30%;
  border-radius: 50%; background: #8a8aa0; border: 1px solid var(--box);
}
@keyframes reader-turn { to { transform: rotate(360deg); } }
/* Reduced motion (popup.js, setStill). */
.still .card[data-state="checking"] svg, .still .card.pressing, .still .card.landing, .still .card.landing svg,
.still .card.pressing::before, .still .card.landing::before, .still .entry.arriving, .still .entry.arriving::before,
.still .rising, .still .settling { animation: none; }
.still .kanji-card, .still .kanji-card.on { transition: none; }
.card-buttons.ask .card { width: calc(30px * var(--scale)); }
.card-buttons.ask .ask-keep { border-color: var(--accent); }
.message { font-size: calc(13px * var(--scale)); padding: 2px 0; }
/* The long arrow before the word an entry leads to: in the middle of the characters beside it, whose
   box reaches 0.88 em above the line and 0.12 em below. */
.sc-arrow { display: inline-block; width: 1.05em; height: 1em; vertical-align: -0.12em; margin-right: 0.15em; line-height: 0; }
.sc-arrow svg { display: block; width: 100%; height: 100%; fill: none; stroke: currentColor; stroke-width: 1.7; stroke-linecap: round; stroke-linejoin: round; }
.link { color: var(--accent); cursor: pointer; text-decoration: underline; }

/* ---- A name of the running game as a card (entry.card): picture, name, part, other names ---- */
.name-card { display: flex; gap: calc(10px * var(--scale)); align-items: flex-start; margin: calc(4px * var(--scale)) 0 calc(3px * var(--scale)); }
.name-card .portrait {
  flex: none; width: calc(54px * var(--scale)); aspect-ratio: 3 / 4; object-fit: cover; object-position: 50% 18%;
  border-radius: calc(6px * var(--scale)); border: 1px solid color-mix(in srgb, var(--edge) 70%, transparent);
  background: color-mix(in srgb, var(--text) 8%, transparent);
}
.popup[data-portrait="large"] .name-card .portrait { width: calc(84px * var(--scale)); }
.name-card .who { min-width: 0; flex: 1; }
.who-name { font-size: calc(18px * var(--scale)); font-weight: 600; line-height: 1.9; margin-top: calc(-2px * var(--scale)); }
.who-name ruby { ruby-position: over; ruby-align: center; margin-right: 0.3em; }
.who-name rt { font-size: 0.55em; font-weight: 400; color: var(--dim); letter-spacing: 0.02em; }
.who-line { display: flex; flex-wrap: wrap; align-items: center; gap: 0.2em 0.6em; margin-top: calc(-1px * var(--scale)); }
.romaji { color: var(--dim); font-size: calc(11px * var(--scale)); letter-spacing: 0.02em; }
.tag.role { color: var(--accent); }
.also { margin-top: calc(3px * var(--scale)); display: flex; flex-wrap: wrap; gap: calc(3px * var(--scale)) calc(5px * var(--scale)); }
.alias {
  font-size: calc(11.5px * var(--scale)); padding: 0 calc(6px * var(--scale)); border-radius: 999px;
  background: color-mix(in srgb, var(--text) 9%, transparent); border: 1px solid color-mix(in srgb, var(--text) 16%, transparent);
}
.about { margin-top: calc(4px * var(--scale)); color: color-mix(in srgb, var(--text) 86%, transparent); font-size: calc(12px * var(--scale)); line-height: 1.45; }
/* ---- The closed part of a name's card: who speaks them, their actor's kept lines from other games
   (model.voices), and the person's facts ---- */
.profile { margin: calc(6px * var(--scale)) 0 calc(4px * var(--scale)); padding-top: calc(4px * var(--scale)); border-top: 1px solid color-mix(in srgb, var(--edge) 80%, transparent); }
.profile-title { display: flex; align-items: center; min-height: calc(24px * var(--scale)); cursor: pointer; list-style: none; color: var(--dim); font-size: calc(12px * var(--scale)); }
.profile-title::-webkit-details-marker { display: none; }
.profile-title::before {
  content: ""; flex: none; width: 0; height: 0; margin-right: 0.55em;
  border-left: 0.4em solid currentColor; border-top: 0.3em solid transparent; border-bottom: 0.3em solid transparent; opacity: 0.75;
}
.profile[open] > .profile-title::before { transform: rotate(90deg); }
.profile-title:hover { color: var(--text); }
.profile-title .key-mark { margin-left: auto; }
.profile[open] > .profile-title .key-mark, .popup:not(.pad) .profile-title .key-mark { display: none; }
.popup.pad.choosing .entry:not(.chosen) .profile-title .key-mark { display: none; }
html.android .popup:not(.pad) .profile-title { min-height: 40px; }
.profile-line { display: flex; align-items: center; gap: calc(10px * var(--scale)); min-height: calc(24px * var(--scale)); }
.profile-label { flex: none; min-width: calc(66px * var(--scale)); color: var(--dim); font-size: calc(11px * var(--scale)); letter-spacing: 0.02em; }
.profile-value { font-size: calc(13px * var(--scale)); }
.voice .voice-heard:last-child { margin-bottom: calc(5px * var(--scale)); }
.voice button { all: unset; box-sizing: border-box; cursor: pointer; }
.voice-name { font-size: calc(14px * var(--scale)); font-weight: 600; }
.voice-actor { cursor: pointer; list-style: none; }
.voice-actor::-webkit-details-marker { display: none; }
.voice-actor .voice-name::after { /* the same mark as the Profile's, behind the name */
  content: ""; display: inline-block; margin-left: 0.55em; vertical-align: 0.08em; color: var(--dim);
  border-left: 0.36em solid currentColor; border-top: 0.27em solid transparent; border-bottom: 0.27em solid transparent;
}
.voice-games[open] > .voice-actor .voice-name::after { transform: rotate(90deg); }
.voice-actor:hover .voice-name { color: var(--accent); }
.voice-actor .key-mark { position: static; margin-left: auto; }
.voice-games[open] > .voice-actor .key-mark { display: none; }
html.android .popup:not(.pad) .voice-actor .profile-line { min-height: 40px; }
.voice-game { display: flex; flex-wrap: wrap; align-items: baseline; column-gap: calc(8px * var(--scale));
  padding: calc(2px * var(--scale)) 0 calc(2px * var(--scale)) calc(76px * var(--scale)); line-height: 1.4; }
.voice-title { font-size: calc(13px * var(--scale)); }
.voice-people { color: var(--dim); font-size: calc(11.5px * var(--scale)); }
.voice-person { white-space: nowrap; }
.voice-person[data-romaji]:hover { color: var(--text); }
.romaji-tip { position: absolute; z-index: 2; pointer-events: none; white-space: nowrap; line-height: 1.35;
  padding: calc(2px * var(--scale)) calc(7px * var(--scale)); border-radius: 4px; font-size: calc(12px * var(--scale));
  color: var(--ground, #000); background: var(--text); text-shadow: none; }
.voice-game:last-child { margin-bottom: calc(5px * var(--scale)); }
.voice-sign { flex: none; display: inline-flex; align-items: center; justify-content: center;
  width: calc(24px * var(--scale)); height: calc(24px * var(--scale)); border-radius: 50%; color: var(--accent);
  border: 1px solid color-mix(in srgb, var(--accent) 55%, transparent); box-sizing: border-box; }
.voice-sign svg { width: calc(13px * var(--scale)); height: calc(13px * var(--scale)); }
.voice .voice-heard { display: flex; align-items: center; gap: calc(9px * var(--scale)); width: 100%; position: relative;
  margin-top: calc(3px * var(--scale)); padding: calc(4px * var(--scale)) 0; }
.voice.clips .voice-heard:not([data-at]) { padding-left: calc(33px * var(--scale)); } /* in line with the rows that have a sign */
.voice-said { min-width: 0; flex: 1; display: block; }
.voice-head { display: flex; align-items: baseline; gap: calc(8px * var(--scale)); min-width: 0; }
.voice-who { flex: none; font-size: calc(14px * var(--scale)); font-weight: 600; }
.voice-where { min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; color: var(--dim); font-size: calc(11.5px * var(--scale)); }
.voice-line { display: block; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; line-height: 1.45;
  color: color-mix(in srgb, var(--text) 86%, transparent); font-size: calc(12px * var(--scale)); }
.voice [data-at]:hover .voice-sign, .voice [data-state="playing"] .voice-sign { background: var(--accent); color: var(--ground, #000); }
.voice [data-at]:active .voice-sign { transform: scale(.94); }
.voice .key-mark { position: absolute; left: calc(15px * var(--scale)); bottom: calc(2px * var(--scale)); box-shadow: 0 0 0 calc(1.5px * var(--scale)) var(--ground, #000); }
.popup:not(.pad) .voice .key-mark, .entry:has(.profile[open] .voice [data-at]) .say .key-mark { display: none; }
.popup.pad.choosing .entry:not(.chosen) .voice .key-mark { display: none; }

/* ---- Compact definitions (model.look.compact) and no part-of-speech tags (hideTags) ---- */
.sense.later { display: none; }
.entry.all .sense.later { display: list-item; }
.entry.all .more { display: none; }
.more { font-size: calc(11px * var(--scale)); text-decoration: none; opacity: 0.9; }
.popup.no-tags .sense .tag[data-category="part-of-speech"] { display: none; }

/* ---- Tabs by kind (words, grammar, kanji, names), each with its count; none for one kind ---- */
.popup.tabbed { padding-top: calc(4px * var(--scale)); }
.tabs {
  display: flex; align-items: stretch; gap: 0; line-height: 1.25;
  margin: 0 0 calc(3px * var(--scale));
  border-bottom: 1px solid var(--edge);
  position: relative;
}
.tab {
  cursor: pointer; color: var(--dim);
  font-size: calc(10.5px * var(--scale)); letter-spacing: 0.12em; text-transform: uppercase;
  padding: calc(3px * var(--scale)) calc(8px * var(--scale)) calc(4px * var(--scale));
  white-space: nowrap;
}
.tab .tab-count { margin-left: 0.5em; font-feature-settings: "tnum" 1; opacity: 0.8; }
.tab.on { color: var(--text); box-shadow: inset 0 -2px 0 var(--accent); }
/* The tab shown turned over (popup.js, the marks): one block of the text's colour under it that
   slides and stretches to the next tab, each word in the ground's colour once the block covers it. */
.tabs.inked .tab { position: relative; z-index: 1; }
.tabs.inked .tab.on { box-shadow: none; color: var(--dim); }
.tabs.inked .tab.inked { color: var(--ground-solid, var(--ground)); }
.tab-ink {
  position: absolute; left: 0; top: 0; bottom: 0; width: 100px; transform-origin: 0 0;
  background: var(--text); pointer-events: none; z-index: 0; will-change: transform;
}
.rising { animation: reader-rise 0.42s cubic-bezier(0.2, 0.9, 0.25, 1) 0.04s both; }
@keyframes reader-rise { from { opacity: 0; transform: translateY(calc(8px * var(--scale))) scale(0.985); } to { opacity: 1; transform: none; } }
/* ---- The controller's buttons, marked like the legend on a key cap: only with a controller ---- */
.key-mark { display: none; }
.popup.pad .key-mark {
  display: grid; place-items: center; pointer-events: none;
  /* A small filled cap in the popup's own text colour, the legend cut out in its ground: seen at
     a glance on any theme, but quieter than the buttons it sits on. */
  min-width: calc(14px * var(--scale)); height: calc(14px * var(--scale)); padding: 0 calc(3px * var(--scale));
  border-radius: calc(7px * var(--scale)); box-sizing: border-box;
  background: var(--text); color: var(--ground, #000);
  font: 700 calc(9.5px * var(--scale)) / 1 var(--font); letter-spacing: 0; text-transform: none;
  opacity: 0.88;
}
.popup.pad .tabs .key-mark { align-self: center; margin: 0 calc(4px * var(--scale)); }
.popup.pad .tabs .key-mark.right { margin-left: auto; }
.popup.pad .card { overflow: visible; }
/* z-index: the mark reaches past its button's corner, and the next button in the row would
   otherwise be drawn over it. */
.popup.pad .card .key-mark {
  position: absolute; right: calc(-6px * var(--scale)); bottom: calc(-6px * var(--scale)); z-index: 1;
  box-shadow: 0 0 0 calc(1.5px * var(--scale)) var(--ground, #000);
}
/* "More" to be held: the same cap in a ring, which fills while the button is down. */
.popup.pad .key-mark.hold {
  position: relative; display: inline-grid; vertical-align: middle; width: calc(14px * var(--scale)); padding: 0;
  margin: calc(-1px * var(--scale)) calc(5px * var(--scale)) calc(-1px * var(--scale)) calc(9px * var(--scale));
}
.key-mark.hold svg {
  position: absolute; left: calc(-4px * var(--scale)); top: calc(-4px * var(--scale));
  width: calc(22px * var(--scale)); height: calc(22px * var(--scale)); transform: rotate(-90deg); overflow: visible;
}
.key-mark.hold circle { fill: none; stroke: var(--text); stroke-width: 2; }
.key-mark.hold .ring { opacity: 0.32; }
.key-mark.hold .ring-fill { stroke-width: 2.6; stroke-dasharray: 1; stroke-dashoffset: 1; transition: stroke-dashoffset 0.14s ease-out; }
.key-mark.hold.holding .ring-fill { stroke-dashoffset: 0; transition: stroke-dashoffset 0.45s linear; }
.popup.pad.choosing .entry:not(.chosen) .key-mark.hold { display: none; }
.popup.pad .parts .key-mark { align-self: center; }
.popup.pad .parts .key-mark.left { margin-left: calc(6px * var(--scale)); }
.popup.pad:not(.parts-held) .parts .key-mark { display: none; }
.popup.pad.parts-tabs .tabs .key-mark { visibility: hidden; }
/* The entry the d-pad is on (Reader.entry): a hairline in the accent down its side, and only its
   card buttons marked, for they are the ones the controller presses. */
.popup.pad.choosing .entry:not(.chosen) .card .key-mark { display: none; }
/* East opens "more": its mark after the word, on the chosen entry's "more" only. */
.popup.pad .more .key-mark { display: inline-grid; vertical-align: middle; margin-left: 0.45em; }
.popup.pad.choosing .entry:not(.chosen) .more .key-mark { display: none; }
/* ... and then the lines the word was read in before, once nothing else is left for it to open. */
.popup.pad .lookups .key-mark { flex: none; margin-left: calc(6px * var(--scale)); }
.popup.pad.choosing .entry:not(.chosen) .lookups .key-mark,
.popup.pad .lookups.open:not(.pad-at) .key-mark,
.popup.pad .entry:not(.all) > .more ~ .lookups:not(.pad-at) .key-mark,
.popup.pad .entry:has(.dictionary-name.folded, .sense-more, .more-tags, .more-frequencies, details:not([open])) .lookups:not(.pad-at) .key-mark { display: none; }
.popup.pad .lookups.pad-at { color: var(--text); }
.popup.pad .earlier-play .key-mark { display: none; }
.popup.pad .earlier-line.pad-at .earlier-play { width: auto; display: flex; align-items: center; gap: calc(3px * var(--scale)); }
.popup.pad .earlier-line.pad-at .earlier-play svg { width: calc(13px * var(--scale)); height: calc(13px * var(--scale)); }
.popup.pad .earlier-line.pad-at .earlier-play .key-mark { display: grid; }
.popup.pad .entry:has(.earlier-line.pad-at .earlier-play) .say .key-mark { display: none; } /* the button is the line's then */
/* East follows the link of an entry that only leads to another word: its mark after the link. */
.popup.pad .key-mark.lead-key { display: inline-grid; vertical-align: middle; margin: 0 0 0 calc(6px * var(--scale)); position: relative; top: calc(-2.5px * var(--scale)); }
.popup.pad.choosing .entry:not(.chosen) .key-mark.lead-key { display: none; }
/* The chosen entry stays at full opacity and keeps its controller marks; the others step back.
   --fold is still used by the kanji folder tab and deck. */
.popup { position: relative; --fold: color-mix(in srgb, var(--raised, color-mix(in srgb, var(--text) 8%, transparent)) calc(var(--opacity) * 100%), transparent); }
.entry-lift { display: none; }
.tab-pane { position: relative; }
.tab-pane.hidden { display: none; }
.popup.pad.choosing > .entry, .popup.pad.choosing .tab-pane > .entry { z-index: 1; transition: opacity 0.3s cubic-bezier(0.2, 0.8, 0.3, 1); }
.popup.pad.choosing > .entry:not(.chosen), .popup.pad.choosing .tab-pane > .entry:not(.chosen) { opacity: 0.5; }
/* ---- A dictionary's own layout (every dictionary's with the full layout; grammar and characters
   always): as it set it, in the popup's colours ---- */
.sense.laid-out { list-style: none; }
.sense.unnumbered { padding-left: 0; }
.sc { white-space: pre-line; margin: calc(2px * var(--scale)) 0 0; }
.sc-definition + .sc-definition { margin-top: calc(6px * var(--scale)); }
.sc .sc-ul, .sc .sc-ol { margin: 0.15em 0; padding-left: 1.4em; white-space: normal; }
.sc .sc-li { white-space: pre-line; }
.sc .sc-table { border-collapse: collapse; margin: 0.3em 0; white-space: normal; font-size: 0.95em; }
.sc .sc-td, .sc .sc-th { border: 1px solid var(--edge); padding: 0.1em 0.45em; vertical-align: top; text-align: left; }
.sc .sc-th { color: var(--dim); font-weight: 600; }
.sc .sc-rt { color: var(--dim); }
.sc .sc-summary { cursor: pointer; color: var(--dim); }
.sc .sc-img { color: var(--dim); }
/* ---- A word's definitions as its dictionary set them (look.glossary "full", Yomitan's way) ----
   The variables some dictionaries' stylesheets read from Yomitan's page are the popup's colours. */
/* Yomitan's own colour names, which dictionaries' stylesheets use. A label "in the background's
   colour on a filled box" (角川新字源's red and black labels) needs a real colour for its text, so
   --background-color-light is the popup's ground; --background-color stays clear for the boxes
   that only repeat the page's background. Plain rgba: WebView 109 has no color-mix. */
.sc { --text-color: var(--text); --fg: var(--text); --background-color: transparent; --background-color-light: var(--ground);
  --accent-color: var(--accent); --link-color: var(--accent); --input-background-color: rgba(128, 128, 128, 0.18);
  --danger-color: #cc3a34; --danger-color-lighter: rgba(204, 58, 52, 0.42); --danger-color-lightest: rgba(204, 58, 52, 0.2);
  --font-size-no-units: 13; }
/* Each line finds its own direction (an Arabic gloss right to left, a Japanese example left to
   right), and is set from its own start. */
.sc-definition, .sc [dir="auto"], .glosses .gloss { unicode-bidi: plaintext; text-align: start; }
.sc [dir="rtl"] { unicode-bidi: isolate; }
/* What a table's cell centres stays centred (the signs of a table of forms). */
.sc :is(td, th) [dir="auto"] { text-align: inherit; }
/* The outline in the ground's colour is for text on the ground, not for text on a filled shape. */
.sc .own-box { text-shadow: none; }
/* A sense laid out by its dictionary: the number in a column of its own, the tags and the
   definitions beside it (a sense without tags starts on the number's line). */
.sense.laid-out { display: grid; grid-template-columns: auto minmax(0, 1fr); column-gap: 0.1em; align-items: baseline; }
.sense.laid-out > :not(.number) { grid-column: 2; }
.sense.laid-out > .number { grid-column: 1; }
.sc-line:empty { display: none; }
/* Compact (look.glossary "compact"), as Yomitan's compact glossaries: a word's gloss lists run on
   one line, and its examples and notes of where it comes from are left out. A grammar or a
   character dictionary keeps its layout. */
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc .sc-ul[data-sc-content="glossary"],
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc .sc-ul[data-sc-content="glossary"] > .sc-li { display: inline; padding: 0; margin: 0; }
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc .sc-ul[data-sc-content="glossary"] > .sc-li + .sc-li::before { content: "; "; color: var(--dim); }
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc [data-sc-content="extra-info"],
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc [data-sc-content="example-sentence"],
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc [data-sc-content="attribution"],
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc [data-sc-content="forms"] { display: none; }
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc.several > .sc-definition.plain { display: inline; margin: 0; }
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc.several > .sc-definition.plain + .sc-definition.plain::before { content: "; "; color: var(--dim); }
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc-definition + .sc-definition { margin-top: 0; }
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc-definition:not(.bidi) .sc-line { display: inline; }
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc-definition:not(.bidi) .sc-line + .sc-line::before { content: " · "; color: var(--dim); }
/* Compact: a laid-out sense of up to six lines whole; a longer one cut after four with a fade, a
   "more" under it (popup.js, clampSenses). */
.popup[data-glossary="compact"] .sense.laid-out:not(.open):not(.uncut):not(.nearly) { max-height: 6em; overflow: hidden; position: relative; }
.popup[data-glossary="compact"] .sense.laid-out.clipped::after {
  content: ""; position: absolute; left: 0; right: 0; bottom: 0; height: 1.5em; pointer-events: none;
  background: linear-gradient(to bottom, transparent, var(--ground)); }
.popup[data-glossary="compact"] .sense-more { margin: 0 0 calc(4px * var(--scale)) calc(16px * var(--scale)); cursor: pointer; }
/* The number, the tags and the definition on one line, as the compact layout had them. */
.popup[data-glossary="compact"] .sense.laid-out[data-kind="word"] { display: block; }
.popup[data-glossary="compact"] .sense.laid-out[data-kind="word"] > .sc,
.popup[data-glossary="compact"] .sense.laid-out[data-kind="word"] > .sc > .sc-definition:not(.bidi) { display: inline; margin: 0; }
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc [data-sc-content="xref"],
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc [data-sc-content="antonym"],
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc [data-sc-content="references"],
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc [data-sc-content="antonyms"],
.popup[data-glossary="compact"] .sense[data-kind="word"] .sc [data-sc-content="attribution-footnote"] { display: none; }
/* Several plain definitions are a list. */
.sc.several > .sc-definition.plain { display: list-item; list-style: disc; margin-left: 1.1em; }
.sc.several > .sc-definition.plain + .sc-definition.plain { margin-top: calc(1px * var(--scale)); }
.sc .sc-li { padding-inline-start: 0.1em; }
.sc .sc-ul .sc-li::marker, .sc .sc-ol .sc-li::marker { color: var(--dim); }
/* JMdict's glossary list (yomitan-import), and how Yomitan sets its parts. */
.sc .sc-ul[data-sc-content="glossary"] { margin: 0; }
.sc [data-sc-content="sense-note"], .sc [data-sc-content="infoGlossary"], .sc [data-sc-content="attribution"] { color: var(--dim); font-size: 0.92em; }
.sc [data-sc-content="xref"], .sc [data-sc-content="antonym"] { color: var(--dim); font-size: 0.92em; }
.sc .sc-a.link { color: var(--accent); text-decoration: underline; text-decoration-thickness: 1px; text-underline-offset: 2px; border-bottom: 0; cursor: default; }
/* A picture from the dictionary's zip: within the popup's width, at the size it asks for. */
.sc .gloss-image-link { display: inline-block; max-width: 100%; vertical-align: middle; line-height: 0; }
.sc .sc-img.gloss-image-container { display: inline-block; position: relative; max-width: 100%; vertical-align: middle; line-height: 0; }
/* Match Yomitan's image container sizing: 1em inside .gloss-image-container equals 1/14 of the
   base text size (1px at Yomitan's 14px), which dictionary stylesheets rely on (e.g. 明鏡 sizes
   inline symbols as 15em). Images sized explicitly in em by structured content use .em-units to
   restore 1em to the surrounding text size. */
.sc .sc-img.gloss-image-container { font-size: calc(1em / 14); }
.sc .sc-img.gloss-image-container.em-units { font-size: 1em; }
.sc .sc-img.gloss-image-container.natural { width: auto; height: auto; }
.sc .gloss-image { display: block; width: 100%; height: 100%; max-width: 100%; object-fit: contain; }
.sc .sc-img.natural .gloss-image { width: auto; height: auto; }
.sc .gloss-image-container[data-sc-appearance="auto"]:not(.no-background) { background: rgba(255, 255, 255, 0.92); border-radius: 2px; }
/* A monochrome picture (a rare character's glyph) in the text's colour. */
.sc .gloss-image-mask { display: block; width: 100%; height: 100%; background-color: currentColor;
  -webkit-mask-size: contain; mask-size: contain; -webkit-mask-repeat: no-repeat; mask-repeat: no-repeat;
  -webkit-mask-position: center; mask-position: center; }
.sc .sc-img.missing { font-style: italic; }
/* ---- Pitch accent: a graph, the reading with the drop marked, or a number ---- */
.pitch-accent { display: inline-flex; align-items: center; gap: 0.35em; color: var(--accent); font-size: calc(12px * var(--scale)); }
.pitch-graph { height: 1.5em; overflow: visible; vertical-align: middle; }
.pitch-graph .pitch-line { fill: none; stroke: currentColor; stroke-width: 6; stroke-linejoin: round; }
.pitch-graph .pitch-line.tail { stroke-dasharray: 10 8; opacity: 0.7; }
.pitch-graph .pitch-dot { fill: currentColor; stroke: currentColor; stroke-width: 6; }
.pitch-graph .pitch-dot.downstep { fill: var(--ground); }
.pitch-graph .pitch-particle { fill: none; stroke: currentColor; stroke-width: 6; stroke-linejoin: round; opacity: 0.8; }
.pitch-text { white-space: nowrap; letter-spacing: 0.02em; }
.pitch-text .mora { display: inline-block; padding-top: 1px; border-top: 1.5px solid transparent; }
.pitch-text .mora.high { border-top-color: currentColor; }
.pitch-text .mora { position: relative; }
/* Pitch downstep marker: a short vertical hook (0.4em) descending from the overline. */
.pitch-text .mora.high.end { padding-right: 2.5px; }
.pitch-text .mora.high.end::after { content: ""; position: absolute; top: 0; right: 0; width: 1.5px;
  height: 0.4em; background: currentColor; }
/* look.pitch "over": the line over a kana word in its own colour and size, or over the whole
   reading beside a word with kanji (.pitch-accent.over), one for each of its falls. */
.pitch-accent.over { color: var(--text); font-size: calc(12px * var(--scale)); }
.pitch-text.over { letter-spacing: inherit; }
.pitch-text.over .mora { padding-top: 0.08em; border-top-width: max(1px, 0.09em); }
.pitch-text.over .mora.high.end { padding-right: calc(max(1px, 0.09em) + 0.04em); }
.pitch-text.over .mora.high.end::after { width: max(1px, 0.09em); }
.headword rt .pitch-text.over .mora { line-height: 1.25; }
.more-frequencies { cursor: pointer; }
.sense.empty { display: none; }
.pitch-text .downstep { font-size: 0.8em; opacity: 0.85; margin: 0 0.05em; }
/* What grammar dictionaries mark (DOJG, Bunpro, 日本語文型辞典 and others): their formation boxes
   and example sentences. */
.sc [data-sc-content="formation"], .sc [data-sc-content="structure"], .sc [data-sc-class="formation"] {
  border: 1px solid var(--edge); border-radius: 3px; padding: 0.2em 0.5em; margin: 0.3em 0; display: block;
}
.sc [data-sc-content="example-sentence"], .sc [data-sc-content="examples"], .sc [data-sc-content="example"] {
  border-left: 2px solid var(--edge); padding-left: 0.6em; margin: 0.25em 0; display: block; color: color-mix(in srgb, var(--text) 88%, transparent);
}
.sc [data-sc-content="example-sentence-b"], .sc [data-sc-content="translation"] { color: var(--dim); }
/* ---- A character, as a character dictionary sets it out ---- */
.kanji-rail {
  display: flex; flex-wrap: wrap; align-items: center; gap: calc(6px * var(--scale));
  margin: calc(2px * var(--scale)) 0 calc(8px * var(--scale));
  padding-bottom: calc(6px * var(--scale));
  border-bottom: 1px solid var(--edge);
}
.kanji-chip {
  min-width: calc(32px * var(--scale)); height: calc(28px * var(--scale));
  padding: 0 calc(7px * var(--scale)); border-radius: 5px;
  border: 1px solid color-mix(in srgb, var(--text) 26%, transparent);
  background: color-mix(in srgb, var(--text) 6%, transparent);
  color: var(--dim); font-family: inherit; font-size: calc(15px * var(--scale)); line-height: 1;
  cursor: pointer; display: inline-flex; align-items: center; justify-content: center;
}
.kanji-chip.active {
  background: color-mix(in srgb, var(--accent) 22%, transparent);
  border-color: var(--accent); color: var(--text); font-weight: 600;
}
.kanji-rail-meta {
  margin-left: auto; display: inline-flex; align-items: center; gap: calc(4px * var(--scale));
  font-size: calc(10px * var(--scale)); color: var(--dim);
}
.popup:not(.pad) .kanji-rail-keys { display: none; }
.popup.pad .kanji-rail-count { display: none; }
.kanji { display: grid; grid-template-columns: auto 1fr; gap: 0 calc(12px * var(--scale)); align-items: start; margin: calc(2px * var(--scale)) 0; }
.kanji .glyph { font-size: calc(54px * var(--scale)); line-height: 1.05; font-weight: 400; }
.kanji-rows { display: grid; grid-template-columns: auto 1fr; gap: calc(1px * var(--scale)) calc(10px * var(--scale)); margin: calc(2px * var(--scale)) 0 0; }
.kanji-rows dt { color: var(--dim); font-size: calc(9.5px * var(--scale)); letter-spacing: 0.12em; text-transform: uppercase; padding-top: 0.25em; }
.kanji-rows dd { margin: 0; }
.kanji-side { min-width: 0; }
/* Folder-tab style for the kanji rail: the active character chip connects seamlessly to the card
   below it with the same background, and the sliding indicator (.kanji-tab) animates between
   characters via popup.js. */
.popup.folder .kanji-rail { position: relative; border-bottom: 0; padding-bottom: 0; margin-bottom: 0; gap: calc(2px * var(--scale)); }
.popup.folder .kanji-chip { position: relative; z-index: 2; border-color: transparent; background: none; font-weight: 600; }
.popup.folder .kanji-chip.active { background: none; border-color: transparent; }
.popup.folder .kanji-chip.folded { color: var(--text); }
.popup.folder .kanji-rail-meta { padding-bottom: calc(4px * var(--scale)); }
.kanji-tab { display: none; }
.popup.folder .kanji-tab {
  display: block; position: absolute; top: 0; bottom: 0; z-index: 1; pointer-events: none;
  background: var(--fold);
  border-radius: min(var(--radius, 4px), 8px) min(var(--radius, 4px), 8px) 0 0;
  transform-origin: 0 0; will-change: transform;
}
.kanji-deck {
  display: grid; background: var(--fold); border-radius: min(var(--radius, 4px), 8px);
  padding: calc(8px * var(--scale)) calc(10px * var(--scale)); margin: 0 0 calc(6px * var(--scale));
}
/* Every character's card in the one cell: the deck is as tall as the tallest. */
.kanji-card { grid-area: 1 / 1; align-self: start; min-width: 0; visibility: hidden; opacity: 0; transition: opacity 0.14s ease-out, visibility 0s linear 0.14s; }
.kanji-card.on { visibility: visible; opacity: 1; transition: opacity 0.26s ease-out 0.04s; }
.kanji-deck .entry { padding: 0; margin: 0; border: 0; background: none; }
.kanji-deck .entry + .entry { border-top: 1px solid var(--edge); margin-top: calc(6px * var(--scale)); padding-top: calc(6px * var(--scale)); }
/* The deck's corner under the tab is square where the tab stands at its very left. */
.popup.folder.first-char .kanji-deck { border-top-left-radius: 0; }
/* The folder card already highlights the active character, so suppress per-entry theme markers
   inside the kanji deck. */
.kanji-deck .entry::before { display: none; }
.popup.folder.pad.choosing > .entry-lift, .popup.folder.pad.choosing .tab-pane > .entry-lift { display: none; }
.popup.folder.pad.choosing > .entry:not(.chosen), .popup.folder.pad.choosing .tab-pane > .entry:not(.chosen) { opacity: 1; }
.settling { animation: reader-settle 0.46s cubic-bezier(0.2, 0.9, 0.25, 1) both; }
@keyframes reader-settle { from { opacity: 0; transform: scale(0.96); } to { opacity: 1; transform: none; } }

/* Where color-mix is not known (the Thor's WebView 109): a color-mix with var() in it is only found
   wrong as it is used, and then counts as unset (no ground at all), so the plain colours are given
   here instead of before it. --ground-see and --fold-see (popup.js, seeThroughGround) are the
   colour's own alpha times --opacity, as the color-mix above gives it. */
@supports not (color: color-mix(in srgb, red 50%, blue)) {
  .popup { background: var(--ground-see, var(--ground)); --fold: var(--fold-see, var(--raised, rgba(128, 128, 128, 0.14))); }
  .popup.scrolling::-webkit-scrollbar-thumb { background-color: rgba(128, 128, 128, 0.42); }
  .popup::-webkit-scrollbar-thumb:active { background-color: rgba(128, 128, 128, 0.62); }
  .kanji-chip { border: 1px solid var(--edge); background: var(--box); }
  .kanji-chip.active { border-color: var(--accent); background: rgba(128, 128, 128, 0.24); }
  .popup.folder .kanji-chip, .popup.folder .kanji-chip.active { border-color: transparent; background: none; }
  .entry.unknown .headword { background: rgba(127, 127, 127, 0.25); box-shadow: none; }
  /* The whole border, not its colour alone: a border shorthand with a color-mix in it counts as
     unset here, so its style is "none" and a colour by itself draws nothing. */
  .tag.name { border: 1px solid var(--accent); }
  .card, .card.book { border: 1px solid var(--edge); }
  .name-card .portrait { border: 1px solid var(--edge); background: rgba(128, 128, 128, 0.12); }
  .alias { background: rgba(128, 128, 128, 0.12); border: 1px solid var(--edge); }
  .about, .sc [data-sc-content="example-sentence"], .sc [data-sc-content="examples"], .sc [data-sc-content="example"] { color: var(--text); }
}

/* The mark that puts a dictionary's or a sense's definition on the card (dressPicks): seen under the
   pointer, where a controller is, and on what was chosen. */
.pick { all: unset; cursor: pointer; order: 2; flex: none; display: inline-flex; align-items: center; gap: 0.4em;
  color: var(--dim); font-size: calc(10px * var(--scale)); line-height: 1.4; opacity: 0; pointer-events: none; }
.sense { position: relative; }
.sense > .pick { position: absolute; right: 0; top: 0; padding: 0 0.4em; background: var(--ground, var(--panel)); border-radius: 3px; }
html:not(.android) .popup:not(.pad) .dictionary-name:hover > .pick,
html:not(.android) .popup:not(.pad) .sense:hover > .pick,
.popup.pad .pad-at > .pick, .popup.pad .pad-sense > .pick { opacity: 1; pointer-events: auto; }
.on-card > .pick { opacity: 1; pointer-events: auto; color: var(--accent); }
.sense.on-card > .pick { position: static; display: flex; width: max-content; margin-left: auto; background: none; }
/* A name's mark takes no room while it is not seen; it also speaks for the senses under it. */
.dictionary-name:not(.on-card):not(.pad-at):not(:hover) > .pick { display: none; }
.dictionary-name.on-card + .senses > .sense:not(.pad-sense) > .pick { display: none; }
/* By touch: always beside the name, as a button of a finger's height. Once a dictionary is on the card,
   each of its senses has its mark too, to take one off again. */
html.android .popup:not(.pad) .dictionary-name > .pick { display: inline-flex; opacity: 1; pointer-events: auto;
  position: relative; padding: 0.25em 0.8em; border: 1px solid var(--edge); border-radius: 3px; }
html.android .popup:not(.pad) .dictionary-name.on-card > .pick { border-color: var(--accent); }
html.android .popup:not(.pad) .dictionary-name > .pick::before { content: ""; position: absolute; inset: -10px -8px; }
html.android .popup:not(.pad) .dictionary-name.on-card + .senses > .sense:not(:only-child) > .pick { display: flex; }
.popup:not(.pad) .pick > .key-mark, .popup.pad .on-card:not(.pad-at):not(.pad-sense) > .pick > .key-mark { display: none; }

/* The word a controller's right stick is on (Reader.stick). */
.word-mark { position: absolute; z-index: 1; pointer-events: none; border-radius: 3px;
  background: color-mix(in srgb, var(--accent) 24%, transparent);
  box-shadow: 0 0 0 calc(2px * var(--scale)) color-mix(in srgb, var(--accent) 24%, transparent); }
/* A link's: east's mark on its corner, and none where east would otherwise act. */
.popup.pad .word-mark > .key-mark {
  position: absolute; right: calc(-9px * var(--scale)); bottom: calc(-8px * var(--scale));
  box-shadow: 0 0 0 calc(1.5px * var(--scale)) var(--ground, #000);
}
.popup.pad.at-word .dictionary-name > .key-mark, .popup.pad.at-word .more > .key-mark,
.popup.pad.at-word .key-mark.lead-key { display: none; }

/* A dictionary folded to its name and the start of its first meaning (look.fold, look.folds): a
   tap on the name opens it, a tap on an open one's name folds it. Only a folded one has the mark. */
.dictionary-name[data-fold] { cursor: pointer; }
.dictionary-name.folded { display: flex; align-items: baseline; gap: 0.6em; }
.dictionary-name.folded::before, .dictionary-name.folded::after { content: none; display: none; }
.dictionary-name.folded .dictionary-label { flex: none; }
.dictionary-name.folded .dictionary-label::before {
  content: ""; display: inline-block; width: 0; height: 0; margin-right: 0.45em; vertical-align: 0.05em;
  border-left: 0.4em solid currentColor; border-top: 0.3em solid transparent; border-bottom: 0.3em solid transparent; opacity: 0.75;
}
/* The dictionary the d-pad's left and right are on (Reader.kanjiStep outside the Kanji tab): a
   tint in the accent drawn round it, which moves nothing. East's mark goes with it. */
.popup.pad .dictionary-name.pad-at {
  color: var(--text); border-radius: calc(4px * var(--scale));
  background: color-mix(in srgb, var(--accent) 16%, transparent);
  box-shadow: 0 0 0 calc(3px * var(--scale)) color-mix(in srgb, var(--accent) 16%, transparent);
}
.popup.pad .dictionary-name > .key-mark { flex: none; }
.popup.pad.choosing .entry:not(.chosen) .dictionary-name .key-mark { display: none; }
/* On Android without a controller every dictionary's name is a row a finger can hit: the
   collapsed ones a list of rows with a hairline between them. */
html.android .popup:not(.pad) .dictionary-name[data-fold] { min-height: 32px; box-sizing: border-box; }
html.android .popup:not(.pad) .dictionary-name.folded {
  min-height: 40px; align-items: center; margin: 0; padding-block: 0;
  font-size: calc(12px * var(--scale)); border-bottom: none;
  border-top: 1px solid color-mix(in srgb, var(--edge, currentColor) 70%, transparent);
}
html.android .popup:not(.pad) .dictionary-name.folded + :not(.dictionary-name.folded) {
  border-top: 1px solid color-mix(in srgb, var(--edge, currentColor) 70%, transparent);
}
html.android .popup:not(.pad) .dictionary-name[data-fold]:active { background: color-mix(in srgb, var(--text) 8%, transparent); }
.fold-preview {
  flex: 1; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap;
  text-transform: none; letter-spacing: 0; font-weight: normal; color: var(--dim); opacity: 0.9;
}
/* The one number for a word that several lists rank (look.frequency): the lists are a tap away. */
.tag.frequency.combined.more-frequencies { cursor: pointer; }
/* A word met before, its meaning kept back until asked (look.recall). */
.entry.recall > .senses, .entry.recall > .dictionary-name, .entry.recall > .name-card,
.entry.recall > .forms, .entry.recall > .more:not(.recall-more) { display: none; }

/* The words that led to a word looked up inside the popup: each is a step back. */
.trail { display: flex; align-items: center; gap: calc(5px * var(--scale)); margin: 0 0 calc(6px * var(--scale));
  padding-bottom: calc(5px * var(--scale)); border-bottom: 1px solid var(--rule, rgba(128,128,128,.35));
  font-size: calc(12px * var(--scale)); color: var(--dim); white-space: nowrap; overflow: hidden; }
.trail-back { all: unset; cursor: pointer; flex: none; width: calc(22px * var(--scale)); height: calc(22px * var(--scale));
  line-height: calc(20px * var(--scale)); text-align: center; font-size: calc(17px * var(--scale)); color: var(--accent);
  border: 1px solid currentColor; border-radius: 50%; box-sizing: border-box; }
.trail-back svg { display: block; width: 100%; height: 100%; fill: none; stroke: currentColor; stroke-width: 2; stroke-linecap: round; stroke-linejoin: round; }
.trail-step { cursor: pointer; flex: 0 1 auto; min-width: 1.5em; overflow: hidden; text-overflow: ellipsis; color: var(--accent); }
.trail-gap { flex: none; opacity: .6; }
.trail-here { flex: 0 1 auto; overflow: hidden; text-overflow: ellipsis; color: var(--text, inherit); }
.senses .link, .kanji .link { cursor: pointer; }

/* The speaker by a word: its recording, played by the page. */
.say { all: unset; cursor: pointer; flex: none; display: inline-flex; align-items: center; justify-content: center;
  width: calc(24px * var(--scale)); height: calc(24px * var(--scale)); margin: 0 calc(2px * var(--scale));
  border-radius: 50%; color: var(--dim); vertical-align: middle; box-sizing: border-box; }
.say svg { width: calc(16px * var(--scale)); height: calc(16px * var(--scale)); fill: currentColor; }
.say:hover, .say[data-state="playing"] { color: var(--accent); }
.say[data-state="working"] { opacity: .45; }
.say[data-state="none"] { opacity: .3; cursor: default; }
.say[data-state="none"] svg { fill: none; stroke: currentColor; stroke-width: 1.5; }
/* Its controller button (L3), at its corner as on the card buttons; on the chosen entry only. */
.popup.pad .say { position: relative; overflow: visible; }
.popup.pad .say .key-mark {
  position: absolute; right: calc(-8px * var(--scale)); bottom: calc(-6px * var(--scale)); z-index: 1;
  box-shadow: 0 0 0 calc(1.5px * var(--scale)) var(--ground, #000);
}
.popup.pad.choosing .entry:not(.chosen) .say .key-mark { display: none; }
/* The Copy key: over the word or the definition that a right click or a held finger is on. */
.copy-key { position: fixed; z-index: 30; min-height: 32px; padding: 0 14px; border: 1px solid var(--edge); border-radius: min(var(--radius), 8px); background: var(--box-pressed, var(--ground)); color: var(--text); font: 500 13px/1.2 var(--font); text-shadow: none; cursor: pointer; }
@media (pointer: coarse) { .copy-key { min-height: 48px; padding: 0 18px; font-size: 15px; } }
.copying { background: rgba(128, 128, 128, 0.24); border-radius: 3px; }
</style>
<style id="console"></style>
<style id="theme"></style>
<style id="device"></style>
<style id="user"></style>
</head>
<body>
<div class="popup" id="popup"></div>
<script>
// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What each inflection means, for the breakdown of an inflected word (popup.js, breakdown). The
// names are the deinflector's (shared/reader/lookup/deinflector.cpp): `title` begins the line,
// `short` stands under the piece, `text` explains it. tools/test_popup.mjs checks that every name
// of the deinflector is here.
window.ReaderInflections = {
  "-ba": { title: "〜ば", short: "if", text: "If this happens, then that follows. Also covers quick spoken shortcuts like なきゃ, けりゃ and 行きゃ, often used to mean \"have to\"." },
  "-cha": { title: "〜ちゃ", short: "if you", text: "Quick spoken version of ては, meaning \"if you do this\", as in 見ちゃだめ (\"don't look\"). Not the same as ちゃう." },
  "-chau": { title: "〜ちゃう", short: "end up", text: "Everyday casual shortcut for てしまう: done all the way, or slipped up by accident. Warmer and lighter than rough ちまう." },
  "-chimau": { title: "〜ちまう", short: "end up (rough)", text: "Rough, blunt shortcut for てしまう: finished off, or messed up with regret. Harsher than everyday ちゃう and common for tough characters." },
  "-garu": { title: "〜がる", short: "act like", text: "Shows how someone else seems to feel or what they appear to want. Used for other people's outward reactions, not your own feelings." },
  "-ge": { title: "〜げ", short: "looking", text: "Looks or seems that way from the outside, whether a person's mood or casual よさげ (\"looks good\") and なさげ. Often slightly story-like." },
  "-karou": { title: "〜かろう", short: "probably is", text: "Old-fashioned or formal \"probably is\" on an い-adjective, like 高かろう, 良かろう or なかろう. Heard in formal writing and lines from elders or nobles." },
  "-ki": { title: "〜き", short: "old style", text: "Old form of an い-adjective placed before a noun. Solemn and literary, common in titles, narration and folklore." },
  "-mu": { title: "〜む", short: "shall / may", text: "Old \"shall\" or \"probably will\", never negative. Very literary, heard in prophecies, scrolls and lines from ancient beings." },
  "-n": { title: "〜ん", short: "not", text: "Short for \"not\". Common in casual and western speech, and also favored by older characters, sages and knights in games." },
  "-n bakari": { title: "〜んばかり", short: "about to", text: "So intense it looks ready to burst or happen any second. Dramatic and bookish, common in story narration." },
  "-n to suru": { title: "〜んとする", short: "try / about to", text: "Trying hard to do something, or on the verge of happening. Old and dramatic, mostly in formal narration or lofty speeches." },
  "-nasai": { title: "〜なさい", short: "do this", text: "A firm, polite order telling someone what to do. Said by parents, teachers or elders, and softened in friendly advice." },
  "-neba": { title: "〜ねば", short: "if not", text: "Old, stiff \"if not\", mostly in \"must do\" lines. Favored by serious knights, leaders and seasoned elders." },
  "-nu": { title: "〜ぬ", short: "not (old)", text: "Old or bookish \"not\". Appears in set sayings and lines from nobles, elders or forest spirits." },
  "-oku": { title: "〜ておく", short: "in advance", text: "Do something ahead of time to prepare for later, or leave it that way on purpose. Standard and neutral." },
  "-shimau": { title: "〜てしまう", short: "completely", text: "Done completely, or happened by mistake with regret. The standard, neutral version of casual ちゃう and rough ちまう." },
  "-sou": { title: "〜そう", short: "looks like", text: "Seems about to happen, or appears that way from what you see or sense (like よさそう and なさそう). Not the そうだ for rumors you heard from others." },
  "-sugiru": { title: "〜すぎる", short: "too much", text: "Overdoing an action or taking a quality too far, including なさすぎる (\"far too little\"). Works on both verbs and adjectives in any setting." },
  "-tai": { title: "〜たい", short: "want to", text: "Want to do something. Normally used for your own wishes, or when asking someone directly what they want." },
  "-tara": { title: "〜たら", short: "if / when", text: "If or once something happens, the next thing follows. The everyday go-to \"if\" for both guesses and future plans." },
  "-tari": { title: "〜たり", short: "do things like", text: "Lists example actions, like \"doing this and that\", with others left unsaid. Often paired with another たり and ending in する." },
  "-te": { title: "〜て", short: "and then", text: "Links actions in order, shows how or why something happened, or joins a verb to a helper ending. Alone, it makes a casual request." },
  "-toku": { title: "〜とく", short: "in advance", text: "Casual spoken shortcut for ておく. Do something ahead of time for later, or leave it as it is." },
  "-yagaru": { title: "〜やがる", short: "have the nerve", text: "Shows anger, scorn or disgust at what someone else is doing. Very rough and rude, common for villains and hot-headed rivals." },
  "-zaru": { title: "〜ざる", short: "un- / not", text: "Bookish \"not\" before a noun, or in \"cannot help but\". Heard in formal narration and grand lines from monarchs or sages." },
  "-zu": { title: "〜ず", short: "without", text: "Old or formal \"without doing\". Common in books, story narration, and stiff lines from scholars or royals." },
  "Kansai negative": { title: "Kansai negative", short: "not (west)", text: "Western Japanese \"does not\" or \"will not\", using へん or ひん. Everyday and lively for characters from Osaka or Kyoto." },
  "Kansai negative past": { title: "Kansai negative past", short: "didn't (west)", text: "Western Japanese \"did not\", using へんかった or ひんかった. Everyday and lively for events that never happened, common in Osaka and Kyoto." },
  "adverb": { title: "Adverb", short: "-ly", text: "Turns an adjective into a word describing how an action happens, like \"quick\" to \"quickly\". Also covers western and formal う endings." },
  "casual volitional": { title: "Casual volitional", short: "shall we?", text: "Light, friendly \"shall we?\" or \"think I'll...\", spoken with っか or a dropped う. Used with close friends or when talking to yourself." },
  "causative": { title: "Causative", short: "make / let", text: "Make or let someone do something. Context tells you whether you are forcing them or giving them permission." },
  "causative passive": { title: "Causative passive", short: "be made to", text: "Forced or talked into doing something you did not really want to do. Often sounds annoyed or reluctant." },
  "emphatic negative": { title: "Emphatic negative", short: "never / won't", text: "Will definitely not happen, or refuses to budge. Stronger than plain \"not\", often showing firm resolve or frustration." },
  "imperative": { title: "Command", short: "do it!", text: "A blunt order. Said in anger, in an emergency, between close friends, or when repeating what someone was told to do." },
  "imperative negative": { title: "Negative command", short: "don't!", text: "Sharp \"don't do that\", including fast spoken んな. Direct and forceful, used in warnings, anger or close banter." },
  "masu stem": { title: "Joining base", short: "joining base", text: "The verb's core linking piece. Connects to polite endings and other verbs, turns into a noun, or joins actions in formal writing." },
  "negative": { title: "Negative", short: "not", text: "Plain \"does not\", \"will not\" or \"is not\", including western うない. Standard in casual speech and inside longer sentences." },
  "negative volitional": { title: "〜まい", short: "won't", text: "Vowing not to do something, or guessing it probably will not happen. Formal and bookish, heard in serious inner thoughts." },
  "noun": { title: "Noun (〜さ)", short: "-ness", text: "Adds さ to an adjective to turn a quality into a thing you can name or measure, like turning \"high\" into \"height\"." },
  "passive": { title: "Passive", short: "be done to", text: "Something is done to you, often unwanted, like getting rained on. Also shows polite respect for what an important person does." },
  "past": { title: "Past", short: "past", text: "Already happened or was true before. Plain and casual, also placed right before a noun to describe a completed state." },
  "polite": { title: "Polite", short: "polite", text: "Respectful present or future action. The standard everyday way to speak to strangers, teachers or coworkers." },
  "polite negative": { title: "Polite negative", short: "not (polite)", text: "Respectful \"does not\" or \"will not\". Used in formal dialogue or when talking to people you do not know well." },
  "polite past": { title: "Polite past", short: "past (polite)", text: "Respectful way to say something already took place. Standard when telling strangers or seniors what occurred." },
  "polite past negative": { title: "Polite past negative", short: "didn't (polite)", text: "Respectful \"did not\" for something that never happened. Common in formal talks and polite explanations." },
  "polite volitional": { title: "Polite volitional", short: "let's (polite)", text: "Respectful \"let's do this\" or \"I shall\". Invites someone along, or offers to help when followed by か." },
  "potential": { title: "Potential", short: "can", text: "Able to do something, or possible in the current situation. Includes the everyday shortened れる ending on る-verbs." },
  "potential or passive": { title: "Potential or passive", short: "can / be done", text: "Means \"can do\", \"is done to\", or polite respect. If the subject does the action, it means \"can\"; if it happens to them, someone else did it." },
  "progressive or perfect": { title: "Ongoing / state", short: "-ing / state", text: "Happening right now, or a state left behind after a change (like a door being open). Includes casual てる, てん and older or western ておる, とる." },
  "slang": { title: "Spoken slang", short: "casual / rough", text: "Fast or rough sound changes like すげえ, 知らねえ and 分かんない. Ranges from everyday casual talk to blunt lines from tough friends or rivals." },
  "volitional": { title: "Volitional", short: "let's / will", text: "Casual \"let's do this\" or \"I'll do it\". Suggests doing something together, states your own plan, or asks \"shall we?\" when followed by か." },
};
</script>
<script>
// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Draws the dictionary popup from what the app hands over (Reader.show), and tells the app what
// it needs to know back: how tall the popup is, where its card buttons are (for the
// controller's cursor), what it says, and which button was pressed. Every word comes in as
// text and is put into the page as text: nothing a dictionary holds is read as markup.
//
// The same file on the desktop (Qt WebEngine on Linux, WebView2 on Windows) and on Android
// (WebView); README.md here has the model and the class names.
"use strict";

(function () {
  const popup = document.getElementById("popup");
  let model = { entries: [] };

  /** A message to the app, by whichever way this engine has. */
  // On Android the app draws the blurred game under the page itself (PopupBlur.kt): the page's own
  // backdrop blur has nothing to blur there and only costs the WebView work on every frame.
  const isAndroid = !!window.readerAndroid;
  const supportsColorMix = typeof CSS !== "undefined" && CSS.supports && CSS.supports("color", "color-mix(in srgb, red 50%, blue)");
  if (isAndroid) document.documentElement.classList.add("android");

  function post(message) {
    const text = JSON.stringify(message);
    if (window.readerPreview) {
      window.readerPreview(message); // a page that shows the popup by itself (a theme's picture)
    } else if (window.chrome && window.chrome.webview) {
      window.chrome.webview.postMessage(text); // WebView2
    } else if (window.readerAndroid) {
      window.readerAndroid.post(text); // Android's JavascriptInterface
    } else {
      console.log("reader:" + text); // Qt WebEngine reads the console
    }
  }

  function element(tag, className, text) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined && text !== null) node.textContent = text;
    return node;
  }

  const SVG = "http://www.w3.org/2000/svg";
  /** The signs of the card buttons, drawn in the button's colour (currentColor). */
  function sign(kind) {
    const svg = document.createElementNS(SVG, "svg");
    svg.setAttribute("viewBox", "0 0 24 24");
    svg.setAttribute("aria-hidden", "true");
    const path = document.createElementNS(SVG, "path");
    path.setAttribute("fill", "none");
    path.setAttribute("stroke", "currentColor");
    path.setAttribute("stroke-width", "2.6");
    path.setAttribute("stroke-linecap", "round");
    path.setAttribute("stroke-linejoin", "round");
    if (kind === "play") {
      path.setAttribute("fill", "currentColor");
      path.setAttribute("d", "M8 5v14l11-7z");
    } else if (kind === "stop") {
      path.setAttribute("fill", "currentColor");
      path.setAttribute("d", "M7 7h10v10H7z");
    } else if (kind === "keep" || kind === "drop") {
      path.setAttribute("stroke-width", "2.2");
      path.setAttribute("d", "M2 9h4l5-4v14l-5-4H2z" + (kind === "keep" ? "M14 12.5l2.5 2.5 5-6" : "M15 9l6 6M21 9l-6 6"));
    } else if (kind === "book") {
      path.setAttribute("d", "M3 6c3-1.5 6-1.5 9 1 3-2.5 6-2.5 9-1v12c-3-1.5-6-1.5-9 1-3-2.5-6-2.5-9-1zM12 7v12");
      path.setAttribute("stroke-width", "1.8");
    } else if (kind === "ring") {
      path.setAttribute("d", "M12 3a9 9 0 1 1-9 9");
    } else if (kind === "done") {
      path.setAttribute("d", "M5 12.5l4.5 4.5L19 7.5");
    } else {
      path.setAttribute("d", "M12 4v16M4 12h16");
    }
    svg.appendChild(path);
    return svg;
  }

  /**
   * Small speaker badge placed in the upper corner of the add-card-with-audio button. Both card
   * buttons share the same size and primary plus icon so the audio button reads as "add with audio"
   * rather than "play audio".
   */
  function speaker() {
    const svg = document.createElementNS(SVG, "svg");
    svg.setAttribute("viewBox", "0 0 12 12");
    svg.setAttribute("aria-hidden", "true");
    svg.setAttribute("class", "with-audio");
    const path = document.createElementNS(SVG, "path");
    path.setAttribute("fill", "none");
    path.setAttribute("stroke", "currentColor");
    path.setAttribute("stroke-width", "1.25");
    path.setAttribute("stroke-linecap", "round");
    path.setAttribute("stroke-linejoin", "round");
    path.setAttribute("d", "M1.4 4.6h2l2.5-2.1v7L3.4 7.4h-2zM8 4.4a2.5 2.5 0 0 1 0 3.2M9.9 2.9a4.9 4.9 0 0 1 0 6.2");
    svg.appendChild(path);
    return svg;
  }

  /**
   * A controller's button as a small mark in a corner, like the legend on a key cap: shown only
   * while a controller is the input (.popup.pad, Reader.setPad), never on touch or a mouse.
   */
  function keyMark(text, className) {
    const mark = element("span", "key-mark" + (className ? " " + className : ""), text);
    mark.setAttribute("aria-hidden", "true");
    return mark;
  }

  /**
   * Controller button hints for popup actions (PopupKeys on Android): north adds a card without
   * audio, west adds a card with audio (matching the left-to-right button order), east expands
   * "more", and L3 plays word audio. Hosts can override labels in model.keys (including keys.left
   * and keys.right for tab switching) to match the active controller layout.
   */
  const KEYS = { add: "△", addAudio: "□", more: "○", say: "L3", pick: "Start" };
  function keyOf(kind) {
    const own = model.keys || {};
    // An app that names "say" as "" has no button for it (both stick clicks are taken).
    if (kind === "say" && typeof own.say === "string") return own.say;
    return own[kind] || KEYS[kind] || "";
  }

  /** The card button last pressed (by a finger, the pointer or the controller). */
  let pressed = { index: -1, kind: "" };

  /** Plays an animation class on a node once, from its start even when it was just played. */
  // ---- The page's own clock (Reader.stage's rate) ----
  // Qt's engine draws at 60 frames a second whatever the screen does, unless its limit is taken
  // away; then it draws as often as it can. The app takes it away for a faster screen and gives
  // the screen's rate, and everything that moves is stepped here at that rate: one even step for
  // each picture of the screen, and nothing drawn in between.
  const pace = { rate: 0, at: 0, timer: 0, waiting: new Map(), next: 1, moves: new WeakMap() };
  /** As requestAnimationFrame, for what moves from frame to frame. */
  function onFrame(callback) {
    if (!pace.rate) return requestAnimationFrame(callback);
    const id = pace.next++;
    pace.waiting.set(id, callback);
    paceOn();
    return id;
  }
  function offFrame(id) {
    if (!pace.waiting.delete(id)) cancelAnimationFrame(id);
  }
  function paceOn() {
    if (pace.timer || !pace.rate) return;
    const step = 1000 / pace.rate, now = performance.now();
    if (now - pace.at > 2 * step) pace.at = now; // at rest until now
    pace.at += step * Math.max(1, Math.ceil((now - pace.at) / step));
    pace.timer = setTimeout(paceStep, pace.at - now);
  }
  function paceStep() {
    pace.timer = 0;
    const due = Array.from(pace.waiting.values());
    pace.waiting.clear();
    due.forEach((callback) => callback(pace.at));
    if (paceMoves() || pace.waiting.size) paceOn();
  }
  /** The animations of the styles and the script, taken off the engine's clock and set to this one's time. */
  function paceMoves() {
    if (!pace.rate) return false;
    let going = false;
    document.getAnimations().forEach((move) => {
      if (move.playState === "finished" || move.playState === "idle") return;
      let from = pace.moves.get(move);
      if (from === undefined) {
        move.pause();
        // Begun just now: its first step is the next one.
        from = Math.max(pace.at, performance.now()) - (move.currentTime || 0);
        pace.moves.set(move, from);
      } else {
        const time = pace.at - from;
        if (time >= move.effect.getComputedTiming().endTime) { move.finish(); return; }
        move.currentTime = Math.max(0, time);
      }
      going = true;
    });
    return going;
  }
  /** Something began to move. */
  function paceNew() {
    if (pace.rate && paceMoves()) paceOn();
  }
  document.addEventListener("animationstart", paceNew);
  document.addEventListener("transitionrun", paceNew);

  function play(node, name) {
    if (!node) return;
    if (node.classList.contains(name)) {
      node.classList.remove(name);
      void node.offsetWidth;
    }
    node.classList.add(name);
    node.addEventListener("animationend", () => node.classList.remove(name), { once: true });
    paceNew();
  }
  /** A button gives under its press and a ring goes out from it. */
  function press(node) { play(node, "pressing"); }

  function button(kind, index, state, label) {
    const node = element("button", "card " + kind);
    node.type = "button";
    node.dataset.kind = kind;
    node.dataset.index = String(index);
    node.dataset.state = state;
    node.title = label || "";
    node.setAttribute("aria-label", label || "");
    // The one pressed turns while its card is made; the other waits, dimmed.
    const making = state === "working" && pressed.index === index && pressed.kind === kind;
    if (making) node.classList.add("making");
    if (state === "done") node.disabled = true;
    node.appendChild(sign(kind === "book" ? "book" : state === "checking" || making ? "ring" : "plus"));
    if (kind === "addAudio") node.appendChild(speaker());
    if (keyOf(kind)) node.appendChild(keyMark(keyOf(kind)));
    node.addEventListener("click", (event) => {
      event.stopPropagation();
      if (node.dataset.state === "working" || node.dataset.state === "done") return;
      pressed = { index: index, kind: kind };
      press(node);
      // Both pluses say "add"; "audio" says which (an app from before them reads only the index).
      if (kind === "book") post({ type: "book", index: index });
      else {
        const message = { type: "add", index: index, audio: kind === "addAudio" };
        const chosenOnes = picks.get(index);
        if (chosenOnes && chosenOnes.size) message.entries = Array.from(chosenOnes).sort((a, b) => a - b);
        post(message);
      }
    });
    return node;
  }

  /**
   * Places an entry's card buttons: for top corners (the default, so buttons stay visible without
   * scrolling), inserts them into the sticky headline (after the headword on the left, or at the
   * right edge); for bottom corners, appends them at the bottom of the entry.
   */
  function placeButtons(section, box) {
    const head = section.querySelector(":scope > .head");
    if (head && /^top/.test(popup.dataset.corner || "top_right")) {
      box.classList.add("in-head");
      const word = head.querySelector(":scope > .headword");
      head.insertBefore(box, word ? word.nextSibling : head.firstChild);
    } else {
      section.appendChild(box);
    }
  }

  /** An entry's card buttons swapped for [box] (a card added, the audio question), in the same place. */
  function swapButtons(section, box) {
    const old = buttonsOf(section);
    if (!old) return;
    if (old.classList.contains("in-head")) box.classList.add("in-head");
    old.replaceWith(box);
  }

  /** An entry's card buttons, wherever placeButtons put them. */
  function buttonsOf(section) {
    return section.querySelector(":scope > .card-buttons, :scope > .head > .card-buttons");
  }

  function buttons(entry, index) {
    const box = element("div", "card-buttons");
    const labels = model.labels || {};
    const inDeck = entry.state === "inDeck";
    // The pluses are the ones nearer the corner, the book beside them. Whatever the corner, the
    // plus with the line's audio is the left one and the one without the right one, as their
    // buttons stand on a controller (west, north).
    const left = /left$/.test(model.corner || "top_right");
    const pluses = [];
    let book = null;
    if (inDeck && !model.duplicates && entry.addedKind) {
      pluses.push(entry.addedKind === "addAudio"
        ? button("book", index, "inDeck", labels.book)
        : button("addAudio", index, "done", labels.addAudio || labels.add));
      pluses.push(entry.addedKind === "add"
        ? button("book", index, "inDeck", labels.book)
        : button("add", index, "done", labels.add));
    } else {
      if (!inDeck || model.duplicates) {
        const state = inDeck ? "add" : entry.state;
        pluses.push(button("addAudio", index, state, labels.addAudio || labels.add));
        pluses.push(button("add", index, state, labels.add));
      }
      if (inDeck) book = button("book", index, "inDeck", labels.book);
    }
    const parts = book ? (left ? pluses.concat([book]) : [book].concat(pluses)) : pluses;
    parts.forEach((part) => box.appendChild(part));
    return box;
  }

  // ---- Kinds: words, grammar, kanji, names (a tab each) ----
  const KINDS = ["word", "grammar", "kanji", "name"];
  const KIND_LABELS = { word: "Words", grammar: "Grammar", kanji: "Kanji", name: "Names" };

  /** What a sense is: its dictionary's kind (sense.kind, made by the app), a name of the game's. */
  function senseKind(sense) {
    if (sense.name) return "name";
    return KINDS.indexOf(sense.kind) >= 0 ? sense.kind : "word";
  }

  /**
   * Returns whether an entry should be displayed. Kanji-only term entries matched by kana reading
   * (e.g. kanji dictionaries matching hiragana queries) are filtered out unless the character
   * actually appears in the looked-up text; entries from kanji banks (entry.kanji) are always shown.
   */
  function wanted(entry) {
    if (kanjiAllowed(entry)) return true;
    const senses = entry.senses || [];
    return !senses.length || !senses.every((sense) => senseKind(sense) === "kanji");
  }
  /** Whether an entry's kanji dictionaries' senses belong on the Kanji tab: its character was looked up. */
  let lookedEntries = null, lookedText = "";
  function kanjiAllowed(entry) {
    if (entry.kanji || !entry.matched) return true;
    const entries = model.entries || [];
    if (entries !== lookedEntries) {
      lookedEntries = entries;
      lookedText = entries.map((one) => one.matched || "").join("");
    }
    return lookedText.indexOf(entry.expression) >= 0;
  }

  /** The kinds an entry has senses of, in the order of its senses. */
  function kindsOf(entry) {
    const out = [];
    const add = (kind) => { if (out.indexOf(kind) < 0) out.push(kind); };
    if (entry.kanji) add("kanji");
    if (entry.card) add("name");
    // A kanji dictionary's sense of a character that was not looked up (其 for それを, beside its
    // JMdict word) does not put the entry on the Kanji tab.
    const kanjiOk = kanjiAllowed(entry);
    (entry.senses || []).forEach((sense) => {
      const kind = senseKind(sense);
      if (kind !== "kanji" || kanjiOk) add(kind);
    });
    if (!out.length) add(entry.name ? "name" : "word"); // a word with only its forms
    return out;
  }

  /**
   * The tabs for these entries: each kind that has results, in the fixed order, with how many
   * entries it has; and the kind the popup opens on, the best match's (the first entry's first).
   */
  function tabsOf(entries) {
    const counts = {};
    const shown = (entries || []).filter(wanted);
    shown.forEach((entry) => kindsOf(entry).forEach((kind) => { counts[kind] = (counts[kind] || 0) + 1; }));
    const tabs = KINDS.filter((kind) => counts[kind]).map((kind) => ({ kind: kind, count: counts[kind] }));
    // Display the Kanji tab count as "<dictionaries> (<characters>)", e.g. "10 (1)" for one
    // character across ten dictionaries or "1 (2)" for two characters in one dictionary, rather
    // than raw entry count.
    const kanjiTab = tabs.find((one) => one.kind === "kanji");
    if (kanjiTab) {
      const dictionaries = new Set();
      shown.forEach((entry) => {
        if (entry.kanji) dictionaries.add(entry.kanji.dictionary || "");
        else if (kindsOf(entry).indexOf("kanji") >= 0) {
          (entry.senses || []).forEach((sense) => { if (senseKind(sense) === "kanji") dictionaries.add(sense.dictionary || ""); });
        }
      });
      kanjiTab.dictionaries = dictionaries.size || kanjiTab.count;
      kanjiTab.characters = kanjiCharsOf(shown).length;
    }
    const first = shown.length ? kindsOf(shown[0])[0] : (tabs[0] ? tabs[0].kind : "word");
    return { tabs: tabs, first: first };
  }

  let tabs = [];
  let tab = "word";
  let kanjiIndex = 0;

  /** The single character a kanji entry represents (empty if not a kanji entry). */
  function kanjiCharOf(entry) {
    if (entry.kanji && entry.kanji.character) return entry.kanji.character;
    if (kindsOf(entry).indexOf("kanji") >= 0 && entry.expression) return entry.expression;
    return "";
  }

  /** Ordered unique characters available on the Kanji tab. */
  function kanjiCharsOf(entries) {
    const out = [];
    (entries || []).forEach((entry) => {
      const ch = wanted(entry) ? kanjiCharOf(entry) : "";
      if (ch && out.indexOf(ch) < 0) out.push(ch);
    });
    return out;
  }

  /** Compact character rail at the top of the Kanji tab when a word has 2+ kanji. */
  function kanjiRail(chars) {
    const rail = element("div", "kanji-rail");
    rail.appendChild(element("i", "kanji-tab"));
    chars.forEach((ch, i) => {
      const chip = element("button", "kanji-chip" + (i === kanjiIndex ? " active" : "") + (foldedChips.has(i) ? " folded" : ""), ch);
      chip.type = "button";
      chip.lang = "ja";
      chip.setAttribute("aria-pressed", i === kanjiIndex ? "true" : "false");
      chip.addEventListener("click", (event) => {
        event.stopPropagation();
        if (kanjiIndex === i) return;
        showKanji(i);
        reportSoon();
      });
      rail.appendChild(chip);
    });
    const keys = element("span", "kanji-rail-meta kanji-rail-keys");
    keys.appendChild(keyMark("◀"));
    keys.appendChild(keyMark("▶"));
    rail.appendChild(keys);
    const count = element("span", "kanji-rail-meta kanji-rail-count", (kanjiIndex + 1) + " / " + chars.length);
    rail.appendChild(count);
    return rail;
  }

  /** Steps to the previous (-1) or next (1) kanji character when the Kanji tab has 2+ characters. */
  function stepKanji(step) {
    // Outside the Kanji tab the same left and right go from dictionary to dictionary of the word.
    if (tab !== "kanji") return stepDictionary(step);
    const chars = kanjiCharsOf(model.entries || []);
    if (chars.length < 2) return false;
    showKanji((kanjiIndex + (step < 0 ? -1 : 1) + chars.length) % chars.length);
    post({ type: "feedback", kind: "step" });
    reportSoon();
    return true;
  }
  /**
   * The entry the controller is on (model.choose: the d-pad goes from one to the next, its card
   * buttons are the ones marked and pressed: Reader.entry, Reader.addChosen), or -1.
   */
  let chosen = -1;
  // The height following the scroll (look.fit; settled() below says how).
  let follow = -1;     // the entry the height follows (-1: the first)
  let restTop = 0;     // where the scroll was when it last came to rest
  let easeUntil = 0;   // till when a change of height is to be eased by the host
  let touching = false, settling = 0, stepping = false;

  /**
   * The dictionary of the chosen entry that the d-pad's left and right are on (Words and Names;
   * on the Kanji tab they go from character to character): { index, fold }, the entry and the
   * dictionary's key, or null. East (○) opens or collapses that one; with none it opens the
   * entry's first collapsed dictionary, as before. The links to other words are stops between
   * the dictionaries (wordAt with its link), and so are the characters in an actor's other games
   * (wordAt with its person).
   */
  let dictCursor = null;
  function dictionaryLines(section) {
    return section ? Array.from(section.querySelectorAll(".dictionary-name[data-fold]")).filter((line) => line.offsetParent !== null) : [];
  }
  /** The rows of the "Looked up" line, where it opens: the line itself and the lines under it. */
  function earlierRows(section) {
    return section ? Array.from(section.querySelectorAll(".lookups.opens, .earlier-line")).filter((line) => line.offsetParent !== null) : [];
  }
  function cursorLine(section) {
    if (!dictCursor || !section || Number(section.dataset.index) !== dictCursor.index) return null;
    // Only while it is drawn: a popup drawn again (another word, a card made) starts without one.
    return dictionaryLines(section).concat(earlierRows(section))
      .find((line) => line.dataset.fold === dictCursor.fold && line.classList.contains("pad-at")) || null;
  }
  /** The cursor drawn on [line] of [section] (none: taken off), with east's mark, and in view. */
  function markLine(section, line) {
    activeRoot().querySelectorAll(".dictionary-name.pad-at, .lookups.pad-at, .earlier-line.pad-at").forEach((one) => one.classList.remove("pad-at"));
    if (!section || !line) return;
    unmarkWord();
    line.classList.add("pad-at");
    if (keyOf("more") && line.classList.contains("dictionary-name")) { // the others have theirs
      section.querySelectorAll(".dictionary-name > .key-mark").forEach((mark) => mark.remove());
      line.appendChild(keyMark(keyOf("more")));
    }
    bringIntoView(section, line.getBoundingClientRect());
  }
  /** Scrolls [box] of [section] into what the popup shows, clear of the tabs and the pinned headline. */
  function bringIntoView(section, box) {
    const view = popup.getBoundingClientRect();
    const row = popup.querySelector(".tabs");
    const top = view.top + (row && getComputedStyle(row).position === "sticky" ? row.offsetHeight : 0) + pinned(section) + 6;
    if (box.top < top) glide(Math.max(0, popup.scrollTop - (top - box.top)));
    else if (box.bottom > view.bottom - 6) glide(popup.scrollTop + Math.min(box.bottom - view.bottom + 6 + box.height * 2, box.top - top));
  }
  /** The first text of [node] that is not a reading over it; null where it has none. */
  function firstText(node) {
    for (const child of Array.from(node.childNodes)) {
      if (child.nodeType === 3) {
        if (child.nodeValue.trim()) return child;
      } else if (child.nodeType === 1 && !/^R[TP]$/.test(child.tagName)) {
        const found = firstText(child);
        if (found) return found;
      }
    }
    return null;
  }
  /** Whether [link] leads to another word and is in sight: not a web address, nor cut off behind "more". */
  function isStop(link) {
    if (link.dataset.address || link.offsetParent === null || !insideArea(link)) return false;
    if (!JAPANESE.test(linkText(link)) || !firstText(link)) return false;
    const sense = link.closest(".sense");
    if (!sense) return true;
    const box = link.getClientRects()[0] || link.getBoundingClientRect();
    return box.top + box.height / 2 <= sense.getBoundingClientRect().bottom;
  }
  function linksOf(section) {
    if (!section || (model.look || {}).inside === "off" || section.classList.contains("recall")) return [];
    return Array.from(section.querySelectorAll(".link")).filter(isStop);
  }
  /** The characters with a reading in the open list of an actor's other games. */
  function peopleOf(section) {
    return section && !section.classList.contains("recall") ? Array.from(section.querySelectorAll(".voice-games[open] .voice-person[data-romaji]")).filter((one) => one.closest(".profile").open) : [];
  }
  const personWord = (one) => ({ node: one.firstChild, start: 0, end: one.textContent.length, person: one });
  /** A character's name in romaji, just over the name, while a pointer or the controller is on it. */
  let romajiOf = null;
  function dropRomaji() {
    romajiOf = null;
    popup.querySelectorAll(".romaji-tip").forEach((one) => one.remove());
  }
  function showRomaji(one) {
    if (romajiOf === one) return;
    dropRomaji();
    const section = one.closest(".entry");
    if (!section) return;
    romajiOf = one;
    const tip = element("span", "romaji-tip", one.dataset.romaji);
    section.appendChild(tip);
    const box = one.getBoundingClientRect(), around = section.getBoundingClientRect();
    const most = section.clientWidth - tip.offsetWidth;
    tip.style.left = Math.max(0, Math.min(box.left - around.left - section.clientLeft + (box.width - tip.offsetWidth) / 2, most)) + "px";
    tip.style.top = box.top - around.top - section.clientTop - tip.offsetHeight - 3 + "px";
  }
  const personAt = (target) => target && target.closest ? target.closest(".voice-person[data-romaji]") : null;
  popup.addEventListener("pointerover", (event) => {
    if (event.pointerType !== "mouse") return;
    const one = personAt(event.target);
    if (one) showRomaji(one);
    else if (romajiOf && !(wordAt && wordAt.person === romajiOf)) dropRomaji();
  });
  popup.addEventListener("pointerleave", (event) => {
    if (event.pointerType === "mouse" && !(wordAt && wordAt.person)) dropRomaji();
  });
  // A finger has no hover: a tap on the name shows it, and the next tap takes it off.
  popup.addEventListener("click", (event) => {
    const one = personAt(event.target);
    if (event.pointerType === "mouse" && one) return;
    if (one && one !== romajiOf) showRomaji(one);
    else dropRomaji();
  });
  // The list closed under it.
  popup.addEventListener("toggle", () => {
    if (!romajiOf || peopleOf(romajiOf.closest(".entry")).includes(romajiOf)) return;
    if (wordAt && wordAt.person) unmarkWord();
    dropRomaji();
  }, true);
  function markLink(link) {
    const node = firstText(link);
    markWord({ node: node, start: 0, end: node.nodeValue.length, link: link });
  }
  /**
   * Left (-1) or right (1) to the stop before or after in the chosen entry, in the order they are
   * read: its dictionaries (where it has several) and the links to other words. False at an end.
   */
  function stepDictionary(step) {
    const section = activeRoot().querySelector('.entry[data-index="' + chosen + '"]') || shownEntries()[0];
    const lines = dictionaryLines(section), links = linksOf(section), rows = earlierRows(section), people = peopleOf(section);
    const free = links.length || rows.length || people.length; // stops besides the dictionaries
    const stops = !free ? lines : Array.from(section.querySelectorAll(".dictionary-name, .link, .lookups.opens, .earlier-line, .voice-person"))
      .filter((one) => links.includes(one) || rows.includes(one) || people.includes(one) || (lines.length > 1 && lines.includes(one)));
    if (stops.length < 2 && !free) return false;
    const word = wordAt && wordAt.node.isConnected && section.contains(wordAt.node) ? wordAt : null;
    let at = stops.indexOf(word ? word.person || word.node.parentElement.closest(".link") : cursorLine(section));
    if (at >= 0) {
      at += step < 0 ? -1 : 1;
    } else if (word) {
      // From a word that the right stick is on: the nearest stop that way.
      const after = stops.findIndex((one) => word.node.compareDocumentPosition(one) & 4 /* following */);
      at = step < 0 ? (after < 0 ? stops.length : after) - 1 : after;
    } else {
      at = step < 0 ? stops.length - 1 : 0;
    }
    if (at < 0 || at >= stops.length) return false;
    const index = Number(section.dataset.index);
    if (chosen !== index && model.choose) chooseEntry(index, false);
    letGoOfParts();
    if (links.includes(stops[at])) {
      markLink(stops[at]);
    } else if (people.includes(stops[at])) {
      markWord(personWord(stops[at]));
    } else {
      dictCursor = { index: index, fold: stops[at].dataset.fold };
      markLine(section, stops[at]);
    }
    post({ type: "feedback", kind: "step" });
    reportSoon();
    return true;
  }

  // ---- The definitions chosen for the card ----
  // A dictionary's name or one of its senses is chosen with the mark that shows under the pointer
  // (on Android always beside the name), or a controller's button; the card then has those definitions in place of the
  // first dictionary's (the "add" message's "entries": their numbers among the word's entries).
  // Chosen again, it is taken back. Offered only where a word has more than one definition.
  const picks = new Map(); // an entry's index → the numbers chosen
  const numbersOf = (node) => node.dataset.pick.split(",").map(Number);
  /** Gives what can be chosen under [root] its mark, and says which is on the card. */
  function dressPicks(root, index) {
    const labels = model.labels || {};
    const on = picks.get(index) || new Set();
    root.querySelectorAll("[data-pick]").forEach((node) => {
      let mark = Array.from(node.children).find((one) => one.classList.contains("pick"));
      if (!mark) {
        mark = element("button", "pick");
        mark.type = "button";
        mark.appendChild(element("span", "pick-label", ""));
        if (keyOf("pick")) mark.appendChild(keyMark(keyOf("pick")));
        mark.addEventListener("click", (event) => { event.stopPropagation(); togglePick(node, index); });
        node.appendChild(mark);
      }
      const chosenNow = numbersOf(node).every((one) => on.has(one));
      node.classList.toggle("on-card", chosenNow);
      mark.setAttribute("aria-pressed", chosenNow ? "true" : "false");
      mark.querySelector(".pick-label").textContent = chosenNow ? labels.picked || "On card" : labels.pick || "Use on card";
    });
  }
  function togglePick(node, index) {
    const on = picks.get(index) || new Set();
    const numbers = numbersOf(node);
    const all = numbers.every((one) => on.has(one));
    numbers.forEach((one) => { if (all) on.delete(one); else on.add(one); });
    picks.set(index, on);
    popup.querySelectorAll('.entry[data-index="' + index + '"]').forEach((section) => dressPicks(section, index));
    post({ type: "feedback", kind: "step" });
    reportSoon();
  }
  const PICK_HOLD_MS = 450;
  let holding = 0, heldAt = null, heldPick = false;
  const letGoOfPick = () => { clearTimeout(holding); heldAt = null; };
  popup.addEventListener("pointerdown", (event) => {
    letGoOfPick();
    heldPick = false;
    // Where the page offers Copy, a held finger is for that alone.
    if (model.copy || event.pointerType !== "touch" || !event.target.closest || event.target.closest("button")) return;
    const node = event.target.closest("[data-pick]");
    if (!node) return;
    heldAt = { x: event.clientX, y: event.clientY };
    holding = setTimeout(() => {
      heldAt = null;
      heldPick = true; // the finger's own click, when it is lifted, is not a tap
      togglePick(node, Number(node.closest(".entry").dataset.index));
    }, PICK_HOLD_MS);
  }, { passive: true });
  popup.addEventListener("pointermove", (event) => {
    if (heldAt && Math.hypot(event.clientX - heldAt.x, event.clientY - heldAt.y) > 10) letGoOfPick();
  }, { passive: true });
  ["pointerup", "pointercancel", "pointerleave"].forEach((name) => popup.addEventListener(name, letGoOfPick, { passive: true }));
  popup.addEventListener("click", (event) => {
    if (!heldPick) return;
    heldPick = false;
    event.stopPropagation();
    event.preventDefault();
  }, true);

  // ---- A controller's place among the words of the meanings ----
  // The right stick goes from word to word (and line to line), east looks the word up. The page
  // does the repeating while the stick is held, so that both apps only pass on where it is.
  let wordAt = null; // { node, start, end }: a word of a text node; with link, that whole link; with person, a name in an actor's other games
  const segmenter = window.Intl && Intl.Segmenter ? new Intl.Segmenter("ja", { granularity: "word" }) : null;
  const RUNS = /[㐀-䶿一-鿿豈-﫿々]+[ぁ-ゖ]*|[ァ-ヺー]+|[ぁ-ゖ]+/g;
  /** The words of [text] worth stopping at, as [start, end]: no lone kana, which is mostly a particle. */
  function wordsOf(text) {
    const found = segmenter
      ? Array.from(segmenter.segment(text), (one) => [one.index, one.index + one.segment.length])
      : Array.from(text.matchAll(RUNS), (one) => [one.index, one.index + one[0].length]);
    return found.filter(([start, end]) => {
      const word = text.slice(start, end);
      return JAPANESE.test(word) && !/^[ぁ-ゖー]$/.test(word);
    });
  }
  function wordList() {
    const out = [], plain = (model.look || {}).inside !== "off";
    const people = Array.from(activeRoot().querySelectorAll(".entry")).flatMap(peopleOf);
    const walker = document.createTreeWalker(activeRoot(), 4 /* text */);
    for (let node = walker.nextNode(); node; node = walker.nextNode()) {
      const parent = node.parentElement;
      if (people.includes(parent)) { out.push(personWord(parent)); continue; }
      if (!plain || !parent || !JAPANESE.test(node.nodeValue) || !insideArea(parent) || parent.closest("rt, rp, .key-mark")) continue;
      if (!parent.getClientRects().length) continue; // not drawn
      wordsOf(node.nodeValue).forEach(([start, end]) => out.push({ node: node, start: start, end: end }));
    }
    return out;
  }
  function boxOf(word) {
    if (word.link) return word.link.getClientRects()[0] || word.link.getBoundingClientRect();
    const range = document.createRange();
    range.setStart(word.node, word.start);
    range.setEnd(word.node, word.end);
    return range.getClientRects()[0] || range.getBoundingClientRect();
  }
  function unmarkWord() {
    wordAt = null;
    linkBack = null;
    dropRomaji();
    popup.classList.remove("at-word");
    popup.querySelectorAll(".word-mark").forEach((one) => one.remove());
    popup.querySelectorAll(".pad-sense").forEach((one) => one.classList.remove("pad-sense"));
  }
  function markWord(word) {
    unmarkWord();
    const section = word.node.parentElement.closest(".entry");
    if (!section) return;
    const index = Number(section.dataset.index);
    if (dictCursor) { dictCursor = null; markLine(null, null); }
    if (chosen !== index && model.choose) chooseEntry(index, false);
    wordAt = word;
    const box = boxOf(word), around = section.getBoundingClientRect();
    const mark = element("i", "word-mark");
    mark.style.left = box.left - around.left - section.clientLeft + "px";
    mark.style.top = box.top - around.top - section.clientTop + "px";
    mark.style.width = box.width + "px";
    mark.style.height = box.height + "px";
    if (word.link && keyOf("more")) mark.appendChild(keyMark(keyOf("more")));
    section.appendChild(mark);
    if (word.person) showRomaji(word.person); // nothing to look up: east stays the entry's
    else popup.classList.add("at-word"); // east is the word's now: its other marks are not shown
    const sense = word.node.parentElement.closest(".sense[data-pick]");
    if (sense) sense.classList.add("pad-sense");
    const tip = word.person && section.querySelector(".romaji-tip");
    const top = tip ? tip.getBoundingClientRect().top : box.top;
    bringIntoView(section, { top: top, bottom: box.bottom, height: box.bottom - top });
  }
  /** One word along ([dx]) or one line up or down ([dy]); false where there is none that way. */
  function stepWord(dx, dy) {
    if (asking >= 0) return false;
    const words = wordList();
    if (!words.length) return false;
    const now = wordAt ? words.findIndex((one) => one.node === wordAt.node && one.start >= wordAt.start) : -1;
    let next = null;
    if (now < 0) {
      // The first one in view of the chosen entry, else of any.
      const view = popup.getBoundingClientRect();
      const seen = words.filter((one) => { const box = boxOf(one); return box.bottom > view.top && box.top < view.bottom; });
      const own = seen.filter((one) => Number(one.node.parentElement.closest(".entry").dataset.index) === chosen);
      next = own[0] || seen[0] || words[0];
    } else if (dx) {
      next = words[now + dx];
    } else {
      const from = boxOf(words[now]), middle = from.left + from.width / 2;
      let line = null, nearest = Infinity;
      for (let at = now + dy; at >= 0 && at < words.length; at += dy) {
        const box = boxOf(words[at]);
        const height = Math.min(box.height, (line || from).height) / 2;
        if (!line) {
          if (dy > 0 ? box.top < from.bottom - height : box.bottom > from.top + height) continue;
          line = box;
        } else if (Math.abs(box.top + box.height / 2 - line.top - line.height / 2) > height) {
          break;
        }
        const away = Math.abs(box.left + box.width / 2 - middle);
        if (away < nearest) { nearest = away; next = words[at]; }
      }
    }
    if (!next) return false;
    markWord(next);
    post({ type: "feedback", kind: "step" });
    reportSoon();
    return true;
  }
  // ---- Back to the link that was opened ----
  // Going back from a word that a link led to puts the controller on that link again, so that the
  // next one is a step away.
  let linksOpened = []; // { depth, word, index, at, text }: one for each word of the trail
  let linkBack = null;  // the one to be marked, until its entry is drawn

  // The words of the trail, by depth: the entry that each word was looked up from. The host names
  // a step by its first result, which can be on a tab that is not shown.
  const trailWords = [];
  function entryWord(entry) { return entry ? kanjiCharOf(entry) || entry.expression || "" : ""; }
  /** Looks up [text] of a meaning; [node] is in the entry that it was found in. */
  function lookInside(text, whole, node) {
    const section = node && node.closest && node.closest(".entry");
    const entries = model.entries || [];
    trailWords[(model.trail || []).length] = entryWord(section ? entries[Number(section.dataset.index)] : entries.find(wanted));
    post({ type: "lookup", text: text, whole: whole });
  }
  function linkPlace(link) {
    const section = link.closest(".entry");
    const first = (model.entries || [])[0];
    return { depth: (model.trail || []).length, word: first ? first.expression : "",
      index: Number(section.dataset.index), at: linksOf(section).indexOf(link), text: linkText(link) };
  }
  function rememberLink(link) {
    const place = linkPlace(link);
    linksOpened = linksOpened.filter((one) => one.depth < place.depth).concat(place);
  }
  /** A result is about to be drawn after one that was [before] words deep. */
  function findLinkBack(before) {
    const depth = (model.trail || []).length, first = (model.entries || [])[0];
    const place = depth < before && pad ? linksOpened.find((one) => one.depth === depth) : null;
    linkBack = place && first && place.word === first.expression ? place : null;
    linksOpened = depth ? linksOpened.filter((one) => one.depth < depth) : [];
  }
  function goLinkBack() {
    if (!linkBack) return;
    const section = activeRoot().querySelector('.entry[data-index="' + linkBack.index + '"]');
    const links = linksOf(section), same = links[linkBack.at];
    const link = same && linkText(same) === linkBack.text ? same : links.find((one) => linkText(one) === linkBack.text);
    if (!link) return;
    linkBack = null;
    markLink(link);
  }

  const STICK_ON = 0.6, STICK_OFF = 0.4, STICK_WAIT_MS = 380, STICK_REPEAT_MS = 120;
  let stickWay = "", stickTimer = 0;
  function stopStick() { stickWay = ""; clearTimeout(stickTimer); }

  /** Marks entry [index] as the chosen one and brings it into view ([scroll]). */
  function chooseEntry(index, scroll, step) {
    if (index !== chosen && dictCursor) {
      dictCursor = null;
      markLine(null, null);
    }
    chosen = index;
    tellOpened();
    const root = activeRoot();
    let section = null;
    root.querySelectorAll(".entry").forEach((node) => {
      const on = Number(node.dataset.index) === index;
      node.classList.toggle("chosen", on);
      if (on) section = node;
    });
    aimEntry(!step);
    if (!section || !scroll) return;
    const top = section.getBoundingClientRect().top - popup.getBoundingClientRect().top + popup.scrollTop;
    const row = popup.querySelector(".tabs");
    // Under the tab row where it stays at the top; the first entry from the very top.
    const above = row && getComputedStyle(row).position === "sticky" ? row.offsetHeight : 0;
    const first = root.querySelector(".entry") === section;
    easeUntil = performance.now() + 600; // the host brings the height to the entry smoothly
    stepping = true;
    const landed = () => {
      if (!stepping) return;
      stepping = false;
      restTop = popup.scrollTop;
    };
    glide(first ? 0 : Math.max(0, top - above - 2), landed);
    setTimeout(landed, 400);
  }

  /** The popup's scroll taken to [to] in about a tenth of a second (at once where motion is unwanted). */
  let gliding = 0;
  const systemStill = !!window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  let still = false;
  /** Nothing glides or turns: the system asks for it, or the program's setting (model.still). The styles go by the class. */
  function setStill(on) {
    still = systemStill || !!on;
    document.documentElement.classList.toggle("still", still);
  }
  setStill(false);
  function glide(to, done) {
    offFrame(gliding);
    const from = popup.scrollTop;
    if (still || Math.abs(to - from) < 2) { popup.scrollTop = to; if (done) done(); return; }
    const began = performance.now(), time = 110;
    const frame = (now) => {
      const part = Math.min(1, (now - began) / time);
      popup.scrollTop = from + (to - from) * (1 - Math.pow(1 - part, 3));
      if (part < 1) gliding = onFrame(frame);
      else { if (done) done(); reportSoon(); }
    };
    gliding = onFrame(frame);
  }
  /** A controller is the input (Reader.setPad, model.pad). */
  let pad = false;

  // ---- Animated indicators: tab bar ink and kanji rail folder tab ----
  // Indicators animate between targets using dual springs (damping ratio and stiffness): the
  // leading edge moves faster than the trailing edge so the indicator stretches and settles.
  // Springs step only while moving and update transforms on absolutely positioned elements to
  // avoid triggering page relayout.
  const QUICK = [0.78, 620], SLOW = [0.86, 260];
  function spring() { return { x: NaN, v: 0, to: NaN, z: 0.9, k: 420 }; }
  const marks = { tab: [spring(), spring()], kanji: [spring(), spring()], entry: [spring(), spring()] };
  let marking = 0, markLast = 0;
  /** A mark's two edges to [from, to]: at once when [snap] (or where motion is unwanted). */
  function aim(edges, from, to, snap) {
    const [a, b] = edges;
    if (snap || still || isNaN(a.x)) {
      a.x = a.to = from; b.x = b.to = to; a.v = b.v = 0;
      return;
    }
    if (from === a.to && to === b.to) return;
    const forward = from > a.to;
    [a.z, a.k] = forward ? SLOW : QUICK;
    [b.z, b.k] = forward ? QUICK : SLOW;
    a.to = from; b.to = to;
    if (!marking) { markLast = 0; marking = onFrame(markFrame); }
  }
  function stepSpring(s, dt) {
    // Substep integration at <= 4 ms per step so spring animations finish in the same wall-clock
    // duration even when frame rates are low (e.g. software rendering).
    const steps = Math.max(2, Math.ceil(dt / 0.004));
    for (let i = 0; i < steps; i++) {
      s.v += (-s.k * (s.x - s.to) - 2 * s.z * Math.sqrt(s.k) * s.v) * dt / steps;
      s.x += s.v * dt / steps;
    }
    if (Math.abs(s.x - s.to) < 0.05 && Math.abs(s.v) < 0.5) { s.x = s.to; s.v = 0; return false; }
    return true;
  }
  function markFrame(time) {
    // Use actual elapsed frame time (capped at 200 ms after stalls) so low frame rates do not
    // slow down spring motion.
    const dt = markLast ? Math.min(0.2, (time - markLast) / 1000) : 0.016;
    markLast = time;
    let moving = false;
    for (const edges of [marks.tab, marks.kanji, marks.entry]) for (const s of edges) if (!isNaN(s.x) && stepSpring(s, dt)) moving = true;
    paintMarks();
    if (moving) {
      marking = onFrame(markFrame);
    } else {
      marking = 0;
      scheduleLater(); // resume background entry filling once the spring settles
    }
  }
  // Where each tab and character is, read once a draw (offsets in their row).
  let tabSpans = [], chipSpans = [];
  // Cached mark nodes and resting target boxes so springs animate purely via GPU transform.
  let inkNode = null, foldNode = null, liftNode = null;
  let foldBox = [0, 0], liftBox = [0, 0];
  // Persistent tab panes (kind -> { pane, later, firstJobsLeft, kanjiChars, kanjiIndex, chosen, scrollTop }).
  let tabPanes = new Map();
  let currentPane = null;
  let laterTimer = 0;
  function activeRoot() { return currentPane ? currentPane.pane : popup; }
  // What the marks covered when last painted (a tab's kind, a character's place), for a redraw.
  const inkedKinds = new Set(), foldedChips = new Set();
  function setFoldTarget(from, to) {
    if (!foldNode) return;
    const width = Math.max(1, to - from);
    foldBox = [from, width];
    foldNode.style.left = from + "px";
    foldNode.style.width = width + "px";
  }
  /** Measures the active pane's kanji rail and entry panel without touching the tab bar. */
  function placePaneMarks(snap) {
    const root = activeRoot();
    const rail = root.querySelector(":scope > .kanji-rail");
    foldNode = rail ? rail.querySelector(":scope > .kanji-tab") : null;
    chipSpans = rail ? Array.from(rail.querySelectorAll(".kanji-chip")).map((c) => [c.offsetLeft, c.offsetLeft + c.offsetWidth, c]) : [];
    const active = chipSpans.find((span) => span[2].classList.contains("active"));
    if (active) {
      setFoldTarget(active[0], active[1]);
      aim(marks.kanji, active[0], active[1], snap);
    }
    popup.classList.toggle("first-char", !!active && active === chipSpans[0]);
    aimEntry(snap);
    paintMarks();
  }
  /** After a draw: the marks to the tab and the character shown, at once for a new lookup. */
  function placeMarks(fresh) {
    const row = popup.querySelector(":scope > .tabs");
    inkNode = row ? row.querySelector(":scope > .tab-ink") : null;
    tabSpans = row ? Array.from(row.querySelectorAll(".tab")).map((t) => [t.offsetLeft, t.offsetLeft + t.offsetWidth, t]) : [];
    const on = tabSpans.find((span) => span[2].classList.contains("on"));
    if (on) aim(marks.tab, on[0], on[1], fresh);
    placePaneMarks(true);
  }
  /**
   * Positions and animates the raised highlight panel (.entry-lift) behind the selected entry
   * when active. Target bounds are set once per move and animated via GPU-composited transform
   * (cleared once settled for crisp corners). When base.css hides .entry-lift (display: none),
   * measurement and spring animation are skipped.
   */
  function aimEntry(snap) {
    const root = activeRoot();
    liftNode = root.querySelector(":scope > .entry-lift");
    if (liftNode && getComputedStyle(liftNode).display === "none") liftNode = null;
    const section = chosen >= 0 ? root.querySelector(':scope > .entry[data-index="' + chosen + '"]') : null;
    if (!liftNode || !section) return;
    const first = root.querySelector(":scope > .entry") === section;
    const top = section.offsetTop + (first ? -3 : 1);
    const bottom = section.offsetTop + section.offsetHeight + 2;
    const height = Math.max(1, bottom - top);
    // Across: past the entry into the popup's padding by as much as it has, up to 10 px.
    const style = getComputedStyle(popup);
    const left = Math.min(10, (parseFloat(style.paddingLeft) || 0) - 1);
    const right = Math.min(10, (parseFloat(style.paddingRight) || 0) - 1);
    liftBox = [top, height];
    liftNode.style.top = top + "px";
    liftNode.style.height = height + "px";
    liftNode.style.left = (section.offsetLeft - left) + "px";
    liftNode.style.width = (section.offsetWidth + left + right) + "px";
    aim(marks.entry, top, bottom, snap || isNaN(marks.entry[0].x));
    paintEntry();
  }
  /** The tabs or characters moved under the marks (a font in, the L and R marks, a new width). */
  function remeasureMarks() {
    placeMarks(!marking);
  }
  /** The marks where their springs are; a word turns over once the mark covers most of it. */
  function paintMarks() {
    paintEntry();
    if (inkNode && !isNaN(marks.tab[0].x)) {
      const [a, b] = marks.tab;
      inkNode.style.transform = "translate3d(" + a.x + "px,0,0) scaleX(" + Math.max(0, b.x - a.x) / 100 + ")";
      inkedKinds.clear();
      tabSpans.forEach(([left, right, node]) => {
        const covered = (Math.min(b.x, right) - Math.max(a.x, left)) / (right - left) > 0.5;
        if (node.classList.contains("inked") !== covered) node.classList.toggle("inked", covered);
        if (covered) inkedKinds.add(node.dataset.kind);
      });
    }
    if (foldNode && !isNaN(marks.kanji[0].x)) {
      const [a, b] = marks.kanji;
      if (a.x === a.to && b.x === b.to) {
        if (foldNode.style.transform) foldNode.style.transform = "";
      } else {
        const scaleX = Math.max(0.01, b.x - a.x) / Math.max(1, foldBox[1]);
        foldNode.style.transform = "translate3d(" + (a.x - foldBox[0]) + "px,0,0) scaleX(" + scaleX + ")";
      }
      foldedChips.clear();
      chipSpans.forEach(([left, right, node], i) => {
        const covered = (Math.min(b.x, right) - Math.max(a.x, left)) / (right - left) > 0.5;
        if (node.classList.contains("folded") !== covered) node.classList.toggle("folded", covered);
        if (covered) foldedChips.add(i);
      });
    }
  }
  function paintEntry() {
    if (!liftNode || isNaN(marks.entry[0].x)) return;
    const [a, b] = marks.entry;
    if (a.x === a.to && b.x === b.to) {
      if (liftNode.style.transform) liftNode.style.transform = "";
      return;
    }
    const scaleY = Math.max(0.01, b.x - a.x) / Math.max(1, liftBox[1]);
    liftNode.style.transform = "translate3d(0," + (a.x - liftBox[0]) + "px,0) scaleY(" + scaleY + ")";
  }
  /**
   * Smoothly animates an entry's height when expanding or collapsing content (such as "more" or
   * folded sections) and signals the host to ease the popup height. Invokes [change] to apply the
   * DOM update; pass [from] if the height change has already occurred.
   */
  const GROW_MS = 340, GROW_EASE = "cubic-bezier(0.2, 0.9, 0.25, 1)";
  /** Where each part of [section] is drawn now, from the entry's top (slide). */
  function places(section) {
    const top = section.getBoundingClientRect().top;
    const at = new Map();
    // An entry that is not grown frame by frame (inPlace): the ones below go along with the parts.
    const after = [];
    for (let next = section.nextElementSibling; inPlace() && next && after.length < 6; next = next.nextElementSibling) after.push(next);
    Array.from(section.children).concat(after).forEach((node) => at.set(node, node.getBoundingClientRect().top - top));
    const box = section.querySelector(":scope > .breakdown:not(.leaving)");
    const tags = section.querySelector(".head .tags.frequencies");
    const first = tags && tags.firstElementChild;
    return { at: at, box: box ? box.offsetHeight : 0, tags: tags, first: first ? first.getBoundingClientRect() : null };
  }
  /**
   * After a change in [section]: each part goes from where it was drawn ([was], places) to its new
   * place, and what the change added is uncovered by them. Transforms and cuts only, so the page is
   * laid out once however long the move takes.
   */
  function slide(section, was) {
    if (still || !was || typeof section.animate !== "function") return;
    was.at.forEach((_, node) => { if (node.sliding) node.sliding.cancel(); });
    const run = (node, frames, done) => {
      const move = node.animate(frames, { duration: GROW_MS, easing: GROW_EASE });
      node.sliding = move;
      move.onfinish = move.oncancel = () => {
        if (node.sliding === move) node.sliding = null;
        if (done) done();
      };
    };
    const top = section.getBoundingClientRect().top;
    const head = section.querySelector(":scope > .head");
    const moves = [];
    was.at.forEach((before, node) => {
      if (node === head || !node.isConnected || node.classList.contains("leaving")) return;
      const by = before - (node.getBoundingClientRect().top - top);
      if (Math.abs(by) >= 0.5) moves.push([node, by]);
    });
    const box = section.querySelector(":scope > .breakdown:not(.leaving)");
    const grew = box && !was.at.has(box) ? box.offsetHeight - was.box : 0;
    const leaving = section.querySelector(":scope > .breakdown.leaving");
    const left = leaving ? leaving.offsetHeight : 0;
    moves.forEach(([node, by], at) => run(node, [{ transform: "translateY(" + by + "px)" }, { transform: "none" }], at === 0 ? pin : null));
    if (grew > 0) {
      const shown = { clipPath: "inset(0 -20px 0 -20px)", opacity: 1 };
      run(box, [{ clipPath: "inset(0 -20px " + grew + "px -20px)", opacity: was.box ? 1 : 0 }, shown]);
    }
    if (leaving) {
      run(leaving, [{ clipPath: "inset(0 -20px 0 -20px)", opacity: 1 }, { clipPath: "inset(0 -20px " + left + "px -20px)", opacity: 0 }],
        () => leaving.remove());
    }
    paceNew();
    // The frequency lists opened: the added tags come in, and the first with them where the row
    // went to a line of its own.
    const tags = section.querySelector(".head .tags.frequencies");
    if (tags && was.first && tags !== was.tags) {
      const stays = tags.firstElementChild && Math.abs(tags.firstElementChild.getBoundingClientRect().top - was.first.top) < 1;
      Array.from(tags.children).slice(stays ? 1 : 0).forEach((tag) => run(tag, [{ opacity: 0 }, { opacity: 1 }]));
    }
  }
  /** After an entry grew or shrank in place: in the layer the box starts at once, along with the entry's parts. */
  function reportGrown() {
    if (!stage) { reportSoon(); return; }
    boxMotion = [GROW_MS, GROW_EASE];
    report(false);
  }
  function grow(section, change, from, seen) {
    if (!section || still) { change(); reportSoon(); return; }
    const was = seen || places(section);
    if (inPlace()) {
      // On Android and in the layer (setStage), skip the per-frame CSS height transition (which triggers full Blink relayout
      // every frame on WebView); the GPU-composited entry panel and host clip-eased height still
      // animate smoothly.
      change();
      slide(section, was);
      easeUntil = performance.now() + 600;
      aimEntry(false);
      reportGrown();
      return;
    }
    const before = from === undefined ? section.offsetHeight : from;
    change();
    const after = section.offsetHeight;
    slide(section, was);
    easeUntil = performance.now() + 600;
    if (Math.abs(after - before) < 2) { reportSoon(); return; }
    aimEntry(false); // the panel to where the entry will end
    section.style.transition = "none";
    section.style.height = before + "px";
    // Cut below only: a button's mark reaches past the entry's side, and "hidden" would also keep
    // the parts' margins inside, which moves them.
    section.style.overflowY = "clip";
    void section.offsetHeight;
    section.style.transition = "height " + GROW_MS + "ms " + GROW_EASE;
    section.style.height = after + "px";
    // Each grow ends once, and only its own: a later grow of the same entry is not cut short by
    // this one's timeout.
    const growth = (section.growth || 0) + 1;
    section.growth = growth;
    let ended = false;
    const done = (event) => {
      if (ended || (event && event.target !== section)) return; // a transition inside the entry
      ended = true;
      section.removeEventListener("transitionend", done);
      clearTimeout(timer);
      if (section.growth !== growth) return;
      section.style.transition = section.style.height = section.style.overflowY = "";
      reportSoon();
    };
    section.addEventListener("transitionend", done);
    const timer = setTimeout(done, 450); // a page given no frames is not left at a fixed height
    reportSoon();
  }
  // A "more" clicked or tapped grows its entry the same way: its height is noted before the
  // link's own handler runs, and the growth begins before the frame that would show the change.
  popup.addEventListener("click", (event) => {
    const link = event.target.closest && event.target.closest(".more, .sense-more, .more-tags, .more-frequencies");
    const section = link && link.closest(".entry");
    if (!section || still) return;
    const was = places(section);
    if (inPlace()) {
      easeUntil = performance.now() + 600;
      requestAnimationFrame(() => { slide(section, was); aimEntry(false); reportGrown(); });
      return;
    }
    const before = section.offsetHeight;
    // Before the next frame is painted, by when the link's handler (which stops the click there) has run.
    requestAnimationFrame(() => {
      const after = section.offsetHeight;
      if (Math.abs(after - before) < 2) return;
      grow(section, () => {}, before, was); // the link's handler made the change already
    });
  }, true);

  // ---- Word audio playback ----
  // Clicking the speaker button requests audio from the host ({type:"say", index}), which replies
  // via Reader.said(index, address) with a data URL or an empty string if unavailable. Fetched
  // recordings are kept per headword/reading while the same result is shown; a new result starts
  // without them, so a changed audio source is asked again. An empty answer is not kept: pressing
  // the speaker asks again (the connection may be back), and only the automatic playing waits a
  // while before it asks for the same word again. look.audio is "button" (default), "auto" (plays
  // the first word after opening), or "off".
  const voices = new Map();
  const noVoice = new Map(); // headword/reading -> when the app last had no recording for it
  const NO_VOICE_WAIT = 30000;
  let voice = null;
  let autoSay = 0;
  const voiceKey = (entry) => entry.expression + "\n" + (entry.reading || "");

  function speaks(entry) {
    if ((model.look || {}).audio === "off" || model.message) return false;
    const kinds = kindsOf(entry);
    return kinds.indexOf("word") >= 0 || kinds.indexOf("name") >= 0;
  }

  function sayButton() {
    const button = element("button", "say");
    button.type = "button";
    button.setAttribute("aria-label", (model.labels && model.labels.say) || "Play audio");
    const svg = document.createElementNS(SVG, "svg");
    svg.setAttribute("viewBox", "0 0 24 24");
    const path = document.createElementNS(SVG, "path");
    path.setAttribute("d", "M4 9v6h4l5 4V5L8 9H4zm11.5 3a3.5 3.5 0 0 0-2-3.15v6.3a3.5 3.5 0 0 0 2-3.15zM13.5 4.4v2.1a6 6 0 0 1 0 11v2.1a8 8 0 0 0 0-15.2z");
    svg.appendChild(path);
    button.appendChild(svg);
    // The controller's button for it (Reader.sayChosen), marked as the card buttons are.
    button.dataset.kind = "say";
    if (keyOf("say")) button.appendChild(keyMark(keyOf("say")));
    button.addEventListener("click", (event) => {
      event.stopPropagation();
      const section = button.closest(".entry");
      if (section) say(Number(section.dataset.index));
    });
    return button;
  }

  function voiceState(index, state) {
    activeRoot().querySelectorAll('.entry[data-index="' + index + '"] .say').forEach((button) => {
      button.dataset.state = state;
      button.title = state === "none" ? ((model.labels && model.labels.noAudio) || "No recording") : "";
    });
  }

  function playVoice(index, address) {
    if (voice) { voice.pause(); voice = null; }
    if (heardNow) { heardNow = null; markHeard(); }
    activeRoot().querySelectorAll(".say[data-state='playing']").forEach((button) => { button.dataset.state = ""; });
    if (!address) { voiceState(index, "none"); return; }
    const sound = new Audio(address);
    voice = sound;
    voiceState(index, "playing");
    const done = () => { if (voice === sound) { voice = null; voiceState(index, ""); } };
    sound.addEventListener("ended", done);
    sound.addEventListener("error", done);
    const playing = sound.play();
    if (playing && playing.catch) playing.catch(done);
  }

  function say(index, automatic) {
    const entry = (model.entries || [])[index];
    if (!entry || !speaks(entry)) return;
    const key = voiceKey(entry);
    if (voices.has(key)) { playVoice(index, voices.get(key)); return; }
    if (automatic && noVoice.has(key) && Date.now() - noVoice.get(key) < NO_VOICE_WAIT) {
      voiceState(index, "none");
      return;
    }
    voiceState(index, "working");
    post({ type: "say", index: index });
  }

  // ---- Recursive in-popup dictionary lookup ----
  // Clicking or tapping Japanese text inside a definition sends {type:"lookup"} to the host,
  // which responds with a new model containing a breadcrumb "trail" of prior lookups. Clicking
  // a trail item or back button sends {type:"back", to} to navigate back.
  const JAPANESE = /[々-〇ぁ-ゖァ-ヺー㐀-䶿一-鿿豈-﫿ｦ-ﾟ]/;
  const INSIDE_LENGTH = 24;

  /** The text from the tapped character to the end of its block, or "" where there is none. */
  function textAt(x, y) {
    let node = null;
    let offset = 0;
    if (document.caretPositionFromPoint) {
      const at = document.caretPositionFromPoint(x, y);
      if (at) { node = at.offsetNode; offset = at.offset; }
    } else if (document.caretRangeFromPoint) {
      const at = document.caretRangeFromPoint(x, y);
      if (at) { node = at.startContainer; offset = at.startOffset; }
    }
    if (!node || node.nodeType !== 3) return "";
    const text = node.nodeValue || "";
    // The caret is put at the nearer edge of a character: the character under the point is the
    // one whose box holds it.
    const range = document.createRange();
    let start = -1;
    for (const index of [offset, offset - 1]) {
      if (index < 0 || index >= text.length) continue;
      range.setStart(node, index);
      range.setEnd(node, index + 1);
      const boxes = range.getClientRects();
      for (let i = 0; i < boxes.length; i++) {
        const box = boxes[i];
        if (x >= box.left - 1 && x <= box.right + 1 && y >= box.top - 1 && y <= box.bottom + 1) start = index;
      }
      if (start >= 0) break;
    }
    return start < 0 || !JAPANESE.test(text[start]) ? "" : textFrom(node, start);
  }

  /** The text from character [start] of [node] to the end of its block, as it is looked up. */
  function textFrom(node, start) {
    const range = document.createRange();
    const block = node.parentNode.closest("li, p, td, th, dd, div, .gloss") || node.parentNode;
    range.setStart(node, start);
    range.setEnd(block, block.childNodes.length);
    // A reading over a word (rt) is not part of the sentence.
    const piece = range.cloneContents();
    piece.querySelectorAll("rt, rp, .key-mark, .more, .sense-more, .pick").forEach((one) => one.remove());
    return (piece.textContent || "").replace(/\s+/g, "").slice(0, INSIDE_LENGTH);
  }

  /** Whether [target] is text of a meaning that a click or a hover looks up. */
  function insideArea(target) {
    if (!target || !target.closest) return false;
    if (target.closest("button, .say, .more, .sense-more, .more-tags, .more-frequencies, .tag, .tab, .trail, .dictionary-name, .actions, .recall-more, summary, .gloss-image-link")) return false;
    const area = target.closest(".senses, .kanji, .name-card, .grammar, .message");
    return !!area && !target.closest(".entry.recall");
  }

  popup.addEventListener("click", (event) => {
    if ((model.look || {}).inside === "off") return;
    const target = event.target;
    if (!target.closest) return;
    // In controller mode, ignore clicks on plain definition text, but still allow clicking
    // explicit dictionary cross-reference links (.link).
    if (pad && !target.closest(".link")) return;
    if (!insideArea(target)) return;
    const selected = window.getSelection && String(window.getSelection());
    const link = target.closest(".link");
    // A browser's popup: text that was selected is there to be copied, and an address is opened.
    if (model.browser && selected) return;
    if ((model.browser || model.links) && link && link.dataset.address) { post({ type: "open", address: link.dataset.address }); return; }
    let text = selected && JAPANESE.test(selected) ? selected.replace(/\s+/g, "").slice(0, INSIDE_LENGTH) : "";
    if (!text && link) text = linkText(link);
    if (!text || !JAPANESE.test(text)) text = textAt(event.clientX, event.clientY);
    if (!text) return;
    clearTimeout(hoverTimer);
    lookInside(text, !!link, target);
    post({ type: "feedback", kind: "step" });
  });

  // ---- Copying (model.copy) ----
  // A right click or a held finger on a word or a definition shows a Copy key there; Reader.copy
  // copies at once, for a key of the keyboard or a controller.
  const COPY_HOLD_MS = 500, COPY_SLIP = 10;
  let copyKey = null, copyTimer = null, copyFrom = null, copyHeld = false;
  /** What a copy at [target] takes: {node, text}, or null. */
  function copied(target) {
    if (!target || !target.closest || target.closest("button, .tag, .tab, .trail, .actions")) return null;
    const section = target.closest(".entry[data-index]");
    const entry = section && (model.entries || [])[Number(section.dataset.index)];
    if (entry && target.closest(".head")) return { node: section.querySelector(".headword") || section, text: entry.expression };
    const node = target.closest(".gloss, .sc-definition, li, td, th, dd, .notes, .sense, .kanji, .name-card, .grammar");
    if (!node) return null;
    const plain = node.cloneNode(true);
    plain.querySelectorAll("rt, rp, .key-mark, .more, .sense-more, .pick, button").forEach((one) => one.remove());
    const text = (plain.textContent || "").replace(/[ \t]+/g, " ").replace(/\s*\n\s*/g, "\n").trim();
    return text ? { node, text } : null;
  }
  function dropCopyKey() {
    clearTimeout(copyTimer);
    if (!copyKey) return;
    copyKey.key.remove();
    copyKey.node.classList.remove("copying");
    copyKey = null;
  }
  function offerCopy(target, x, y) {
    const found = copied(target);
    dropCopyKey();
    if (!found) return false;
    const key = element("button", "copy-key", (model.labels && model.labels.copy) || "Copy");
    key.type = "button";
    key.addEventListener("click", (event) => {
      event.stopPropagation();
      post({ type: "copy", text: found.text });
      dropCopyKey();
    });
    found.node.classList.add("copying");
    // Beside the popup, not in it: a blurred popup would place it by its own box.
    document.body.appendChild(key);
    const box = key.getBoundingClientRect(), frame = popup.getBoundingClientRect();
    key.style.left = Math.max(frame.left + 4, Math.min(x - box.width / 2, frame.right - box.width - 4)) + "px";
    const above = y - box.height - 10;
    key.style.top = (above > frame.top + 2 ? above : Math.min(y + 14, frame.bottom - box.height - 4)) + "px";
    copyKey = { key, node: found.node };
    post({ type: "feedback", kind: "step" });
    return true;
  }
  /** The definition the cursor is on, or the word. */
  function copyNow() {
    const line = wordAt && wordAt.node.isConnected ? wordAt.node.parentElement : null;
    const found = line ? copied(line) : null;
    const entry = (model.entries || [])[Math.max(0, chosen)];
    const text = found ? found.text : entry && entry.expression;
    if (text) post({ type: "copy", text });
  }
  popup.addEventListener("contextmenu", (event) => {
    if (!model.copy) return;
    event.preventDefault();
    if (!copyHeld) offerCopy(event.target, event.clientX, event.clientY);
  });
  popup.addEventListener("pointerdown", (event) => {
    copyHeld = false;
    if (copyKey && !copyKey.key.contains(event.target)) dropCopyKey();
    if (!model.copy || event.pointerType === "mouse") return;
    copyFrom = { x: event.clientX, y: event.clientY };
    const target = event.target;
    clearTimeout(copyTimer);
    copyTimer = setTimeout(() => { copyHeld = offerCopy(target, copyFrom.x, copyFrom.y); }, COPY_HOLD_MS);
  });
  popup.addEventListener("pointermove", (event) => {
    if (copyFrom && Math.hypot(event.clientX - copyFrom.x, event.clientY - copyFrom.y) > COPY_SLIP) clearTimeout(copyTimer);
  });
  ["pointerup", "pointercancel"].forEach((kind) => popup.addEventListener(kind, () => clearTimeout(copyTimer)));
  popup.addEventListener("scroll", dropCopyKey, { passive: true, capture: true });
  // The tap that a held finger ends with looks nothing up.
  popup.addEventListener("click", (event) => {
    if (!copyHeld) return;
    copyHeld = false;
    if (copyKey && copyKey.key.contains(event.target)) return;
    event.stopImmediatePropagation();
    event.preventDefault();
  }, { capture: true });

  function linkText(link) {
    return (link.dataset.query || link.textContent || "").replace(/\s+/g, "").slice(0, INSIDE_LENGTH);
  }

  // ---- Mouse hover lookup inside definitions ----
  // Follows model.hover ("always", "shift", or "off"; desktop only). Waits briefly for the
  // pointer to rest before triggering a lookup, and requires pointer movement after a new result
  // renders so the stationary cursor does not immediately chain-lookup the replacement text.
  let lastPointer = null;
  document.addEventListener("pointermove", (event) => { lastPointer = { x: event.clientX, y: event.clientY }; }, { passive: true });
  const HOVER_REST_MS = 180;
  const HOVER_MOVE_PX = 6;
  let hoverTimer = 0;
  let hoverHeld = null; // Where the pointer was when a result came; null: free to look up
  let hoverLast = "";

  // The desktop's popup editor gives the popup the controller when it is clicked (model.tellPress).
  document.addEventListener("pointerdown", () => { if (model.tellPress) post({ type: "press" }); }, { capture: true, passive: true });

  popup.addEventListener("pointermove", (event) => {
    clearTimeout(hoverTimer);
    if (event.pointerType !== "mouse" || pad || (model.look || {}).inside === "off") return;
    const mode = model.hover || "off";
    if (mode === "off" || (mode === "shift" && !event.shiftKey)) return;
    if (event.buttons) return; // a selection being made, or a drag
    if (hoverHeld) {
      if (Math.hypot(event.clientX - hoverHeld.x, event.clientY - hoverHeld.y) < HOVER_MOVE_PX) return;
      hoverHeld = null;
    }
    const target = event.target;
    if (!insideArea(target) || target.closest(".link")) return;
    const x = event.clientX;
    const y = event.clientY;
    hoverTimer = setTimeout(() => {
      const text = textAt(x, y);
      if (!text || text === hoverLast) return;
      hoverLast = text;
      hoverHeld = { x: x, y: y };
      lookInside(text, false, target);
      post({ type: "feedback", kind: "step" });
    }, HOVER_REST_MS);
  });
  popup.addEventListener("pointerleave", () => {
    clearTimeout(hoverTimer);
    hoverLast = "";
  });

  /** The words that led to this result, each a step back to it. */
  function trailRow() {
    const row = element("div", "trail");
    const back = element("button", "trail-back");
    // Drawn, because a font's "‹" does not stand in the middle of its line.
    const mark = document.createElementNS(SVG, "svg");
    mark.setAttribute("viewBox", "0 0 24 24");
    mark.setAttribute("aria-hidden", "true");
    const line = document.createElementNS(SVG, "path");
    line.setAttribute("d", "M14.5 7 9.5 12 14.5 17");
    mark.appendChild(line);
    back.appendChild(mark);
    back.type = "button";
    back.setAttribute("aria-label", (model.labels && model.labels.back) || "Back");
    back.addEventListener("click", (event) => { event.stopPropagation(); post({ type: "back" }); });
    row.appendChild(back);
    if (keyOf("back")) row.appendChild(keyMark(keyOf("back")));
    model.trail.forEach((word, index) => {
      const step = element("span", "trail-step", trailWords[index] || word);
      step.addEventListener("click", (event) => { event.stopPropagation(); post({ type: "back", to: index }); });
      row.appendChild(step);
      row.appendChild(element("span", "trail-gap", "›"));
    });
    row.appendChild(element("span", "trail-here", entryWord((model.entries || []).find(wanted)) || model.here || ""));
    return row;
  }

  /** Another tab's page rises a little into view (Furochibi's Turns.rise). */
  function rise(nodes) {
    if (still) return;
    // Only animate the first few visible nodes so switching tabs never promotes dozens of
    // offscreen entries to compositor layers.
    let count = 0;
    for (let i = 0; i < nodes.length && count < 3; i++) {
      play(nodes[i], "rising");
      count++;
    }
  }
  /**
   * Another character of the rail: its card shown over the one before (a crossfade with it
   * settling from a touch further away, Furochibi's Turns.place), the rail's tab on its way to it.
   * Nothing is drawn again, so the popup keeps its height and the text never goes blank.
   */
  function showKanji(index) {
    kanjiIndex = index;
    if (currentPane) currentPane.kanjiIndex = index;
    const root = activeRoot();
    root.querySelectorAll(":scope > .kanji-deck > .kanji-card").forEach((card) => {
      const on = Number(card.dataset.char) === index;
      if (on && !card.classList.contains("on") && !still) play(card, "settling");
      card.classList.toggle("on", on);
    });
    chipSpans.forEach(([, , chip], i) => {
      chip.classList.toggle("active", i === index);
      chip.setAttribute("aria-pressed", i === index ? "true" : "false");
    });
    const count = root.querySelector(":scope > .kanji-rail .kanji-rail-count");
    if (count) count.textContent = (index + 1) + " / " + chipSpans.length;
    const chip = chipSpans[index];
    if (chip) {
      setFoldTarget(chip[0], chip[1]);
      aim(marks.kanji, chip[0], chip[1], false);
    }
    popup.classList.toggle("first-char", index === 0);
    if (model.choose) {
      const first = shownEntries()[0];
      if (first) chooseEntry(Number(first.dataset.index), false);
    }
  }
  /** The entries that can be seen: not those of a hidden tab or a kanji card that is not shown. */
  function shownEntries() {
    return Array.from(activeRoot().querySelectorAll(".entry")).filter((node) => !node.closest(".kanji-card:not(.on)"));
  }

  /** The row of tabs, with the controller's L and R at its ends (shown only with a controller). */
  function tabRow() {
    const row = element("div", "tabs inked");
    row.setAttribute("role", "tablist");
    row.appendChild(element("i", "tab-ink"));
    row.appendChild(keyMark(keyOf("left") || "L", "left"));
    const labels = model.labels || {};
    tabs.forEach((one) => {
      // Turned over as before a redraw, so that a word does not fade in again each time.
      const node = element("span", "tab" + (one.kind === tab ? " on" : "") + (inkedKinds.has(one.kind) ? " inked" : ""));
      node.dataset.kind = one.kind;
      node.setAttribute("role", "tab");
      node.appendChild(element("span", "tab-name", labels[one.kind + "s"] || (one.kind === "name" ? null : labels[one.kind]) || KIND_LABELS[one.kind]));
      node.appendChild(element("span", "tab-count", one.kind === "kanji" && one.characters
        ? one.dictionaries + " (" + one.characters + ")" : String(one.count)));
      node.addEventListener("click", (event) => {
        event.stopPropagation();
        choose(one.kind);
      });
      row.appendChild(node);
    });
    row.appendChild(keyMark(keyOf("right") || "R", "right"));
    return row;
  }

  // ---- In-page popup height easing (Reader.easeInPage) ----
  // When the host window cannot animate height smoothly (e.g. Qt WebEngine, where per-frame
  // viewport resizes are expensive), the page animates .popup height itself: the host expands
  // immediately to the taller height, the CSS height transitions to the target, and the page
  // posts {type:"eased"} when finished so the host can shrink the window if needed.
  let pageEase = false, easeToEntry = false, heightEase = null, lastFit = 0, lastContent = 0;
  // True for the one report a tab's change sends before its ease starts: the app reads it as
  // "an ease follows" (the size message's pageEase), and keeps the taller window until "eased".
  let easeComing = false;
  /** Stops an ease's timer and its wait for the window to grow. */
  function letGo(state) {
    clearTimeout(state.timer);
    if (state.go) window.removeEventListener("resize", state.go);
  }
  /**
   * A running ease ends where it is (a new word, another tab): the box takes its own height
   * again. [tell]: the app is told, as at an ease's end; not where another ease follows at once.
   */
  function cancelEase(tell) {
    const state = heightEase;
    if (!state) return;
    letGo(state);
    heightEase = null;
    popup.style.transition = "";
    popup.style.height = "";
    if (tell) post({ type: "eased" });
  }
  function easeHeight(from) {
    if (!pageEase || stage || still || !(from > 0)) return;
    const before = heightEase;
    if (before) letGo(before);
    // A report held back by the ease before is owed by this one.
    const state = { timer: 0, started: false, go: null, owed: !!(before && before.owed) };
    heightEase = state;
    popup.style.transition = "none";
    popup.style.height = from + "px";
    void popup.offsetHeight;
    const finish = () => {
      letGo(state);
      if (heightEase !== state) return;
      heightEase = null;
      popup.style.transition = "";
      popup.style.height = "";
      post({ type: "eased" });
      if (state.owed) reportSoon();
    };
    function go() {
      window.removeEventListener("resize", go);
      if (state.started || heightEase !== state) return;
      state.started = true;
      // The height the window will take: the entry's or the whole content's, as the app fits it.
      const asked = (easeToEntry ? Math.min(lastFit || lastContent, lastContent || lastFit) : lastContent) || popup.scrollHeight;
      const to = Math.max(1, Math.min(asked, window.innerHeight));
      popup.style.transition = "height 0.2s cubic-bezier(0.2, 0.8, 0.3, 1)";
      popup.style.height = to + "px";
      clearTimeout(state.timer);
      state.timer = setTimeout(finish, 240);
    }
    state.go = go;
    if (((easeToEntry ? Math.min(lastFit || lastContent, lastContent || lastFit) : lastContent) || 0) > window.innerHeight + 1) {
      // Taller: once the window has grown (or a moment later, if it cannot).
      window.addEventListener("resize", go);
      state.timer = setTimeout(go, 150);
    } else {
      go();
    }
  }

  // ---- The layer (Reader.stage) ----
  // Where the app gives the page a window that covers the whole game and never moves (Furoshiki on
  // Linux), the page places the box in it. The box, its content, its height and the blurred game
  // behind it are then drawn in one frame, and nothing waits for a window to be moved or resized.
  let stage = null, stageBox = null, behind = null;
  let boxEase = null;     // the height's animation, while it runs
  let boxAt = null;       // where the box is at rest: { left, top, width, height, above }
  let boxHeight = 0;      // how tall it is there
  let boxFresh = true;    // the next placement is a new word's: at once, without an ease
  let boxMotion = null;   // [milliseconds, curve] of the next ease, where it is not the usual one
  /** A long way takes a little longer, up to 120 ms, so that its first steps are not leaps. */
  const TAB_MOTION = [200, "cubic-bezier(0.2, 0.8, 0.3, 1)"];
  /** Entries change their height at once and their parts slide there: the box's height is eased apart from them. */
  const inPlace = () => isAndroid || !!stage;
  function setStage(spec) {
    if (!stageBox) {
      const whole = element("div", "stage");
      stageBox = element("div", "stage-box");
      behind = element("div", "behind");
      popup.parentNode.insertBefore(whole, popup);
      whole.appendChild(stageBox);
      stageBox.appendChild(behind);
      stageBox.appendChild(popup);
      document.documentElement.classList.add("staged");
    }
    stage = spec;
    stageBox.parentNode.style.width = spec.w + "px";
    stageBox.parentNode.style.height = spec.h + "px";
    stageBox.style.width = spec.wide + "px";
    pace.rate = spec.rate || 0;
  }
  /**
   * Where the box goes for these measures, as LookupFlow::Position places a window: above what it
   * keeps clear of where it fits there, else below, else on the side with more room and only as
   * tall as that room.
   */
  function placeFor(measures) {
    const s = stage, m = s.margin;
    const want = Math.ceil(s.entry ? Math.min(measures.fit, measures.content) : measures.content);
    const above = s.keepTop - 2 * m, below = s.h - s.keepBottom - 2 * m;
    const within = (tallest) => Math.max(1, Math.min(want, Math.max(56, Math.floor(tallest))));
    let height = within(Math.min(Math.max(s.h * s.share / 100, measures.need), Math.max(above, below)));
    const goesAbove = height <= above || above >= below;
    const room = goesAbove ? above : below;
    if (height > room) height = within(room);
    const left = Math.max(m, Math.min(s.near - 10, Math.max(m, s.w - 1 - m - s.wide)));
    const top = goesAbove ? Math.max(s.keepTop - m - height, m)
      : Math.min(s.keepBottom - 1 + m, Math.max(m, s.h - 1 - m - height));
    return { left: left, top: top, width: s.wide, height: height, above: goesAbove };
  }
  function putBox(at) {
    stageBox.style.left = at.left + "px";
    // The edge next to the word stays where it is while the height eases.
    stageBox.style.top = at.above ? "" : at.top + "px";
    stageBox.style.bottom = at.above ? (stage.h - at.top - at.height) + "px" : "";
    stageBox.style.setProperty("--room", at.height + "px");
  }
  /** Stops the box's ease, if one runs, and says how far it was. */
  function stopBoxEase() {
    const was = boxEase;
    if (!was) return null;
    boxEase = null;
    was.now = popup.getBoundingClientRect().height;
    was.time = was.move.currentTime || 0;
    was.move.onfinish = null;
    was.move.cancel();
    popup.style.overflowY = "";
    return was;
  }
  function easeBox(from, to, motion, time) {
    // A bar that comes and goes with the height would lay the text out anew on the way.
    popup.style.overflowY = popup.scrollHeight > popup.clientHeight + 1 ? "scroll" : "hidden";
    const move = popup.animate([{ height: from + "px", maxHeight: from + "px" }, { height: to + "px", maxHeight: to + "px" }],
      { duration: motion[0], easing: motion[1] });
    if (time) move.currentTime = time;
    paceNew();
    const ease = { move: move, from: from, to: to, motion: motion };
    boxEase = ease;
    move.onfinish = () => {
      if (boxEase !== ease) return;
      boxEase = null;
      popup.style.overflowY = "";
    };
  }
  /**
   * The box to its place for [measures], from the height it was drawn at (that of the ease [was],
   * else the one it rested at): eased, or at once for a new word.
   */
  function settleBox(measures, was) {
    const drawn = was ? was.now : boxHeight;
    let at = placeFor(measures);
    const moved = !boxAt || boxAt.height !== at.height;
    putBox(at);
    if (moved) {
      // The bar at the side takes a little of the width: with it, or without it, the text can be another height.
      const again = measureBox();
      if (again.content !== measures.content || again.fit !== measures.fit) {
        measures = again;
        at = placeFor(measures);
        putBox(at);
      }
    }
    const same = boxAt && boxAt.above === at.above && boxAt.left === at.left &&
      (at.above ? boxAt.top + boxAt.height === at.top + at.height : boxAt.top === at.top);
    boxAt = at;
    behind.style.borderRadius = getComputedStyle(popup).borderRadius;
    const to = popup.getBoundingClientRect().height;
    const easing = !still && !boxFresh && same && drawn > 0;
    if (easing && was && Math.abs(was.to - to) < 1) {
      easeBox(was.from, was.to, was.motion, was.time); // on its way there already
    } else if (easing && Math.abs(drawn - to) >= 1 && (was || performance.now() < easeUntil)) {
      easeBox(drawn, to, boxMotion || [TAB_MOTION[0] + Math.min(120, 0.3 * Math.abs(drawn - to)), TAB_MOTION[1]], 0);
    }
    boxHeight = to;
    boxFresh = false;
    boxMotion = null;
    return measures;
  }

  /** Shows another kind's tab: [kind], or a step along the row (Reader.tab). Keeps built panes cached. */
  function choose(kind) {
    if (asking >= 0 || kind === tab || !tabs.some((one) => one.kind === kind)) return;
    letGoOfParts(); // the pieces are the other tab's
    const heightBefore = popup.offsetHeight;
    // The new tab's height is measured without the ease before (report below), which then goes
    // on from where it was.
    cancelEase(false);
    if (currentPane) {
      currentPane.scrollTop = popup.scrollTop;
      currentPane.chosen = chosen;
      currentPane.kanjiIndex = kanjiIndex;
      currentPane.pane.classList.add("hidden");
    }
    clippedParts.forEach((part) => { if (part.style.clipPath) part.style.clipPath = ""; });
    clippedParts.clear();
    tab = kind;
    popup.dataset.tab = kind;
    // Update the persistent tab row and immediately start the tab-ink spring.
    tabSpans.forEach(([left, right, node]) => {
      const on = node.dataset.kind === kind;
      node.classList.toggle("on", on);
      if (on) aim(marks.tab, left, right, false);
    });
    let state = tabPanes.get(kind);
    const cached = !!state;
    if (state) {
      state.pane.classList.remove("hidden");
      kanjiIndex = state.kanjiIndex;
      chosen = state.chosen;
      popup.scrollTop = state.scrollTop;
    } else {
      state = buildPane(kind, true);
      kanjiIndex = state.kanjiIndex;
      chosen = state.chosen;
      popup.scrollTop = 0;
    }
    currentPane = state;
    follow = -1;
    restTop = popup.scrollTop;
    stepping = false;
    popup.classList.toggle("folder", state.kanjiChars.length > 1 && !model.message);
    easeUntil = performance.now() + 600; // set BEFORE report() so the host eases height smoothly
    clampSenses();
    pin();
    placePaneMarks(true);
    rise([state.pane]);
    // The same test as easeHeight's: this report is the only one the app gets before the ease
    // (report waits while one runs), so it has to say that one follows.
    easeComing = pageEase && !stage && !still && heightBefore > 0;
    report(true);
    easeComing = false;
    easeHeight(heightBefore);
    if (laterTimer) { clearTimeout(laterTimer); laterTimer = 0; } // the old tab's, if still waiting
    scheduleLater();
    tellOpened(); // of the entry chosen in this tab
    post({ type: "tab", kind: kind });
  }

  // ---- A dictionary's own layout: Yomitan's structured content, as the dictionary sets it ----
  // Built element by element from a list of what may be there: a dictionary's text is never read
  // as markup, its links lead nowhere, and a style cannot fetch anything.
  const CONTENT_TAGS = new Set(["br", "ruby", "rt", "rp", "table", "thead", "tbody", "tfoot", "tr", "td", "th",
    "span", "div", "ol", "ul", "li", "details", "summary", "a", "img", "b", "i", "em", "strong", "sub", "sup", "p"]);
  const CONTENT_STYLES = ["fontStyle", "fontWeight", "fontSize", "color", "backgroundColor", "textDecorationLine",
    "textDecorationStyle", "textDecorationColor", "borderColor", "borderStyle", "borderRadius", "borderWidth",
    "verticalAlign", "textAlign", "textEmphasis", "margin", "marginTop", "marginLeft", "marginRight", "marginBottom",
    "padding", "paddingTop", "paddingLeft", "paddingRight", "paddingBottom", "wordBreak", "whiteSpace", "listStyleType",
    "background", "clipPath", "textShadow", "cursor"];

  const RTL_LANGS = /^(ar|he|fa|ur|yi|ps|ckb|dv|sd|ug)(-|$)/i;
  const BLOCK_TAGS = new Set(["div", "li", "p", "td", "th", "summary", "details"]);

  function unsafeCss(text) {
    const plain = String(text || "").replace(/\\([0-9a-f]{1,6}\s?|.)/gi, (_, esc) => {
      if (/^[0-9a-f]/i.test(esc)) {
        const code = parseInt(esc, 16);
        return code > 0 && code <= 0x10ffff ? String.fromCodePoint(code) : "";
      }
      return esc;
    });
    return /url\s*\(|image-set\s*\(|expression\s*\(|javascript\s*:|-moz-binding|@import/i.test(plain);
  }

  /**
   * The long arrow that dictionaries put before the word an entry leads to. Drawn, not written: few
   * fonts have it (U+27F6), and those that do have it at a height of their own, off the middle of
   * the characters beside it.
   */
  function arrow() {
    const node = element("span", "sc-arrow");
    node.setAttribute("aria-hidden", "true");
    node.innerHTML = '<svg viewBox="0 0 24 16"><path d="M1.5 8H22M16.5 2.5 22 8l-5.5 5.5"/></svg>';
    return node;
  }

  function content(node, out, media) {
    if (node === null || node === undefined) return;
    if (typeof node === "string" || typeof node === "number") {
      String(node).split("\u27f6").forEach((text, at) => {
        if (at) out.appendChild(arrow());
        if (text) out.appendChild(document.createTextNode(text));
      });
      return;
    }
    if (Array.isArray(node)) {
      node.forEach((one) => content(one, out, media));
      return;
    }
    if (typeof node !== "object") return;
    const tag = String(node.tag || "span");
    if (!CONTENT_TAGS.has(tag)) {
      content(node.content, out, media);
      return;
    }
    if (tag === "img") {
      out.appendChild(picture(node, media));
      return;
    }
    // Yomitan's class names beside this page's, as some dictionaries' stylesheets use them.
    const made = element(tag === "a" ? "span" : tag, "sc-" + tag + " gloss-sc-" + tag);
    if (node.data && typeof node.data === "object") {
      Object.keys(node.data).forEach((key) => {
        if (/^[\p{L}\p{N}_-]+$/u.test(key)) made.setAttribute(dataName(key), String(node.data[key]));
      });
    }
    if (node.style && typeof node.style === "object") {
      CONTENT_STYLES.forEach((key) => {
        const value = node.style[key];
        if (value === undefined || value === null) return;
        const text = String(value);
        if (unsafeCss(text)) return;
        if (key === "backgroundColor" && solidColour(text)) made.classList.add("own-ground");
        made.style[key] = typeof value === "number" && /^(margin|padding|fontSize|borderWidth|borderRadius)/.test(key) ? value + "em" : text;
      });
    }
    // Text on a box of the dictionary's own colour keeps its colour, and so does what is in the box.
    const css = node.style && typeof node.style === "object" ? node.style : {};
    const boxed = [css.background, css.backgroundColor].some((one) => one && fills(String(one)));
    const cut = /^var\(--background-color(?![\w-])/.test(String(css.color || ""));
    if (boxed || cut) made.classList.add("own-box");
    if (css.color && (cut || !(boxed || boxesOpen)) && made.style.color) {
      made.dataset.ink = String(css.color);
      ink(made);
    }
    if (node.lang && /^[A-Za-z-]{2,12}$/.test(node.lang)) made.lang = node.lang;
    // Arabic, Hebrew, Persian or Urdu runs right to left; any block finds its own direction from
    // its first letters, so a line of Arabic with Japanese in it reads in the right order.
    if (RTL_LANGS.test(made.lang || "")) made.dir = "rtl";
    else if (BLOCK_TAGS.has(tag)) made.dir = "auto";
    if (node.title) made.title = String(node.title);
    if ((tag === "td" || tag === "th") && node.colSpan > 1) made.colSpan = Math.min(20, Number(node.colSpan));
    if ((tag === "td" || tag === "th") && node.rowSpan > 1) made.rowSpan = Math.min(50, Number(node.rowSpan));
    if (tag === "details" && node.open) made.open = true;
    if (tag === "a") {
      made.classList.add("link");
      // A dictionary's link to another of its words ("?query=筋書き&wildcards=off"): the word it
      // names is what a click looks up, whatever the link's own text says ("→", "see also").
      const query = /[?&]query=([^&#]*)/.exec(String(node.href || ""));
      if (query) {
        try { made.dataset.query = decodeURIComponent(query[1].replace(/\+/g, " ")); } catch (error) { /* its text is used */ }
      } else if (/^https?:\/\//i.test(String(node.href || ""))) {
        made.dataset.address = String(node.href);
      }
    }
    if (boxed) boxesOpen++;
    content(node.content, made, media);
    if (boxed) boxesOpen--;
    out.appendChild(made);
  }
  const filling = new Map(); // a background as the dictionary gives it → whether it hides the ground
  function fills(background) {
    let known = filling.get(background);
    if (known === undefined) {
      const colour = resolved(background);
      known = colour ? colour[3] >= 0.5 : /gradient|url\(/i.test(background);
      filling.set(background, known);
    }
    return known;
  }
  let boxesOpen = 0; // the dictionary's own coloured boxes round what is being made

  /**
   * Converts a Yomitan structured-content data key into its HTML attribute name, matching
   * dataset["sc" + Key]: capitalizes the first character so both "Contents" and "contents" map
   * to data-sc-contents (avoiding double hyphens for capitalized keys such as 大辞泉's), while
   * preserving non-ASCII keys such as "歴史" as data-sc歴史 for dictionary stylesheets.
   */
  function dataName(key) {
    const camel = key.charAt(0).toUpperCase() + key.slice(1);
    return "data-sc" + camel.replace(/[A-Z]/g, (c) => "-" + c.toLowerCase());
  }

  /** A number of a picture's size in its unit (Yomitan's sizeUnits: px, or em to sit in a line). */
  function measure(value, unit) {
    const number = Number(value);
    return number > 0 && number < 4000 ? number + unit : "";
  }

  /**
   * A picture from the dictionary's zip (Yomitan's "img", or an image item), as the app handed it
   * over: [media] maps its path to a data address, the only source a picture may have. A
   * monochrome one (a rare character's glyph) is drawn in the text's colour through it as a mask.
   * Without the picture, what it stands for, when it says.
   */
  function picture(node, media) {
    let source = media && typeof node.path === "string" ? media[node.path] : null;
    // A picture sent once and named after ("pic:" and its key), kept until the page loads again.
    if (typeof source === "string" && source.startsWith("pic:")) source = pictureStore.get(source.slice(4));
    if (typeof source !== "string" || !/^data:image\/[a-z0-9.+-]+;base64,[a-z0-9+/=\s]+$/i.test(source)) {
      return element("span", "sc-img missing", node.alt || node.title || node.description || "");
    }
    const unit = node.sizeUnits === "em" ? "em" : "px";
    const ratio = Number(node.width) > 0 && Number(node.height) > 0 ? Number(node.height) / Number(node.width) : 0;
    let width = Number(node.preferredWidth) || 0, height = Number(node.preferredHeight) || 0;
    if (width && !height && ratio) height = width * ratio;
    if (height && !width && ratio) width = height / ratio;
    if (!width && !height) { width = Number(node.width) || 0; height = Number(node.height) || 0; }
    const box = element("span", "sc-img gloss-image-container" + (unit === "em" ? " em-units" : ""));
    box.dataset.scAppearance = node.appearance === "monochrome" ? "monochrome" : "auto";
    if (node.data && typeof node.data === "object") {
      Object.keys(node.data).forEach((key) => {
        if (/^[\p{L}\p{N}_-]+$/u.test(key)) box.setAttribute(dataName(key), String(node.data[key]));
      });
    }
    if (measure(width, unit)) box.style.width = measure(width, unit);
    if (measure(height, unit)) box.style.height = measure(height, unit);
    if (typeof node.verticalAlign === "string" && /^[a-z-]+$/.test(node.verticalAlign)) box.style.verticalAlign = node.verticalAlign;
    if (typeof node.border === "string" && !unsafeCss(node.border)) box.style.border = node.border;
    if (typeof node.borderRadius === "string" && !unsafeCss(node.borderRadius)) box.style.borderRadius = node.borderRadius;
    if (node.title) box.title = String(node.title);
    if (node.appearance === "monochrome") {
      const mask = element("span", "gloss-image-mask");
      const address = 'url("' + source.replace(/[\s"'()\\]/g, "") + '")';
      mask.style.webkitMaskImage = address;
      mask.style.maskImage = address;
      box.appendChild(mask);
    } else {
      const image = element("img", "gloss-image");
      image.alt = node.alt || "";
      image.decoding = "async";
      if (node.pixelated || node.imageRendering === "pixelated") image.style.imageRendering = "pixelated";
      else if (node.imageRendering === "crisp-edges") image.style.imageRendering = "crisp-edges";
      if (node.background === false) box.classList.add("no-background");
      image.addEventListener("load", () => {
        // A picture that says no size takes its own, as Yomitan gives it (it keeps each picture's
        // size when it imports), so that the dictionary's stylesheet can cap it (max-width on
        // .gloss-image-link: a rhyme mark or a rare character one letter wide).
        if (!width && !height && image.naturalWidth > 0 && image.naturalHeight > 0) {
          box.style.width = image.naturalWidth + "px";
          box.style.aspectRatio = image.naturalWidth + " / " + image.naturalHeight;
          box.classList.remove("natural");
        }
        reportSoon();
      });
      image.src = source;
      box.appendChild(image);
    }
    if (!width && !height) box.classList.add("natural");
    // Yomitan's own wrapper, which dictionaries' stylesheets size and pick pictures by.
    const link = element("span", "gloss-image-link");
    if (typeof node.path === "string") link.dataset.path = node.path;
    link.appendChild(box);
    return link;
  }

  /**
   * A plain definition's lines, each a block that finds its own direction: one line of Arabic and
   * the next of Japanese each read in their own order (a bidi paragraph per line).
   */
  function lines(text, out) {
    const all = String(text === undefined || text === null ? "" : text);
    // Right-to-left lines among the others keep a line each even in the compact layout: run on,
    // a line of Arabic and one of Japanese cannot be read in either order.
    if (/[\u0590-\u08FF\uFB1D-\uFDFF\uFE70-\uFEFF]/.test(all)) out.classList.add("bidi");
    all.split(/\r?\n/).forEach((line) => {
      const node = element("div", "sc-line", line);
      node.dir = "auto";
      out.appendChild(node);
    });
  }

  /**
   * One glossary as its dictionary laid it out: its definitions, each a block of its own, with
   * the pictures of [media] (path to data address). Several plain definitions are a list.
   */
  function glossary(items, media) {
    const out = element("div", "sc");
    const list = Array.isArray(items) ? items : [items];
    if (list.length > 1) out.classList.add("several");
    list.forEach((item) => {
      const block = element("div", "sc-definition");
      block.dir = "auto";
      if (typeof item === "string" || (item && item.type === "text")) lines(typeof item === "string" ? item : item.text, block);
      else if (item && item.type === "structured-content") content(item.content, block, media);
      else if (item && item.type === "image") block.appendChild(picture(item, media));
      else return; // the pointer of an inflected form
      if (typeof item === "string" || (item && item.type === "text")) block.classList.add("plain");
      out.appendChild(block);
    });
    return out;
  }

  // ---- The dictionaries' own stylesheets (styles.css), as Yomitan applies them ----
  // Each rule's selectors are put under its own dictionary's senses, so it styles nothing else,
  // and nested rules are written out flat (the Thor's WebView, Chromium 109, has no CSS nesting,
  // and Jitendex's stylesheet uses it). Nothing may be fetched: @import, @font-face and any
  // declaration with url() are left out.

  /** The rules of a stylesheet: {prelude, decls, rules} blocks, at-rules among them. */
  function parseCss(text) {
    let at = 0;
    function block(top) {
      const out = { decls: [], rules: [] };
      let buffer = "";
      while (at < text.length) {
        const c = text[at];
        if (c === '"' || c === "'") {
          let stop = at + 1;
          while (stop < text.length) {
            if (text[stop] === "\\") { stop += 2; continue; }
            if (text[stop] === c) { stop++; break; }
            stop++;
          }
          const end = Math.min(stop, text.length);
          buffer += text.slice(at, end);
          at = end;
          continue;
        }
        at++;
        if (c === "{") {
          const prelude = buffer.trim();
          buffer = "";
          const inner = block();
          inner.prelude = prelude;
          out.rules.push(inner);
        } else if (c === "}") {
          if (!top) break;
          buffer = ""; // one too many: what comes after it still counts
        } else if (c === ";") {
          if (buffer.trim()) out.decls.push(buffer.trim());
          buffer = "";
        } else {
          buffer += c;
        }
      }
      if (buffer.trim()) out.decls.push(buffer.trim());
      return out;
    }
    text = text.replace(/\/\*[\s\S]*?\*\//g, "");
    return block(true);
  }

  /** A selector list split at its top-level commas. */
  function selectorsOf(prelude) {
    const out = [];
    let depth = 0, from = 0, quote = "";
    for (let i = 0; i < prelude.length; ++i) {
      const c = prelude[i];
      if (quote) {
        if (c === "\\") { i++; continue; }
        if (c === quote) quote = "";
        continue;
      }
      if (c === '"' || c === "'") quote = c;
      else if (c === "(" || c === "[") depth++;
      else if (c === ")" || c === "]") depth = Math.max(0, depth - 1);
      else if (c === "," && depth === 0) { out.push(prelude.slice(from, i).trim()); from = i + 1; }
    }
    out.push(prelude.slice(from).trim());
    return out.filter(Boolean);
  }

  /**
   * Whether a CSS colour hides what is behind it. Text on such a ground of a dictionary's own (a
   * tag) goes without the popup's outline, which has the popup's ground: white round the white
   * letters of a tag on a light look.
   */
  function solidColour(value) {
    const text = value.replace(/\s*!important\s*$/i, "").trim();
    if (/^(transparent|none|inherit|initial|unset|revert|currentcolor)$/i.test(text)) return false;
    return /^(#[0-9a-f]{3}|#[0-9a-f]{6}|[a-z]+|(rgb|hsl)a?\([^,\/()]+(,[^,\/()]+){2}\)|(rgb|hsl)\([^,\/()]+\))$/i.test(text);
  }

  /** The rules of [node] written out under [parents] (selectors), flat. */
  function writeCss(node, parents, out) {
    const decls = node.decls.filter((decl) => !unsafeCss(decl) && !/^@/.test(decl));
    const ground = decls.map((decl) => /^background(?:-color)?\s*:\s*([\s\S]+)$/i.exec(decl)).filter(Boolean).pop();
    if (ground && solidColour(ground[1]) && !decls.some((decl) => /^text-shadow\s*:/i.test(decl))) decls.push("text-shadow: none");
    if (node.prelude !== undefined && decls.length) out.push(parents.join(",\n") + " { " + decls.join("; ") + "; }");
    node.rules.forEach((rule) => {
      const prelude = rule.prelude || "";
      if (prelude[0] === "@") {
        // @media and @supports keep their condition; the rest (@font-face, @keyframes, @import...) go.
        if (!/^@(media|supports)\b/i.test(prelude) || unsafeCss(prelude)) return;
        const inner = [];
        writeCss({ decls: [], rules: rule.rules.concat(rule.decls.length ? [{ prelude: "&", decls: rule.decls, rules: [] }] : []) }, parents, inner);
        if (inner.length) out.push(prelude + " {\n" + inner.join("\n") + "\n}");
        return;
      }
      const selectors = [];
      selectorsOf(prelude).forEach((selector) => parents.forEach((parent) => {
        selectors.push(selector.indexOf("&") >= 0 ? selector.replace(/&/g, parent) : parent + " " + selector);
      }));
      if (selectors.length) writeCss(rule, selectors, out);
    });
  }

  let stylesShown = "";

  let scopedStyles = new Map(); // title → { css, scoped }
  const pictureStore = new Map(); // a picture's key → its data address (SharePictures)
  function dictionaryStyles(styles) {
    let node = document.getElementById("dictionaries");
    if (!node) {
      node = document.createElement("style");
      node.id = "dictionaries";
      const before = document.getElementById("console");
      document.head.insertBefore(node, before || null);
    }
    const parts = [];
    const kept = new Map();
    Object.keys(styles || {}).sort().forEach((title) => {
      const css = String(styles[title] || "");
      if (!css.trim()) return;
      // A stylesheet is scoped once and kept: the same ones come with every lookup.
      const known = scopedStyles.get(title);
      let scoped;
      if (known && known.css === css) {
        scoped = known.scoped;
      } else {
        const name = String(title).replace(/["\\]/g, "\\$&").replace(/\n/g, " ");
        const out = [];
        writeCss(parseCss(css), ['.sense[data-dictionary="' + name + '"] .sc'], out);
        // Text in the page's own ground is a sign cut out of a filled box: it needs a real colour.
        scoped = out.join("\n").replace(/(^|[{;\s])color:\s*var\(--background-color(?![\w-])[^)]*\)/g, "$1color: var(--ground)");
      }
      kept.set(title, { css, scoped });
      parts.push(scoped);
    });
    scopedStyles = kept;
    const text = parts.join("\n").replace(/<\/style/gi, "");
    if (text !== stylesShown) {
      stylesShown = text;
      node.textContent = text;
      inkSheets();
    }
  }

  // ---- A dictionary's own colours, made to be read on the popup's ground ----
  // Dictionaries choose the colours of their text for white paper. A colour that is hard to read on
  // the style's ground is made lighter, or darker on a light ground, as far as it needs to be. Each
  // colour is worked out once for a style and an opacity.
  const READABLE = 4.5;
  const inks = new Map();        // a colour as the dictionary gives it → as the popup shows it
  const authored = new WeakMap(); // a stylesheet's rule → its colour as the dictionary gives it
  let paper = null;              // the ground over the scene that suits it least; null where it has no plain colour
  let inkEnd = [255, 255, 255];
  let probe = null;
  const lightOf = (rgb) => [0.2126, 0.7152, 0.0722].reduce((sum, part, at) => {
    const value = rgb[at] / 255;
    return sum + part * (value <= 0.04045 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4));
  }, 0);
  const contrastOf = (a, b) => {
    const one = lightOf(a), other = lightOf(b);
    return (Math.max(one, other) + 0.05) / (Math.min(one, other) + 0.05);
  };
  const between = (a, b, part) => [0, 1, 2].map((at) => a[at] * (1 - part) + b[at] * part);
  /** Any colour of a dictionary as [red, green, blue, alpha], or null: names and variables too. */
  function resolved(colour) {
    if (!probe) {
      const place = element("div", "sc");
      place.hidden = true;
      probe = place.appendChild(document.createElement("i"));
      document.body.appendChild(place);
    }
    probe.style.color = "";
    probe.style.color = colour;
    if (!probe.style.color) return null;
    const said = getComputedStyle(probe).color;
    // A mixed colour is computed as color(srgb red green blue / alpha), each from 0 to 1.
    const mixed = /^color\(srgb ([\d.e-]+) ([\d.e-]+) ([\d.e-]+)(?: \/ ([\d.e-]+))?\)$/.exec(said);
    return mixed ? [mixed[1] * 255, mixed[2] * 255, mixed[3] * 255, mixed[4] === undefined ? 1 : Number(mixed[4])] : parseRgb(said);
  }
  function readable(colour) {
    if (!paper) return colour;
    let shown = inks.get(colour);
    if (shown === undefined) {
      const from = resolved(colour);
      shown = colour;
      if (from && from[3] > 0.5 && contrastOf(from, paper) < READABLE) {
        let made = from;
        for (let step = 1; step <= 10 && contrastOf(made, paper) < READABLE; step++) made = between(from, inkEnd, step / 10);
        shown = "rgb(" + made.slice(0, 3).map(Math.round).join(", ") + ")";
      }
      inks.set(colour, shown);
    }
    return shown;
  }
  /** The colour of one element's text. */
  function ink(node) {
    const own = node.dataset.ink;
    node.style.color = /^var\(--background-color(?![\w-])/.test(own) ? "var(--ground)" : readable(own);
  }
  function inkSheets() {
    const node = document.getElementById("dictionaries");
    if (!paper || !node || !node.sheet) return;
    const walk = (rules) => Array.from(rules || []).forEach((rule) => {
      const style = rule.style;
      if (style && style.color && !style.background && !style.backgroundColor) {
        if (!authored.has(rule)) authored.set(rule, style.color);
        const colour = authored.get(rule);
        if (!/inherit|currentcolor|transparent|initial|unset|var\(--(ground|text|fg)\b/i.test(colour)) {
          style.setProperty("color", readable(colour), style.getPropertyPriority("color"));
        }
      }
      if (rule.cssRules) walk(rule.cssRules);
    });
    walk(node.sheet.cssRules);
  }
  /** After a change of the style or of its opacity ([ground] as parseRgb gives it, or null). */
  function inkGround(ground, opacity) {
    inks.clear();
    filling.clear();
    if (ground) {
      const scene = lightOf(ground) < 0.2 ? [255, 255, 255] : [0, 0, 0];
      paper = between(scene, ground, Math.min(1, Math.max(0.2, ground[3] * opacity)));
      inkEnd = lightOf(paper) < 0.2 ? [255, 255, 255] : [0, 0, 0];
    } else paper = null;
    popup.querySelectorAll("[data-ink]").forEach(ink);
    inkSheets();
  }
  /** For the tests: a stylesheet as this page puts it under [scope]. */
  function scopedCss(css, scope) {
    const out = [];
    writeCss(parseCss(String(css || "")), [scope], out);
    return out.join("\n");
  }

  // ---- An inflected word's parts (entry.parts: the text's own kana, and what each piece says) ----
  // The label beside the headword ("« past « negative") opens into the word as it stands in the
  // text, cut into its pieces in reading order, each with its meaning under it; the piece in hand is
  // explained in a line. The words are inflections.js's. The label opens by a click, or with a
  // controller by holding "more" (morePress), whose mark there has a ring that fills meanwhile. The
  // label stays in the headline while the parts are open, so that nothing beside it moves.
  const MORE_HOLD_MS = 450;
  let partsAt = null;      // the breakdown that is open: {index, part}
  let partsHeld = false;   // L1 and R1 go between its pieces
  let partsTold = "";      // what the app was last told of that
  let moreTimer = 0, moreMark = null;
  const saidOf = (name) => (window.ReaderInflections || {})[name];
  /** The pieces that can be explained; none for a word without them. */
  function partsOf(entry) {
    const parts = (entry && entry.parts) || [];
    return parts.some((part) => (part.names || []).some(saidOf)) ? parts : [];
  }
  function inflectionLabel(entry) {
    const said = "« " + entry.reasons.join(" « ");
    if (!partsOf(entry).length) return element("span", "reasons", said);
    const label = element("button", "reasons opens");
    label.type = "button";
    label.setAttribute("aria-expanded", "false");
    label.appendChild(element("span", "reasons-said", said));
    label.appendChild(holdMark());
    label.addEventListener("click", (event) => { event.stopPropagation(); toggleParts(label.closest(".entry")); });
    return label;
  }
  /** "More"'s mark for a held press: the button's letter in a ring. */
  function holdMark() {
    const mark = keyMark("", "hold");
    const ring = document.createElementNS(SVG, "svg");
    ring.setAttribute("viewBox", "0 0 24 24");
    ["ring", "ring-fill"].forEach((name) => {
      const circle = document.createElementNS(SVG, "circle");
      circle.setAttribute("class", name);
      circle.setAttribute("cx", "12");
      circle.setAttribute("cy", "12");
      circle.setAttribute("r", "10.5");
      circle.setAttribute("pathLength", "1");
      ring.appendChild(circle);
    });
    mark.appendChild(ring);
    mark.appendChild(element("span", "hold-key", keyOf("more")));
    return mark;
  }
  /** What a piece means, under it: the word's own meaning under its stem where that is one short English verb. */
  function meaningOf(entry, part) {
    const names = part.names || [];
    if (names.length) return names.map((name) => (saidOf(name) || {}).short || name).join(" · ");
    // The first gloss, plain or somewhere in the dictionary's own layout.
    const verb = (node, depth) => {
      if (typeof node === "string") return /^to [a-z][a-z ]{0,13}$/.test(node.trim()) ? node.trim().slice(3) : "";
      if (Array.isArray(node)) {
        for (const one of node) { const found = verb(one, depth + 1); if (found) return found; }
        return "";
      }
      return node && typeof node === "object" && depth < 40 ? verb(node.content || node.text || "", depth + 1) : "";
    };
    const sense = (entry.senses || [])[0] || {};
    return verb(sense.glosses || [], 0) || verb(sense.content || [], 0);
  }
  function breakdown(entry, index) {
    const box = element("div", "breakdown");
    const row = box.appendChild(element("div", "parts"));
    const parts = partsOf(entry);
    const explained = parts.map((part, at) => at).filter((at) => (parts[at].names || []).length);
    parts.forEach((part, at) => {
      const own = (part.names || []).length > 0;
      const piece = element(own ? "button" : "span", "part" + (own ? "" : " stem") + (at === partsAt.part ? " on" : ""));
      piece.appendChild(element("span", "part-text", part.text));
      piece.appendChild(element("span", "part-means", meaningOf(entry, part)));
      if (own) {
        piece.type = "button";
        piece.setAttribute("aria-pressed", at === partsAt.part ? "true" : "false");
        piece.addEventListener("click", (event) => {
          event.stopPropagation();
          const section = piece.closest(".entry");
          if (partsAt && partsAt.part === at) toggleParts(section); else goToPart(section, at);
        });
      }
      row.appendChild(piece);
    });
    // Both marks after the pieces, which then stand still as the marks come and go.
    if (explained.length > 1) {
      row.appendChild(keyMark(keyOf("partLeft") || "L1", "left"));
      row.appendChild(keyMark(keyOf("partRight") || "R1", "right"));
    }
    ((parts[partsAt.part] || {}).names || []).forEach((name) => {
      const said = saidOf(name);
      if (!said) return;
      const line = box.appendChild(element("div", "part-says"));
      line.appendChild(element("b", null, said.title));
      line.appendChild(document.createTextNode(said.text));
    });
    return box;
  }
  /** Draws or takes away the breakdown of [section], as partsAt says. */
  function placeParts(section) {
    if (!section) return;
    const index = Number(section.dataset.index);
    const open = !!partsAt && partsAt.index === index;
    section.querySelectorAll(":scope > .breakdown.leaving").forEach((node) => node.remove());
    const old = section.querySelector(":scope > .breakdown");
    const label = section.querySelector(".reasons.opens");
    const box = open && label ? breakdown((model.entries || [])[index], index) : null;
    if (old && !box && label && !still && typeof old.animate === "function") {
      // Out of the layout at once, where it was: slide covers it up and takes it away.
      const top = old.offsetTop;
      old.classList.add("leaving");
      old.style.top = top + "px";
      old.setAttribute("aria-hidden", "true");
    } else if (old) {
      old.remove();
    }
    if (box) section.insertBefore(box, label.closest(".head").nextSibling);
    section.classList.toggle("parted", !!box);
    if (label) label.setAttribute("aria-expanded", box ? "true" : "false");
    tellParts();
  }
  function toggleParts(section) {
    if (!section || !section.querySelector(".reasons.opens")) return false;
    const index = Number(section.dataset.index);
    const before = partsAt;
    if (before && before.index !== index) {
      partsAt = null;
      placeParts(activeRoot().querySelector('.entry[data-index="' + before.index + '"]'));
    }
    if (before && before.index === index) partsAt = null;
    else partsAt = { index: index, part: partsOf(model.entries[index]).findIndex((part) => (part.names || []).length) };
    partsHeld = !!partsAt;
    unmarkWord();
    grow(section, () => placeParts(section));
    if (partsAt) {
      noteOpened({ at: section.querySelector(".head"), close: toggleParts,
        open: (one) => !!partsAt && partsAt.index === Number(one.dataset.index) });
    }
    post({ type: "feedback", kind: "step" });
    return true;
  }
  function goToPart(section, at) {
    partsAt = { index: Number(section.dataset.index), part: at };
    partsHeld = true;
    grow(section, () => placeParts(section));
    post({ type: "feedback", kind: "step" });
  }
  /** The piece [step] along from the one in hand, or -1. */
  function partAlong(step) {
    if (!partsAt || !partsHeld) return -1;
    const parts = partsOf((model.entries || [])[partsAt.index]);
    for (let at = partsAt.part + step; at >= 0 && at < parts.length; at += step) {
      if ((parts[at].names || []).length) return at;
    }
    return -1;
  }
  /** L1 and R1 are the breakdown's only while there is a piece that way: the app hears which. */
  function tellParts() {
    const held = !!partsAt && partsHeld;
    popup.classList.toggle("parts-held", held);
    // Where the same buttons go from tab to tab, the tabs' marks are off meanwhile.
    popup.classList.toggle("parts-tabs", held && (keyOf("left") || "L1") === (keyOf("partLeft") || "L1"));
    const said = { type: "parts", before: partAlong(-1) >= 0, after: partAlong(1) >= 0 };
    const told = said.before + "," + said.after;
    if (told === (partsTold || "false,false")) return;
    partsTold = told;
    post(said);
  }
  /** "More" went on to something else: L1 and R1 have their own work again. */
  function letGoOfParts() {
    if (!partsHeld) return;
    partsHeld = false;
    tellParts();
  }
  // ---- What was opened in an entry, for south to collapse again ----
  // Only what a press or a click opened: what the look has open from the start stays, so that south
  // closes such a popup at once. Each is { open(section), close(section), at }: whether it is still
  // open in that entry, how it is collapsed, and what is kept in view then.
  let opened = [];
  let openedTold = false; // what the app was last told
  function noteOpened(one) {
    opened.push(one);
    tellOpened();
  }
  /** What was opened last in [section] and still is. */
  function lastOpened(section) {
    return section ? opened.filter((one) => one.open(section)).slice(-1)[0] || null : null;
  }
  /** Whether south has something to collapse: the app hears it, as the button is else its own. */
  function tellOpened() {
    const on = !!lastOpened(chosenSection());
    if (on === openedTold) return;
    openedTold = on;
    post({ type: "opened", on: on });
  }
  /** Opens a dictionary's own collapsible part. */
  function openDetails(node) {
    grow(node.closest(".entry"), () => { node.open = true; });
    noteDetails(node);
  }
  function noteDetails(node) {
    noteOpened({ at: node, open: (section) => section.contains(node) && node.open,
      close: (section) => grow(section, () => { node.open = false; }) });
  }
  // One opened by a click opens after the click's handlers have run.
  popup.addEventListener("click", (event) => {
    const summary = event.target.closest && event.target.closest("summary");
    const node = summary && summary.closest("details");
    if (node && node.closest(".entry") && !node.open) requestAnimationFrame(() => { if (node.open) noteDetails(node); });
  }, true);

  // ---- The lines a word was read in before (model.earlier) ----
  // "Looked up 3 times" opens the player's own lines with the word. The app looks for them only then
  // ({"type": "earlier", index, on}) and hands them over as it finds them (Reader.earlier). Without
  // model.earlier the line is plain text.
  const EARLIER_BATCH_MS = 50, EARLIER_WAIT_MS = 300;
  let earlier = null; // { index, lines, done, waited, playing } while a word's lines are open
  let earlierTimer = 0;
  const labelOf = (name, plain) => (model.labels && model.labels[name]) || plain;
  function historyLine(entry, index) {
    if (!model.earlier) {
      const plain = element("div", "lookups", entry.history);
      plain.title = entry.history;
      return plain;
    }
    const line = element("button", "lookups opens" + (earlier && earlier.index === index ? " open" : ""));
    line.type = "button";
    line.dataset.fold = "lookups";
    line.setAttribute("aria-expanded", earlier && earlier.index === index ? "true" : "false");
    line.appendChild(element("span", "lookups-said", entry.history));
    if (keyOf("more")) line.appendChild(keyMark(keyOf("more")));
    line.addEventListener("click", (event) => { event.stopPropagation(); toggleEarlier(line.closest(".entry")); });
    return line;
  }
  function earlierLine(one) {
    const row = element("div", "earlier-line" + (model.earlier.opens ? " leads" : ""));
    row.dataset.fold = "line " + one.id;
    const head = row.appendChild(element("div", "earlier-head"));
    if (one.who) head.appendChild(element("span", "earlier-who", one.who));
    head.appendChild(element("span", "earlier-where", one.where));
    head.appendChild(element("span", "earlier-when", one.when));
    if (one.play) {
      const play = head.appendChild(element("button", "earlier-play"));
      play.type = "button";
      play.dataset.line = one.id;
      play.setAttribute("aria-label", labelOf("playLine", "Play line"));
      play.appendChild(sign(earlier.playing === one.id ? "stop" : "play"));
      if (keyOf("say")) play.appendChild(keyMark(keyOf("say")));
      play.addEventListener("click", (event) => { event.stopPropagation(); post({ type: "line", id: one.id, play: true }); });
    }
    const text = row.appendChild(element("div", "earlier-text"));
    text.lang = "ja";
    if (one.before) text.appendChild(document.createTextNode(one.before));
    text.appendChild(element("span", "earlier-word", one.word));
    if (one.after) text.appendChild(document.createTextNode(one.after));
    if (model.earlier.opens) row.addEventListener("click", (event) => {
      event.stopPropagation();
      // The second half of a double click on "Looked up": the popup grew, and a line is under the pointer.
      if (!(event.detail > 1)) post({ type: "line", id: one.id });
    });
    return row;
  }
  /** What stands under the "Looked up" line of entry [index]; null while it is closed or has nothing to say yet. */
  function earlierLines(index) {
    if (!earlier || earlier.index !== index) return null;
    const said = earlier.lines.length ? labelOf("linesWith", "Lines with this word") : earlier.done ? labelOf("noLines", "No other lines found")
      : earlier.waited ? labelOf("searching", "Searching…") : "";
    if (!said) return null;
    const box = element("div", "earlier");
    box.appendChild(element("div", "earlier-said", said));
    earlier.lines.forEach((one) => box.appendChild(earlierLine(one)));
    return box;
  }
  /** Draws them anew in every section of their entry, the d-pad's place kept. */
  function drawEarlier(index) {
    clearTimeout(earlierTimer);
    earlierTimer = 0;
    popup.querySelectorAll('.entry[data-index="' + index + '"]').forEach((section) => {
      const line = section.querySelector(":scope > .lookups.opens");
      if (!line) return;
      const change = () => {
        const at = cursorLine(section);
        const fold = at && at.dataset.fold;
        section.querySelectorAll(":scope > .earlier").forEach((old) => old.remove());
        const open = !!earlier && earlier.index === index;
        line.classList.toggle("open", open);
        line.setAttribute("aria-expanded", open ? "true" : "false");
        const box = earlierLines(index);
        if (box) line.after(box);
        // On a line that is gone, the place is the "Looked up" line's.
        if (fold) markLine(section, earlierRows(section).find((row) => row.dataset.fold === fold) || line);
      };
      if (activeRoot().contains(section)) grow(section, change); else change();
    });
  }
  function closeEarlier() {
    if (!earlier) return;
    const index = earlier.index;
    earlier = null;
    post({ type: "earlier", index: index, on: false });
    drawEarlier(index);
  }
  function toggleEarlier(section) {
    if (!section) return;
    const index = Number(section.dataset.index);
    const open = !!earlier && earlier.index === index;
    closeEarlier();
    if (open) { tellOpened(); return; }
    const mine = earlier = { index: index, lines: [], done: false, waited: false, playing: "" };
    drawEarlier(index);
    noteOpened({ at: section.querySelector(":scope > .lookups"), close: toggleEarlier,
      open: (one) => !!earlier && earlier.index === Number(one.dataset.index) });
    post({ type: "earlier", index: index, on: true });
    setTimeout(() => {
      if (earlier !== mine || mine.lines.length || mine.done) return;
      mine.waited = true;
      drawEarlier(index);
    }, EARLIER_WAIT_MS);
  }

  function stopHolding() {
    clearTimeout(moreTimer);
    moreTimer = 0;
    if (moreMark) moreMark.classList.remove("holding");
    moreMark = null;
  }

  /** The chosen entry, else the first one this tab shows (the others' entries are hidden). */
  function chosenSection() {
    return activeRoot().querySelector('.entry[data-index="' + chosen + '"]') || shownEntries()[0];
  }
  /** What east does in [section] apart from the word's parts, as a function; null when there is nothing. */
  function moreWork(section) {
    const step = () => post({ type: "feedback", kind: "step" });
    // A word of a meaning that the right stick is on: looked up.
    if (wordAt && !wordAt.person && wordAt.node.isConnected) return () => {
      const link = wordAt.node.parentElement.closest(".link");
      if (link) rememberLink(link);
      lookInside(link ? linkText(link) : textFrom(wordAt.node, wordAt.start), !!link, section);
      step();
    };
    // The dictionary the d-pad's left and right are on: opened, or collapsed again.
    const line = cursorLine(section);
    if (line && !section.classList.contains("recall")) return () => { line.click(); markLine(section, line); step(); reportSoon(); };
    // An entry that only leads to another word: that word.
    const lead = section.querySelector(".link.lead");
    if (lead && !section.classList.contains("recall")) return () => { lookInside(linkText(lead), true, section); step(); };
    // Definitions first, then the tags and the frequency lists behind their "+N".
    const seen = (query) => Array.from(section.querySelectorAll(query)).find((node) => node.offsetParent !== null);
    const more = seen(".more, .sense-more, .dictionary-name.folded") || seen(".more-tags, .more-frequencies");
    if (more) return () => { more.click(); step(); reportSoon(); };
    const closed = section.querySelector("details:not([open])");
    if (closed) return () => { openDetails(closed); step(); };
    // Then the lines the word was read in before, with the d-pad's place at them.
    const lookups = seen(".lookups.opens:not(.open)");
    if (lookups) return () => {
      dictCursor = { index: Number(section.dataset.index), fold: lookups.dataset.fold };
      lookups.click();
      markLine(section, lookups);
      step();
    };
    const opened = Array.from(section.querySelectorAll("details[open]"));
    if (opened.length) return () => { grow(section, () => { opened[opened.length - 1].open = false; }); step(); };
    if (section.classList.contains("all")) return () => { grow(section, () => section.classList.remove("all")); step(); };
    return null;
  }

  /** Every frequency list of the words shown, or the first few and "+N" again. */
  function showFrequencies(all) {
    allFrequencies = all;
    document.querySelectorAll(".tags.frequencies").forEach((row) => {
      const index = Number(row.closest(".entry") ? row.closest(".entry").dataset.index : -1);
      const one = (model.entries || [])[index];
      if (one) row.replaceWith(headline(one).querySelector(".tags.frequencies"));
    });
    reportSoon();
  }
  function headline(entry) {
    const head = element("div", "head");
    const word = element("ruby", "headword");
    // look.pitch "over" (the default): the pitch line is drawn over the kana of a kana word, and
    // over the full reading beside a word with kanji. The furigana itself carries no line.
    const first = overReading(entry);
    // A word with kanji has its furigana over the kanji alone, which leaves no whole reading to
    // draw a line over, so every pitch of the reading is in one row beside the headword. Kana-only
    // headwords have the first pitch line on the headword itself, to avoid repeating the word.
    const row = !!(first && entry.reading);
    const over = row ? null : first;
    if (!over && entry.reading && entry.furigana) {
      // The reading given out over the kanji: [[text, its reading or ""], ...].
      entry.furigana.forEach(([text, reading]) => {
        word.appendChild(document.createTextNode(text));
        word.appendChild(element("rt", null, reading));
      });
    } else word.appendChild(over && !entry.reading ? over.draw() : document.createTextNode(entry.expression));
    if (entry.reading && (over || !entry.furigana)) {
      const rt = element("rt", null, over ? null : entry.reading);
      if (over) rt.appendChild(over.draw());
      word.appendChild(rt);
    }
    head.appendChild(word);
    // Place pitch accents matching the entry's reading in the reading position. In "text" or
    // "all" modes (or multi-pitch "over" rows), omit the plain .reading span so the reading is
    // not duplicated beside the pitch-annotated reading; furigana (<rt>) above the headword is
    // still kept.
    const form = pitchForm();
    const pitches = pitchesOf(entry, first, row);
    const readingHira = toHiragana(entry.reading || "");
    const own = entry.reading && (form === "text" || form === "all" || (form === "over" && first))
      ? pitches.filter((node) => node.dataset.reading === readingHira && node.classList.contains("pitch-accent")) : [];
    if (entry.reading && !(own.length && (form !== "over" || row))) {
      const reading = element("span", "reading");
      reading.appendChild(over ? over.draw() : document.createTextNode(entry.reading));
      head.appendChild(reading);
    }
    own.forEach((node) => head.appendChild(node));
    // Game character/place names appear on the Names tab without an inline badge beside the headword.
    if (entry.reasons && entry.reasons.length) head.appendChild(inflectionLabel(entry));
    pitches.filter((node) => own.indexOf(node) < 0).forEach((node) => head.appendChild(node));
    if (speaks(entry)) head.appendChild(sayButton());
    if (entry.frequencies && entry.frequencies.length) {
      const tags = element("span", "tags frequencies");
      // The first few; the others behind "+N" (look.frequencies, 0 for all), open for this
      // word once tapped.
      const few = (model.look || {}).frequencies;
      const shown = allFrequencies ? 0 : (few === undefined ? FREQUENCIES_SHOWN : Number(few) || 0);
      // One badge a dictionary: a list with several figures for a word (BCCWJ's short and long
      // units) says its name once, the figures after it.
      const lists = [];
      entry.frequencies.forEach((frequency) => {
        const said = String(frequency.value);
        const rank = Number(frequency.rank) > 0 ? Number(frequency.rank) : 0;
        const list = lists.find((one) => one.dictionary === frequency.dictionary);
        if (!list) lists.push({ dictionary: frequency.dictionary, values: [said], rank: rank });
        else {
          if (list.values.indexOf(said) < 0) list.values.push(said);
          if (rank && (!list.rank || rank < list.rank)) list.rank = rank;
        }
      });
      const showAll = () => {
        showFrequencies(true);
        noteOpened({ at: null, open: (section) => allFrequencies && !!section.querySelector(".head .tags.frequencies"),
          close: (section) => grow(section, () => showFrequencies(false)) });
      };
      // One number for a word that two or more lists rank (look.frequency "auto", the default):
      // their harmonic mean, which a single list that has the word far down cannot pull away.
      // The lists stand behind it, a tap away. "lists": each list, as before.
      const ranked = lists.filter((one) => one.rank);
      const combined = (model.look || {}).frequency !== "lists" && ranked.length >= 2;
      if (combined) {
        const mean = ranked.length / ranked.reduce((sum, one) => sum + 1 / one.rank, 0);
        const tag = element("span", "tag frequency combined" + (allFrequencies ? "" : " more-frequencies"));
        tag.dataset.category = "frequency";
        tag.appendChild(element("span", "tag-name", (model.labels && model.labels.rank) || "Rank"));
        tag.appendChild(element("span", "tag-value", String(Math.max(1, Math.round(mean)))));
        tag.title = lists.map((f) => f.dictionary + " " + f.values.join(", ")).join("\n");
        if (!allFrequencies) tag.addEventListener("click", (event) => { event.stopPropagation(); showAll(); });
        tags.appendChild(tag);
      }
      lists.forEach((list, index) => {
        if (combined && !allFrequencies) return;
        if (shown && index >= shown) return;
        const tag = element("span", "tag frequency");
        tag.dataset.category = "frequency";
        tag.dataset.dictionary = list.dictionary;
        tag.appendChild(element("span", "tag-name", ((model.look || {}).names || {})[list.dictionary] || list.dictionary));
        tag.appendChild(element("span", "tag-value", list.values.join(", ")));
        tags.appendChild(tag);
      });
      if (shown && lists.length > shown && !combined) {
        const more = element("span", "tag frequency more-frequencies", "+" + (lists.length - shown));
        more.dataset.category = "frequency";
        more.title = lists.slice(shown).map((f) => f.dictionary + " " + f.values.join(", ")).join("\n");
        more.addEventListener("click", (event) => { event.stopPropagation(); showAll(); });
        tags.appendChild(more);
      }
      head.appendChild(tags);
    }
    return head;
  }

  // ---- Pitch accent (entry.pitchAccents: dictionary, reading, positions), as Yomitan shows it ----
  const SMALL_KANA = "ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ";

  /** A reading's morae: a small kana goes with the one before it. */
  function morae(reading) {
    const out = [];
    Array.from(reading || "").forEach((c) => {
      if (out.length && SMALL_KANA.indexOf(c) >= 0) out[out.length - 1] += c;
      else out.push(c);
    });
    return out;
  }

  /** Whether mora [at] (0-based; the count of morae is the particle after them) is high. */
  function high(position, at) {
    if (position === 0) return at > 0;
    if (position === 1) return at === 0;
    return at > 0 && at < position;
  }

  /** The downstep graph: a dot a mora, the particle after them a triangle, as Yomitan draws it. */
  function pitchGraph(count, position) {
    const svg = document.createElementNS(SVG, "svg");
    const width = 50 * (count + 1);
    svg.setAttribute("viewBox", "0 0 " + width + " 100");
    svg.setAttribute("class", "pitch-graph");
    svg.style.width = (count + 1) * 0.75 + "em"; // half as wide a mora as tall (base.css: 1.5em)
    const y = (at) => (high(position, at) ? 25 : 75);
    const points = [];
    for (let at = 0; at <= count; ++at) points.push((25 + at * 50) + "," + y(at));
    const line = document.createElementNS(SVG, "polyline");
    line.setAttribute("points", points.slice(0, count).join(" "));
    line.setAttribute("class", "pitch-line");
    svg.appendChild(line);
    const tail = document.createElementNS(SVG, "polyline");
    tail.setAttribute("points", points.slice(count - 1, count + 1).join(" "));
    tail.setAttribute("class", "pitch-line tail");
    svg.appendChild(tail);
    for (let at = 0; at < count; ++at) {
      const dot = document.createElementNS(SVG, "circle");
      dot.setAttribute("cx", String(25 + at * 50));
      dot.setAttribute("cy", String(y(at)));
      dot.setAttribute("r", "13");
      // The last high mora before the fall is drawn open.
      const falls = position > 0 && at === position - 1;
      dot.setAttribute("class", "pitch-dot" + (falls ? " downstep" : ""));
      svg.appendChild(dot);
    }
    const particle = document.createElementNS(SVG, "path");
    const px = 25 + count * 50, py = y(count);
    particle.setAttribute("d", "M" + px + " " + (py - 13) + " L" + (px + 13) + " " + (py + 10) + " L" + (px - 13) + " " + (py + 10) + " Z");
    particle.setAttribute("class", "pitch-particle");
    svg.appendChild(particle);
    return svg;
  }

  /** The reading with a line over the high morae and ꜜ where it falls. */
  function pitchText(parts, position, mark) {
    const out = element("span", "pitch-text");
    parts.forEach((mora, at) => {
      const node = element("span", "mora" + (high(position, at) ? " high" : ""), mora);
      // The line comes down where it falls: after this mora (a flat word's goes on into the particle).
      if (high(position, at) && (at === parts.length - 1 ? position === parts.length : !high(position, at + 1))) node.classList.add("end");
      out.appendChild(node);
      if (mark && position > 0 && at === position - 1) out.appendChild(element("span", "downstep", "ꜜ"));
    });
    return out;
  }

  /** The frequencies shown before "+N" when look.frequencies does not say. */
  /** Words whose meaning was asked for while it was kept back (look.recall), since the page loaded. */
  const recalled = {};
  const FREQUENCIES_SHOWN = 4;
  let allFrequencies = false;

  function toHiragana(text) {
    return String(text || "").replace(/[\u30a1-\u30f6]/g, (c) => String.fromCharCode(c.charCodeAt(0) - 0x60));
  }

  /**
   * How pitch is drawn (look.pitch). A style that hides pitch says so with "--pitch: off" on the
   * popup, so that a style with its reading beside the word gets the plain reading back.
   */
  function pitchForm() {
    if (getComputedStyle(popup).getPropertyValue("--pitch").trim() === "off") return "off";
    return (model.look || {}).pitch || "over";
  }

  /**
   * The pitch accent to draw over the entry's reading (look.pitch "over"): the first position a
   * dictionary gives for this very reading, as {position, several, draw()}; null when there is
   * none or another form is chosen. `several`: the reading has more than one fall.
   */
  function overReading(entry) {
    if (pitchForm() !== "over") return null;
    const reading = entry.reading || entry.expression;
    const readingHira = toHiragana(reading);
    const accents = Array.isArray(entry.pitchAccents) ? entry.pitchAccents : [];
    const one = accents.find((a) => toHiragana(a.reading || reading) === readingHira && (a.positions || []).length);
    if (!one || !/^[\u3040-\u30ff]+$/.test(reading)) return null;
    const position = one.positions[0];
    const parts = morae(reading);
    // Every fall the dictionaries give this very reading, each once.
    const falls = [];
    accents.forEach((a) => {
      if (toHiragana(a.reading || reading) !== readingHira) return;
      (a.positions || []).forEach((p) => { if (falls.indexOf(p) < 0) falls.push(p); });
    });
    return {
      position: position,
      reading: reading,
      several: falls.length > 1,
      draw: () => {
        const node = pitchText(parts, position, false);
        node.classList.add("over");
        node.title = "[" + position + "] " + accents.filter((a) => (a.positions || []).indexOf(position) >= 0)
          .map((a) => a.dictionary).filter((d, i, all) => all.indexOf(d) === i).join(" · ");
        return node;
      },
    };
  }

  /**
   * The headline's pitch accents in the form chosen (look.pitch: over, graph, text, number, all,
   * off). With "over", the one drawn over the reading (`over`) is left out and any other is
   * written beside the word as a reading with its line, in the reading's look (`.pitch-accent.over`);
   * `withFirst` keeps the first too (a word said in several ways: all of them in one row).
   */
  function pitchesOf(entry, over, withFirst) {
    let form = pitchForm();
    if (form === "off") return [];
    if (form === "over") form = "text";
    const accents = Array.isArray(entry.pitchAccents) ? entry.pitchAccents : [];
    if (!accents.length || form === "number") {
      if (accents.length) {
        const seen = [];
        accents.forEach((one) => (one.positions || []).forEach((p) => { if (seen.indexOf(p) < 0) seen.push(p); }));
        const tag = element("span", "pitch", "[" + seen.join(",") + "]");
        tag.title = accents.map((one) => one.dictionary).filter((d, i, all) => all.indexOf(d) === i).join(" · ");
        return [tag];
      }
      return (entry.pitches || []).map((pitch) => element("span", "pitch", pitch));
    }
    // One of each position, whichever dictionaries say it; the dictionaries in its title.
    const shown = [];
    accents.forEach((one) => (one.positions || []).forEach((position) => {
      const reading = one.reading || entry.reading || entry.expression;
      const same = shown.find((s) => s.position === position && s.reading === reading);
      if (same) { if (same.dictionaries.indexOf(one.dictionary) < 0) same.dictionaries.push(one.dictionary); }
      else shown.push({ position: position, reading: reading, dictionaries: [one.dictionary] });
    }));
    return shown.filter((one) => !over || withFirst || one.position !== over.position || toHiragana(one.reading) !== toHiragana(over.reading)).map((one) => {
      const parts = morae(one.reading);
      // Beside a reading that has its line over it (`over`): another fall of the word, drawn alike.
      const node = element("span", over ? "pitch-accent over" : "pitch-accent");
      node.dataset.position = String(one.position);
      node.dataset.reading = toHiragana(one.reading);
      node.title = "[" + one.position + "] " + one.dictionaries.join(" · ");
      if (form === "text" || form === "all") {
        const text = pitchText(parts, one.position, form === "all");
        if (over) text.classList.add("over");
        node.appendChild(text);
      }
      if ((form === "graph" || form === "all") && parts.length) node.appendChild(pitchGraph(parts.length, one.position));
      if (form === "all") node.appendChild(element("span", "pitch", "[" + one.position + "]"));
      return node;
    });
  }

  /** A name written with its reading over it, part by part where the two have as many parts. */
  function nameRuby(name, reading) {
    const out = element("div", "who-name");
    const parts = name.split(/\s+/).filter(Boolean);
    const readings = (reading || "").split(/\s+/).filter(Boolean);
    const paired = readings.length === parts.length;
    (paired ? parts : [name]).forEach((part, index) => {
      const ruby = element("ruby", null);
      ruby.appendChild(document.createTextNode(part));
      const over = paired ? readings[index] : reading;
      if (over && over !== part) ruby.appendChild(element("rt", null, over));
      out.appendChild(ruby);
    });
    return out;
  }

  /**
   * Who or what a name of the running game is (entry.card, from the game's names dictionary):
   * the picture, the full name under its reading, what part it has, its other names and a
   * sentence about it. Drawn in place of the name's senses.
   */
  function nameCard(card) {
    const look = model.look || {};
    const out = element("div", "name-card");
    out.dataset.kind = card.kind || "person";
    if (card.image && look.portrait !== "off") {
      const picture = element("img", "portrait");
      picture.alt = "";
      picture.decoding = "async";
      picture.addEventListener("load", reportSoon);
      picture.addEventListener("error", () => { picture.remove(); out.classList.remove("pictured"); reportSoon(); });
      picture.src = card.image;
      out.classList.add("pictured");
      out.appendChild(picture);
    }
    const who = element("div", "who");
    who.appendChild(nameRuby(card.name, card.reading));
    const line = element("div", "who-line");
    if (card.romaji) line.appendChild(element("span", "romaji", card.romaji));
    if (card.role) {
      const role = element("span", "tag role", card.role);
      role.dataset.category = "role";
      line.appendChild(role);
    }
    if (line.childNodes.length) who.appendChild(line);
    if (card.also && card.also.length) {
      const also = element("div", "also");
      card.also.forEach((alias) => also.appendChild(element("span", "alias", alias)));
      who.appendChild(also);
    }
    if (card.about) who.appendChild(element("div", "about", card.about));
    out.appendChild(who);
    return out;
  }

  // ---- Who speaks a character (model.voices) ----
  // {card id: {actor, own, heard: [{name, title, line, clip}]}}: the actor, and characters of theirs
  // that the player has met in other games. A press asks the app for the kept line
  // ({type: "voice", id, at}; at -1: this character's own), which answers with Reader.heard.
  let heardNow = null; // {id, at} of the line that plays
  let heardTurn = -1; // the one the controller's button played last

  function markHeard() {
    popup.querySelectorAll(".voice [data-at]").forEach((button) => {
      const on = !!heardNow && heardNow.id === button.closest(".voice").dataset.id && heardNow.at === Number(button.dataset.at);
      button.dataset.state = on ? "playing" : "";
      button.querySelector(".voice-sign").replaceChildren(sign(on ? "stop" : "play"));
    });
  }

  function stopHeard() {
    if (!heardNow) return;
    heardNow = null;
    if (voice) { voice.pause(); voice = null; }
    markHeard();
  }

  function askHeard(id, at) {
    if (heardNow && heardNow.id === id && heardNow.at === at) { stopHeard(); return; }
    post({ type: "voice", id: id, at: at });
  }

  function voiceButton(node, id, at, label) {
    node.type = "button";
    node.dataset.at = String(at);
    node.setAttribute("aria-label", label);
    const mark = element("span", "voice-sign");
    mark.appendChild(sign("play"));
    node.insertBefore(mark, node.firstChild);
    node.addEventListener("click", (event) => { event.stopPropagation(); askHeard(id, at); });
    return node;
  }

  /**
   * The closed part of [card], or null where there is nothing to say: the actor, from the names
   * dictionary, and who else of theirs the player has met, where the app knows of somebody; then
   * the person's birthday, age, height and blood type. Always closed at first. The actor's line opens
   * in its turn where the dictionary knows other games of theirs (card.games).
   */
  const PROFILE = [["birthday", "Birthday"], ["age", "Age"], ["height", "Height"], ["blood", "Blood type"]];
  function profileOf(card) {
    const known = (model.voices || {})[card.id];
    const met = !!(known && known.heard && known.heard.length);
    const carded = (model.look || {}).cards !== false;
    const actor = met ? known.actor : carded ? card.voice : "";
    const facts = carded ? PROFILE.filter(([name]) => card[name]) : [];
    if (!actor && !facts.length) return null;
    const told = met ? known : { actor: actor, heard: [] };
    const play = labelOf("listen", "Listen");
    const out = element("details", "profile");
    const title = element("summary", "profile-title", labelOf("profile", "Profile"));
    if (keyOf("more")) title.appendChild(keyMark(keyOf("more")));
    out.appendChild(title);
    const line = (label, node) => {
      const row = element("div", "profile-line");
      row.appendChild(element("span", "profile-label", label));
      row.appendChild(node);
      return row;
    };
    const voiced = element("div", "voice");
    voiced.dataset.id = card.id;
    if (actor) {
      const name = element("span", "voice-name", actor);
      const games = carded && card.games ? card.games.split("\n").map((game) => game.split("\t")) : [];
      const who = line(labelOf("voice", "Voice"), name);
      if (told.own) who.appendChild(voiceButton(element("button", "voice-own"), card.id, -1, play + ": " + card.name));
      if (games.length) {
        const more = element("details", "voice-games");
        const press = element("summary", "voice-actor");
        if (keyOf("more")) who.appendChild(keyMark(keyOf("more")));
        press.appendChild(who);
        more.appendChild(press);
        games.forEach(([title, people, romaji]) => {
          const row = element("div", "voice-game");
          row.appendChild(element("span", "voice-title", title));
          if (people) {
            const cast = element("span", "voice-people");
            const read = (romaji || "").split("、");
            people.split("、").forEach((person, at) => {
              if (at) cast.appendChild(document.createTextNode("、"));
              const one = element("span", "voice-person", person);
              if (read[at]) one.dataset.romaji = read[at];
              cast.appendChild(one);
            });
            row.appendChild(cast);
          }
          more.appendChild(row);
        });
        voiced.appendChild(more);
      } else {
        voiced.appendChild(who);
      }
    }
    voiced.classList.toggle("clips", told.heard.some((one) => one.clip));
    told.heard.forEach((one, at) => {
      const row = element(one.clip ? "button" : "div", "voice-heard");
      const said = element("span", "voice-said");
      const head = element("span", "voice-head");
      head.appendChild(element("span", "voice-who", one.name));
      head.appendChild(element("span", "voice-where", one.title));
      said.appendChild(head);
      if (one.line) said.appendChild(element("span", "voice-line", one.line));
      row.appendChild(said);
      if (one.clip) {
        voiceButton(row, card.id, at, play + ": " + one.name);
        if (keyOf("say") && !voiced.querySelector(".key-mark")) row.querySelector(".voice-sign").after(keyMark(keyOf("say")));
      }
      voiced.appendChild(row);
    });
    if (actor) out.appendChild(voiced);
    facts.forEach(([name, plain]) => out.appendChild(line(labelOf(name, plain), element("span", "profile-value", card[name]))));
    return out;
  }

  /** The senses of [kind] (all of them without tabs). */
  function sensesOf(entry, kind) {
    return (entry.senses || []).filter((sense) => !kind || senseKind(sense) === kind);
  }

  /** A dictionary's name as a label: without the date or revision its title ends in. */
  function dictionaryLabel(name) {
    // Use the custom display alias from look.names if configured for this dictionary title.
    const own = ((model.look || {}).names || {})[name];
    if (own) return String(own);
    const short = String(name).replace(/\s*[\[(（]?(?:rev\.?\s*)?\d{4}[-./]\d{1,2}[-./]\d{1,2}[\])）]?\s*$/i, "").trim();
    return short || String(name);
  }

  /**
   * Hides senses whose rendered definition has no visible text or media (such as empty numbered
   * headings in some dictionaries). Also marks Yomitan gloss lists as uncut for compact mode.
   */
  function emptied(item, made) {
    // Compact leaves Yomitan-style gloss lists whole (clampSenses): known as soon as it is drawn.
    if (made.querySelector('[data-sc-content="glossary"]')) item.classList.add("uncut");
    if (made.textContent.trim() || made.querySelector(".sc-img, img, svg, table")) return;
    item.classList.add("empty");
  }

  // ---- Dictionaries folded to a line (look.fold, look.folds; README, "Folded dictionaries") ----
  /** What the reader opened or folded by hand since the page loaded, by dictionary: it wins. */
  const foldChoice = {};

  /** Which of an entry's dictionaries (`names`, in order) are folded: name → true. */
  function foldedOf(names) {
    const look = model.look || {};
    const asked = look.fold === undefined || look.fold === null ? -1 : Number(look.fold);
    const set = look.folds || {};
    // By itself (-1): nothing changes for up to three dictionaries; with more, the first two are
    // open. 0: all open. N: the first N.
    const open = asked < 0 ? (names.length > 3 ? 2 : names.length) : (asked === 0 ? names.length : asked);
    const folded = {};
    let any = false;
    names.forEach((name, at) => {
      let fold = at >= open;
      if (set[name] === "open") fold = false;
      else if (set[name] === "folded") fold = true;
      if (foldChoice[name] !== undefined) fold = !foldChoice[name];
      folded[name] = fold;
      if (!fold) any = true;
    });
    // A word is never shown with every dictionary folded: the first one that has it opens.
    if (!any && names.length) folded[names[0]] = false;
    return folded;
  }

  /** The first words of a glossary item, as plain text (`room.left` characters at most). */
  function plainOf(node, room) {
    if (room.left <= 0 || node === null || node === undefined) return "";
    if (typeof node === "string") {
      const text = node.slice(0, room.left);
      room.left -= text.length + 1;
      return text;
    }
    if (Array.isArray(node)) {
      const parts = [];
      for (let i = 0; i < node.length && room.left > 0; ++i) {
        const part = plainOf(node[i], room);
        if (part) parts.push(part);
      }
      return parts.join(" ");
    }
    if (typeof node !== "object") return "";
    if (node.type === "image" || node.tag === "img" || node.tag === "rt" || node.tag === "rp") return "";
    if (node.type === "text") return plainOf(node.text, room);
    return plainOf(node.content, room);
  }

  /** Single-line preview for a folded dictionary: the beginning of its first meaning. */
  function previewOf(sense) {
    const flat = (sense.glosses || []).join("; ");
    const text = flat || plainOf(sense.content, { left: 120 });
    return text.replace(/\s+/g, " ").trim().slice(0, 120);
  }

  /**
   * A sense as its list item. `per`: how many senses each dictionary has among those shown.
   * `state.defer`, when given, takes the drawing of the layouts after the first few (a function
   * to run a moment later): an entry with many dictionaries shows its first ones at once.
   */
  function senseItem(sense, per, state) {
    const item = element("li", "sense");
    if (sense.dictionary) item.dataset.dictionary = sense.dictionary;
    if (sense.choosable) item.dataset.pick = String(sense.entry);
    item.dataset.kind = senseKind(sense);
    if (sense.name) item.classList.add("name");
    // Every dictionary's layout is its own; look.glossary "compact" runs a word's gloss lists on
    // one line and leaves its examples out (base.css, .popup[data-glossary="compact"]), as
    // Yomitan's compact glossaries do. The flattened glosses are for a sense without one.
    const laidOut = sense.content !== undefined && sense.content !== null;
    if (laidOut) item.classList.add("laid-out");
    if (!laidOut || per[sense.dictionary] > 1) item.appendChild(element("span", "number", String(sense.number)));
    else item.classList.add("unnumbered");
    // The tags stand as one quiet run before the meaning: the first two, the rest behind a
    // count (a tap shows them), so a sense with five tags does not push its meaning away.
    const tags = sense.tags || [];
    if (tags.length) {
      const run = element("span", "sense-tags");
      tags.forEach((tag, at) => {
        const node = element("span", "tag" + (at >= 2 && tags.length > 3 ? " extra" : ""), tag);
        node.dataset.category = "part-of-speech";
        run.appendChild(node);
      });
      if (tags.length > 3) {
        const more = element("span", "tag more-tags", "+" + (tags.length - 2));
        more.dataset.category = "part-of-speech";
        more.title = tags.slice(2).join(" · ");
        more.addEventListener("click", (event) => {
          event.stopPropagation();
          run.classList.add("all");
          noteOpened({ at: run, open: (section) => section.contains(run) && run.classList.contains("all"),
            close: (section) => grow(section, () => run.classList.remove("all")) });
          reportSoon();
        });
        run.appendChild(more);
      }
      item.appendChild(run);
    }
    if (laidOut) {
      // A grammar or a character dictionary: its formation boxes, examples and tables as it set them.
      if (state && state.defer && state.drawnNow >= EAGER_SENSES) {
        const place = element("span", "sc-later");
        item.appendChild(place);
        state.defer(() => {
          if (!place.parentNode) return;
          const made = glossary(sense.content, sense.media);
          place.parentNode.replaceChild(made, place);
          emptied(item, made);
        });
      } else {
        const made = glossary(sense.content, sense.media);
        item.appendChild(made);
        emptied(item, made);
        if (state) ++state.drawnNow;
      }
    } else {
      const glosses = element("span", "glosses");
      (sense.glosses || []).forEach((gloss) => {
        const one = element("span", "gloss", gloss);
        one.dir = "auto"; // an Arabic gloss keeps its own order among the others
        glosses.appendChild(one);
      });
      item.appendChild(glosses);
      if (sense.notes) item.appendChild(element("span", "notes", " (" + sense.notes + ")"));
    }
    return item;
  }

  /**
   * Opens a folded dictionary under its name, or folds an open one to its line. The words after
   * this one follow, unless it is folded on the way out of the popup ([passing]: south).
   */
  function toggleFold(name, mine, per, passing) {
    const opening = name.classList.contains("folded");
    if (!passing) foldChoice[name.dataset.fold] = opening;
    grow(name.closest(".entry"), () => {
      if (opening) {
        name.classList.remove("folded");
        const preview = name.querySelector(".fold-preview");
        if (preview) preview.remove();
        const list = element("ol", "senses");
        mine.forEach((sense) => list.appendChild(senseItem(sense, per, null)));
        dressPicks(list, Number(name.closest(".entry").dataset.index));
        name.after(list);
      } else {
        while (name.nextElementSibling && name.nextElementSibling.classList.contains("senses")) name.nextElementSibling.remove();
        name.classList.add("folded");
        if (mine.length) name.appendChild(element("span", "fold-preview", previewOf(mine[0])));
      }
    });
    if (opening) {
      noteOpened({ at: name, open: (section) => section.contains(name) && !name.classList.contains("folded"),
        close: () => toggleFold(name, mine, per, true) });
    } else {
      tellOpened();
    }
  }

  function senses(entry, kind, defer) {
    const out = document.createDocumentFragment();
    const state = { defer: defer, drawnNow: 0 };
    let list = null;
    const look = model.look || {};
    // With its card drawn, a name's own senses (the card's words again, as plain lines) are left out.
    const carded = entry.card && look.cards !== false;
    const shown = sensesOf(entry, kind).filter((sense) => !(carded && sense.name));
    // Compact is for words: a grammar or a character dictionary's entry is shown as it is laid out.
    const most = look.compact > 0 && (!kind || kind === "word") ? look.compact : 0;
    // A number says nothing beside a dictionary's only sense.
    const per = {};
    const names = [];
    shown.forEach((sense) => {
      per[sense.dictionary] = (per[sense.dictionary] || 0) + 1;
      if (names.indexOf(sense.dictionary) < 0) names.push(sense.dictionary);
    });
    // Where the word has more than one definition, any of them can be the card's (dressPicks).
    const choosable = !entry.noCard && shown.filter((sense) => sense.entry !== undefined).length > 1;
    shown.forEach((sense) => { sense.choosable = choosable && sense.entry !== undefined; });
    let count = 0;
    // A dictionary's name says nothing where every sense shown is that dictionary's.
    const several = names.length > 1;
    // With several, a dictionary may be folded to its name and the start of its first meaning:
    // its senses are drawn when it is opened (a tap on the name; a tap on an open one folds it).
    const folded = several ? foldedOf(names) : {};
    let marked = false;
    shown.forEach((sense) => {
      if (sense.heading && several) {
        const name = element("div", "dictionary-name");
        name.appendChild(element("span", "dictionary-label", dictionaryLabel(sense.heading)));
        name.dataset.dictionary = sense.heading;
        name.dataset.fold = sense.dictionary;
        const mine = shown.filter((one) => one.dictionary === sense.dictionary);
        if (mine.every((one) => one.choosable)) name.dataset.pick = mine.map((one) => one.entry).join(",");
        if (folded[sense.dictionary]) {
          name.classList.add("folded");
          name.appendChild(element("span", "fold-preview", previewOf(mine[0])));
          // Opened as a "more" is: the same button of a controller, marked on the first one.
          if (keyOf("more") && !marked) { name.appendChild(keyMark(keyOf("more"))); marked = true; }
        }
        name.addEventListener("click", (event) => { event.stopPropagation(); toggleFold(name, mine, per); });
        out.appendChild(name);
        list = null;
      }
      if (folded[sense.dictionary]) return;
      if (!list) {
        list = element("ol", "senses");
        out.appendChild(list);
      }
      const item = senseItem(sense, per, state);
      // Compact: the first few senses, the rest behind "more".
      if (most && ++count > most) item.classList.add("later");
      list.appendChild(item);
    });
    // One short sense left over takes no more room than the "more" that would hide it.
    const later = most && count === most + 1 ? out.querySelector(".sense.later") : null;
    const short = !!later && later.textContent.length > 0 && later.textContent.length <= 60;
    if (short) later.classList.remove("later");
    if (most && count > most && !short) {
      const more = element("div", "link more", "+" + (count - most) + " " + ((model.labels && model.labels.more) || "more"));
      if (keyOf("more")) more.appendChild(keyMark(keyOf("more")));
      more.addEventListener("click", (event) => {
        event.stopPropagation();
        const whole = more.closest(".entry");
        whole.classList.add("all");
        noteOpened({ at: whole.querySelector(".head"), open: (section) => section === whole && whole.classList.contains("all"),
          close: () => grow(whole, () => whole.classList.remove("all")) });
        reportSoon();
      });
      out.appendChild(more);
    }
    if (choosable) dressPicks(out, (model.entries || []).indexOf(entry));
    markLead(out);
    return out;
  }

  /**
   * An entry that only leads to another word ("⟶層が厚い") has nothing for east to open, so east
   * follows its link (moreWork), and the link has the button's mark after it.
   */
  function markLead(out) {
    const items = Array.from(out.querySelectorAll(".sense"));
    const bare = (item) => {
      const body = item.querySelector(".sc");
      const links = body ? Array.from(body.querySelectorAll(".link")).filter((link) => link.dataset.query) : [];
      const rest = links.reduce((text, link) => text.replace(link.textContent, ""), body ? body.textContent : "");
      return links.length && /^[\s\u2192\u21d2\u27a1\u27f6:：,;、。・]*$/.test(rest) ? links[0] : null;
    };
    if (!items.length || out.querySelector(".folded") || !items.every(bare)) return;
    const link = bare(items[0]);
    link.classList.add("lead");
    link.after(keyMark(keyOf("more"), "lead-key"));
  }

  /**
   * A character as a character dictionary sets it out: the glyph large, then its rows (meaning,
   * on, kun, strokes with grade and JLPT where the dictionary gives them, parts). [kanji] is a
   * kanji bank's entry (entry.kanji: character, meanings, onyomi, kunyomi, stats, parts); without
   * one, a term dictionary of characters: the glyph and the dictionary's own layout beside it.
   */
  function character(entry, kind) {
    const labels = model.labels || {};
    const out = element("div", "kanji");
    const kanji = entry.kanji;
    const glyph = element("div", "glyph", kanji ? kanji.character : entry.expression);
    glyph.lang = "ja";
    out.appendChild(glyph);
    const rows = element("dl", "kanji-rows");
    const row = (key, label, value) => {
      if (value === undefined || value === null || value === "" || (Array.isArray(value) && !value.length)) return;
      const term = element("dt", null, labels[key] || label);
      term.dataset.row = key;
      const said = element("dd", null, Array.isArray(value) ? value.join(" · ") : String(value));
      said.dataset.row = key;
      rows.appendChild(term);
      rows.appendChild(said);
    };
    if (kanji) {
      const stats = kanji.stats || {};
      row("meaning", "Meaning", kanji.meanings);
      row("on", "On", kanji.onyomi);
      row("kun", "Kun", kanji.kunyomi);
      const counts = [];
      if (stats.strokes) counts.push(String(stats.strokes));
      if (stats.grade) counts.push((labels.grade || "Grade") + " " + stats.grade);
      if (stats.jlpt) counts.push("JLPT N" + String(stats.jlpt).replace(/^N/i, ""));
      if (stats.freq || stats.frequency) counts.push((labels.frequency || "Frequency") + " " + (stats.freq || stats.frequency));
      row("strokes", "Strokes", counts.join(" · "));
      row("parts", "Parts", kanji.parts);
      out.appendChild(rows);
    } else {
      const side = element("div", "kanji-side");
      if (entry.reading) {
        row("reading", "Reading", entry.reading);
        side.appendChild(rows);
      }
      side.appendChild(senses(entry, kind));
      out.appendChild(side);
    }
    return out;
  }

  function forms(entry) {
    const out = element("div", "forms");
    const tag = element("span", "tag", (model.labels && model.labels.forms) || "forms");
    tag.dataset.category = "forms";
    out.appendChild(tag);
    entry.forms.forEach((form) => out.appendChild(element("span", "form", form)));
    return out;
  }

  /**
   * Computes plain rgba fallback variables (--ground-see, --fold-see) with the configured opacity
   * applied for WebViews that do not support CSS color-mix() (such as Chromium/WebView 109),
   * keeping translucent popup backgrounds working when base.css falls back from color-mix().
   */
  let styleEpoch = 0, groundCacheKey = "";
  /** A colour's red, green, blue and its own alpha (1 where it has none), or null. */
  function parseRgb(color) {
    if (!color) return null;
    const hex = /^#([0-9a-f]{3,4}|[0-9a-f]{6}|[0-9a-f]{8})$/i.exec(color);
    if (hex) {
      let digits = hex[1];
      if (digits.length <= 4) digits = digits.split("").map((one) => one + one).join("");
      const rgba = [0, 2, 4].map((at) => parseInt(digits.substr(at, 2), 16));
      rgba.push(digits.length === 8 ? parseInt(digits.substr(6, 2), 16) / 255 : 1);
      return rgba;
    }
    const found = /^rgba?\(\s*([\d.]+)[ ,]+([\d.]+)[ ,]+([\d.]+)(?:\s*[,/]\s*([\d.]+)(%?))?/i.exec(color);
    if (!found) return null;
    const alpha = found[4] === undefined ? 1 : Number(found[4]) / (found[5] ? 100 : 1);
    return [found[1], found[2], found[3]].map(Number).concat(Math.min(1, Math.max(0, alpha)));
  }
  /**
   * [rgba] at [opacity]: its own alpha times the opacity, as color-mix(in srgb, colour p%,
   * transparent) gives it where it is known (base.css), so that a see-through look (Glass, Kuro)
   * keeps its own transparency on WebView 109 too.
   */
  function seeThrough(rgba, opacity) {
    const alpha = Math.round(rgba[3] * opacity * 1000) / 1000;
    return `rgba(${rgba[0]}, ${rgba[1]}, ${rgba[2]}, ${alpha})`;
  }
  function seeThroughGround(root, opacityVal) {
    // Reader.setStyle calls this with nothing: the page's own style, and the opacity as it is set.
    root = root || document.documentElement.style;
    if (opacityVal === undefined) opacityVal = root.getPropertyValue("--opacity").trim();
    const key = styleEpoch + ":" + (opacityVal || "");
    if (key === groundCacheKey) return;
    groundCacheKey = key;
    // The ground without its alpha, for the outline round the text (base.css, --halo): text on a
    // see-through popup keeps its contrast over a light scene. Set here rather than in CSS, as
    // WebView 109 cannot take the alpha out of a colour.
    const solid = parseRgb(getComputedStyle(popup).getPropertyValue("--ground").trim()
      || getComputedStyle(document.documentElement).getPropertyValue("--ground").trim());
    if (solid) root.setProperty("--halo", seeThrough([solid[0], solid[1], solid[2], 1], 1));
    else root.removeProperty("--halo");
    const opacity = opacityVal ? Number(opacityVal) : (parseFloat(getComputedStyle(document.documentElement).getPropertyValue("--opacity")) || 1);
    inkGround(solid, opacity);
    if (supportsColorMix) return;
    const alpha = Math.min(1, Math.max(0, opacity));
    const popStyle = getComputedStyle(popup);
    const rootStyle = getComputedStyle(document.documentElement);
    const ground = popStyle.getPropertyValue("--ground").trim() || rootStyle.getPropertyValue("--ground").trim();
    const rgb = parseRgb(ground);
    if (rgb) root.setProperty("--ground-see", seeThrough(rgb, alpha));
    else root.removeProperty("--ground-see");
    const raised = popStyle.getPropertyValue("--raised").trim() || rootStyle.getPropertyValue("--raised").trim();
    const foldRgb = parseRgb(raised);
    if (foldRgb) root.setProperty("--fold-see", seeThrough(foldRgb, alpha));
    else root.removeProperty("--fold-see");
  }

  /** Draws the model; [fresh] for a new one (Reader.show), else another tab of the same. */
  /** Entries drawn at once, and of them the laid-out senses; the rest are filled in after (draw). */
  const EAGER = 1;
  const EAGER_HEADS = 3;
  const EAGER_SENSES = 4;
  let drawn = 0;

  function scheduleLater() {
    if (!currentPane || !currentPane.later.length || laterTimer) return;
    // Let active spring animations (tab ink, kanji tab, entry lift) finish at 60fps before
    // running background DOM construction for offscreen entries.
    if (marking && !still) return;
    const drawing = drawn;
    const paneState = currentPane;
    laterTimer = setTimeout(() => {
      laterTimer = 0;
      if (drawing !== drawn) return;
      // Another tab was chosen while this waited (choose() could not set its own timer): its
      // entries are filled in instead.
      if (paneState !== currentPane) { scheduleLater(); return; }
      if (!paneState.later.length) return;
      if (marking && !still) return;
      const until = performance.now() + 6;
      let ranFirst = false;
      do {
        paneState.later.shift()();
        if (paneState.firstJobsLeft > 0) {
          paneState.firstJobsLeft--;
          if (paneState.firstJobsLeft === 0) ranFirst = true;
        }
      } while (paneState.later.length && performance.now() < until);
      goLinkBack();
      if (!paneState.later.length || ranFirst) reportSoon();
      if (paneState.later.length) scheduleLater();
    }, 0);
  }

  /** Whether [entry] should hide its meaning behind "Show meaning" under look.recall. */
  function wantsRecall(entry) {
    const recall = (model.look || {}).recall;
    const inDeck = entry.state === "inDeck";
    return recall === "seen" ? !!entry.history || inDeck : recall === "anki" ? inDeck : false;
  }

  /** Hides [section]'s meaning behind "Show meaning" when [entry] matches look.recall. */
  function applyRecall(section, entry, insert) {
    if (!wantsRecall(entry) || section.classList.contains("recall") || section.querySelector(":scope > .recall-more")) return;
    if (recalled[entry.expression + "\n" + entry.reading]) return;
    const before = !insert && section.querySelector(":scope > .dictionary-name, :scope > .senses, :scope > .name-card, :scope > .grammar, :scope > .forms");
    if (!insert && !before) return;
    section.classList.add("recall");
    const show = element("div", "link more recall-more", (model.labels && model.labels.recall) || "Show meaning");
    if (keyOf("more")) show.appendChild(keyMark(keyOf("more")));
    show.addEventListener("click", (event) => {
      event.stopPropagation();
      recalled[entry.expression + "\n" + entry.reading] = true;
      section.classList.remove("recall");
      show.remove();
      reportSoon();
    });
    if (insert) insert(show);
    else section.insertBefore(show, before);
  }

  /** Keeps [section]'s recall curtain in step when Anki status arrives asynchronously. */
  function syncRecall(section, entry, was) {
    if (wantsRecall(entry)) {
      if (was !== "working") applyRecall(section, entry, null);
    } else if (section.classList.contains("recall")) {
      section.classList.remove("recall");
      const show = section.querySelector(":scope > .recall-more");
      if (show) show.remove();
    }
  }

  /** Builds and caches one tab's pane (<div class="tab-pane">) with only the first entry eager. */
  function buildPane(paneKind, tabbed) {
    const pane = element("div", "tab-pane");
    pane.dataset.kind = paneKind || "";
    if (model.choose) pane.appendChild(element("i", "entry-lift"));
    const kanjiChars = (paneKind === "kanji" || (!tabbed && tabs.length === 1 && tabs[0].kind === "kanji"))
      ? kanjiCharsOf(model.entries || [])
      : [];
    const activeCharIndex = 0;
    const activeKanji = kanjiChars.length > 1 ? kanjiChars[activeCharIndex] : "";
    if (kanjiChars.length > 1 && !model.message) {
      const savedIndex = kanjiIndex;
      kanjiIndex = activeCharIndex;
      pane.appendChild(kanjiRail(kanjiChars));
      kanjiIndex = savedIndex;
    }
    const deck = activeKanji ? pane.appendChild(element("div", "kanji-deck")) : null;
    const cards = {};
    if (deck) kanjiChars.forEach((ch, i) => {
      cards[ch] = deck.appendChild(element("div", "kanji-card" + (i === activeCharIndex ? " on" : "")));
      cards[ch].dataset.char = String(i);
    });
    let eager = 0, heads = 0, firstJobsLeft = 0;
    const later = [];
    (model.entries || []).forEach((entry, index) => {
      if (!wanted(entry)) return;
      const kinds = kindsOf(entry);
      if (tabbed && kinds.indexOf(paneKind) < 0) return;
      const entryKanji = deck ? kanjiCharOf(entry) : "";
      if (deck && !cards[entryKanji]) return;
      const kind = tabbed ? paneKind : "";
      const section = element("section", "entry");
      section.dataset.index = String(index);
      section.dataset.state = entry.state || "add";
      section.dataset.kind = kind || kinds[0];
      section.classList.toggle("unknown", !!entry.unknown);
      const asCharacter = (kind || kinds[0]) === "kanji";
      // Read the latest entry object (so Reader.fill updates are seen by deferred jobs).
      const current = () => (model.entries || [])[index] || entry;
      const head = () => {
        const cur = current();
        if (!asCharacter) section.insertBefore(headline(cur), section.firstChild);
        if (partsAt && partsAt.index === index) placeParts(section);
        if (!cur.kanji && !cur.noCard) placeButtons(section, buttons(cur, index));
      };
      const isVisibleCard = !deck || entryKanji === activeKanji;
      const headNow = isVisibleCard && heads < EAGER_HEADS;
      if (headNow) { head(); ++heads; }
      const fill = () => {
        const cur = current();
        const before = section.querySelector(":scope > .card-buttons");
        const put = (node) => section.insertBefore(node, before);
        if (cur.card && (!kind || kind === "name")) {
          [cur.card].concat(cur.card.others || []).forEach((card) => {
            if ((model.look || {}).cards !== false) put(nameCard(card));
            const rows = profileOf(card);
            if (rows) put(rows);
          });
        }
        // look.recall: a word in Anki ("anki") or looked up before ("seen") keeps its meaning
        // back until asked, so the reader can try to remember it first.
        if (!asCharacter) applyRecall(section, cur, put);
        if (asCharacter) put(character(cur, kind));
        else put(senses(cur, kind, (job) => later.push(job)));
        if (cur.forms && cur.forms.length && (!kind || kind === "word")) put(forms(cur));
        if (cur.history) {
          put(historyLine(cur, index));
          const open = earlierLines(index);
          if (open) put(open);
        }
      };
      if (!headNow) {
        section.classList.add("filling");
        later.push(head);
      }
      if (isVisibleCard && eager < EAGER) {
        fill();
        ++eager;
        if (eager === 1) firstJobsLeft = later.length;
      } else {
        section.classList.add("filling");
        later.push(() => { fill(); section.classList.remove("filling"); });
      }
      (deck ? cards[entryKanji] : pane).appendChild(section);
    });
    popup.appendChild(pane);
    let paneChosen = -1;
    if (model.choose) {
      const first = Array.from(pane.querySelectorAll(".entry")).find((node) => !node.closest(".kanji-card:not(.on)"));
      if (first) {
        paneChosen = Number(first.dataset.index);
        first.classList.add("chosen");
      }
    }
    const state = { pane, later, firstJobsLeft, kanjiChars, kanjiIndex: activeCharIndex, chosen: paneChosen, scrollTop: 0 };
    tabPanes.set(tabbed ? paneKind : "", state);
    return state;
  }

  function draw(fresh) {
    if (fresh) {
      allFrequencies = false;
      cancelEase(true);
    }
    if (laterTimer) { clearTimeout(laterTimer); laterTimer = 0; }
    clippedParts.clear();
    tabPanes.clear();
    currentPane = null;
    popup.textContent = "";
    popup.classList.remove("at-word");
    popup.dataset.corner = model.corner || "top_right";
    popup.dataset.console = model.console || "";
    popup.dataset.game = model.game || "";
    popup.classList.toggle("no-mark", model.markUnknown === false);
    const root = document.documentElement.style;
    root.setProperty("--scale", String((model.scale || 100) / 100));
    // The look's own settings (model.look), as variables every theme reads: how solid the
    // ground is, how round the corners, and what is left out.
    const look = model.look || {};
    const share = (value, low, high) => Math.min(high, Math.max(low, Number(value)));
    const opacityStr = look.opacity > 0 ? String(share(look.opacity, 20, 100) / 100) : "";
    if (opacityStr) root.setProperty("--opacity", opacityStr);
    else root.removeProperty("--opacity");
    popup.classList.toggle("translucent", look.opacity > 0 && look.opacity < 100);
    seeThroughGround(root, opacityStr);
    if (look.radius >= 0 && look.radius !== null && look.radius !== undefined && look.radius !== "") root.setProperty("--radius", share(look.radius, 0, 28) + "px");
    else root.removeProperty("--radius");
    if (look.accent && /^#[0-9a-fA-F]{6}$/.test(look.accent)) root.setProperty("--accent", look.accent);
    else root.removeProperty("--accent");
    popup.classList.toggle("no-tags", !!look.hideTags);
    popup.dataset.glossary = look.glossary === "compact" ? "compact" : "full";
    popup.classList.toggle("pad", pad);
    popup.dataset.portrait = look.portrait || "small";
    if (model.message) {
      popup.appendChild(element("div", "message", model.message.text));
      if (model.message.dictionaries) {
        const link = element("div", "link", (model.labels && model.labels.dictionaries) || "Open dictionaries");
        link.addEventListener("click", () => post({ type: "dictionaries" }));
        popup.appendChild(link);
      }
    }
    if (model.trail && model.trail.length) popup.appendChild(trailRow());
    // A tab for each kind of result there is (words, grammar, kanji, names), none for one kind;
    // the popup opens on the best match's.
    if (fresh) {
      const found = tabsOf(model.entries);
      tabs = found.tabs;
      tab = found.first;
      kanjiIndex = 0;
    }
    const tabbed = tabs.length > 1;
    popup.classList.toggle("tabbed", tabbed);
    popup.dataset.tab = tab;
    if (tabbed && !model.message) popup.appendChild(tabRow());
    ++drawn;
    popup.classList.toggle("choosing", !!model.choose);
    const state = buildPane(tab, tabbed);
    currentPane = state;
    kanjiIndex = state.kanjiIndex;
    chosen = state.chosen;
    popup.classList.toggle("folder", state.kanjiChars.length > 1 && !model.message);
    popup.scrollTop = 0;
    follow = -1;
    restTop = 0;
    stepping = false;
    clampSenses();
    pin();
    const marksFrom = performance.now();
    placeMarks(fresh);
    spent.marks = performance.now() - marksFrom;
    report(true);
    scheduleLater();
  }

  /** The content's height, the height that shows the entry in hand and the least that is of use. */
  /**
   * Where [node] is, as its getBoundingClientRect. In the layer the box is placed while a pane or an
   * entry still rises to its place: the rise (a move and a scale) is taken out again, so that the
   * box is as tall as the content at rest.
   */
  function placeOf(node) {
    const drawn = node.getBoundingClientRect();
    if (!stage) return drawn;
    let { left, top, right, bottom } = drawn;
    const undo = [];
    for (let at = node; at && at !== popup; at = at.parentElement) {
      const style = getComputedStyle(at);
      if (style.transform === "none") continue;
      const now = at.getBoundingClientRect(), move = new DOMMatrixReadOnly(style.transform);
      const origin = style.transformOrigin.split(" ").map((one) => parseFloat(one) || 0);
      undo.unshift({ x: { at: now.left, move: move.e, scale: move.a || 1, origin: origin[0] },
                     y: { at: now.top, move: move.f, scale: move.d || 1, origin: origin[1] } });
    }
    // From the outermost in, for each axis: drawn = rest + origin + move + scale * (at rest - rest - origin).
    undo.forEach((one, index) => {
      const back = (axis, value) => {
        const fixed = axis.at - axis.move + axis.scale * axis.origin; // where the origin rests
        return fixed + (value - fixed - axis.move) / axis.scale;
      };
      left = back(one.x, left); right = back(one.x, right);
      top = back(one.y, top); bottom = back(one.y, bottom);
      undo.slice(index + 1).forEach((inner) => {
        inner.x.at = back(one.x, inner.x.at);
        inner.y.at = back(one.y, inner.y.at);
      });
    });
    return { left: left, top: top, right: right, bottom: bottom, width: right - left, height: bottom - top };
  }
  function measureBox() {
    const content = popup.scrollHeight + (popup.offsetHeight - popup.clientHeight);
    // fit: height needed to show the active entry in full (selected entry, or the first entry
    // including the tab row). need: minimum height showing at least two lines of the first
    // definition so the meaning is never clipped out of view.
    const frame = popup.offsetHeight - popup.clientHeight;
    const style = getComputedStyle(popup);
    const under = parseFloat(style.paddingBottom) || 0;
    const padTop = parseFloat(style.paddingTop) || 0;
    const popupBox = popup.getBoundingClientRect();
    const entries = shownEntries();
    const hand = chosen >= 0 ? chosen : follow;
    const section = entries.find((node) => Number(node.dataset.index) === hand) || entries[0];
    let fit = content, need = 0;
    if (section) {
      const box = popupBox;
      const place = placeOf(section);
      const card = section.closest(".kanji-card.on");
      const deck = card ? card.closest(".kanji-deck") : null;
      if (card && deck) {
        const cardPlace = placeOf(card);
        const deckPad = parseFloat(getComputedStyle(deck).paddingBottom) || 0;
        fit = Math.ceil(cardPlace.bottom - box.top + popup.scrollTop + deckPad + under + frame);
      } else {
        const row = popup.querySelector(".tabs");
        const stickyTab = (row && getComputedStyle(row).position === "sticky") ? row.offsetHeight : 0;
        const top = section === entries[0] ? 0 : place.top - box.top + popup.scrollTop - stickyTab - padTop;
        fit = Math.ceil(place.bottom - box.top + popup.scrollTop - top + under + frame);
      }
      const first = section.querySelector(".sense, .name-card, .kanji, .forms");
      if (first) {
        const line = parseFloat(getComputedStyle(first).lineHeight) || 20;
        const firstRect = placeOf(first);
        const startTop = section === entries[0] ? 0 : place.top - box.top + popup.scrollTop - padTop;
        const start = firstRect.top - box.top + popup.scrollTop - startTop;
        need = Math.ceil(Math.min(fit, start + Math.min(firstRect.height, line * 2) + under + frame));
      }
    } else if (popup.firstElementChild) {
      need = content; // a message
    }
    return { content: content, fit: fit, need: need, entries: entries };
  }

  /** How tall the popup is, where its buttons are and what it says, for the app. */
  const spent = { marks: 0, report: 0 };
  function report(alreadyPrepared, positionOnly) {
    if (stage && document.documentElement.classList.contains("closed")) return; // nothing is laid out
    if (!positionOnly) tellOpened();
    // While the page eases the box (Reader.easeInPage) its height is held by the ease, and the
    // content would be measured as the height in between: the report waits for the ease's end.
    if (heightEase) { heightEase.owed = true; return; }
    // In the layer the box is measured at rest, and an ease that ran goes on afterwards.
    const was = stage ? stopBoxEase() : null;
    const reportFrom = performance.now();
    if (!alreadyPrepared) {
      // A scroll moves the content and changes none of it: the senses' heights are compared
      // again only after something that can change them (content, width, fonts, pictures).
      if (!positionOnly) clampSenses();
      pin();
      if (chosen >= 0) aimEntry(!marking); // an entry filled in later, or a sense opened, moved it
    }
    let measures = measureBox();
    if (stage) measures = settleBox(measures, was);
    const boxes = [];
    activeRoot().querySelectorAll(".card").forEach((node) => {
      const r = placeOf(node);
      // In the layer an ease of the box has just begun: where the button is once the box is at rest.
      const down = stage && r.height > 0 ? boxAt.top - popup.getBoundingClientRect().top : 0;
      boxes.push({ index: Number(node.dataset.index), kind: node.dataset.kind, x: r.left, y: r.top + down, w: r.width, h: r.height });
    });
    const { content, fit, need, entries } = measures;
    const style = getComputedStyle(popup);
    // The corners and the height as drawn, for what an app draws behind the page (Android's blurred game).
    lastFit = fit;
    lastContent = content;
    post({ type: "size", width: popup.offsetWidth, height: content, fit: fit, need: need, entries: entries.length, tabs: tabs.length,
           rail: !!activeRoot().querySelector(":scope > .kanji-rail"),
           scrolled: popup.scrollTop, boxes: boxes, ease: performance.now() < easeUntil,
           pageEase: easeComing,
           radius: parseFloat(style.borderTopLeftRadius) || 0,
           box: popup.getBoundingClientRect().height,
           at: stage ? [boxAt.left, boxAt.top, boxAt.width, boxAt.height] : undefined });
    spent.report = performance.now() - reportFrom;
  }

  let pending = false;
  /**
   * Compact (look.glossary "compact"): a sense longer than a few lines (a monolingual
   * dictionary's, an encyclopedia's, a grammar's with its pictures) is cut there (base.css) and
   * a "more" under it opens it whole. Checked as the page reports its size, so a sense drawn a
   * moment later or a picture that loaded is seen too. A sense that is only a little longer stays
   * whole ("nearly"): the "more" takes a line itself, so cutting one or two lines saves nothing.
   */
  const CLAMP_EM = 6, WORTH_EM = 3.2; // base.css has the same 6em
  function clampSenses() {
    if (popup.dataset.glossary !== "compact") return;
    const candidates = Array.from(activeRoot().querySelectorAll(".sense.laid-out:not(.open):not(.clipped):not(.uncut)"));
    if (!candidates.length) return;
    // Two passes: measure all items first, then mutate classes/DOM so Blink doesn't reflow per sense.
    const uncut = [];
    const clip = [];
    const nearly = [];
    for (const item of candidates) {
      if (item.querySelector('[data-sc-content="glossary"]')) {
        uncut.push(item);
      } else if (item.classList.contains("nearly") || item.scrollHeight > item.clientHeight + 4) {
        const em = parseFloat(getComputedStyle(item).fontSize) || 13.5;
        (item.scrollHeight - CLAMP_EM * em > WORTH_EM * em ? clip : nearly).push(item);
      }
    }
    for (const item of uncut) item.classList.add("uncut");
    for (const item of nearly) item.classList.add("nearly");
    const moreLabel = (model.labels && model.labels.more) || "more";
    const moreKey = keyOf("more");
    for (const item of clip) {
      item.classList.remove("nearly");
      item.classList.add("clipped");
      const more = element("div", "link more sense-more", moreLabel);
      if (moreKey) more.appendChild(keyMark(moreKey));
      more.addEventListener("click", (event) => {
        event.stopPropagation();
        item.classList.remove("clipped");
        item.classList.add("open");
        more.remove();
        noteOpened({ at: item, open: (section) => section.contains(item) && item.classList.contains("open"),
          close: (section) => grow(section, () => { item.classList.remove("open"); clampSenses(); }) });
        reportSoon();
      });
      item.after(more);
    }
  }

  let pendingContent = false;
  /** Reports at the next frame. `positionOnly`: after a scroll, with no content to measure again. */
  function reportSoon(positionOnly) {
    if (positionOnly !== true) pendingContent = true;
    if (pending) return;
    pending = true;
    requestAnimationFrame(() => {
      pending = false;
      const content = pendingContent;
      pendingContent = false;
      report(false, !content);
    });
  }

  let scrollReportTimer = 0;
  popup.addEventListener("scroll", () => {
    clearTimeout(scrollReportTimer);
    scrollReportTimer = setTimeout(() => reportSoon(true), isAndroid ? 120 : 60);
  }, { passive: true });

  /**
   * Implements "fit height to entry" (look.fit) during scrolling. Once scrolling settles (touch
   * released or wheel/fling ends), snaps to the entry scrolled toward by gliding its top into
   * view and reporting its height so the host resizes to fit it. Scrolling down advances past the
   * active entry and scrolling up moves to an earlier entry; within an entry taller than the
   * viewport, free scrolling continues until its bottom (or top) reaches the viewport edge.
   */
  function settleSoon() {
    clearTimeout(settling);
    settling = setTimeout(settled, 180);
  }
  function settled() {
    if (touching || stepping || asking >= 0 || !(model.look || {}).fit) return;
    // A controller steps by itself (Reader.entry); a trackpad or a fine wheel beside it still settles.
    if (!isAndroid && popup.classList.contains("pad") && chosen >= 0 && performance.now() - wheeledAt > 900) return;
    const entries = Array.from(activeRoot().querySelectorAll(".entry"));
    const moved = popup.scrollTop - restTop;
    if (entries.length < 2 || Math.abs(moved) < 12) return;
    const box = popup.getBoundingClientRect();
    const padTop = parseFloat(getComputedStyle(popup).paddingTop) || 0;
    const viewTop = box.top + padTop, viewBottom = box.bottom;
    const hand = chosen >= 0 ? chosen : follow;
    const at = Math.max(0, entries.findIndex((node) => Number(node.dataset.index) === hand));
    const current = entries[at].getBoundingClientRect();
    let target = at;
    // In a tall entry this scroll began in, the gesture that brings its end (or start) into view
    // stops there: the next one steps on.
    const reached = (moved > 0 ? current.bottom + moved > viewBottom + 2 : current.top + moved < viewTop - 2);
    if (moved > 0) {
      if (current.bottom > viewBottom + 2 || reached) { restTop = popup.scrollTop; return; } // in a tall entry
      // On to the entry after it that is most in view (a fling may have passed several).
      let most = -1;
      for (let i = at + 1; i < entries.length; i++) {
        const r = entries[i].getBoundingClientRect();
        const seen = Math.min(r.bottom, viewBottom) - Math.max(r.top, viewTop);
        if (seen > most) { most = seen; target = i; }
        if (r.top > viewBottom) break;
      }
      if (target === at && at + 1 < entries.length) target = at + 1;
    } else {
      if (current.top < viewTop - 2) { restTop = popup.scrollTop; return; } // in a tall entry
      if (reached) {
        // Its start came into view: there it stands, at the top.
        glideTo(at);
        return;
      }
      // Back to the entry that holds the top of the view.
      target = at > 0 ? at - 1 : 0;
      for (let i = at - 1; i >= 0; i--) {
        const r = entries[i].getBoundingClientRect();
        if (r.top <= viewTop + 2) { target = i; break; }
      }
    }
    glideTo(target);
  }
  /** The scroll glides to entry [target]'s top (of the tab's entries), and the height follows it. */
  function glideTo(target) {
    const entries = Array.from(activeRoot().querySelectorAll(".entry"));
    const section = entries[target];
    if (!section) return;
    const box = popup.getBoundingClientRect();
    const padTop = parseFloat(getComputedStyle(popup).paddingTop) || 0;
    follow = Number(section.dataset.index);
    if (chosen >= 0) chooseEntry(follow, false);
    const top = target === 0 ? 0 : section.getBoundingClientRect().top - box.top + popup.scrollTop - padTop;
    easeUntil = performance.now() + 600;
    stepping = true;
    const landed = () => {
      if (!stepping) return;
      stepping = false;
      restTop = popup.scrollTop;
      reportSoon();
    };
    glide(Math.max(0, top), landed);
    setTimeout(landed, 400); // a page that is given no frames (hidden) is not left stepping
    reportSoon();
  }
  /**
   * A mouse wheel on a computer goes from entry to entry as a controller's stick does, one a click,
   * and the height follows (look.fit). An entry taller than the popup scrolls first; the turn that
   * brings its end into view stops there, and the next one goes on. A trackpad and a wheel without
   * clicks scroll freely and settle as they come to rest (settled).
   */
  const WHEEL_CLICK = 120, WHEEL_REST_MS = 280;
  let wheeledAt = -1e9;   // the last free scroll by a wheel or trackpad
  let wheelStepAt = -1e9; // the last step to another entry by a click of the wheel
  let wheelInAt = -1e9;   // the last scroll within an entry by a click of the wheel
  let wheelGoal = 0;      // where that scroll glides to
  function wheelClicks(event) {
    if (event.deltaMode) return 1;
    const delta = Math.abs(event.wheelDeltaY || 0);
    const way = Math.abs(event.deltaY);
    // A trackpad says three times its distance, which may be a click's number by chance. So does a
    // wheel on a screen at 250%, whose click is 100 of the screen's own pixels.
    const trackpad = delta === way * 3 && Math.round(way * window.devicePixelRatio) % 100 !== 0;
    if (!delta || delta % WHEEL_CLICK || trackpad || performance.now() - wheeledAt < WHEEL_REST_MS) return 0;
    return Math.min(3, delta / WHEEL_CLICK);
  }
  function turned(event) {
    if (isAndroid || event.ctrlKey || event.shiftKey || !event.deltaY || asking >= 0) return;
    const now = performance.now();
    const clicks = wheelClicks(event);
    if (!clicks) { wheeledAt = now; return; }
    const entries = shownEntries();
    if (entries.length < 2) return;
    const way = event.deltaY > 0 ? 1 : -1;
    const box = popup.getBoundingClientRect();
    const row = popup.querySelector(".tabs");
    const above = row && getComputedStyle(row).position === "sticky" ? row.offsetHeight : 0;
    const viewTop = box.top + above, viewBottom = box.bottom;
    const flying = now - wheelStepAt < WHEEL_REST_MS; // the last step may still glide, and the height with it
    const hand = chosen >= 0 ? chosen : follow;
    let at = Math.max(0, entries.findIndex((node) => Number(node.dataset.index) === hand));
    let place = entries[at].getBoundingClientRect();
    if (!flying && (place.bottom <= viewTop || place.top >= viewBottom)) {
      // Scrolled away from it by the scroll bar: on from the entry at the top of the view.
      const seen = entries.findIndex((node) => node.getBoundingClientRect().bottom > viewTop + 2);
      if (seen >= 0) { at = seen; place = entries[at].getBoundingClientRect(); }
    }
    if (!flying) {
      const inside = now - wheelInAt < WHEEL_REST_MS;
      const from = inside ? wheelGoal : popup.scrollTop; // a glide under way counts as landed
      const moved = from - popup.scrollTop;
      const left = way > 0 ? place.bottom - moved - viewBottom : viewTop - (place.top - moved);
      if (left > 4) {
        event.preventDefault();
        const line = event.deltaMode === 1 ? 32 : event.deltaMode === 2 ? popup.clientHeight : 1;
        wheelInAt = now;
        wheelGoal = Math.max(0, from + way * Math.min(left + 2, Math.max(24, Math.abs(event.deltaY) * line)));
        glideWheel(wheelGoal);
        return;
      }
      if (inside) { event.preventDefault(); wheelInAt = now; return; }
    }
    const next = Math.max(0, Math.min(entries.length - 1, at + way * clicks));
    if (next === at) return; // the first or the last one: what is left of the page scrolls
    event.preventDefault();
    clearTimeout(settling);
    wheelStepAt = now;
    unmarkWord();
    letGoOfParts();
    const index = Number(entries[next].dataset.index);
    if (chosen >= 0) chooseEntry(index, true, way);
    else glideTo(Array.from(activeRoot().querySelectorAll(".entry")).indexOf(entries[next]));
    reportSoon();
  }
  function glideWheel(to) {
    clearTimeout(settling);
    stepping = true;
    const landed = () => {
      if (!stepping || wheelGoal !== to) return;
      stepping = false;
      restTop = popup.scrollTop;
      reportSoon(true);
    };
    glide(to, landed);
    setTimeout(landed, 400);
  }
  popup.addEventListener("wheel", turned, { passive: false });
  popup.addEventListener("scroll", () => { if (!stepping) settleSoon(); }, { passive: true });
  popup.addEventListener("touchstart", () => { touching = true; clearTimeout(settling); }, { passive: true });
  const lifted = () => { touching = false; settleSoon(); };
  popup.addEventListener("touchend", lifted, { passive: true });
  popup.addEventListener("touchcancel", lifted, { passive: true });

  /**
   * The headline of an entry taller than the popup stays at the top (base.css: sticky); what
   * of the entry has gone under it is cut away here, part by part, so that it is not seen
   * through the headline on a popup that is not solid.
   */
  // Track currently clipped parts so pin() only visits entries near the top of the viewport.
  const clippedParts = new Set();
  let pinFrame = 0;
  function pin() {
    const row = popup.querySelector(".tabs");
    const above = row && getComputedStyle(row).position === "sticky" ? row.offsetHeight : 0;
    if (popup.style.getPropertyValue("--pin") !== above + "px") popup.style.setProperty("--pin", above + "px");
    if (popup.scrollTop < 1 && clippedParts.size === 0) return;
    // Every place read first, then every cut written: a write between reads made the page lay
    // itself out again for each part of each entry (the Thor took tens of ms a lookup).
    const cuts = [];
    const nextClipped = new Set();
    const viewTop = popup.getBoundingClientRect().top;
    const entries = activeRoot().querySelectorAll(".entry");
    for (let i = 0; i < entries.length; i++) {
      const section = entries[i];
      const sectionRect = section.getBoundingClientRect();
      if (sectionRect.top >= viewTop + above + 1) break;
      if (sectionRect.bottom <= viewTop) continue;
      const head = section.querySelector(":scope > .head");
      if (!head) continue;
      const edge = head.getBoundingClientRect().bottom;
      const children = section.children;
      for (let j = 0; j < children.length; j++) {
        const part = children[j];
        if (part === head) continue;
        // The card buttons set above the headline (a top corner) never pass under it.
        if (part.classList.contains("card-buttons") && getComputedStyle(part).order === "-1") continue;
        const place = part.getBoundingClientRect();
        const under = Math.min(place.height, edge - place.top);
        if (under > 0.5) {
          cuts.push([part, "inset(" + under.toFixed(1) + "px -999px -999px -999px)"]);
          nextClipped.add(part);
        }
      }
    }
    clippedParts.forEach((part) => {
      if (!nextClipped.has(part)) {
        if (part.style.clipPath) part.style.clipPath = "";
        clippedParts.delete(part);
      }
    });
    cuts.forEach(([part, cut]) => {
      if (part.style.clipPath !== cut) part.style.clipPath = cut;
      clippedParts.add(part);
    });
  }
  function pinSoon() {
    if (pinFrame) return;
    pinFrame = requestAnimationFrame(() => { pinFrame = 0; pin(); });
  }
  popup.addEventListener("scroll", pinSoon, { passive: true });
  /** How much of the popup's height the pinned headline of entry [section] takes. */
  function pinned(section) {
    const head = section && section.querySelector(":scope > .head");
    return head ? head.offsetHeight + (parseFloat(popup.style.getPropertyValue("--pin")) || 0) : 0;
  }
  window.addEventListener("resize", () => { remeasureMarks(); reportSoon(); });
  if (document.fonts && document.fonts.ready) document.fonts.ready.then(remeasureMarks);
  if (document.fonts && document.fonts.ready) document.fonts.ready.then(reportSoon);
  // Clicks between the buttons answer nothing, and never reach the game.
  document.addEventListener("mousedown", (event) => {
    if (event.target.closest(".card, .link, .tab") || (model.browser && event.target.closest(".senses, .headword, .reading, .kanji, .part-says"))) return;
    event.preventDefault();
  });

  // The question about a card's audio, in the place of the entry's buttons: listen (stop while
  // it plays), with the audio, without. The press that asked for the card is not an answer.
  let asking = -1;
  let askedAt = 0;
  function askButton(kind, label) {
    const node = element("button", "card ask-" + kind);
    node.type = "button";
    node.title = label || "";
    node.setAttribute("aria-label", label || "");
    node.appendChild(sign(kind));
    node.addEventListener("click", (event) => {
      event.stopPropagation();
      if (Date.now() - askedAt < 300) return;
      post({ type: kind === "stop" ? "listen" : kind });
    });
    return node;
  }
  function drawAsk(playing) {
    const section = activeRoot().querySelector('.entry[data-index="' + asking + '"]');
    if (!section) return;
    const labels = model.labels || {};
    const box = element("div", "card-buttons ask");
    box.appendChild(askButton(playing ? "stop" : "play", playing ? labels.stop : labels.listen));
    box.appendChild(askButton("keep", labels.keep));
    box.appendChild(askButton("drop", labels.drop));
    swapButtons(section, box);
    reportSoon();
  }


  let fontParts = [];
  window.Reader = {
    ask(index) {
      asking = index;
      askedAt = Date.now();
      drawAsk(false);
    },
    askPlaying(on) {
      if (asking >= 0) drawAsk(!!on);
    },
    copy() { copyNow(); },
    /** A dictionary's colour as the popup shows it. */
    readable(colour) { return readable(colour); },
    askDone() {
      const index = asking;
      asking = -1;
      const entry = (model.entries || [])[index];
      const section = activeRoot().querySelector('.entry[data-index="' + index + '"]');
      if (entry && section) swapButtons(section, buttons(entry, index));
      reportSoon();
    },
    /** The app's answer to {type:"earlier"}: more [lines] of entry [index], and whether they are the last. */
    earlier(index, lines, done) {
      if (!earlier || earlier.index !== index) return;
      earlier.lines = earlier.lines.concat(lines || []);
      earlier.done = !!done;
      if (!lines.length && earlier.lines.length) return; // the end of the search changes nothing
      if (!earlierTimer) earlierTimer = setTimeout(() => drawEarlier(index), EARLIER_BATCH_MS);
    },
    /** The line [id] is being played; "-1" when none is. */
    linePlaying(id) {
      if (!earlier) return;
      earlier.playing = id;
      popup.querySelectorAll(".earlier-play").forEach((play) => {
        const on = play.dataset.line === id;
        play.classList.toggle("on", on);
        play.querySelector("svg").replaceWith(sign(on ? "stop" : "play"));
      });
    },
    /** The app's answer to {type:"say"}: the recording's address, or nothing where there is none. */
    said(index, address) {
      const entry = (model.entries || [])[index];
      if (!entry) return;
      const key = voiceKey(entry);
      if (address) {
        if (voices.size > 40) voices.clear();
        voices.set(key, address);
        noVoice.delete(key);
      } else {
        if (noVoice.size > 200) noVoice.clear();
        noVoice.set(key, Date.now());
      }
      playVoice(index, address || "");
    },
    /** The app's answer to {type:"voice"}: the kept line's address, or nothing where it is gone. */
    heard(id, at, address) {
      stopHeard();
      if (!address) return;
      playVoice(-1, address);
      const sound = voice;
      heardNow = { id: id, at: at };
      markHeard();
      const done = () => { if (heardNow && voice !== sound) { heardNow = null; markHeard(); } };
      sound.addEventListener("ended", done);
      sound.addEventListener("error", done);
    },
    show(next) {
      asking = -1;
      heardNow = null;
      heardTurn = -1;
      dropCopyKey();
      picks.clear();
      partsAt = null;
      partsHeld = false;
      earlier = null;
      clearTimeout(earlierTimer);
      earlierTimer = 0;
      stopHolding();
      tellParts();
      opened = [];
      tellOpened();
      wordAt = null;
      stopStick();
      // A new result: a word under a resting pointer is not looked up until it moves.
      clearTimeout(hoverTimer);
      if (hoverHeld === null && lastPointer) hoverHeld = { x: lastPointer.x, y: lastPointer.y };
      if (!next || !next.trail || !next.trail.length) hoverLast = "";
      const depth = (model.trail || []).length;
      if (voice) { voice.pause(); voice = null; }
      clearTimeout(autoSay);
      voices.clear();
      model = next || { entries: [] };
      setStill(model.still);
      if (model.pad !== undefined) pad = !!model.pad;
      if (model.inside !== undefined) this.setInside(model.inside);
      if (model.pointerHidden !== undefined) this.setPointerHidden(model.pointerHidden);
      findLinkBack(depth);
      if (model.styles !== undefined) dictionaryStyles(model.styles);
      if (model.forgetPictures) pictureStore.clear();
      if (model.pictures && typeof model.pictures === "object") {
        Object.keys(model.pictures).forEach((key) => pictureStore.set(key, model.pictures[key]));
      }
      if (model.stage) setStage(model.stage);
      boxFresh = true;
      document.documentElement.classList.remove("closed");
      const began = performance.now();
      draw(true);
      goLinkBack();
      // Said by itself once the popup has stood for a moment: a pointer passing over words asks for nothing.
      if ((model.look || {}).audio === "auto" && model.entries && model.entries[0] && speaks(model.entries[0])) {
        autoSay = setTimeout(() => say(0, true), 350);
      }
      // Report draw and first-paint timing metrics to the host for performance logging.
      const drawn = performance.now();
      requestAnimationFrame(() => post({ type: "timing", draw: Math.round(drawn - began),
        marks: Math.round(spent.marks), report: Math.round(spent.report),
        shown: Math.round(performance.now() - began), entries: (model.entries || []).length }));
    },
    /**
     * Updates the current lookup with additional definitions loaded asynchronously (e.g. Android
     * renders initial headwords first and streams the rest immediately after), preserving the
     * active tab, scroll position, and selected entry.
     */
    fill(next) {
      if (!next || !Array.isArray(next.entries)) return;
      if (next.pictures && typeof next.pictures === "object") {
        Object.keys(next.pictures).forEach((key) => pictureStore.set(key, next.pictures[key]));
      }
      const previous = model.entries || [];
      const marked = wordAt && wordAt.link && wordAt.node.isConnected ? linkPlace(wordAt.link) : linkBack;
      const merged = next.entries.map((entry, index) => {
        const old = previous[index];
        if (!old || old.expression !== entry.expression || old.reading !== entry.reading) return entry;
        return Object.assign({}, entry, {
          state: old.state && old.state !== "add" ? old.state : entry.state,
          addedKind: old.addedKind || "",
          unknown: old.unknown !== undefined ? old.unknown : entry.unknown,
        });
      });
      const scrolled = popup.scrollTop;
      const wasChosen = chosen;
      const wasFollowed = follow, wasRest = restTop;
      model.entries = merged;
      const found = tabsOf(model.entries);
      const sameTabs = tabs.length === found.tabs.length && tabs.every((t, i) =>
        t.kind === found.tabs[i].kind && t.count === found.tabs[i].count &&
        t.dictionaries === found.tabs[i].dictionaries && t.characters === found.tabs[i].characters);
      // If the tab bar is unchanged and every already-rendered (non-filling) entry in the active
      // pane already had its senses, keep the DOM in place: deferred jobs read model.entries live.
      if (sameTabs && currentPane) {
        const alreadyDrawnChanged = Array.from(currentPane.pane.querySelectorAll(".entry:not(.filling)")).some((node) => {
          const idx = Number(node.dataset.index);
          const oldSenses = (previous[idx] && previous[idx].senses) || [];
          const newSenses = (merged[idx] && merged[idx].senses) || [];
          return oldSenses.length !== newSenses.length;
        });
        if (!alreadyDrawnChanged) {
          // Drop other cached panes so they build with the filled-in definitions on next visit.
          Array.from(tabPanes.entries()).forEach(([k, st]) => {
            if (st !== currentPane) { st.pane.remove(); tabPanes.delete(k); }
          });
          scheduleLater();
          return;
        }
      }
      tabs = found.tabs;
      if (!tabs.some((one) => one.kind === tab)) tab = found.first;
      draw(false);
      if (model.choose && wasChosen >= 0 && activeRoot().querySelector('.entry[data-index="' + wasChosen + '"]')) {
        chooseEntry(wasChosen, false);
      }
      if (asking >= 0) drawAsk(false);
      popup.scrollTop = scrolled;
      linkBack = marked;
      goLinkBack();
      follow = wasFollowed;
      restTop = wasRest;
      reportSoon();
    },
    /** Whether the page eases the box's height on a tab's change (where the app's window cannot). */
    easeInPage(on, toEntry) {
      pageEase = !!on;
      easeToEntry = !!toEntry;
    },
    /**
     * The layer the page places its box in, in the page's pixels: { w, h } its size, { keepTop,
     * keepBottom } the rows to stay clear of, near: the word's left edge, wide: the box's width,
     * share: the most of the height it takes in percent, entry: as tall as the entry in hand,
     * margin, rate: the screen's pictures a second where the engine's own
     * limit is off, else 0. A lookup brings its own (model.stage); this one moves the box that is shown.
     */
    stage(spec) {
      setStage(spec);
      boxFresh = true;
      if (popup.firstElementChild) report(false);
    },
    /** The screen's pictures a second, where the engine draws without a limit of its own; else 0. */
    pace(rate) {
      pace.rate = rate || 0;
      paceNew();
    },
    /** The popup is closed, in a window that stays: nothing is drawn until the next show. */
    close() {
      document.documentElement.classList.add("closed");
      stopBoxEase();
    },
    /**
     * The game behind the layer, blurred: a picture's address and its place in the layer; none
     * takes it away. The picture is ready before the one before it goes.
     */
    behind(address, x, y, w, h) {
      if (!behind) return;
      const turn = behind.turn = (behind.turn || 0) + 1;
      if (!address) { behind.style.background = ""; return; }
      const picture = new Image();
      picture.src = address;
      picture.decode().then(() => {
        if (behind.turn !== turn) return;
        behind.style.background = "#000 url(" + address + ") " + x + "px " + y + "px / " + w + "px " + h + "px no-repeat fixed";
      }, () => {});
    },
    /** Which edge of the window the box keeps to: "bottom" for a popup above its word. */
    anchor(side) {
      document.documentElement.classList.toggle("anchor-bottom", side === "bottom");
    },
    /** The next tab (1) or the one before (-1), round the row: a controller's R1 and L1. */
    tab(step) {
      if (tabs.length < 2) return;
      unmarkWord();
      const at = Math.max(0, tabs.findIndex((one) => one.kind === tab));
      choose(tabs[(at + (step < 0 ? tabs.length - 1 : 1)) % tabs.length].kind);
    },
    /**
     * The controller went into the popup from the game's text, or back to it: outlined while in it.
     * Back on the text no word of the popup stays marked, or east would still look it up.
     */
    setInside(on) {
      if (!on && popup.classList.contains("inside")) unmarkWord();
      popup.classList.toggle("inside", !!on);
    },
    /** The mouse pointer is out of the way: a controller's button was pressed since it last moved. */
    setPointerHidden(on) {
      document.documentElement.classList.toggle("pointer-hidden", !!on);
    },
    /**
     * The d-pad's left and right: from character to character on the Kanji tab, elsewhere through
     * the chosen entry's dictionaries and links.
     */
    kanjiStep(step) {
      stepKanji(step);
    },
    /** Expands or collapses "more" and <details> sections inside the chosen entry (east on a controller). */
    toggleMore() {
      const section = chosenSection();
      if (!section) return;
      const work = moreWork(section);
      if (work) { letGoOfParts(); work(); }
    },
    /**
     * East pressed ([release] false) and let go again. A tap is toggleMore; held for MORE_HOLD_MS
     * on an inflected word it opens the word's parts, or closes them, and nothing else does. On a
     * word without parts the press acts at once.
     */
    morePress() {
      stopHolding();
      const section = chosenSection();
      if (!section || !section.querySelector(".reasons.opens")) { this.toggleMore(); return; }
      moreMark = section.querySelector(".reasons .key-mark.hold");
      if (moreMark) {
        void moreMark.offsetWidth;
        moreMark.classList.add("holding");
      }
      moreTimer = setTimeout(() => { stopHolding(); toggleParts(section); }, MORE_HOLD_MS);
    },
    moreRelease() {
      if (!moreTimer) return;
      stopHolding();
      this.toggleMore();
    },
    /**
     * South: collapses what was opened last in the chosen entry, one thing a press. False when
     * nothing is open there, and south is the app's (back, then closed).
     */
    collapse() {
      stopHolding();
      const section = chosenSection();
      const last = lastOpened(section);
      if (!last) return false;
      const parts = last.close === toggleParts;
      last.close(section);
      if (last.at && last.at.isConnected) bringIntoView(section, last.at.getBoundingClientRect());
      if (!parts) post({ type: "feedback", kind: "step" }); // toggleParts says it itself
      tellOpened();
      return true;
    },
    /** L1 (-1) and R1 (1) while the parts are open: the piece before or after. False at an end. */
    part(step) {
      const at = partAlong(step < 0 ? -1 : 1);
      const section = at < 0 ? null : activeRoot().querySelector('.entry[data-index="' + partsAt.index + '"]');
      if (!section) return false;
      goToPart(section, at);
      return true;
    },
    /**
     * Where the controller's right stick is (-1 to 1, down positive): it goes from word to word
     * of the meanings, on and on while it is held. East (toggleMore) then looks the word up.
     */
    stick(x, y) {
      const most = Math.max(Math.abs(x), Math.abs(y));
      if (most < (stickWay ? STICK_OFF : STICK_ON)) { stopStick(); return; }
      const across = Math.abs(x) > Math.abs(y);
      const dx = across ? Math.sign(x) : 0, dy = across ? 0 : Math.sign(y);
      if (stickWay === dx + "," + dy) return;
      stopStick();
      stickWay = dx + "," + dy;
      const go = (wait) => {
        if (stepWord(dx, dy)) stickTimer = setTimeout(() => go(STICK_REPEAT_MS), wait);
      };
      go(STICK_WAIT_MS);
    },
    /** Puts the sense or the dictionary the controller is at on the card, or takes it off again. */
    pick() {
      const section = activeRoot().querySelector('.entry[data-index="' + chosen + '"]') || shownEntries()[0];
      const node = wordAt && wordAt.node.isConnected ? wordAt.node.parentElement.closest("[data-pick]") : cursorLine(section);
      if (node && node.dataset.pick) togglePick(node, Number(node.closest(".entry").dataset.index));
    },
    /**
     * The next entry (1) or the one before (-1) of the tab, for the controller's d-pad
     * (model.choose): it is marked and brought into view. At the last entry, down only scrolls
     * on to what is left of it.
     */
    entry(step) {
      unmarkWord();
      letGoOfParts();
      if (isAndroid && !model.choose) {
        model.choose = true;
        popup.classList.add("choosing");
        tabPanes.forEach((st) => {
          if (!st.pane.querySelector(":scope > .entry-lift")) st.pane.insertBefore(element("i", "entry-lift"), st.pane.firstChild);
        });
      }
      const all = shownEntries().map((node) => Number(node.dataset.index));
      if (!all.length) return;
      const at = all.indexOf(chosen);
      const next = at < 0 ? 0 : at + (step < 0 ? -1 : 1);
      if (next < 0 || next >= all.length) {
        // A page on, less what the pinned headline covers and a line that was already read.
        const section = activeRoot().querySelector('.entry[data-index="' + chosen + '"]');
        const page = Math.max(40, popup.clientHeight - pinned(section) - 20);
        popup.scrollTop += step < 0 ? -page : page;
        if (next < 0) popup.scrollTop = 0;
      } else {
        chooseEntry(all[next], true, step);
        // The app's own answer to a step (a tick, a touch of the motor).
        post({ type: "feedback", kind: "step" });
      }
      reportSoon();
    },
    /** The chosen entry's card ([audio]: with the line's audio), as its own button makes it. */
    addChosen(audio) {
      if (asking >= 0) return;
      const root = activeRoot();
      const section = root.querySelector('.entry[data-index="' + chosen + '"]') || root.querySelector(".entry");
      const button = section && section.querySelector(".card." + (audio ? "addAudio" : "add"));
      if (button) button.click();
    },
    /**
     * Says the chosen entry's word (the controller's L3, Ctrl+P on a computer): the chosen
     * entry, else the first one this tab shows. False where it has no speaker.
     */
    sayChosen() {
      if (asking >= 0) return false;
      const section = activeRoot().querySelector('.entry[data-index="' + chosen + '"]') || shownEntries()[0];
      // With the d-pad on a line read before, that line.
      const line = cursorLine(section);
      const heard = line && line.querySelector(".earlier-play");
      if (heard) { heard.click(); return true; }
      // With a character's profile open, their actor's kept lines, one after the other.
      const kept = section ? Array.from(section.querySelectorAll(".profile[open] :is(.voice-heard[data-at], .voice-own)")) : [];
      if (kept.length) {
        kept.sort((a, b) => Number(b.dataset.at) < 0 ? -1 : Number(a.dataset.at) < 0 ? 1 : 0);
        heardTurn = (heardTurn + 1) % kept.length;
        press(kept[heardTurn]);
        askHeard(kept[heardTurn].closest(".voice").dataset.id, Number(kept[heardTurn].dataset.at));
        return true;
      }
      const button = section && section.querySelector(".say");
      if (!button) return false;
      press(button);
      say(Number(section.dataset.index));
      return true;
    },
    /** Whether a controller is the input: its buttons are marked on the tabs and the card buttons. */
    setPad(on, keys) {
      pad = !!on;
      popup.classList.toggle("pad", pad);
      if (isAndroid && pad && !model.choose) {
        model.choose = true;
        popup.classList.add("choosing");
        tabPanes.forEach((st) => {
          if (!st.pane.querySelector(":scope > .entry-lift")) st.pane.insertBefore(element("i", "entry-lift"), st.pane.firstChild);
        });
        if (chosen < 0) {
          const first = shownEntries()[0];
          if (first) {
            chosen = Number(first.dataset.index);
            first.classList.add("chosen");
          }
        }
      }
      // The controller's own letters for the marks (model.keys), known once it was used.
      if (keys) {
        model.keys = keys;
        popup.querySelectorAll(".card .key-mark, .say .key-mark, .pick .key-mark, .lookups .key-mark, .earlier-play .key-mark").forEach((mark) => {
          const one = mark.parentNode;
          mark.textContent = keyOf(one.classList.contains("lookups") ? "more" : one.classList.contains("earlier-play") ? "say" : one.dataset.kind || "pick");
          mark.style.display = mark.textContent ? "" : "none"; // no button for it
        });
        const left = popup.querySelector(".tabs .key-mark.left");
        const right = popup.querySelector(".tabs .key-mark.right");
        if (left) left.textContent = keyOf("left") || "L";
        if (right) right.textContent = keyOf("right") || "R";
        popup.querySelectorAll(".hold-key, .lead-key").forEach((mark) => { mark.textContent = keyOf("more"); });
      }
      remeasureMarks(); // the L and R marks came or went, and the tabs moved with them
    },
    /** A dictionary's stylesheet as the page applies it under [scope] (for the tests). */
    scopedCss(css, scope) {
      return scopedCss(css, scope);
    },
    /** The tabs these entries make and the one the popup opens on (for the app and the tests). */
    kinds(entries) {
      return tabsOf(entries);
    },
    setBox(index, state) {
      const entry = (model.entries || [])[index];
      if (!entry || entry.state === state) return;
      const was = entry.state;
      entry.state = state;
      if (state === "inDeck" && pressed.index === index && (pressed.kind === "add" || pressed.kind === "addAudio")) {
        entry.addedKind = pressed.kind;
      } else if (state !== "inDeck" && state !== "working") {
        entry.addedKind = "";
      }
      const sections = popup.querySelectorAll('.entry[data-index="' + index + '"]');
      if (!sections.length) return;
      sections.forEach((section) => {
        section.dataset.state = state;
        swapButtons(section, buttons(entry, index));
        syncRecall(section, entry, was);
        // The card was just made: the book lands where the plus was.
        if (state === "inDeck" && was === "working") play(section.querySelector(".card.book"), "landing");
      });
      // One tick for the card, however many tabs show its entry.
      if (state === "inDeck" && was === "working") post({ type: "feedback", kind: "land" });
      reportSoon();
    },
    setUnknown(index, unknown) {
      const entry = (model.entries || [])[index];
      if (entry) entry.unknown = unknown;
      popup.querySelectorAll('.entry[data-index="' + index + '"]').forEach((section) => {
        section.classList.toggle("unknown", !!unknown);
      });
    },
    /** Batched Anki state update (Android askAnki): applies all entries in one pass across all built panes. */
    setStates(list) {
      if (!Array.isArray(list) || !list.length) return;
      let buttonsChanged = false, landed = false;
      const sections = new Map();
      popup.querySelectorAll(".entry").forEach((node) => {
        const idx = Number(node.dataset.index);
        let arr = sections.get(idx);
        if (!arr) { arr = []; sections.set(idx, arr); }
        arr.push(node);
      });
      list.forEach((item) => {
        const index = item.index;
        const entry = (model.entries || [])[index];
        if (!entry) return;
        const nodes = sections.get(index) || [];
        if (item.unknown !== undefined) {
          entry.unknown = !!item.unknown;
          nodes.forEach((section) => section.classList.toggle("unknown", !!item.unknown));
        }
        if (item.state !== undefined && entry.state !== item.state) {
          const was = entry.state;
          entry.state = item.state;
          if (item.state === "inDeck" && pressed.index === index && (pressed.kind === "add" || pressed.kind === "addAudio")) {
            entry.addedKind = pressed.kind;
          } else if (item.state !== "inDeck" && item.state !== "working") {
            entry.addedKind = "";
          }
          nodes.forEach((section) => {
            section.dataset.state = item.state;
            swapButtons(section, buttons(entry, index));
            syncRecall(section, entry, was);
            buttonsChanged = true;
            if (item.state === "inDeck" && was === "working") {
              play(section.querySelector(".card.book"), "landing");
              landed = true;
            }
          });
        }
      });
      // One tick for the call, however many entries and tabs had a card land.
      if (landed) post({ type: "feedback", kind: "land" });
      if (buttonsChanged) reportSoon();
    },
    setStyle(id, css) {
      const node = document.getElementById(id);
      const pitch = pitchForm();
      if (node) node.textContent = css || "";
      // A style that begins or ceases to hide pitch changes what the headline is made of.
      if (pitch !== pitchForm() && model && (model.entries || []).length) draw(false);
      // Recompute rgba fallback background colours after theme, console, or custom CSS changes.
      if (id === "theme" || id === "console" || id === "user") {
        styleEpoch++;
        seeThroughGround();
      }
      reportSoon();
    },
    scrollTo(y) {
      popup.scrollTop = y;
      reportSoon();
    },
    /** A step down (or up) through the popup: a controller's stick on Android. */
    scrollBy(dy) {
      popup.scrollTop += dy;
      reportSoon();
    },
    /**
     * A font the app brings, for a style that names it: [part] of its file in base64, in as many
     * calls as it takes, [last] with the last of them. The text is drawn in it once it is in.
     */
    font(family, part, last) {
      fontParts.push(part);
      if (!last) return;
      const face = new FontFace(family, "url(data:font/ttf;base64," + fontParts.join("") + ")");
      fontParts = [];
      face.load().then((ready) => { document.fonts.add(ready); reportSoon(); }, () => {});
    },
  };
  // Prevent mouse/trackpad clicks inside the popup from stealing Win32 focus into WebView2
  // (which would drop Steam Input out of Gamepad mode into desktop mouse mode).
  popup.addEventListener("mousedown", (event) => {
    event.preventDefault();
  });
  // Scroll-only scrollbar thumb: visible while actively scrolling, hidden at rest.
  let scrollHideTimer = 0;
  popup.addEventListener("scroll", () => {
    popup.classList.add("scrolling");
    clearTimeout(scrollHideTimer);
    scrollHideTimer = setTimeout(() => popup.classList.remove("scrolling"), 700);
  }, { passive: true });
  // Horizontal swipe on the Kanji tab cycles characters for single-screen touch users.
  let swipeX = 0, swipeY = 0, swiping = false;
  popup.addEventListener("touchstart", (event) => {
    if (event.touches.length !== 1 || tab !== "kanji") { swiping = false; return; }
    swipeX = event.touches[0].clientX;
    swipeY = event.touches[0].clientY;
    swiping = true;
  }, { passive: true });
  popup.addEventListener("touchend", (event) => {
    if (!swiping || !event.changedTouches.length) return;
    swiping = false;
    const dx = event.changedTouches[0].clientX - swipeX;
    const dy = event.changedTouches[0].clientY - swipeY;
    if (Math.abs(dx) > 36 && Math.abs(dx) > Math.abs(dy) * 1.5) stepKanji(dx < 0 ? 1 : -1);
  }, { passive: true });
  post({ type: "ready" });
})();
</script>
</body>
</html>
)popup";
struct PopupTheme {
    const char* name;
    const char* css;
};
static const PopupTheme PopupThemes[] = {
    {"dense", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Dense: compact layout for a small popup and quick scanning. The headword, reading, and
   senses run inline without boxes, with the first sense's glosses highlighted. */
:root {
  --font: "Noto Sans JP", "Yu Gothic UI", "Meiryo", sans-serif;
  --ground: rgba(17, 17, 20, 0.95); --text: #e8e8ea; --dim: #9a9aa6; --accent: #ffcf70; --edge: #3a3a44; --radius: 3px;
  --box: transparent; --box-pressed: #33333c; --sign: #7fd08a; --book: #8fb8ff;
}
.popup { border: 1px solid #3a3a44; padding: calc(4px * var(--scale)) calc(7px * var(--scale)); font-size: calc(12px * var(--scale)); line-height: 1.3; }
.entry { padding: 2px 0; }
.entry + .entry { border-top: 1px dotted #3a3a44; }
.head { gap: 0 0.45em; }
.headword { font-size: calc(14px * var(--scale)); font-weight: 700; color: #fff; }
.reading { color: var(--accent); font-size: calc(12px * var(--scale)); }
.reading::before { content: "【"; color: var(--dim); }
.reading::after { content: "】"; color: var(--dim); }
.pitch-accent.over { color: var(--accent); font-size: calc(12px * var(--scale)); }
.tag { font-size: calc(10px * var(--scale)); }
.tag.frequency .tag-name { display: none; }
.tag.frequency .tag-value::before { content: "#"; }
.lookups { display: none; }
.senses { display: inline; }
.sense { display: inline; }
.sense + .sense::before { content: " "; }
.number { margin-right: 0.15em; color: var(--accent); }
.number::after { content: "."; }
.sense:first-child .glosses { color: #fff; }
.glosses .gloss + .gloss::before { content: "; "; }
.dictionary-name { display: inline; margin-right: 0.4em; }
.senses + .dictionary-name::before { content: " "; white-space: pre; }
.dictionary-name::after { content: ":"; background: none; height: auto; opacity: 1; flex: none; }
.forms { display: none; }
.entry.unknown .headword { background: none; box-shadow: none; padding: 0; color: var(--accent); }
.card { width: calc(20px * var(--scale)); height: calc(20px * var(--scale)); border: none; }
.entry.all .sense.later { display: inline; }
.name-card { gap: calc(7px * var(--scale)); margin: 2px 0; }
.name-card .portrait { width: calc(38px * var(--scale)); border-radius: 3px; }
.popup[data-portrait="large"] .name-card .portrait { width: calc(58px * var(--scale)); }
.who-name { font-size: calc(14px * var(--scale)); line-height: 1.75; }
.about { font-size: calc(11px * var(--scale)); margin-top: 2px; line-height: 1.35; }
.alias { border: none; background: none; padding: 0; color: var(--dim); }
.alias + .alias::before { content: "・"; }
.also { gap: 0; margin-top: 1px; }
)popup"},
    {"furoshiki", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Yuka (its id is still furoshiki): a translucent indigo panel with a lavender double border and rounded white
   gothic text with a soft glow, as Furoshiki's own menus (and Never7's). */
:root { --font: "M PLUS Rounded 1c", "Hiragino Maru Gothic ProN", "Noto Sans JP", sans-serif; --text: #fff; --accent: #7ff0c8; --dim: #cfc9f5; --ground: rgba(52, 40, 130, 0.86); --radius: 14px; }
.popup {
  border: 3px double #b9b0f2;
  padding: 10px 14px;
  color: #fff;
}
.headword { text-shadow: 0 0 10px rgba(255, 255, 255, 0.5); }
.entry + .entry { border-top-color: rgba(185, 176, 242, 0.45); }
.tag { background: rgba(255, 255, 255, 0.12); border: 1px solid rgba(185, 176, 242, 0.6); border-radius: 999px; padding: 0 8px; color: #e9e5ff; }
.tag.frequency { border-color: #7ff0c8; color: #c4ffe9; }
.card, .card.book { background: rgba(255, 255, 255, 0.14); border: 1px solid #b9b0f2; border-radius: 8px; color: #fff; }
.card:active, .card.pressed { background: rgba(224, 79, 168, 0.6); }
)popup"},
    {"glass", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Glass: a pane of smoked glass over the game, made for the opacity slider (two thirds solid
   by itself). White type with a soft shadow so it reads on any scene, hairlines of light, and
   no boxes inside it: labels are small tracked capitals, not chips. --ground, --text, --dim,
   --accent and --rule are the whole palette. */
:root {
  --font: "Noto Sans JP", "Yu Gothic UI", "Meiryo", sans-serif;
  --ground: rgba(14, 16, 22, 0.66); --text: #ffffff; --dim: rgba(255, 255, 255, 0.68); --accent: #9ad4ff;
  --rule: rgba(255, 255, 255, 0.18); --edge: var(--rule); --radius: 14px;
  --box: transparent; --box-pressed: rgba(255, 255, 255, 0.22); --sign: #ffffff; --book: var(--accent);
}
.popup {
  border: 1px solid var(--rule); border-top-color: rgba(255, 255, 255, 0.4);
  padding: calc(11px * var(--scale)) calc(15px * var(--scale));
  text-shadow: 0 1px 2px rgba(0, 0, 0, 0.7), 0 0 10px rgba(0, 0, 0, 0.35);
  -webkit-backdrop-filter: blur(14px) saturate(1.15); backdrop-filter: blur(14px) saturate(1.15);
  font-feature-settings: "tnum" 1;
}
.entry { padding: 2px 0 8px; }
.entry + .entry { border-top-color: var(--rule); padding-top: 8px; }
.head { gap: 0 0.8em; }
.headword { font-weight: 600; font-size: calc(22px * var(--scale)); letter-spacing: 0.02em; }
.headword rt { display: revert; color: var(--text); letter-spacing: 0.1em; }
.reading { display: none; }
.reasons, .pitch, .tag, .dictionary-name, .lookups, .romaji { font-size: calc(10.5px * var(--scale)); letter-spacing: 0.08em; color: var(--dim); }
.tag, .dictionary-name { text-transform: uppercase; }
.tags { gap: 0 0.9em; }
.tag { background: none; border: none; padding: 0; }
.tag.frequency .tag-value { color: var(--text); }
.tag.name { border: none; padding: 0; color: var(--accent); }
.tag.role { color: var(--accent); }
.dictionary-name { margin-top: 6px; }
.sense .tag[data-category="part-of-speech"] { color: var(--accent); }
.glosses .gloss + .gloss::before { content: " / "; color: var(--dim); }
.entry.unknown .headword { background: none; box-shadow: none; padding: 0; text-decoration: underline; text-decoration-color: var(--accent); text-decoration-thickness: 1.5px; text-underline-offset: 6px; }
.name-card .portrait { border: 1px solid rgba(255, 255, 255, 0.35); border-radius: calc(8px * var(--scale)); }
.alias { background: none; border: none; padding: 0; font-size: calc(12px * var(--scale)); }
.alias + .alias::before { content: "/ "; color: var(--dim); }
.also { gap: 0 0.8em; }
.card { border-radius: 999px; border-color: rgba(255, 255, 255, 0.4); text-shadow: none; }
)popup"},
    {"kon", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Kon (紺, deep indigo): cream text on deep indigo, small tracked uppercase labels in pale blue,
   cream hairlines, a white Gothic headword with 64% furigana above it, a white top border, a
   tinted highlight for unknown words, 24px card buttons, 10px frequency tags (first four shown),
   and 10px rounded popup corners. Every colour is exposed as a CSS custom property. */
:root {
  --font: "Noto Sans JP", "Yu Gothic UI", "Hiragino Sans", "Meiryo", sans-serif;
  --ground: #101a3a; --raised: #18244d; --text: #ece5d3; --dim: #b0b8d4; --accent: #ffffff;
  --rule: rgba(236, 229, 211, 0.22); --headword: #ffffff; --top: #ffffff;
  --edge: var(--rule); --radius: 10px;
  --box: transparent; --box-pressed: var(--raised); --sign: var(--text); --book: var(--dim);
}
.popup {
  border: 1px solid var(--rule); border-top: 3px solid var(--top);
  padding: calc(11px * var(--scale)) calc(16px * var(--scale)) calc(10px * var(--scale));
  font-size: calc(13.5px * var(--scale)); line-height: 1.5; font-feature-settings: "tnum" 1, "palt" 1;
}
.entry { padding: 0 0 calc(10px * var(--scale)); }
.entry + .entry { border-top: 1px solid var(--rule); padding-top: calc(10px * var(--scale)); }
.head { gap: 0 0.9em; align-items: baseline; }
.headword { font-size: calc(25px * var(--scale)); font-weight: 600; letter-spacing: 0.02em; line-height: 1.3; color: var(--headword);
  font-family: "Noto Sans JP", "Yu Gothic UI", "Hiragino Sans", "Meiryo", sans-serif; }
.headword rt { display: revert; font-size: 0.64em; color: var(--text); letter-spacing: 0.1em; }
.reading { display: none; }
.reasons, .pitch, .lookups, .tag, .dictionary-name, .romaji, .more {
  font-size: calc(10px * var(--scale)); letter-spacing: 0.12em; text-transform: uppercase; color: var(--dim);
}
.lookups { margin: calc(5px * var(--scale)) 0 0; text-transform: none; letter-spacing: 0.04em; }
.tags { gap: calc(4px * var(--scale)) 0.6em; }
.tag { background: none; border: 1px solid var(--rule); border-radius: 2px; padding: 0 5px; }
.tag.frequency { background: var(--raised); border-color: transparent; font-size: calc(10px * var(--scale)); letter-spacing: 0.08em; }
.tag.frequency .tag-value { color: var(--text); letter-spacing: 0.04em; }
.tag.name { color: var(--accent); border-color: var(--accent); }
.tag.role { color: var(--text); }
.dictionary-name { margin-top: calc(5px * var(--scale)); }
.dictionary-name::after { background: var(--rule); opacity: 1; }
.popup.tabbed { padding-top: calc(5px * var(--scale)); }
.head { margin-top: calc(2px * var(--scale)); }
.senses { margin-top: calc(3px * var(--scale)); }
.sense { padding-left: 1.6em; margin: 1px 0; }
.sense > .number { display: inline-block; width: 1.6em; margin: 0 0 0 -1.6em; color: var(--dim); font-size: 0.9em; }
.sense .tag { margin-right: 0.35em; }
.sense-tags .tag { font-size: calc(8.5px * var(--scale)); letter-spacing: 0.08em; padding: 0 3px; border-color: transparent;
  background: color-mix(in srgb, var(--text) 9%, transparent); border-radius: 2px; }
.forms .tag { font-size: calc(8.5px * var(--scale)); letter-spacing: 0.08em; padding: 0 3px; }
.glosses .gloss + .gloss::before { content: " · "; color: var(--dim); }
.notes { color: var(--dim); font-size: 0.9em; }
.forms { margin-top: calc(4px * var(--scale)); }
.entry.unknown .headword { box-shadow: none; padding: 0 3px; border-radius: 4px; color: var(--headword);
  background: color-mix(in srgb, var(--accent) 22%, transparent); }
.popup.no-mark .entry.unknown .headword { background: none; padding: 0; }
.name-card { gap: calc(14px * var(--scale)); margin: calc(6px * var(--scale)) 0 calc(4px * var(--scale)); }
.name-card .portrait { width: calc(60px * var(--scale)); border-radius: 2px; border: 1px solid var(--rule); }
.popup[data-portrait="large"] .name-card .portrait { width: calc(92px * var(--scale)); }
.who-name { font-size: calc(19px * var(--scale)); font-weight: 600; letter-spacing: 0.04em; }
.who-line { gap: 0 1em; }
.alias { background: var(--raised); border: none; border-radius: 2px; font-size: calc(12px * var(--scale)); }
.about { color: var(--text); opacity: 0.85; margin-top: calc(6px * var(--scale)); max-width: 46em; }
.card-buttons { margin-top: calc(6px * var(--scale)); }
.card { border: 1px solid var(--rule); border-radius: 2px; width: calc(24px * var(--scale)); height: calc(24px * var(--scale)); }
.card:hover { border-color: var(--text); }
.card svg { width: 64%; height: 64%; }
.card .with-audio { width: 36%; height: 36%; top: 4%; right: 4%; }
.link { color: var(--text); text-decoration: none; border-bottom: 1px solid var(--accent); }
.more { margin-top: 2px; display: inline-block; }
.tab.on { box-shadow: inset 0 -2px 0 var(--accent); }
.kanji .glyph { color: var(--headword); font-size: calc(58px * var(--scale)); }
.sc [data-sc-content="formation"], .sc [data-sc-content="structure"], .sc [data-sc-class="formation"] { border-color: var(--rule); border-radius: 2px; }
.sc [data-sc-content="example-sentence"], .sc [data-sc-content="examples"], .sc [data-sc-content="example"] { border-left-color: var(--rule); }
@supports not (color: color-mix(in srgb, red 50%, blue)) {
  .entry.unknown .headword { background: rgba(255, 255, 255, 0.22); }
}
)popup"},
    {"kumihan", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Kumihan (組版, typesetting): type and rules, nothing else. One ink on one ground, a single
   accent used once (the word not yet known), labels in small tracked capitals, figures that
   line up, hairlines where a box would be. Every colour is a variable: set --ground, --text,
   --dim, --accent and --rule in your own CSS and the whole look follows. */
:root {
  --font: "Noto Sans JP", "Yu Gothic UI", "Hiragino Sans", "Meiryo", sans-serif;
  --ground: #101012; --text: #ecebe6; --dim: #8d8c86; --accent: #e8502a; --rule: rgba(236, 235, 230, 0.16);
  --edge: var(--rule); --radius: 0px;
  --box: transparent; --box-pressed: color-mix(in srgb, var(--text) 14%, transparent); --sign: var(--text); --book: var(--dim);
  --label: 0.62em;
}
.popup {
  border: 1px solid var(--rule); border-top: 2px solid var(--text);
  padding: calc(12px * var(--scale)) calc(16px * var(--scale)) calc(10px * var(--scale));
  font-size: calc(13.5px * var(--scale)); line-height: 1.5; font-feature-settings: "tnum" 1, "palt" 1;
}
.entry { padding: 0 0 calc(10px * var(--scale)); }
.entry + .entry { border-top: 1px solid var(--rule); padding-top: calc(10px * var(--scale)); }
.head { gap: 0 0.9em; align-items: baseline; }
.headword { font-size: calc(26px * var(--scale)); font-weight: 500; letter-spacing: 0.02em; line-height: 1.7; }
.headword rt { display: revert; font-size: 0.4em; color: var(--text); letter-spacing: 0.12em; }
.reading { display: none; }
.reasons, .pitch, .lookups, .tag, .dictionary-name, .romaji, .more {
  font-size: calc(10px * var(--scale)); letter-spacing: 0.1em; text-transform: uppercase; color: var(--dim);
}
.reasons { color: var(--dim); }
.pitch { color: var(--dim); }
.lookups { margin: calc(-2px * var(--scale)) 0 calc(4px * var(--scale)); text-transform: none; letter-spacing: 0.04em; }
.tags { gap: 0 1em; }
.tag { background: none; border: none; padding: 0; }
.tag.frequency .tag-value { color: var(--text); letter-spacing: 0.04em; }
.tag.name { border: none; padding: 0; color: var(--text); border-bottom: 1px solid var(--text); border-radius: 0; }
.tag.role { color: var(--text); }
.dictionary-name { margin-top: calc(8px * var(--scale)); padding-bottom: 2px; border-bottom: 1px solid var(--rule); }
.dictionary-name::after { display: none; }
.senses { margin-top: calc(3px * var(--scale)); }
.sense { padding-left: 1.6em; margin: 1px 0; }
.sense > .number { display: inline-block; width: 1.6em; margin: 0 0 0 -1.6em; color: var(--dim); font-size: 1em; text-align: left; }
.sense .tag { margin-right: 0.7em; }
.glosses .gloss + .gloss::before { content: " / "; color: var(--dim); }
.notes { color: var(--dim); font-size: 0.9em; }
.forms { margin-top: calc(4px * var(--scale)); }
.entry.unknown .headword { background: none; box-shadow: none; padding: 0; border-radius: 0; color: var(--accent); }
.name-card { gap: calc(14px * var(--scale)); margin: calc(6px * var(--scale)) 0 calc(4px * var(--scale)); }
.name-card .portrait { width: calc(60px * var(--scale)); border-radius: 0; border: none; filter: grayscale(1) contrast(1.05); }
.popup[data-portrait="large"] .name-card .portrait { width: calc(92px * var(--scale)); }
.who-name { font-size: calc(19px * var(--scale)); font-weight: 500; letter-spacing: 0.04em; }
.who-name rt { letter-spacing: 0.12em; }
.who-line { gap: 0 1em; }
.also { gap: 0 0.9em; margin-top: calc(2px * var(--scale)); }
.alias { background: none; border: none; padding: 0; border-radius: 0; font-size: calc(12px * var(--scale)); }
.alias + .alias::before { content: "/ "; color: var(--dim); }
.about { color: var(--text); opacity: 0.82; margin-top: calc(6px * var(--scale)); max-width: 46em; }
.card-buttons { margin-top: calc(6px * var(--scale)); }
.card { border: 1px solid var(--rule); border-radius: 0; width: calc(26px * var(--scale)); height: calc(26px * var(--scale)); }
.card svg { width: 46%; height: 46%; }
.link { color: var(--text); text-decoration: none; border-bottom: 1px solid var(--rule); }
.more { margin-top: 2px; display: inline-block; }
)popup"},
    {"kuro", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Kuro: a black sheet, each dictionary a block of its own under a thin rule (after JL): Meiryo,
   the reading beside the word in its own colour, frequencies as plain numbers, most at home at
   85 % solid. */
:root {
  --font: "Meiryo", "Yu Gothic UI", "Noto Sans JP", sans-serif;
  --ground: rgba(0, 0, 0, 0.85); --text: #ffffff; --dim: #a9a9a9; --accent: #7bc8ff; --edge: #5a5a5a; --radius: 0px;
  --box: #000; --box-pressed: #2b2b2b; --sign: #ffffff; --book: #ffd75e;
}
.popup { border: 1px solid #5a5a5a; padding: calc(6px * var(--scale)) calc(9px * var(--scale)); }
.entry + .entry { border-top: 2px solid #3d3d3d; }
.headword { font-size: calc(21px * var(--scale)); font-weight: 400; color: #7bc8ff; }
.reading { color: #ffd75e; font-size: calc(15px * var(--scale)); }
.pitch-accent.over { color: #ffd75e; font-size: calc(15px * var(--scale)); }
.reasons { color: #c9a0ff; }
.pitch { color: #9be29b; }
.tag { color: #a9a9a9; }
.tag.frequency .tag-name { color: #ff9ecb; }
.tag.frequency .tag-value { color: #ff9ecb; }
.tag.name { border-radius: 0; }
.lookups { color: #7f7f7f; }
.dictionary-name { color: #e8c98b; border-top: 1px solid #3d3d3d; margin-top: 4px; padding-top: 3px; font-size: calc(11px * var(--scale)); }
.dictionary-name:first-of-type { border-top: none; }
.senses { font-size: calc(14px * var(--scale)); }
.sense .tag[data-category="part-of-speech"] { color: #9be29b; }
.sense .tag[data-category="part-of-speech"]::before { content: "("; }
.sense .tag[data-category="part-of-speech"]::after { content: ")"; }
.number { color: #fff; }
.number::after { content: "."; }
.glosses .gloss + .gloss::before { content: "; "; color: #a9a9a9; }
.entry.unknown .headword { background: none; box-shadow: none; padding: 0; border-bottom: 1px dashed #7bc8ff; border-radius: 0; }
.who-name { color: #fff; font-weight: 400; }
.name-card .portrait { border-radius: 0; border-color: #5a5a5a; }
.alias { border-radius: 0; background: none; border-color: #3d3d3d; color: #ffd75e; }
.card { border-radius: 0; border-color: #5a5a5a; }
)popup"},
    {"ookii", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Ookii (大きい): for reading from the sofa. Large type on a generous scale, one sense to a
   line with room between them, the reading always over the word; no chips or circles, only
   size, weight and one accent. --ground, --text, --dim, --accent and --rule are the palette. */
:root {
  --font: "Noto Sans JP", "Hiragino Sans", "Yu Gothic UI", "Meiryo", sans-serif;
  --ground: rgba(22, 24, 30, 0.97); --text: #f4f3ee; --dim: #9c9fa8; --accent: #f2c14e; --rule: rgba(244, 243, 238, 0.14);
  --edge: var(--rule); --radius: 10px;
  --box: transparent; --box-pressed: rgba(244, 243, 238, 0.16); --sign: var(--text); --book: var(--accent);
  --device-text: 17px; --device-headword: 30px; --device-small: 12px; --device-name: 22px; --device-about: 15px;
}
.popup { border: 1px solid var(--rule); padding: calc(16px * var(--scale)) calc(20px * var(--scale)); font-size: calc(17px * var(--scale)); line-height: 1.55; box-shadow: 0 10px 34px rgba(0, 0, 0, 0.5); font-feature-settings: "tnum" 1, "palt" 1; }
.entry { padding: 2px 0 10px; }
.entry + .entry { border-top: 1px solid var(--rule); padding-top: 12px; }
.head { gap: 0 1em; }
.headword { font-size: calc(36px * var(--scale)); font-weight: 700; letter-spacing: 0.02em; line-height: 1.6; }
.headword rt { display: revert; font-size: 0.38em; color: var(--text); font-weight: 400; letter-spacing: 0.12em; }
.reading { display: none; }
.reasons, .pitch, .lookups, .tag, .notes, .dictionary-name, .romaji, .more { font-size: calc(12px * var(--scale)); letter-spacing: 0.08em; color: var(--dim); }
.tag, .dictionary-name { text-transform: uppercase; }
.tags { gap: 0 1em; }
.tag { background: none; border: none; padding: 0; }
.tag.frequency .tag-value { color: var(--text); }
.tag.name, .tag.role { border: none; padding: 0; color: var(--accent); }
.sense { padding-left: 1.4em; margin: 6px 0; }
.sense > .number { display: inline-block; width: 1.4em; margin: 0 0 0 -1.4em; font-size: 1em; color: var(--accent); font-weight: 700; }
.glosses .gloss + .gloss::before { content: " / "; color: var(--dim); }
.dictionary-name { margin-top: 10px; padding-bottom: 3px; border-bottom: 1px solid var(--rule); }
.dictionary-name::after { display: none; }
.entry.unknown .headword { background: none; box-shadow: inset 0 -0.12em 0 var(--accent); padding: 0; border-radius: 0; }
.name-card { gap: calc(16px * var(--scale)); }
.name-card .portrait { width: calc(80px * var(--scale)); border-radius: calc(6px * var(--scale)); border: 1px solid var(--rule); }
.popup[data-portrait="large"] .name-card .portrait { width: calc(116px * var(--scale)); }
.who-name { font-size: calc(26px * var(--scale)); font-weight: 700; }
.alias { background: none; border: none; padding: 0; font-size: calc(14px * var(--scale)); }
.alias + .alias::before { content: "/ "; color: var(--dim); }
.also { gap: 0 0.8em; }
.about { font-size: calc(15px * var(--scale)); line-height: 1.6; margin-top: 8px; }
.card { width: calc(36px * var(--scale)); height: calc(36px * var(--scale)); border-radius: var(--radius); border: 1px solid var(--rule); }
)popup"},
    {"paper-dark", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Paper dark: Paper's quiet serif on dark brown, cream ink. */
:root { --font: "Noto Serif JP", "Yu Mincho", serif; --dim: #b8a88a; --accent: #d9a55a; --ground: #2b2119; --radius: 4px; --text: #efe4cf; }
.popup { border: 1px solid #5a4632; color: #efe4cf; box-shadow: 0 4px 18px rgba(0, 0, 0, 0.6); }
.entry + .entry { border-top-color: #4a3a2a; }
.tag { font-family: "Noto Sans JP", sans-serif; color: #e3cfa6; background: #3e3023; border-radius: 3px; padding: 0 5px; }
.tag.frequency { background: #2f3a26; color: #bcd6a8; }
.entry.unknown .headword { background: rgba(217, 165, 90, 0.28); box-shadow: none; }
.card, .card.book { background: #3e3023; border-color: #8a7050; color: #efd9ae; }
.card:active, .card.pressed { background: #57432f; }
)popup"},
    {"paper", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Paper: light, quiet, a serif. */
:root { --font: "Noto Serif JP", "Yu Mincho", serif; --dim: #655a48; --accent: #8a5a16; --ground: #fbf8f1; --radius: 4px; --text: #2a2620; }
.popup { border: 1px solid #d9d0bd; color: #2a2620; box-shadow: 0 4px 18px rgba(0, 0, 0, 0.5); }
.entry + .entry { border-top-color: #e2d9c6; }
.tag { font-family: "Noto Sans JP", sans-serif; color: #6b5a3a; background: #efe6d2; border-radius: 3px; padding: 0 5px; }
.tag.frequency { background: #e3eedc; color: #3e6a35; }
.entry.unknown .headword { background: #fff1b8; box-shadow: none; }
.card, .card.book { background: #efe6d2; border-color: #a8956c; color: #5a4524; }
.card:active, .card.pressed { background: #e2d4b3; }
)popup"},
    {"shoin", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Shoin (書院): a page from a well-set dictionary. Ivory paper inside one ruled frame, a mincho
   headword with its reading over it, senses numbered in the margin in vermilion, the
   dictionary named in small tracked capitals over a hairline. --ground, --text, --dim,
   --accent (the vermilion) and --rule are the palette. */
:root {
  --font: "Noto Serif JP", "Yu Mincho", "Hiragino Mincho ProN", serif;
  --ground: #f5efe1; --text: #26211a; --dim: #776a53; --accent: #a8321f; --rule: #c9bb99; --edge: var(--rule); --radius: 0px;
  --box: transparent; --box-pressed: #e6dcc3; --sign: var(--accent); --book: var(--text);
  --sans: "Noto Sans JP", "Yu Gothic UI", sans-serif;
}
.popup {
  border: 1px solid var(--text); outline: 1px solid var(--rule); outline-offset: -5px;
  padding: calc(14px * var(--scale)) calc(17px * var(--scale)) calc(12px * var(--scale));
  box-shadow: 0 6px 20px rgba(0, 0, 0, 0.45); font-feature-settings: "palt" 1;
}
.entry + .entry { border-top: 1px solid var(--rule); margin-top: 6px; padding-top: 8px; }
.head { gap: 0 0.9em; }
.headword { font-size: calc(26px * var(--scale)); font-weight: 600; letter-spacing: 0.05em; }
.headword rt { display: revert; color: var(--text); letter-spacing: 0.14em; font-size: 0.4em; }
.reading { display: none; }
.reasons { color: var(--dim); font-style: italic; }
.pitch { color: var(--dim); }
.tag, .dictionary-name, .lookups, .romaji, .more { font-family: var(--sans); font-size: calc(10px * var(--scale)); letter-spacing: 0.1em; color: var(--dim); }
.tag, .dictionary-name { text-transform: uppercase; }
.tags { gap: 0 0.9em; }
.tag { border: none; background: none; padding: 0; }
.tag.frequency .tag-value { color: var(--text); font-weight: 700; }
.tag.name { color: var(--accent); border: none; padding: 0; }
.tag.role { color: var(--accent); }
.dictionary-name { margin: 8px 0 3px; padding-bottom: 2px; border-bottom: 1px solid var(--rule); }
.dictionary-name::after { display: none; }
.sense { padding-left: 1.5em; margin: 2px 0; font-size: calc(14px * var(--scale)); line-height: 1.55; }
.sense > .number { display: inline-block; width: 1.5em; margin: 0 0 0 -1.5em; color: var(--accent); font-size: 1em; font-feature-settings: "tnum" 1; }
.glosses .gloss + .gloss::before { content: " ・ "; color: var(--dim); }
.notes { font-style: italic; color: var(--dim); }
.entry.unknown .headword { background: none; box-shadow: none; padding: 0; text-decoration: underline; text-decoration-color: var(--accent); text-decoration-thickness: 1px; text-underline-offset: 7px; }
.name-card .portrait { border: 1px solid var(--text); border-radius: 0; }
.who-name { font-size: calc(20px * var(--scale)); letter-spacing: 0.05em; }
.alias { border: none; background: none; padding: 0; border-radius: 0; font-size: calc(12.5px * var(--scale)); }
.alias + .alias::before { content: "・"; color: var(--rule); }
.also { gap: 0 0.2em; }
.about { font-size: calc(12.5px * var(--scale)); line-height: 1.65; }
.card { border-radius: 0; border-color: var(--text); }
.link { color: var(--text); }
)popup"},
    {"solarized-dark", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Solarized Dark (Ethan Schoonover's palette): base03 ground, base02 panels, base1 text, the
   yellow as the accent; labels as coloured text, no boxes; the palette's names are in the rules below, the main ones variables. */
:root {
  --font: "Noto Sans JP", "Yu Gothic UI", "Meiryo", sans-serif;
  --ground: #002b36; --text: #93a1a1; --dim: #839496; --accent: #b58900; --edge: #586e75; --radius: 8px;
  --box: #073642; --box-pressed: #0a4a5a; --sign: #b58900; --book: #2aa198;
}
.popup { border: 1px solid #586e75; padding: calc(9px * var(--scale)) calc(12px * var(--scale)); box-shadow: 0 6px 22px rgba(0, 0, 0, 0.45); }
.entry + .entry { border-top-color: #073642; }
.headword { color: #eee8d5; font-weight: 700; font-size: calc(20px * var(--scale)); }
.headword rt { display: revert; color: var(--text); }
.reading { display: none; }
.reasons { color: #cb4b16; }
.pitch { color: #6c71c4; }
.tag { background: none; padding: 0; color: #93a1a1; letter-spacing: 0.04em; }
.tags { gap: 0 0.9em; }
.tag.frequency .tag-name { color: #2aa198; }
.tag.frequency .tag-value { color: #eee8d5; }
.tag.name { background: none; color: var(--accent); border: none; padding: 0; font-weight: 700; }
.tag.role { background: none; border: none; color: var(--accent); }
.sense .tag[data-category="part-of-speech"] { color: #268bd2; }
.number { color: #586e75; }
.glosses { color: #93a1a1; }
.glosses .gloss + .gloss::before { color: #586e75; }
.dictionary-name { color: #2aa198; letter-spacing: 0.06em; text-transform: uppercase; font-size: calc(9.5px * var(--scale)); margin-top: 3px; }
.entry.unknown .headword { background: none; box-shadow: inset 0 -2px 0 #b58900; border-radius: 0; padding: 0; }
.who-name { color: #eee8d5; }
.alias { background: none; border: none; padding: 0; }
.alias + .alias::before { content: "/ "; color: var(--dim); }
.also { gap: 0 0.7em; }
.name-card .portrait { border-color: #586e75; }
.card { border-color: #586e75; border-radius: 6px; }
.link { color: #268bd2; }
)popup"},
    {"solarized-light", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Solarized Light: the same palette turned over, base3 ground, its text
   and accents darkened until they can be read on it (4.5 to 1). */
:root {
  --font: "Noto Sans JP", "Yu Gothic UI", "Meiryo", sans-serif;
  --ground: #fdf6e3; --text: #4d6067; --dim: #5e737a; --accent: #8b6900; --edge: #d3cbb7; --radius: 8px;
  --box: #eee8d5; --box-pressed: #e0d9c2; --sign: #b58900; --book: #2aa198;
}
.popup { border: 1px solid #d3cbb7; padding: calc(9px * var(--scale)) calc(12px * var(--scale)); box-shadow: 0 6px 22px rgba(0, 0, 0, 0.35); }
.entry + .entry { border-top-color: #eee8d5; }
.headword { color: #073642; font-weight: 700; font-size: calc(20px * var(--scale)); }
.headword rt { display: revert; color: var(--text); }
.reading { display: none; }
.reasons { color: #c14715; }
.pitch { color: #6368b4; }
.tag { background: none; padding: 0; color: #4d6067; letter-spacing: 0.04em; }
.tags { gap: 0 0.9em; }
.tag.frequency .tag-name { color: #207c75; }
.tag.frequency .tag-value { color: #073642; }
.tag.name { background: none; color: var(--accent); border: none; padding: 0; font-weight: 700; }
.tag.role { background: none; border: none; color: var(--accent); }
.sense .tag[data-category="part-of-speech"] { color: #2073ae; }
.dictionary-name { color: #207c75; letter-spacing: 0.06em; text-transform: uppercase; font-size: calc(9.5px * var(--scale)); margin-top: 3px; }
.entry.unknown .headword { background: none; box-shadow: inset 0 -2px 0 #b58900; border-radius: 0; padding: 0; }
.who-name { color: #073642; }
.alias { background: none; border: none; padding: 0; }
.alias + .alias::before { content: "/ "; color: var(--dim); }
.also { gap: 0 0.7em; }
.card { border-color: #93a1a1; border-radius: 6px; }
.link { color: #2073ae; }
)popup"},
    {"yomitan-dark", R"popup(/* SPDX-FileCopyrightText: Readers contributors
   SPDX-License-Identifier: GPL-2.0-or-later
   Yomitan dark: black, serif glosses, glowing tag boxes,
   furigana over the headword, a blue triangle beside it. */
:root { --font: "Noto Serif JP", "Yu Mincho", serif; --dim: #c8c8d8; --ground: #0b0b0b; --radius: 8px; --text: #f2f2f2; --accent: #6aa0ff; }
.popup { border: 1px solid #555; padding: 10px 14px 10px 18px; color: #f2f2f2; }
.entry::before { content: ""; position: absolute; left: -15px; top: calc(20px * var(--scale)); border: 7px solid transparent; border-left: 8px solid #3b8cf0; }
.headword { font-weight: 400; font-size: calc(26px * var(--scale)); }
.headword rt { display: revert; }
.reading { display: none; }
.tags { gap: 6px; }
.tag {
  font-family: "Noto Sans JP", sans-serif; font-weight: 700; font-size: calc(12.5px * var(--scale));
  background: #000; color: #e6e6ff; border: 1px solid #c9c9ee; border-radius: 5px; padding: 1px 6px;
  box-shadow: 0 0 6px rgba(200, 200, 255, 0.7);
}
/* The frequency as one small box: its source and number on a line, no bigger than a tag. */
.tag.frequency { font-size: calc(10.5px * var(--scale)); padding: 0 5px; }
.tag.frequency .tag-name { color: #bfe6c8; }
.tag.frequency .tag-value { font-weight: 400; color: #fff; }
.glosses, .forms .form { font-size: calc(16px * var(--scale)); }
.number { display: none; }
.entry.unknown .headword { background: linear-gradient(transparent 62%, rgba(59, 140, 240, 0.35) 62%); box-shadow: none; }
.card { background: transparent; border: none; color: #5cbf5c; }
.card.book { color: #6aa0ff; }
)popup"},
};
