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
    function realSend(message) {
        fridaSend(['frida:stdout', JSON.stringify({ type: 'send', payload: message }) + '\n']);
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
