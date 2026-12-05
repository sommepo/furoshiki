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
   * The card with the line's audio: the same plus as the plain card's, and a small speaker in the
   * button's upper corner (a speaker alone read as "play the audio"; the maintainer, 2026-11-20:
   * both buttons one size, the plus most of the button, the speaker smaller).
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
   * The controller's button for each card button (PopupKeys on Android): north for the card
   * without audio, west for the one with it, so that the left plus is the left button (the
   * maintainer, 2026-11-27); east opens "more". An app names them as its controller prints them
   * (model.keys: Furoshiki on a computer says Y and X, the Steam Controller's letters); the tab
   * row's L and R likewise (keys.left, keys.right).
   */
  const KEYS = { add: "△", addAudio: "□", more: "○", say: "L3" };
  function keyOf(kind) {
    const own = model.keys || {};
    // An app that names "say" as "" has no button for it (both stick clicks are taken).
    if (kind === "say" && typeof own.say === "string") return own.say;
    return own[kind] || KEYS[kind] || "";
  }

  /** The card button last pressed (by a finger, the pointer or the controller). */
  let pressed = { index: -1, kind: "" };

  /** Plays an animation class on a node once, from its start even when it was just played. */
  function play(node, name) {
    if (!node) return;
    if (node.classList.contains(name)) {
      node.classList.remove(name);
      void node.offsetWidth;
    }
    node.classList.add(name);
    node.addEventListener("animationend", () => node.classList.remove(name), { once: true });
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
      else post({ type: "add", index: index, audio: kind === "addAudio" });
    });
    return node;
  }

  /**
   * The buttons an entry offers in its state: the card without the line's audio and the card
   * with it (the controller's △ and ○), the book, or all three.
   */
  /**
   * Where an entry's card buttons go: with a top corner (the default since 2026-11-24, the
   * maintainer: "visible without scrolling"), in its headline, which stays pinned at the top
   * while a long entry of many dictionaries scrolls (left: just after the word; right: at the
   * edge); with a bottom corner, after the entry as before.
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
   * Whether an entry is shown at all: a character of a kanji dictionary found by its reading
   * (其, 夫 and a dozen more for それを) is not, unless it is in the text that was looked up
   * (the maintainer, 2026-11-28: "showing 14 kanji on this 3 hiragana lookup"). The characters of
   * the word itself come from the kanji banks (entry.kanji), which are always shown.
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
    // The Kanji tab says its kanji dictionaries, then its characters: "10 (1)" for one character
    // in ten dictionaries, "1 (2)" for two characters in one (the maintainer, 2026-11-28; it said
    // its entries, one a character a dictionary, which read as ten kanji for one).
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
   * entry's first collapsed dictionary, as before.
   */
  let dictCursor = null;
  function dictionaryLines(section) {
    return section ? Array.from(section.querySelectorAll(".dictionary-name[data-fold]")).filter((line) => line.offsetParent !== null) : [];
  }
  function cursorLine(section) {
    if (!dictCursor || !section || Number(section.dataset.index) !== dictCursor.index) return null;
    // Only while it is drawn: a popup drawn again (another word, a card made) starts without one.
    return dictionaryLines(section).find((line) => line.dataset.fold === dictCursor.fold && line.classList.contains("pad-at")) || null;
  }
  /** The cursor drawn on [line] of [section] (none: taken off), with east's mark, and in view. */
  function markLine(section, line) {
    activeRoot().querySelectorAll(".dictionary-name.pad-at").forEach((one) => one.classList.remove("pad-at"));
    if (!section || !line) return;
    line.classList.add("pad-at");
    if (keyOf("more")) {
      section.querySelectorAll(".dictionary-name > .key-mark").forEach((mark) => mark.remove());
      line.appendChild(keyMark(keyOf("more")));
    }
    const box = line.getBoundingClientRect(), view = popup.getBoundingClientRect();
    const row = popup.querySelector(".tabs");
    const top = view.top + (row && getComputedStyle(row).position === "sticky" ? row.offsetHeight : 0) + pinned(section) + 6;
    if (box.top < top) glide(Math.max(0, popup.scrollTop - (top - box.top)));
    else if (box.bottom > view.bottom - 6) glide(popup.scrollTop + Math.min(box.bottom - view.bottom + 6 + box.height * 2, box.top - top));
  }
  /** Left (-1) or right (1) to the dictionary before or after of the chosen entry; false at an end. */
  function stepDictionary(step) {
    const section = activeRoot().querySelector('.entry[data-index="' + chosen + '"]') || shownEntries()[0];
    const lines = dictionaryLines(section);
    if (lines.length < 2) return false;
    const now = cursorLine(section);
    const at = now ? lines.indexOf(now) + (step < 0 ? -1 : 1) : (step < 0 ? lines.length - 1 : 0);
    if (at < 0 || at >= lines.length) return false;
    const index = Number(section.dataset.index);
    if (chosen !== index && model.choose) chooseEntry(index, false);
    dictCursor = { index: index, fold: lines[at].dataset.fold };
    markLine(section, lines[at]);
    post({ type: "feedback", kind: "step" });
    reportSoon();
    return true;
  }

  /** Marks entry [index] as the chosen one and brings it into view ([scroll]). */
  function chooseEntry(index, scroll, step) {
    if (index !== chosen && dictCursor) {
      dictCursor = null;
      markLine(null, null);
    }
    chosen = index;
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
  const still = window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  function glide(to, done) {
    cancelAnimationFrame(gliding);
    const from = popup.scrollTop;
    if (still || Math.abs(to - from) < 2) { popup.scrollTop = to; if (done) done(); return; }
    const began = performance.now(), time = 110;
    const frame = (now) => {
      const part = Math.min(1, (now - began) / time);
      popup.scrollTop = from + (to - from) * (1 - Math.pow(1 - part, 3));
      if (part < 1) gliding = requestAnimationFrame(frame);
      else { if (done) done(); reportSoon(); }
    };
    gliding = requestAnimationFrame(frame);
  }
  /** A controller is the input (Reader.setPad, model.pad). */
  let pad = false;

  // ---- The marks that move: the tab's ink and the kanji rail's folder tab ----
  // As Furochibi's rail (the maintainer, 2026-11-27: tabs "B", the kanji rail "B"): a mark goes
  // from one place to the next on springs, the edge in front quickly and the other slowly, so it
  // stretches and then gathers. Springs as Compose's (damping ratio, stiffness), stepped once a
  // frame only while one moves; what they move is written as a transform or as the left and
  // width of an absolutely placed mark, so nothing else on the page is laid out again.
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
    if (!marking) { markLast = 0; marking = requestAnimationFrame(markFrame); }
  }
  function stepSpring(s, dt) {
    // In steps of at most 4 ms however long the frame was, so that a mark gets there in the
    // same time on a page drawn slowly (the Steam Deck's software-drawn popup, 2026-11-30: "the
    // animation when hitting L and R on popup extremely sluggish") as on a fast one.
    const steps = Math.max(2, Math.ceil(dt / 0.004));
    for (let i = 0; i < steps; i++) {
      s.v += (-s.k * (s.x - s.to) - 2 * s.z * Math.sqrt(s.k) * s.v) * dt / steps;
      s.x += s.v * dt / steps;
    }
    if (Math.abs(s.x - s.to) < 0.05 && Math.abs(s.v) < 0.5) { s.x = s.to; s.v = 0; return false; }
    return true;
  }
  function markFrame(time) {
    // The time that really passed (up to a fifth of a second, after a stall): a cap of one
    // frame at 30 a second made the marks crawl wherever frames came slower than that.
    const dt = markLast ? Math.min(0.2, (time - markLast) / 1000) : 0.016;
    markLast = time;
    let moving = false;
    for (const edges of [marks.tab, marks.kanji, marks.entry]) for (const s of edges) if (!isNaN(s.x) && stepSpring(s, dt)) moving = true;
    paintMarks();
    if (moving) {
      marking = requestAnimationFrame(markFrame);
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
   * The entry the d-pad is on lies on a raised panel (the maintainer, 2026-11-27: entries "B and C
   * at the same time", "no edge line"): the panel slides and stretches to the next entry as the
   * marks do, and the others step back. Its target box is set once per aim, and each frame animates
   * transform only (GPU-composited; cleared when settled so corners stay crisp).
   * Since 2026-11-28 (0ac1e7fb48) base.css hides the panel: while it is not displayed nothing is
   * measured, written or set moving, so a step of the d-pad starts no springs for it.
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
   * An entry made longer or shorter ("more" opened or closed, a part of it unfolded): it grows to
   * its new height on the same curve as the marks settle, the panel under it with it, and the host
   * eases the popup's height (the maintainer, 2026-11-27: "as smooth as moving through entries").
   * [change] makes the change; the entry's height is animated from what it was ([from], where the
   * change was made already).
   */
  function grow(section, change, from) {
    if (!section || still) { change(); reportSoon(); return; }
    if (isAndroid) {
      // On Android, skip the per-frame CSS height transition (which triggers full Blink relayout
      // every frame on WebView); the GPU-composited entry panel and host clip-eased height still
      // animate smoothly.
      change();
      easeUntil = performance.now() + 600;
      aimEntry(false);
      reportSoon();
      return;
    }
    const before = from === undefined ? section.offsetHeight : from;
    change();
    const after = section.offsetHeight;
    easeUntil = performance.now() + 600;
    if (Math.abs(after - before) < 2) { reportSoon(); return; }
    aimEntry(false); // the panel to where the entry will end
    section.style.transition = "none";
    section.style.height = before + "px";
    section.style.overflow = "hidden";
    void section.offsetHeight;
    section.style.transition = "height 0.34s cubic-bezier(0.2, 0.9, 0.25, 1)";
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
      section.style.transition = section.style.height = section.style.overflow = "";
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
    if (isAndroid) {
      easeUntil = performance.now() + 600;
      requestAnimationFrame(() => { aimEntry(false); reportSoon(); });
      return;
    }
    const before = section.offsetHeight;
    // Before the next frame is painted, by when the link's handler (which stops the click there) has run.
    requestAnimationFrame(() => {
      const after = section.offsetHeight;
      if (Math.abs(after - before) < 2) return;
      grow(section, () => {}, before); // the link's handler made the change already
    });
  }, true);

  // ---- The word said aloud (2026-12-05) ----
  // A speaker by the word asks the app for its recording ({type:"say", index}); the app answers
  // Reader.said(index, address) with a recording the page plays (a data: address), or with
  // nothing where no source has one. A recording heard once is kept for the next press.
  // look.audio: "button" (the default), "auto" (the first word is said as the popup opens) or "off".
  const voices = new Map();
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

  function say(index) {
    const entry = (model.entries || [])[index];
    if (!entry || !speaks(entry)) return;
    const key = voiceKey(entry);
    if (voices.has(key)) { playVoice(index, voices.get(key)); return; }
    voiceState(index, "working");
    post({ type: "say", index: index });
  }

  // ---- A word inside a meaning is looked up in the popup itself (2026-12-05) ----
  // A tap or click on Japanese text in a definition asks the app for that word ({type:"lookup"});
  // the app answers with a new model whose "trail" lists the words that led here, drawn as a row
  // of steps above the result. A step (or the arrow) goes back to it ({type:"back", to}).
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
    if (start < 0 || !JAPANESE.test(text[start])) return "";
    const block = node.parentNode.closest("li, p, td, th, dd, div, .gloss") || node.parentNode;
    range.setStart(node, start);
    range.setEnd(block, block.childNodes.length);
    // A reading over a word (rt) is not part of the sentence.
    const piece = range.cloneContents();
    piece.querySelectorAll("rt, rp, .key-mark, .more, .sense-more").forEach((one) => one.remove());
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
    if (design || (model.look || {}).inside === "off") return;
    const target = event.target;
    if (!target.closest) return;
    // With a controller in the hand a click on plain text does nothing, as before; a
    // dictionary's own link is still a link (the maintainer, 2026-12-05: "this doesnt work either").
    if (pad && !target.closest(".link")) return;
    if (!insideArea(target)) return;
    const selected = window.getSelection && String(window.getSelection());
    const link = target.closest(".link");
    let text = selected && JAPANESE.test(selected) ? selected.replace(/\s+/g, "").slice(0, INSIDE_LENGTH) : "";
    if (!text && link) text = (link.dataset.query || link.textContent || "").replace(/\s+/g, "").slice(0, INSIDE_LENGTH);
    if (!text || !JAPANESE.test(text)) text = textAt(event.clientX, event.clientY);
    if (!text) return;
    clearTimeout(hoverTimer);
    post({ type: "lookup", text: text, whole: !!link });
    post({ type: "feedback", kind: "step" });
  });

  // ---- And on hover, with a mouse (the maintainer, 2026-12-05: "yes add hover") ----
  // As the app's own hover setting says (model.hover: "always", "shift" or "off"; the desktop
  // hands it over, a touch screen has none). The pointer rests a moment on the word first, and
  // after a new result it must move before the next: the words under it change with the result,
  // and a pointer at rest would otherwise go on looking up whatever came under it.
  let lastPointer = null;
  document.addEventListener("pointermove", (event) => { lastPointer = { x: event.clientX, y: event.clientY }; }, { passive: true });
  const HOVER_REST_MS = 180;
  const HOVER_MOVE_PX = 6;
  let hoverTimer = 0;
  let hoverHeld = null; // Where the pointer was when a result came; null: free to look up
  let hoverLast = "";

  popup.addEventListener("pointermove", (event) => {
    clearTimeout(hoverTimer);
    if (event.pointerType !== "mouse" || design || pad || (model.look || {}).inside === "off") return;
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
      post({ type: "lookup", text: text, whole: false });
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
    const back = element("button", "trail-back", "‹");
    back.type = "button";
    back.setAttribute("aria-label", (model.labels && model.labels.back) || "Back");
    back.addEventListener("click", (event) => { event.stopPropagation(); post({ type: "back" }); });
    row.appendChild(back);
    if (keyOf("back")) row.appendChild(keyMark(keyOf("back")));
    model.trail.forEach((word, index) => {
      const step = element("span", "trail-step", word);
      step.addEventListener("click", (event) => { event.stopPropagation(); post({ type: "back", to: index }); });
      row.appendChild(step);
      row.appendChild(element("span", "trail-gap", "›"));
    });
    row.appendChild(element("span", "trail-here", model.here || ""));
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

  // ---- The box's height eased by the page (Reader.easeInPage) ----
  // Where the app's window cannot ease its own height smoothly (Qt WebEngine: every step a resize
  // of the page's view, slow even on the GPU; the Steam Deck, 2026-11-30), the page eases the box:
  // the window takes the taller of the two heights at once, the box goes from the old height to
  // the new one, and the page says "eased" so that a window that is to be shorter shrinks only then.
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
    if (!pageEase || still || !(from > 0)) return;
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

  /** Shows another kind's tab: [kind], or a step along the row (Reader.tab). Keeps built panes cached. */
  function choose(kind) {
    if (asking >= 0 || design || kind === tab || !tabs.some((one) => one.kind === kind)) return;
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
    easeComing = pageEase && !still && heightBefore > 0;
    report(true);
    easeComing = false;
    easeHeight(heightBefore);
    if (laterTimer) { clearTimeout(laterTimer); laterTimer = 0; } // the old tab's, if still waiting
    scheduleLater();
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

  function content(node, out, media) {
    if (node === null || node === undefined) return;
    if (typeof node === "string" || typeof node === "number") {
      out.appendChild(document.createTextNode(String(node)));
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
        made.style[key] = typeof value === "number" && /^(margin|padding|fontSize|borderWidth|borderRadius)/.test(key) ? value + "em" : text;
      });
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
      }
    }
    content(node.content, made, media);
    out.appendChild(made);
  }

  /**
   * A structured-content data key as Yomitan names its attribute (dataset["sc" + Key]): the first
   * letter as a capital, so "Contents" and "contents" are both data-sc-contents. 大辞泉's keys
   * begin with a capital; written data-sc--contents, its stylesheet's "1.5em" missed them and its
   * text came out at 0.7 of the size (2026-11-24). Keys in Japanese ("歴史") are kept as they
   * are, which its stylesheet names too (span[data-sc歴史]).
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
    function block() {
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
          break;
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
    return block();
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

  /** The rules of [node] written out under [parents] (selectors), flat. */
  function writeCss(node, parents, out) {
    const decls = node.decls.filter((decl) => !unsafeCss(decl) && !/^@/.test(decl));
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
        scoped = out.join("\n");
      }
      kept.set(title, { css, scoped });
      parts.push(scoped);
    });
    scopedStyles = kept;
    const text = parts.join("\n").replace(/<\/style/gi, "");
    if (text !== stylesShown) {
      stylesShown = text;
      node.textContent = text;
    }
  }
  /** For the tests: a stylesheet as this page puts it under [scope]. */
  function scopedCss(css, scope) {
    const out = [];
    writeCss(parseCss(String(css || "")), [scope], out);
    return out.join("\n");
  }

  function headline(entry) {
    const head = element("div", "head");
    const word = element("ruby", "headword");
    // look.pitch "over" (the default): the pitch line is drawn over the reading's kana, where the
    // reading is (the furigana, the reading beside the word, or a kana word itself).
    const first = overReading(entry);
    // A word with a reading of its own that is said in several ways: no fall is the reading's
    // own. The reading over or beside the word has no line, and the falls stand in one row
    // beside the word, alike (the maintainer, 2026-12-04, after a tester asked for them to be
    // "unified": "Build equal row"). Which of them a dictionary lists first says little, and in a
    // theme with furigana the first stood over the word and the others beside it. A word written
    // in kana keeps the first line on itself: the row would say the word a third time.
    const row = !!(first && entry.reading && first.several);
    const over = row ? null : first;
    word.appendChild(over && !entry.reading ? over.draw() : document.createTextNode(entry.expression));
    if (entry.reading) {
      const rt = element("rt", null, over ? null : entry.reading);
      if (over) rt.appendChild(over.draw());
      word.appendChild(rt);
    }
    head.appendChild(word);
    // The pitch accents of this very reading stand where the reading is. Written out as readings
    // ("text", "all") they are the reading beside the word, which is then not said a second time
    // without its pitch (a tester, 2026-12-04: "this redundant reading is still listed on the
    // left"); a theme's furigana over the word stays. With "over" a single fall is the line over
    // the reading, and several are the row (above), in the reading's look.
    const form = (model.look || {}).pitch || "over";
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
    // A name in this game is shown on the Names tab, with no badge of its own by the word (the
    // maintainer, 2026-11-23: "dont put name in japanese on the popup").
    if (entry.reasons && entry.reasons.length) head.appendChild(element("span", "reasons", "« " + entry.reasons.join(" « ")));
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
        allFrequencies = true;
        document.querySelectorAll(".tags.frequencies").forEach((row) => {
          const index = Number(row.closest(".entry") ? row.closest(".entry").dataset.index : -1);
          const one = (model.entries || [])[index];
          if (one) row.replaceWith(headline(one).querySelector(".tags.frequencies"));
        });
        reportSoon();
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
   * The pitch accent to draw over the entry's reading (look.pitch "over"): the first position a
   * dictionary gives for this very reading, as {position, several, draw()}; null when there is
   * none or another form is chosen. `several`: the reading has more than one fall.
   */
  function overReading(entry) {
    if (((model.look || {}).pitch || "over") !== "over") return null;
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
    let form = ((model.look || {}).pitch || "over");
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

  /** The senses of [kind] (all of them without tabs). */
  function sensesOf(entry, kind) {
    return (entry.senses || []).filter((sense) => !kind || senseKind(sense) === kind);
  }

  /** A dictionary's name as a label: without the date or revision its title ends in. */
  function dictionaryLabel(name) {
    // The user's own name for it (look.names, by title), where one is set.
    const own = ((model.look || {}).names || {})[name];
    if (own) return String(own);
    const short = String(name).replace(/\s*[\[(（]?(?:rev\.?\s*)?\d{4}[-./]\d{1,2}[-./]\d{1,2}[\])）]?\s*$/i, "").trim();
    return short || String(name);
  }

  /**
   * A sense whose definition came out with nothing to read or see (a dictionary's empty
   * numbered heading: the maintainer's recording showed "1" and "3" alone) is not shown.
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

  /** What a folded dictionary says of the word in one line: the start of its first meaning. */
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
        more.addEventListener("click", (event) => { event.stopPropagation(); run.classList.add("all"); reportSoon(); });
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

  /** Opens a folded dictionary under its name, or folds an open one to its line. */
  function toggleFold(name, mine, per) {
    const opening = name.classList.contains("folded");
    foldChoice[name.dataset.fold] = opening;
    grow(name.closest(".entry"), () => {
      if (opening) {
        name.classList.remove("folded");
        const preview = name.querySelector(".fold-preview");
        if (preview) preview.remove();
        const list = element("ol", "senses");
        mine.forEach((sense) => list.appendChild(senseItem(sense, per, null)));
        name.after(list);
      } else {
        while (name.nextElementSibling && name.nextElementSibling.classList.contains("senses")) name.nextElementSibling.remove();
        name.classList.add("folded");
        if (mine.length) name.appendChild(element("span", "fold-preview", previewOf(mine[0])));
      }
    });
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
    if (most && count > most) {
      const more = element("div", "link more", "+" + (count - most) + " " + ((model.labels && model.labels.more) || "more"));
      if (keyOf("more")) more.appendChild(keyMark(keyOf("more")));
      more.addEventListener("click", (event) => {
        event.stopPropagation();
        more.closest(".entry").classList.add("all");
        reportSoon();
      });
      out.appendChild(more);
    }
    return out;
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
   * The ground at the look's opacity as a plain rgba colour (--ground-see), for a WebView without
   * color-mix (the AYN Thor's is 109), where base.css falls back on it: the opacity was not kept
   * there before, and the popup was solid whatever was set (the maintainer, 2026-11-27).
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
    if (supportsColorMix) return;
    // Reader.setStyle calls this with nothing: the page's own style, and the opacity as it is set.
    root = root || document.documentElement.style;
    if (opacityVal === undefined) opacityVal = root.getPropertyValue("--opacity").trim();
    const key = styleEpoch + ":" + (opacityVal || "");
    if (key === groundCacheKey) return;
    groundCacheKey = key;
    const opacity = opacityVal ? Number(opacityVal) : (parseFloat(getComputedStyle(document.documentElement).getPropertyValue("--opacity")) || 1);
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
        if (!cur.kanji && !cur.noCard) placeButtons(section, buttons(cur, index));
      };
      const isVisibleCard = !deck || entryKanji === activeKanji;
      const headNow = isVisibleCard && heads < EAGER_HEADS;
      if (headNow) { head(); ++heads; }
      const fill = () => {
        const cur = current();
        const before = section.querySelector(":scope > .card-buttons");
        const put = (node) => section.insertBefore(node, before);
        if (cur.card && (model.look || {}).cards !== false && (!kind || kind === "name")) {
          [cur.card].concat(cur.card.others || []).forEach((card) => put(nameCard(card)));
        }
        // look.recall: a word in Anki ("anki") or looked up before ("seen") keeps its meaning
        // back until asked, so the reader can try to remember it first.
        if (!asCharacter) applyRecall(section, cur, put);
        if (asCharacter) put(character(cur, kind));
        else put(senses(cur, kind, (job) => later.push(job)));
        if (cur.forms && cur.forms.length && (!kind || kind === "word")) put(forms(cur));
        if (cur.history) {
          const lookups = element("div", "lookups", cur.history);
          lookups.title = cur.history;
          put(lookups);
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
    if (design) mark(picked);
  }

  /** How tall the popup is, where its buttons are and what it says, for the app. */
  const spent = { marks: 0, report: 0 };
  function report(alreadyPrepared) {
    // While the page eases the box (Reader.easeInPage) its height is held by the ease, and the
    // content would be measured as the height in between: the report waits for the ease's end.
    if (heightEase) { heightEase.owed = true; return; }
    const reportFrom = performance.now();
    if (!alreadyPrepared) {
      clampSenses();
      pin();
      if (chosen >= 0) aimEntry(!marking); // an entry filled in later, or a sense opened, moved it
    }
    const boxes = [];
    activeRoot().querySelectorAll(".card").forEach((node) => {
      const r = node.getBoundingClientRect();
      boxes.push({ index: Number(node.dataset.index), kind: node.dataset.kind, x: r.left, y: r.top, w: r.width, h: r.height });
    });
    const content = popup.scrollHeight + (popup.offsetHeight - popup.clientHeight);
    // fit: the height that shows the entry in hand whole (the chosen one, else the first), with
    // the tab row above the first. need: the least that still shows where its definition begins
    // (two lines of it): a popup is never so short that the meaning is out of sight.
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
      const place = section.getBoundingClientRect();
      const card = section.closest(".kanji-card.on");
      const deck = card ? card.closest(".kanji-deck") : null;
      if (card && deck) {
        const cardPlace = card.getBoundingClientRect();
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
        const firstRect = first.getBoundingClientRect();
        const startTop = section === entries[0] ? 0 : place.top - box.top + popup.scrollTop - padTop;
        const start = firstRect.top - box.top + popup.scrollTop - startTop;
        need = Math.ceil(Math.min(fit, start + Math.min(firstRect.height, line * 2) + under + frame));
      }
    } else if (popup.firstElementChild) {
      need = content; // a message
    }
    // The corners and the height as drawn, for what an app draws behind the page (Android's blurred game).
    lastFit = fit;
    lastContent = content;
    post({ type: "size", width: popup.offsetWidth, height: content, fit: fit, need: need, entries: entries.length, tabs: tabs.length,
           rail: !!activeRoot().querySelector(":scope > .kanji-rail"),
           scrolled: popup.scrollTop, boxes: boxes, ease: performance.now() < easeUntil,
           pageEase: easeComing,
           radius: parseFloat(style.borderTopLeftRadius) || 0,
           box: popupBox.height });
    spent.report = performance.now() - reportFrom;
  }

  let pending = false;
  /**
   * Compact (look.glossary "compact"): a sense longer than a few lines (a monolingual
   * dictionary's, an encyclopedia's, a grammar's with its pictures) is cut there (base.css) and
   * a "more" under it opens it whole. Checked as the page reports its size, so a sense drawn a
   * moment later or a picture that loaded is seen too.
   */
  function clampSenses() {
    if (popup.dataset.glossary !== "compact") return;
    const candidates = Array.from(activeRoot().querySelectorAll(".sense.laid-out:not(.open):not(.clipped):not(.uncut)"));
    if (!candidates.length) return;
    // Two passes: measure all items first, then mutate classes/DOM so Blink doesn't reflow per sense.
    const uncut = [];
    const clip = [];
    for (const item of candidates) {
      if (item.querySelector('[data-sc-content="glossary"]')) {
        uncut.push(item);
      } else if (item.scrollHeight > item.clientHeight + 4) {
        clip.push(item);
      }
    }
    for (const item of uncut) item.classList.add("uncut");
    const moreLabel = (model.labels && model.labels.more) || "more";
    const moreKey = keyOf("more");
    for (const item of clip) {
      item.classList.add("clipped");
      const more = element("div", "link more sense-more", moreLabel);
      if (moreKey) more.appendChild(keyMark(moreKey));
      more.addEventListener("click", (event) => {
        event.stopPropagation();
        item.classList.remove("clipped");
        item.classList.add("open");
        more.remove();
        reportSoon();
      });
      item.after(more);
    }
  }

  function reportSoon() {
    if (pending) return;
    pending = true;
    requestAnimationFrame(() => { pending = false; report(); });
  }

  let scrollReportTimer = 0;
  popup.addEventListener("scroll", () => {
    clearTimeout(scrollReportTimer);
    scrollReportTimer = setTimeout(reportSoon, isAndroid ? 120 : 60);
  }, { passive: true });

  /**
   * The height follows the entry as the popup is scrolled (look.fit, the "fit height to entry"
   * setting; the maintainer, 2026-11-24: "as you scroll, the height begins to match the next entry
   * down"). Once a scroll comes to rest (a finger lifted, a fling or the wheel stopped), the popup
   * steps to the entry it was scrolled towards, as the controller's d-pad does: that entry's top
   * glides to the top and the host brings the height to it. Down goes on to an entry after the
   * one in hand, up back to one before it, so a short entry is never left half shown with the next
   * one's start under it and a short scroll never springs back. Inside an entry taller than the
   * popup the scroll is free until its end (or its start, going up) comes into view.
   */
  function settleSoon() {
    clearTimeout(settling);
    settling = setTimeout(settled, 180);
  }
  function settled() {
    if (touching || stepping || asking >= 0 || !(model.look || {}).fit) return;
    if (!isAndroid && popup.classList.contains("pad") && chosen >= 0) return;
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
  document.addEventListener("mousedown", (event) => { if (!event.target.closest(".card, .link, .tab")) event.preventDefault(); });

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


  // ---- The customiser's design mode (Furoshiki's popup customiser) ----
  // In its preview, a click picks the element under it (the customiser shows its settings), a
  // block of an entry or a part of its headline is dragged to another place, and the picked
  // element's corner is dragged to size it. Nothing of it runs in a popup over a game.
  let design = null;
  let picked = "";
  let handle = null, marker = null;
  function designStyle() {
    if (document.getElementById("design-mode")) return;
    const style = element("style", null,
      ".designing .design-picked { outline: 1px dashed #4aa3ff !important; outline-offset: 2px; }" +
      ".designing .entry > *, .designing .head > * { cursor: grab; }" +
      ".designing .design-dragging { opacity: 0.35; }" +
      "#design-handle { position: fixed; width: 10px; height: 10px; background: #4aa3ff; border: 1px solid #fff; border-radius: 2px; cursor: nwse-resize; z-index: 10; }" +
      "#design-marker { position: fixed; height: 2px; background: #4aa3ff; z-index: 10; pointer-events: none; }" +
      "#design-marker.across { width: 2px; }");
    style.id = "design-mode";
    document.head.appendChild(style);
  }
  function pickOf(node) {
    for (let at = node; at && at !== document.body; at = at.parentElement) {
      if (!(at instanceof Element)) continue;
      for (const [id, selector] of design.pick) if (at.matches(selector)) return id;
    }
    return "";
  }
  function selectorOf(id) {
    const found = (design.pick || []).find((one) => one[0] === id);
    return found ? found[1] : "";
  }
  function mark(id) {
    picked = id || "";
    document.querySelectorAll(".design-picked").forEach((node) => node.classList.remove("design-picked"));
    const selector = selectorOf(picked);
    if (selector) popup.querySelectorAll(selector).forEach((node) => node.classList.add("design-picked"));
    placeHandle();
  }
  function sizeOf(id) {
    return (design && design.sizes || []).find((one) => one.element === id);
  }
  function scale() {
    return Number(getComputedStyle(document.documentElement).getPropertyValue("--scale")) || 1;
  }
  function placeHandle() {
    if (handle) { handle.remove(); handle = null; }
    if (!design || !picked) return;
    const size = sizeOf(picked);
    const node = popup.querySelector(".design-picked");
    if (!size || !node) return;
    const box = node.getBoundingClientRect();
    handle = element("div");
    handle.id = "design-handle";
    handle.style.left = Math.round(Math.min(box.right, innerWidth - 12) - 5) + "px";
    handle.style.top = Math.round(Math.min(box.bottom, innerHeight - 12) - 5) + "px";
    handle.addEventListener("pointerdown", (event) => {
      event.preventDefault();
      event.stopPropagation();
      handle.setPointerCapture(event.pointerId);
      const start = size.width ? node.getBoundingClientRect().width / scale() : parseFloat(getComputedStyle(node).fontSize) / scale();
      const x = event.clientX, y = event.clientY;
      const move = (next) => {
        const along = size.width ? next.clientX - x : ((next.clientX - x) + (next.clientY - y)) / 3;
        const value = Math.min(size.high, Math.max(size.low, Math.round((start + along) * 2) / 2));
        post({ type: "value", key: size.key, value: value });
      };
      const done = () => {
        handle.removeEventListener("pointermove", move);
        handle.removeEventListener("pointerup", done);
        handle.removeEventListener("pointercancel", done);
        post({ type: "valueDone", key: size.key });
      };
      handle.addEventListener("pointermove", move);
      handle.addEventListener("pointerup", done);
      handle.addEventListener("pointercancel", done);
    });
    document.body.appendChild(handle);
  }
  /** What a node of an entry or of its headline is as a block or a part: [which, id, parent]. */
  function movable(node) {
    for (let at = node; at && at !== popup; at = at.parentElement) {
      const parent = at.parentElement;
      if (!parent) break;
      const list = parent.classList.contains("entry") ? ["entry", design.blocks] : parent.classList.contains("head") ? ["head", design.parts] : null;
      if (!list) continue;
      for (const [id, selector] of list[1]) if (at.matches(selector)) return [list[0], id, parent];
    }
    return null;
  }
  /** The blocks or parts of a parent in the order they stand, each with the box of its first node. */
  function placesIn(parent, which) {
    const list = which === "entry" ? design.blocks : design.parts;
    const seen = new Map();
    Array.from(parent.children).forEach((child) => {
      for (const [id, selector] of list) {
        if (child.matches(selector)) {
          const box = child.getBoundingClientRect();
          const was = seen.get(id);
          seen.set(id, was ? { top: Math.min(was.top, box.top), bottom: Math.max(was.bottom, box.bottom), left: Math.min(was.left, box.left), right: Math.max(was.right, box.right) }
                           : { top: box.top, bottom: box.bottom, left: box.left, right: box.right });
        }
      }
    });
    return Array.from(seen.entries()).sort((a, b) => which === "entry" ? a[1].top - b[1].top : (a[1].top - b[1].top) || (a[1].left - b[1].left));
  }
  document.addEventListener("click", (event) => {
    if (!design) return;
    event.preventDefault();
    event.stopPropagation();
    const id = pickOf(event.target);
    mark(id);
    post({ type: "pick", element: id });
  }, true);
  document.addEventListener("pointerdown", (event) => {
    if (!design || event.target === handle) return;
    const found = movable(event.target);
    if (!found) return;
    const [which, id, parent] = found;
    const x = event.clientX, y = event.clientY;
    let dragging = false, before = null;
    const nodes = () => Array.from(parent.children).filter((child) => (which === "entry" ? design.blocks : design.parts).some(([one, selector]) => one === id && child.matches(selector)));
    const move = (next) => {
      if (!dragging && Math.hypot(next.clientX - x, next.clientY - y) < 6) return;
      if (!dragging) {
        dragging = true;
        nodes().forEach((node) => node.classList.add("design-dragging"));
        marker = element("div");
        marker.id = "design-marker";
        if (which === "head") marker.classList.add("across");
        document.body.appendChild(marker);
      }
      const places = placesIn(parent, which).filter(([one]) => one !== id);
      before = null;
      for (const [one, box] of places) {
        const middle = which === "entry" ? (box.top + box.bottom) / 2 : (box.left + box.right) / 2;
        if ((which === "entry" ? next.clientY : next.clientX) < middle) { before = [one, box]; break; }
      }
      const whole = parent.getBoundingClientRect();
      if (which === "entry") {
        const top = before ? before[1].top - 2 : whole.bottom;
        Object.assign(marker.style, { left: whole.left + "px", width: whole.width + "px", top: top + "px" });
      } else {
        const last = places.length ? places[places.length - 1][1] : whole;
        const left = before ? before[1].left - 3 : last.right + 2;
        const box = before ? before[1] : last;
        Object.assign(marker.style, { left: left + "px", top: box.top + "px", height: (box.bottom - box.top) + "px" });
      }
    };
    const done = () => {
      document.removeEventListener("pointermove", move);
      document.removeEventListener("pointerup", done);
      document.removeEventListener("pointercancel", done);
      if (!dragging) return;
      nodes().forEach((node) => node.classList.remove("design-dragging"));
      if (marker) { marker.remove(); marker = null; }
      post({ type: "move", which: which, id: id, before: before ? before[0] : "" });
    };
    document.addEventListener("pointermove", move);
    document.addEventListener("pointerup", done);
    document.addEventListener("pointercancel", done);
  }, true);
  window.Reader = {
    ask(index) {
      asking = index;
      askedAt = Date.now();
      drawAsk(false);
    },
    askPlaying(on) {
      if (asking >= 0) drawAsk(!!on);
    },
    askDone() {
      const index = asking;
      asking = -1;
      const entry = (model.entries || [])[index];
      const section = activeRoot().querySelector('.entry[data-index="' + index + '"]');
      if (entry && section) swapButtons(section, buttons(entry, index));
      reportSoon();
    },
    /** The app's answer to {type:"say"}: the recording's address, or nothing where there is none. */
    said(index, address) {
      const entry = (model.entries || [])[index];
      if (!entry) return;
      if (voices.size > 40) voices.clear();
      voices.set(voiceKey(entry), address || "");
      playVoice(index, address || "");
    },
    show(next) {
      asking = -1;
      // A new result: a word under a resting pointer is not looked up until it moves.
      clearTimeout(hoverTimer);
      if (hoverHeld === null && lastPointer) hoverHeld = { x: lastPointer.x, y: lastPointer.y };
      if (!next || !next.trail || !next.trail.length) hoverLast = "";
      if (voice) { voice.pause(); voice = null; }
      clearTimeout(autoSay);
      model = next || { entries: [] };
      if (model.pad !== undefined) pad = !!model.pad;
      if (model.styles !== undefined) dictionaryStyles(model.styles);
      if (model.forgetPictures) pictureStore.clear();
      if (model.pictures && typeof model.pictures === "object") {
        Object.keys(model.pictures).forEach((key) => pictureStore.set(key, model.pictures[key]));
      }
      const began = performance.now();
      draw(true);
      // Said by itself once the popup has stood for a moment: a pointer passing over words asks for nothing.
      if ((model.look || {}).audio === "auto" && model.entries && model.entries[0] && speaks(model.entries[0])) {
        autoSay = setTimeout(() => say(0), 350);
      }
      // How long the page took, for the app's log (the maintainer, 2026-11-28: the popup slow on
      // the Thor); the first frame after it says when it was on the screen.
      const drawn = performance.now();
      requestAnimationFrame(() => post({ type: "timing", draw: Math.round(drawn - began),
        marks: Math.round(spent.marks), report: Math.round(spent.report),
        shown: Math.round(performance.now() - began), entries: (model.entries || []).length }));
    },
    /**
     * The same words with more of their definitions (Android reads the first headwords' before
     * the popup shows and the rest straight after): drawn again on the same tab, at the same
     * scroll, the entry in hand kept.
     */
    fill(next) {
      if (!next || !Array.isArray(next.entries)) return;
      if (next.pictures && typeof next.pictures === "object") {
        Object.keys(next.pictures).forEach((key) => pictureStore.set(key, next.pictures[key]));
      }
      const previous = model.entries || [];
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
      follow = wasFollowed;
      restTop = wasRest;
      reportSoon();
    },
    /** Whether the page eases the box's height on a tab's change (where the app's window cannot). */
    easeInPage(on, toEntry) {
      pageEase = !!on;
      easeToEntry = !!toEntry;
    },
    /** Which edge of the window the box keeps to: "bottom" for a popup above its word. */
    anchor(side) {
      document.documentElement.classList.toggle("anchor-bottom", side === "bottom");
    },
    /** The next tab (1) or the one before (-1), round the row: a controller's R1 and L1. */
    tab(step) {
      if (tabs.length < 2) return;
      const at = Math.max(0, tabs.findIndex((one) => one.kind === tab));
      choose(tabs[(at + (step < 0 ? tabs.length - 1 : 1)) % tabs.length].kind);
    },
    /** Cycles characters on the Kanji tab (d-pad Left / Right on a controller). */
    kanjiStep(step) {
      stepKanji(step);
    },
    /** Expands or collapses "more" and <details> sections inside the chosen entry (east on a controller). */
    toggleMore() {
      // The chosen entry, else the first one this tab shows (the others' entries are hidden).
      const section = activeRoot().querySelector('.entry[data-index="' + chosen + '"]') || shownEntries()[0];
      if (!section) return;
      // The dictionary the d-pad's left and right are on: opened, or collapsed again.
      const line = cursorLine(section);
      if (line && !section.classList.contains("recall")) {
        line.click();
        markLine(section, line);
        post({ type: "feedback", kind: "step" });
        reportSoon();
        return;
      }
      const more = Array.from(section.querySelectorAll(".more, .sense-more, .dictionary-name.folded, .more-tags, .more-frequencies"))
        .find((el) => el.offsetParent !== null);
      if (more) {
        more.click();
        post({ type: "feedback", kind: "step" });
        reportSoon();
        return;
      }
      const closed = section.querySelector("details:not([open])");
      if (closed) {
        grow(section, () => { closed.open = true; });
        post({ type: "feedback", kind: "step" });
        return;
      }
      const opened = Array.from(section.querySelectorAll("details[open]"));
      if (opened.length) {
        grow(section, () => { opened[opened.length - 1].open = false; });
        post({ type: "feedback", kind: "step" });
        return;
      }
      if (section.classList.contains("all")) {
        grow(section, () => section.classList.remove("all"));
        post({ type: "feedback", kind: "step" });
      }
    },
    /**
     * The next entry (1) or the one before (-1) of the tab, for the controller's d-pad
     * (model.choose): it is marked and brought into view. At the last entry, down only scrolls
     * on to what is left of it.
     */
    entry(step) {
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
        popup.querySelectorAll(".card .key-mark, .say .key-mark").forEach((mark) => {
          mark.textContent = keyOf(mark.parentNode.dataset.kind);
          mark.style.display = mark.textContent ? "" : "none"; // no button for it
        });
        const left = popup.querySelector(".tabs .key-mark.left");
        const right = popup.querySelector(".tabs .key-mark.right");
        if (left) left.textContent = keyOf("left") || "L";
        if (right) right.textContent = keyOf("right") || "R";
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
      if (node) node.textContent = css || "";
      // A new ground for the see-through colours (seeThroughGround), the user's CSS included.
      if (id === "theme" || id === "console" || id === "user") {
        styleEpoch++;
        seeThroughGround();
      }
      reportSoon();
      if (design) requestAnimationFrame(placeHandle);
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
    /** The customiser's preview: its elements, blocks and sizes (config), or off (null). */
    design(config) {
      design = config || null;
      document.documentElement.classList.toggle("designing", !!design);
      if (design) designStyle();
      mark(design ? picked : "");
    },
    /** The element the customiser shows the settings of, marked in the preview. */
    pick(id) {
      if (design) mark(id);
    },
  };
  // Prevent mouse/trackpad clicks inside the popup from stealing Win32 focus into WebView2
  // (which would drop Steam Input out of Gamepad mode into desktop mouse mode).
  popup.addEventListener("mousedown", (event) => {
    if (!design) event.preventDefault();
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
