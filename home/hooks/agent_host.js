// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The host a 0xDC00 Agent script expects, inside the script itself (docs/hooks.md). Agent's own
// runtime (libLoader.js of github.com/0xDC00/scripts, fetched at the user's request, never part
// of this repository) asks its host for everything by send({cmd, ..., key}) and then waits in
// recv(key).wait(): the script's file, the files it requires, its storage. frida-inject can send
// nothing back to a script, so Furoshiki puts what would be asked for into the bundle (FILES,
// MISSION, STORAGE: written in front of this file by Hooks::Agent::Bundle) and this file answers
// in place. What is not a question goes out as it is: {cmd:"copy", text} is a line of the game.
const __furoshiki = (function () {
    // frida-inject writes a message as a line of its output but lets it wait in a buffer; what is
    // sent as ['frida:stdout', text] it writes at once. So every message goes out as its own
    // line of JSON that way, in the form frida-inject would have given it, and twice a second
    // an empty one pushes out what frida-inject wrote by itself (a script's error).
    const fridaSend = send;
    // Under Wine (a Windows game on Linux, the Steam Deck: docs/hooks.md, "Windows games on
    // Linux") frida-inject's output goes through a console, which changes every letter that is
    // not ASCII by the prefix's code page and breaks a line at the console's width. There
    // (FUROSHIKI_ASCII, written in front of this file by Furoshiki) a line goes out in ASCII
    // alone, its other letters as \uXXXX, which is the same JSON, and a long one in parts that
    // Furoshiki joins again (furoshiki_part: `n` of `of`, `data` the piece).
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

// A click on another program's window is not the game's (the maintainer, 2026-12-02: a click in
// Furoshiki's companion turned Rance X's page). Furoshiki's windows over a game never take the
// focus, so that a full-screen game is not minimized; the game stays the active window, and a
// game that reads its buttons with GetKeyState while it is active (Rance X does, 0x4fca4f)
// counts a press anywhere. So the mouse buttons read as up, in every way a game asks, from a
// press that begins over a window of another program until they are let go. A window the
// pointer goes through (WS_EX_TRANSPARENT: Furoshiki's layer over the game) is not another's.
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
        const oneKey = {
            onEnter(args) { this.vk = args[0].toInt32() & 0xff; },
            onLeave(result) {
                if (buttons.indexOf(this.vk) < 0) return;
                const state = result.toInt32() & 0xffff;
                if (hidden(this.vk, (state & 0x8000) !== 0)) result.replace(ptr(state & 0x7fff));
            },
        };
        Interceptor.attach(user32.getExportByName('GetKeyState'), oneKey);
        Interceptor.attach(user32.getExportByName('GetAsyncKeyState'), oneKey);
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

// The controller kept from the game while Furoshiki's popup over it has it (the maintainer,
// 2026-12-04: the d-pad went through the popup's entries and turned the game's page as well).
// Furoshiki keeps one byte in a file (FUROSHIKI_PAD_FILE, written in front of this file by
// Hooks::Runner): '1' while the popup has the controller and until every button pressed
// meanwhile is let go. Then the game's reads of a controller come back as a controller at
// rest, in each way a game reads one: DirectInput 8's devices (Rance 01 and Subahibi: no button
// down, the hats centred, the axes as they were before; buffered presses dropped), XInput, and
// winmm's joystick calls. The keyboard and the mouse are left alone.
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
        Interceptor.attach(address, callbacks);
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
            const isJoystick = {}; // by device
            const info = Memory.alloc(kind.info);
            keepAlive.push(info);
            function joystick(self) {
                const key = self.toString();
                if (isJoystick[key] === undefined) {
                    info.writeU32(kind.info);
                    // dwDevType's low byte: 0x12 a mouse, 0x13 a keyboard, any other a game's controller.
                    const type = getDeviceInfo(self, info) >= 0 ? info.add(36).readU32() & 0xff : 0x13;
                    isJoystick[key] = type !== 0x12 && type !== 0x13;
                }
                return isJoystick[key];
            }
            const rest = {}; // by device: the axes and sliders as they were while the controller was the game's
            if (attach(getDeviceState, {
                onEnter(args) { this.self = args[0]; this.size = args[1].toUInt32(); this.data = args[2]; },
                onLeave(result) {
                    // DIJOYSTATE (80 bytes) and DIJOYSTATE2 (272): six axes and two sliders,
                    // four hats, then 32 or 128 buttons.
                    if (result.toInt32() < 0 || this.data.isNull() || (this.size !== 80 && this.size !== 272)) return;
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
                onEnter(args) { this.self = args[0]; this.events = args[2]; this.count = args[3]; },
                onLeave(result) {
                    if (result.toInt32() < 0 || this.events.isNull() || this.count.isNull() || !kept()) return;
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
