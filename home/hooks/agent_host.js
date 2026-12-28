// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// In-script host shim for 0xDC00 Agent scripts. Agent's runtime
// (libLoader.js from github.com/0xDC00/scripts, downloaded on demand and not shipped in this
// repository) requests files, imports, and storage from its host via send({cmd, ..., key}) and
// blocks in recv(key).wait(). Because frida-inject cannot send replies back into a script,
// Furoshiki prepends FILES, MISSION, and STORAGE (via Hooks::Agent::Bundle) and this shim
// answers host requests locally. All other messages (such as {cmd:"copy", text}) are forwarded
// unchanged to stdout.
const __furoshiki = (function () {
    // frida-inject writes a message as a line of its output but lets it wait in a buffer; what is
    // sent as ['frida:stdout', text] it writes at once. So every message goes out as its own
    // line of JSON that way, in the form frida-inject would have given it, and twice a second
    // an empty one pushes out what frida-inject wrote by itself (a script's error).
    const fridaSend = send;
    // Wine consoles wrap long lines and convert non-ASCII text to the local code page.
    // In FUROSHIKI_ASCII mode escape Unicode as \uXXXX and split long JSON messages
    // into numbered furoshiki_part chunks for the host to reassemble.
    const ascii = typeof FUROSHIKI_ASCII !== 'undefined' && FUROSHIKI_ASCII;
    const PART = 6000;
    let parts = 0;
    function writeLine(line) {
        if (!ascii) {
            fridaSend(['frida:stdout', line + '\n']);
            return;
        }
        const safe = line.replace(/[\u007f-\uffff]/g, (c) => '\\u' + ('000' + c.charCodeAt(0).toString(16)).slice(-4));
        if (safe.length <= PART) {
            fridaSend(['frida:stdout', safe + '\n']);
            return;
        }
        const id = ++parts, of = Math.ceil(safe.length / PART);
        for (let n = 1; n <= of; n++) {
            const piece = safe.slice((n - 1) * PART, n * PART);
            fridaSend(['frida:stdout', JSON.stringify({ type: 'send', payload: { cmd: 'furoshiki_part', id: id, n: n, of: of, data: piece } }) + '\n']);
        }
    }
    function realSend(message) {
        writeLine(JSON.stringify({ type: 'send', payload: message }));
    }
    if (ascii) {
        // What a script logs would go the console's way too: as a message, it arrives as written.
        for (const level of ['log', 'info', 'debug', 'warn', 'error']) {
            console[level] = function () {
                writeLine(JSON.stringify({ type: 'log', level: level, payload: Array.prototype.map.call(arguments, String).join(' ') }));
            };
        }
    }
    setInterval(() => fridaSend(['frida:stdout', '']), 500);
    const answers = {};
    const dir = '/scripts';

    function clean(path) {
        // "./x.js", "/scripts/./lib/../x.js", "x.js": one name within the scripts folder.
        let p = String(path).replace(/\\/g, '/');
        if (p.startsWith(dir + '/')) p = p.slice(dir.length + 1);
        const out = [];
        for (const part of p.split('/')) {
            if (part === '' || part === '.') continue;
            if (part === '..') out.pop();
            else out.push(part);
        }
        return out.join('/');
    }
    function isDir(name) {
        if (name === '') return true;
        for (const file in FILES) if (file.startsWith(name + '/')) return true;
        return false;
    }
    const functions = {
        __dirname: () => dir,
        __mission: () => './' + MISSION,
        fs_readFileSync(path) {
            const name = clean(path);
            return Object.prototype.hasOwnProperty.call(FILES, name) ? FILES[name] : null;
        },
        fs_writeFileSync: () => false,
        fs_realpathSync: (path) => dir + '/' + clean(path),
        path_dirname(path) {
            const name = clean(path), cut = name.lastIndexOf('/');
            return cut < 0 ? dir : dir + '/' + name.slice(0, cut);
        },
        _statPath(path) {
            const name = clean(path);
            const file = Object.prototype.hasOwnProperty.call(FILES, name);
            return { path: dir + '/' + name, isFile: file, isDir: !file && isDir(name) };
        },
        evalJs: () => null,
    };
    function storage(which, op, args) {
        const store = STORAGE[which];
        switch (op) {
        case 'getItem': return Object.prototype.hasOwnProperty.call(store, args[0]) ? store[args[0]] : (args[1] === undefined ? null : args[1]);
        case 'setItem': store[args[0]] = String(args[1]); return undefined;
        case 'removeItem': delete store[args[0]]; return undefined;
        case 'clear': for (const key in store) delete store[key]; return undefined;
        case 'key': { const keys = Object.keys(store); return args[0] < keys.length ? keys[args[0]] : null; }
        case 'length': return Object.keys(store).length;
        case 'keys': return Object.keys(store);
        }
        return undefined;
    }
    function answer(message) {
        const cmd = message.cmd;
        if (cmd === 'eval') {
            const f = functions[String(message.func)];
            if (f === undefined) {
                console.warn('[furoshiki] the script asked its host for ' + message.func + ', which Furoshiki does not have');
                return null;
            }
            return f.apply(null, message.args || []);
        }
        const split = typeof cmd === 'string' ? cmd.match(/^(sessionStorage|localStorage)_(\w+)$/) : null;
        if (split !== null) {
            const result = storage(split[1], split[2], message.args || []);
            if (split[2] === 'setItem' || split[2] === 'removeItem' || split[2] === 'clear') {
                // Kept by Furoshiki for the next time this game is hooked.
                realSend({ cmd: 'furoshiki_storage', which: split[1], op: split[2], args: (message.args || []).map(String) });
            }
            return result;
        }
        if (cmd === 'prompt') return message.default === undefined ? null : message.default;
        if (cmd === 'getScripts') return [];
        if (cmd === 'rpc_invoke') return null;
        return undefined;
    }
    const mine = /^(eval|prompt|getScripts|rpc_invoke|rpc_send|writeBytes|loadHtml|setTargetID|(sessionStorage|localStorage)_\w+)$/;
    function vsend(message, data) {
        if (message !== null && typeof message === 'object' && typeof message.cmd === 'string' && mine.test(message.cmd)) {
            const result = answer(message);
            if (message.key !== undefined) answers[message.key] = result;
            return;
        }
        realSend(message);
    }
    function vrecv(key, callback) {
        if (typeof key === 'function') return recv.apply(null, arguments);
        const result = answers[key];
        delete answers[key];
        let called = false;
        const call = () => { if (!called) { called = true; callback({ type: key, result: result === undefined ? null : result }, null); } };
        // Agent's runtime waits for the answer; a promise's caller does not.
        setTimeout(call, 0);
        return { wait: call };
    }
    return { send: vsend, recv: vrecv };
})();

// Suppress mouse clicks that begin over another application's window. Furoshiki's overlay and
// companion windows avoid taking focus so full-screen games are not minimized, which leaves the
// game active. Games that poll mouse buttons with GetKeyState while active (such as Rance X at
// 0x4fca4f) would otherwise treat clicks in external windows as game input. Report mouse buttons
// as released from press until release whenever a press starts over another process's window,
// ignoring click-through windows (WS_EX_TRANSPARENT, such as Furoshiki's overlay). The same is
// done for raw input (WM_INPUT, which the window in front gets wherever the pointer is) and, in
// keepPadFromGame, for a DirectInput mouse; GetAsyncKeyState's "pressed since the last call" bit
// is cleared too, for a click pressed and let go between two of the game's calls.
(function keepOtherWindowsClicks() {
    if (Process.platform !== 'windows') return;
    try {
        const user32 = Process.getModuleByName('user32.dll');
        // 'stdcall' is a 32-bit program's; Frida refuses the name in a 64-bit one, which has one way to call.
        const abi = Process.pointerSize === 4 ? 'stdcall' : 'win64';
        const fn = (name, ret, args) => new NativeFunction(user32.getExportByName(name), ret, args, abi);
        const getCursorPos = fn('GetCursorPos', 'int', ['pointer']);
        const windowFromPoint = fn('WindowFromPoint', 'pointer', [['int', 'int']]);
        const getWindowThreadProcessId = fn('GetWindowThreadProcessId', 'uint', ['pointer', 'pointer']);
        const getWindowLong = fn('GetWindowLongW', 'int', ['pointer', 'int']);
        const GWL_EXSTYLE = -20, WS_EX_TRANSPARENT = 0x20;
        const point = Memory.alloc(8), owner = Memory.alloc(4);
        const buttons = [0x01, 0x02, 0x04, 0x05, 0x06]; // left, right, middle, the two side buttons
        const pressed = {}; // a button held down: true when its press began over another program
        let asking = false; // WindowFromPoint may send the game's own window a message

        function overAnother() {
            if (asking || getCursorPos(point) === 0) return false;
            asking = true;
            try {
                const window = windowFromPoint([point.readS32(), point.add(4).readS32()]);
                if (window.isNull() || (getWindowLong(window, GWL_EXSTYLE) & WS_EX_TRANSPARENT) !== 0) return false;
                owner.writeU32(0);
                getWindowThreadProcessId(window, owner);
                const pid = owner.readU32();
                return pid !== 0 && pid !== Process.id;
            } finally {
                asking = false;
            }
        }
        // Whether a button the game is told is down must be told it is up.
        function hidden(vk, down) {
            if (!down) {
                delete pressed[vk];
                return false;
            }
            if (pressed[vk] === undefined) pressed[vk] = overAnother();
            return pressed[vk];
        }
        // Presses that come as events (raw input, DirectInput's buffer): a press over another
        // program's window is dropped, and so is the release that ends it.
        const eventPressed = {};
        function eventHidden(vk, down) {
            if (down) {
                if (eventPressed[vk] === undefined) eventPressed[vk] = overAnother();
                return eventPressed[vk];
            }
            const was = eventPressed[vk] === true;
            delete eventPressed[vk];
            return was;
        }
        globalThis.furoshikiClicks = { hidden, eventHidden };
        let saidHidden = false;
        function told() {
            if (!saidHidden) {
                saidHidden = true;
                console.log('[furoshiki] a click on another window was kept from the game');
            }
        }
        const oneKey = (async) => ({
            onEnter(args) { this.vk = args[0].toInt32() & 0xff; },
            onLeave(result) {
                if (buttons.indexOf(this.vk) < 0) return;
                const state = result.toInt32() & 0xffff;
                const down = (state & 0x8000) !== 0;
                // GetKeyState's low bit is a toggle; GetAsyncKeyState's says "pressed since the last call".
                if (hidden(this.vk, down)) {
                    told();
                    result.replace(ptr(state & (async ? 0x7ffe : 0x7fff)));
                } else if (async && !down && (state & 1) !== 0 && overAnother()) {
                    told();
                    result.replace(ptr(state & 0x7ffe));
                }
            },
        });
        Interceptor.attach(user32.getExportByName('GetKeyState'), oneKey(false));
        Interceptor.attach(user32.getExportByName('GetAsyncKeyState'), oneKey(true));
        // RAWINPUT: the header (16 bytes in a 32-bit program, 24 in a 64-bit one), then RAWMOUSE:
        // its flags (2), padding (2), then usButtonFlags: each button's down and up bits.
        const rawButtons = [[0x01, 0x1, 0x2], [0x02, 0x4, 0x8], [0x04, 0x10, 0x20], [0x05, 0x40, 0x80], [0x06, 0x100, 0x200]];
        const rawHeader = Process.pointerSize === 8 ? 24 : 16;
        Interceptor.attach(user32.getExportByName('GetRawInputData'), {
            onEnter(args) { this.command = args[1].toUInt32(); this.data = args[2]; },
            onLeave(result) {
                // RID_INPUT, a buffer filled, of the mouse (RIM_TYPEMOUSE 0).
                if (this.command !== 0x10000003 || this.data.isNull() || result.toInt32() <= 0) return;
                if (this.data.readU32() !== 0) return;
                const at = this.data.add(rawHeader + 4);
                let flags = at.readU16();
                const before = flags;
                for (const [vk, down, up] of rawButtons) {
                    if ((flags & down) !== 0 && eventHidden(vk, true)) flags &= ~down;
                    if ((flags & up) !== 0 && eventHidden(vk, false)) flags &= ~up;
                }
                if (flags !== before) {
                    told();
                    at.writeU16(flags);
                }
            },
        });
        Interceptor.attach(user32.getExportByName('GetKeyboardState'), {
            onEnter(args) { this.keys = args[0]; },
            onLeave(result) {
                if (result.toInt32() === 0 || this.keys.isNull()) return;
                for (const vk of buttons) {
                    const at = this.keys.add(vk), state = at.readU8();
                    if (hidden(vk, (state & 0x80) !== 0)) at.writeU8(state & 0x7f);
                }
            },
        });
    } catch (e) {
        console.warn('[furoshiki] clicks on other windows may reach the game: ' + e);
    }
})();

// How many functions of the game the script has hooked: a script that finds nothing to hook still
// loads without an error. Frida's own Interceptor cannot be changed, so the script gets one that
// counts; Furoshiki's own hooks use the real one.
const furoshikiInterceptor = Interceptor;
(function () {
    const real = furoshikiInterceptor;
    let live = 0, told = -1;
    const counting = {};
    for (const name of Object.getOwnPropertyNames(real)) {
        if (typeof real[name] === 'function') {
            counting[name] = real[name].bind(real);
        } else {
            Object.defineProperty(counting, name, { enumerable: true, get() { return real[name]; }, set(value) { real[name] = value; } });
        }
    }
    counting.attach = function () {
        const listener = real.attach.apply(real, arguments);
        live++;
        let gone = false;
        const letGo = listener.detach;
        try {
            listener.detach = function () {
                if (!gone) {
                    gone = true;
                    live--;
                }
                return letGo.call(listener);
            };
        } catch (e) { /* counted for good */ }
        return listener;
    };
    counting.replace = function () {
        const result = real.replace.apply(real, arguments);
        live++;
        return result;
    };
    counting.detachAll = function () {
        live = 0;
        return real.detachAll();
    };
    globalThis.Interceptor = counting;
    setInterval(() => {
        if (live !== told) {
            told = live;
            console.log('[furoshiki] hooks: ' + live);
        }
    }, 250);
})();

// Block controller input from reaching the game while Furoshiki's dictionary popup owns the
// gamepad, preventing popup navigation (such as D-pad input) from advancing the game. Furoshiki
// maintains a 1-byte flag file (FUROSHIKI_PAD_FILE, prepended by Hooks::Runner) set to '1' while
// the popup holds the controller and until all buttons pressed during that time are released.
// While active, controller polls return an idle state across DirectInput 8 (buttons cleared,
// POV hats centered, axes held at their last pre-popup values, buffered events dropped; used by
// Rance 01 and Subahibi), XInput, and winmm joystick APIs. The keyboard is untouched; a
// DirectInput mouse has its presses over other windows kept from the game (keepOtherWindowsClicks).
(function keepPadFromGame() {
    if (Process.platform !== 'windows' || typeof FUROSHIKI_PAD_FILE === 'undefined') return;
    const abi = Process.pointerSize === 4 ? 'stdcall' : 'win64';
    const ps = Process.pointerSize;
    let flag = null;
    try {
        const kernel32 = Process.getModuleByName('kernel32.dll');
        const fn = (name, ret, args) => new NativeFunction(kernel32.getExportByName(name), ret, args, abi);
        const createFile = fn('CreateFileW', 'pointer', ['pointer', 'uint', 'uint', 'pointer', 'uint', 'uint', 'pointer']);
        const createMapping = fn('CreateFileMappingW', 'pointer', ['pointer', 'pointer', 'uint', 'uint', 'uint', 'pointer']);
        const mapView = fn('MapViewOfFile', 'pointer', ['pointer', 'uint', 'uint', 'uint', 'size_t']);
        const GENERIC_READ = 0x80000000, SHARE_ALL = 7, OPEN_EXISTING = 3, PAGE_READONLY = 2, FILE_MAP_READ = 4;
        const file = createFile(Memory.allocUtf16String(FUROSHIKI_PAD_FILE), GENERIC_READ, SHARE_ALL, NULL, OPEN_EXISTING, 0, NULL);
        if (file.equals(ptr(-1))) throw new Error('the file cannot be opened');
        const mapping = createMapping(file, NULL, PAGE_READONLY, 0, 0, NULL);
        if (mapping.isNull()) throw new Error('the file cannot be mapped');
        flag = mapView(mapping, FILE_MAP_READ, 0, 0, 1);
        if (flag.isNull()) throw new Error('the file cannot be seen');
    } catch (e) {
        console.warn('[furoshiki] the game hears the controller with the popup open: ' + e);
        return;
    }
    let saidKept = false;
    function kept() {
        const now = flag.readU8() === 0x31;
        if (now && !saidKept) {
            saidKept = true;
            console.log('[furoshiki] the controller is kept from the game while the popup has it');
        }
        return now;
    }
    const hooked = {}; // what is hooked already, by address

    function attach(address, callbacks) {
        const key = address.toString();
        if (hooked[key]) return false;
        hooked[key] = true;
        furoshikiInterceptor.attach(address, callbacks);
        return true;
    }
    function guid(text) {
        // "{XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}" as the 16 bytes Windows keeps.
        const hex = text.replace(/[{}-]/g, '');
        const out = Memory.alloc(16);
        out.writeU32(parseInt(hex.slice(0, 8), 16));
        out.add(4).writeU16(parseInt(hex.slice(8, 12), 16));
        out.add(6).writeU16(parseInt(hex.slice(12, 16), 16));
        for (let i = 0; i < 8; i++) out.add(8 + i).writeU8(parseInt(hex.slice(16 + 2 * i, 18 + 2 * i), 16));
        return out;
    }
    const keepAlive = []; // memory handed to DirectInput or its methods, kept while the script runs

    // DirectInput 8: a game makes it through DirectInput8Create or COM (Rance 01), so its devices'
    // methods are found from a device of our own, made once, whose table every device shares
    // (Windows' and Wine's DirectInput alike): GetDeviceState (9), GetDeviceData (10), and
    // GetDeviceInfo (15) to tell a joystick from the keyboard and the mouse.
    function hookDirectInput(module) {
        const create = module.findExportByName('DirectInput8Create');
        if (create === null) return;
        const directInput8Create = new NativeFunction(create, 'int', ['pointer', 'uint', 'pointer', 'pointer', 'pointer'], abi);
        const getModuleHandle = new NativeFunction(Process.getModuleByName('kernel32.dll').getExportByName('GetModuleHandleW'), 'pointer', ['pointer'], abi);
        const instance = getModuleHandle(NULL);
        const keyboard = guid('{6F1D2B61-D5A0-11CF-BFC7-444553540000}');
        keepAlive.push(keyboard);
        const kinds = [
            { iid: '{BF798030-483A-4DA2-AA99-5D64ED369700}', info: 580 },  // IDirectInput8A, DIDEVICEINSTANCEA
            { iid: '{BF798031-483A-4DA2-AA99-5D64ED369700}', info: 1100 }, // IDirectInput8W, DIDEVICEINSTANCEW
        ];
        let count = 0;
        for (const kind of kinds) {
            const iid = guid(kind.iid);
            keepAlive.push(iid);
            const out = Memory.alloc(ps);
            if (directInput8Create(instance, 0x0800, iid, out, NULL) < 0 || out.readPointer().isNull()) continue;
            const di = out.readPointer();
            const diTable = di.readPointer();
            const call = (table, index, ret, args) => new NativeFunction(table.add(index * ps).readPointer(), ret, args, abi);
            const release = call(diTable, 2, 'uint', ['pointer']);
            const deviceOut = Memory.alloc(ps);
            if (call(diTable, 3, 'int', ['pointer', 'pointer', 'pointer', 'pointer'])(di, keyboard, deviceOut, NULL) < 0) {
                release(di);
                continue;
            }
            const device = deviceOut.readPointer();
            const table = device.readPointer();
            const getDeviceState = table.add(9 * ps).readPointer();
            const getDeviceData = table.add(10 * ps).readPointer();
            const getDeviceInfo = new NativeFunction(table.add(15 * ps).readPointer(), 'int', ['pointer', 'pointer'], abi);
            call(table, 2, 'uint', ['pointer'])(device);
            release(di);
            const types = {}; // by device
            const info = Memory.alloc(kind.info);
            keepAlive.push(info);
            function typeOf(self) {
                const key = self.toString();
                if (types[key] === undefined) {
                    info.writeU32(kind.info);
                    // dwDevType's low byte: 0x12 a mouse, 0x13 a keyboard, any other a game's controller.
                    types[key] = getDeviceInfo(self, info) >= 0 ? info.add(36).readU32() & 0xff : 0x13;
                }
                return types[key];
            }
            function joystick(self) {
                const type = typeOf(self);
                return type !== 0x12 && type !== 0x13;
            }
            const mouseButtons = [0x01, 0x02, 0x04, 0x05, 0x06]; // DirectInput's buttons 0-4 as virtual keys
            const rest = {}; // by device: the axes and sliders as they were while the controller was the game's
            if (attach(getDeviceState, {
                onEnter(args) { this.self = args[0]; this.size = args[1].toUInt32(); this.data = args[2]; },
                onLeave(result) {
                    if (result.toInt32() < 0 || this.data.isNull()) return;
                    // DIMOUSESTATE (16 bytes) and DIMOUSESTATE2 (20): three axes, then 4 or 8 buttons.
                    if ((this.size === 16 || this.size === 20) && typeOf(this.self) === 0x12 && globalThis.furoshikiClicks) {
                        for (let b = 0; b < mouseButtons.length && 12 + b < this.size; b++) {
                            const at = this.data.add(12 + b);
                            const state = at.readU8();
                            if (globalThis.furoshikiClicks.hidden(mouseButtons[b], (state & 0x80) !== 0)) at.writeU8(state & 0x7f);
                        }
                        return;
                    }
                    // DIJOYSTATE (80 bytes) and DIJOYSTATE2 (272): six axes and two sliders,
                    // four hats, then 32 or 128 buttons.
                    if (this.size !== 80 && this.size !== 272) return;
                    const key = this.self.toString();
                    if (!kept()) {
                        rest[key] = this.data.readByteArray(32);
                        return;
                    }
                    if (rest[key] !== undefined) this.data.writeByteArray(rest[key]);
                    for (let hat = 0; hat < 4; hat++) this.data.add(32 + 4 * hat).writeU32(0xffffffff);
                    const buttons = this.size === 80 ? 32 : 128;
                    for (let b = 0; b < buttons; b++) this.data.add(48 + b).writeU8(0);
                },
            })) count++;
            if (attach(getDeviceData, {
                onEnter(args) {
                    this.self = args[0];
                    this.stride = args[1].toUInt32();
                    this.events = args[2];
                    this.count = args[3];
                    this.peek = (args[4].toUInt32() & 1) !== 0; // DIGDD_PEEK
                },
                onLeave(result) {
                    if (result.toInt32() < 0 || this.events.isNull() || this.count.isNull()) return;
                    if (typeOf(this.self) === 0x12) {
                        // DIDEVICEOBJECTDATA: the offset (DIMOFS_BUTTON0 is 12), then the data (0x80 down).
                        if (this.peek || !globalThis.furoshikiClicks || this.stride < 8) return;
                        const n = this.count.readU32();
                        let kept_ = 0;
                        for (let i = 0; i < n; i++) {
                            const event = this.events.add(i * this.stride);
                            const offset = event.readU32();
                            let keep = true;
                            if (offset >= 12 && offset < 12 + mouseButtons.length) {
                                const down = (event.add(4).readU32() & 0x80) !== 0;
                                keep = !globalThis.furoshikiClicks.eventHidden(mouseButtons[offset - 12], down);
                            }
                            if (!keep) continue;
                            if (kept_ !== i) this.events.add(kept_ * this.stride).writeByteArray(event.readByteArray(this.stride));
                            kept_++;
                        }
                        if (kept_ !== n) this.count.writeU32(kept_);
                        return;
                    }
                    if (!kept()) return;
                    if (joystick(this.self)) this.count.writeU32(0); // read and dropped
                },
            })) count++;
        }
        if (count > 0) console.log('[furoshiki] DirectInput: the controller can be kept from the game');
    }
    function hookXInput(module) {
        const getState = module.findExportByName('XInputGetState');
        if (getState === null) return;
        attach(getState, {
            onEnter(args) { this.state = args[1]; },
            onLeave(result) {
                // XINPUT_STATE: the packet's number, then the buttons, the triggers and the sticks.
                if (result.toUInt32() !== 0 || this.state.isNull() || !kept()) return;
                for (let i = 4; i < 16; i++) this.state.add(i).writeU8(0);
            },
        });
    }
    function hookWinmm(module) {
        const ex = module.findExportByName('joyGetPosEx');
        if (ex !== null) {
            attach(ex, {
                onEnter(args) { this.info = args[1]; },
                onLeave(result) {
                    // JOYINFOEX: the buttons at 32, how many are down at 36, the hat at 40.
                    if (result.toUInt32() !== 0 || this.info.isNull() || !kept()) return;
                    this.info.add(32).writeU32(0);
                    this.info.add(36).writeU32(0);
                    this.info.add(40).writeU32(0xffff);
                },
            });
        }
        const plain = module.findExportByName('joyGetPos');
        if (plain !== null) {
            attach(plain, {
                onEnter(args) { this.info = args[1]; },
                onLeave(result) {
                    if (result.toUInt32() !== 0 || this.info.isNull() || !kept()) return;
                    this.info.add(12).writeU32(0); // JOYINFO's buttons
                },
            });
        }
    }
    const ways = [
        [/^dinput8\.dll$/i, hookDirectInput],
        [/^xinput(1_[1-4]|9_1_0)\.dll$/i, hookXInput],
        [/^winmm\.dll$/i, hookWinmm],
    ];
    const seen = {};
    function look() {
        for (const module of Process.enumerateModules()) {
            const name = module.name.toLowerCase();
            if (seen[name]) continue;
            for (const [pattern, hook] of ways) {
                if (!pattern.test(name)) continue;
                seen[name] = true;
                try {
                    hook(module);
                } catch (e) {
                    console.warn('[furoshiki] ' + name + ': the controller may reach the game with the popup open: ' + e);
                }
            }
        }
    }
    // Now, and again for a library the game loads later.
    look();
    setInterval(look, 2000);
})();
