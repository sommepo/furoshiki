// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The tea check (Settings › Display › Background): a checkerboard behind the page that fades from
// the upper left corner, whose tiles turn over now and then to a lighter back. It can stay on one
// colour or cycle slowly through all six. The same pattern and numbers as the desktop's
// (home/src/tea_check.h): a change to a number here is made there too.
// Only the tiles that are turning are drawn again, at most thirty times a second, and when cycling
// all of them twice a second for the colour.

'use strict';

window.Tea = (() => {
  // Ordered around the hue wheel so cycling stays smooth: each a tile's front and lighter back.
  const FLAVOURS = [
    {key: 'sencha',    name: 'Sencha',    front: [0x62, 0xad, 0x70], back: [0xc4, 0xe3, 0xb8]},
    {key: 'genmaicha', name: 'Genmaicha', front: [0xa2, 0xa5, 0x7f], back: [0xde, 0xdc, 0xc4]},
    {key: 'hojicha',   name: 'Hojicha',   front: [0xb9, 0x97, 0x5c], back: [0xea, 0xd3, 0xa2]},
    {key: 'vermilion', name: 'Vermilion', front: [0xc9, 0x5d, 0x47], back: [0xeb, 0xb4, 0xa4]},
    {key: 'sakura',    name: 'Sakura',    front: [0xcf, 0x7f, 0x92], back: [0xf0, 0xcd, 0xd4]},
    {key: 'indigo',    name: 'Indigo',    front: [0x5a, 0x84, 0xb8], back: [0xb8, 0xd1, 0xeb]},
  ];
  const SIDE = 44, ROUND = 48, TURN = 2.3 / ROUND, STEEP = 60, AWAY = .28, REACH = .85;
  const DARK_SHADE = {front: .7, back: .6}, DARK_STRENGTH = .92, LIGHT_STRENGTH = .72;
  const FRAME = 1000 / 30;
  const clamp = value => Math.max(0, Math.min(1, value));
  const part = value => value - Math.floor(value);

  let on = false, cycling = false, fixed = null, quiet = () => false;
  let canvas = null, pen = null, tiles = [], colours = null, coloured = 0, light = false, strength = 0;
  let dim = null, rail = 0, seconds = 0, last = 0, timer = 0, asked = 0;

  const still = () => !!window.matchMedia && matchMedia('(prefers-reduced-motion: reduce)').matches;

  /** A tile's width as a share of its side, and whether it shows its back. */
  function face(own) {
    if (still()) return [1, false];
    const at = part(seconds / ROUND + own);
    const through = at < TURN ? at / TURN : at >= AWAY && at < AWAY + TURN ? (at - AWAY) / TURN : 1;
    const goingBack = at < AWAY;
    const eased = through * through * (3 - 2 * through);
    return [Math.max(Math.abs(Math.cos(eased * Math.PI)), .04), eased >= .5 ? goingBack : !goingBack];
  }

  /** The colours of this moment: fixed to one flavour, or smoothly cycling through all six. */
  function colour() {
    const shade = light ? {front: 1, back: 1} : DARK_SHADE;
    if (fixed) {
      colours = ['front', 'back'].map(side => `rgb(${fixed[side].map(one => Math.round(one * shade[side])).join(',')})`);
      coloured = seconds;
      return;
    }
    const at = still() ? 0 : seconds / STEEP, which = Math.floor(at) % FLAVOURS.length, through = part(at);
    const eased = through * through * (3 - 2 * through), next = FLAVOURS[(which + 1) % FLAVOURS.length];
    colours = ['front', 'back'].map(side => `rgb(${FLAVOURS[which][side].map((one, j) =>
      Math.round((one + (next[side][j] - one) * eased) * shade[side])).join(',')})`);
    coloured = seconds;
  }

  /** The tiles that are strong enough to be seen, with their edges on the screen's own pixels. */
  function lay() {
    const ratio = window.devicePixelRatio || 1;
    const width = Math.round(innerWidth * ratio), height = Math.round(innerHeight * ratio);
    canvas.width = width;
    canvas.height = height;
    // The desktop's sheet is 1280 by 720; here the window may be of any shape, so its area counts.
    const fit = Math.sqrt(width * height / (1280 * 720)), side = SIDE * fit;
    const ground = getComputedStyle(document.documentElement).getPropertyValue('--ground').trim().match(/^#([0-9a-f]{6})$/i);
    const value = ground ? parseInt(ground[1], 16) : 0;
    const channels = [value >> 16, value >> 8 & 255, value & 255];
    light = (Math.max(...channels) + Math.min(...channels)) / 2 > 140;
    strength = light ? LIGHT_STRENGTH : DARK_STRENGTH;
    colour();
    tiles = [];
    for (let row = 0; row * side < height; row++) {
      for (let column = row % 2; column * side < width; column += 2) {
        const middle = (column + .5) * side, down = (row + .5) * side;
        const fade = Math.pow(clamp(1 - Math.hypot(middle / width, down / height * .75) / REACH), 1.2);
        if (fade <= 0) break; // it only gets fainter to the right
        const left = Math.round(column * side), top = Math.round(row * side);
        tiles.push({
          fade, middle, half: side / 2, left, top, wide: Math.round((column + 1) * side) - left, tall: Math.round((row + 1) * side) - top,
          tabs: 1 - clamp((down / fit - 70) / 30), own: part(Math.sin(column * 127.1 + row * 311.7) * 43758.5453), shown: '',
        });
      }
    }
  }

  function paint(all) {
    // Fainter behind the places down the left edge too, as behind the head.
    if (all) rail = (document.getElementById('rail')?.offsetWidth || 0) * (window.devicePixelRatio || 1);
    for (const tile of tiles) {
      const [width, back] = face(tile.own);
      const from = Math.round(tile.middle - tile.half * width), to = Math.max(Math.round(tile.middle + tile.half * width), from + 1);
      const shown = from + ' ' + to + back;
      if (!all && shown === tile.shown) continue;
      tile.shown = shown;
      pen.clearRect(tile.left - 1, tile.top, tile.wide + 2, tile.tall);
      pen.globalAlpha = tile.fade * strength * (1 - .62 * Math.max(tile.middle - tile.half / 2 < rail ? 1 : tile.tabs, dim));
      pen.fillStyle = colours[back ? 1 : 0];
      pen.fillRect(from, tile.top, to - from, tile.tall);
    }
  }

  function step(now) {
    asked = 0;
    if (!on) return;
    const since = Math.min((now - last) / 1000, .1);
    last = now;
    seconds += since;
    const to = quiet() ? 1 : 0, before = dim;
    dim = still() || Math.abs(to - dim) < .01 ? to : dim + (to - dim) * (1 - Math.exp(-since / .085));
    const recolour = cycling && !still() && seconds - coloured >= .5;
    if (recolour) colour();
    paint(recolour || dim !== before);
    next();
  }

  // The frame is asked for only once it is due: a page out of sight gets none, and this rests too.
  function next() {
    clearTimeout(timer);
    timer = setTimeout(() => { if (!asked) asked = requestAnimationFrame(step); }, FRAME - 8);
  }

  /** The window or the theme is another: all of it is laid and drawn again. */
  function again() {
    if (!on) return;
    lay();
    if (dim === null) dim = quiet() ? 1 : 0;
    paint(true);
    next();
  }

  addEventListener('resize', again);

  return {
    FLAVOURS,
    again,
    /** The pattern as it is after so many seconds (pictures of it). */
    at(when) { seconds = when; again(); },
    /** Shows the pattern ('tea' to cycle all six, or a flavour key) or takes it away ('off'). */
    show(wanted, isQuiet) {
      const mode = wanted === true ? 'tea' : (wanted || 'off');
      cycling = mode === 'tea';
      fixed = cycling ? null : (FLAVOURS.find(one => one.key === mode) || null);
      on = cycling || !!fixed;
      if (isQuiet) quiet = isQuiet;
      if (!on) {
        clearTimeout(timer);
        canvas?.remove();
        canvas = null;
        return;
      }
      if (!canvas) {
        canvas = document.createElement('canvas');
        canvas.id = 'tea';
        canvas.setAttribute('aria-hidden', 'true');
        document.body.prepend(canvas);
        pen = canvas.getContext('2d');
        last = performance.now();
      }
      again();
    },
  };
})();
