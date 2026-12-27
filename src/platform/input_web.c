/*
 * input_web.c - the browser's keyboard and mouse (Emscripten): input.h.
 *
 * The page's events become the same events evdev gives on the Pi: keys
 * by KeyboardEvent.code (the key's place, whatever the layout says it
 * prints) turned into Linux KEY_* codes, so doomkeys.c and the bindings
 * work unchanged; the mouse by Pointer Lock (a click on the canvas takes
 * it, Esc gives it back), its movement as relative motion. The browser
 * hands over a frame's worth of the mouse's reports at once, but each
 * with its time (getCoalescedEvents): motion.c shares them out evenly, as
 * on the Pi, so a steady turn doesn't jump (v2.0.1).
 *
 * Keys are taken while the canvas has focus (it's made focusable and
 * focused on a click); the site decides when the game window is active.
 */
#include "input.h"
#include "motion.h"
#include <emscripten.h>
#include <stdlib.h>

#define QSIZE 256
static ri_event Q[QSIZE];
static int qhead, qtail;
static int mdx, mdy;            /* motion since the last poll, coalesced */
static motion move;             /* ...and for ri_motion */
static double last_t;           /* the newest report's time, seconds */
static float raw_dx, raw_dy, part_dx, part_dy;
static int fresh;               /* reports since the last ri_motion */
static int smooth = 1;

/* One report of the mouse: when (event.timeStamp: performance.now's clock)
 * and how far, in the page's pixels (fractions on some screens) */
EMSCRIPTEN_KEEPALIVE
void rdoom_web_motion(double ms, double dx, double dy)
{
    double t = ms / 1000;
    int x, y;

    if (t <= last_t)            /* (a coarse clock: keep them in order) */
        t = last_t + 1e-5;
    last_t = t;
    part_dx += (float)dx;
    part_dy += (float)dy;
    x = (int)part_dx;
    y = (int)part_dy;
    part_dx -= (float)x;
    part_dy -= (float)y;
    if (!x && !y)
        return;
    mdx += x;
    mdy += y;
    raw_dx += (float)x;
    raw_dy += (float)y;
    motion_report(&move, t, x, y);
    fresh = 1;
}

EMSCRIPTEN_KEEPALIVE
void rdoom_web_event(int type, int code, int value, int dx, int dy)
{
    (void)dx, (void)dy;
    int next = (qtail + 1) % QSIZE;
    if (next == qhead)
        return;                 /* full: drop (a stalled page) */
    Q[qtail] = (ri_event){ (ri_type)type, code, value, 0, 0 };
    qtail = next;
}

EM_JS(void, web_input_init, (void), {
    var canvas = Module['canvas'];
    /* KeyboardEvent.code -> Linux KEY_* */
    var K = {
        Escape: 1, Digit1: 2, Digit2: 3, Digit3: 4, Digit4: 5, Digit5: 6,
        Digit6: 7, Digit7: 8, Digit8: 9, Digit9: 10, Digit0: 11, Minus: 12,
        Equal: 13, Backspace: 14, Tab: 15, KeyQ: 16, KeyW: 17, KeyE: 18,
        KeyR: 19, KeyT: 20, KeyY: 21, KeyU: 22, KeyI: 23, KeyO: 24, KeyP: 25,
        BracketLeft: 26, BracketRight: 27, Enter: 28, ControlLeft: 29,
        KeyA: 30, KeyS: 31, KeyD: 32, KeyF: 33, KeyG: 34, KeyH: 35, KeyJ: 36,
        KeyK: 37, KeyL: 38, Semicolon: 39, Quote: 40, Backquote: 41,
        ShiftLeft: 42, Backslash: 43, KeyZ: 44, KeyX: 45, KeyC: 46, KeyV: 47,
        KeyB: 48, KeyN: 49, KeyM: 50, Comma: 51, Period: 52, Slash: 53,
        ShiftRight: 54, NumpadMultiply: 55, AltLeft: 56, Space: 57,
        CapsLock: 58, F1: 59, F2: 60, F3: 61, F4: 62, F5: 63, F6: 64, F7: 65,
        F8: 66, F9: 67, F10: 68, Numpad7: 71, Numpad8: 72, Numpad9: 73,
        NumpadSubtract: 74, Numpad4: 75, Numpad5: 76, Numpad6: 77,
        NumpadAdd: 78, Numpad1: 79, Numpad2: 80, Numpad3: 81, Numpad0: 82,
        NumpadDecimal: 83, F11: 87, F12: 88, NumpadEnter: 96,
        ControlRight: 97, NumpadDivide: 98, AltRight: 100, Home: 102,
        ArrowUp: 103, PageUp: 104, ArrowLeft: 105, ArrowRight: 106, End: 107,
        ArrowDown: 108, PageDown: 109, Insert: 110, Delete: 111, Pause: 119
    };
    var ev = Module['_rdoom_web_event'];
    canvas.tabIndex = 0;
    canvas.style.outline = 'none';
    function key(e, down) {
        var c = K[e.code];
        if (c === undefined)
            return;
        /* Esc while the pointer is locked only unlocks it (the browser's
         * rule); the game still sees the press */
        ev(down ? (e.repeat ? 3 : 1) : 2, c, down ? 1 : 0, 0, 0);
        e.preventDefault();
    }
    canvas.addEventListener('keydown', function (e) { key(e, true); });
    function allUp() {
        for (var n in K) ev(2, K[n], 0, 0, 0);
    }
    canvas.addEventListener('keyup', function (e) {
        /* a Mac says nothing of keys let go while Cmd is down (Cmd+F:
         * full screen): let them all go with it, or one sticks */
        if (e.key === 'Meta')
            allUp();
        key(e, false);
    });
    /* a key held when focus goes: let it go, or it sticks */
    canvas.addEventListener('blur', allUp);
    var B = [0x110, 0x112, 0x111];      /* BTN_LEFT, MIDDLE, RIGHT */
    canvas.addEventListener('mousedown', function (e) {
        canvas.focus();
        if (document.pointerLockElement !== canvas && canvas.requestPointerLock) {
            canvas.requestPointerLock();
            return;                     /* the click that locks isn't a shot */
        }
        if (B[e.button] !== undefined) ev(4, B[e.button], 1, 0, 0);
        e.preventDefault();
    });
    canvas.addEventListener('mouseup', function (e) {
        if (document.pointerLockElement === canvas && B[e.button] !== undefined)
            ev(4, B[e.button], 0, 0, 0);
    });
    /* the pointer let go (Esc) with a button down: its release won't come */
    document.addEventListener('pointerlockchange', function () {
        if (document.pointerLockElement !== canvas)
            for (var i = 0; i < 3; i++) ev(4, B[i], 0, 0, 0);
    });
    var moved = Module['_rdoom_web_motion'];
    function move(e) {
        if (document.pointerLockElement !== canvas)
            return;
        var c = e.getCoalescedEvents ? e.getCoalescedEvents() : [];
        if (!c.length)
            c = [e];
        /* the reports' own movement, if it adds up to the event's (not in
         * every browser): else the event's, shared among them */
        var x = 0, y = 0, i;
        for (i = 0; i < c.length; i++) {
            x += c[i].movementX;
            y += c[i].movementY;
        }
        var own = Math.abs(x - e.movementX) < 1 && Math.abs(y - e.movementY) < 1;
        x = y = 0;
        for (i = 0; i < c.length; i++) {
            x += own ? c[i].movementX : e.movementX / c.length;
            y += own ? c[i].movementY : e.movementY / c.length;
            if (i + 1 < c.length && c[i + 1].timeStamp <= c[i].timeStamp)
                continue;       /* (a coarse clock: as one) */
            moved(c[i].timeStamp, x, y);
            x = y = 0;
        }
    }
    canvas.addEventListener(window.PointerEvent ? 'pointermove' : 'mousemove', move);
    canvas.addEventListener('wheel', function (e) {
        if (document.pointerLockElement === canvas) {
            ev(6, 0, e.deltaY < 0 ? 1 : -1, 0, 0);
            e.preventDefault();
        }
    }, { passive: false });
    canvas.addEventListener('contextmenu', function (e) { e.preventDefault(); });
});

int ri_init(void)
{
    const char *e = getenv("RDOOM_MOUSE_SMOOTH");
    smooth = !e || !*e || atoi(e) != 0;
    web_input_init();
    return 0;
}

int ri_poll(ri_event *ev)
{
    if (mdx || mdy) {
        *ev = (ri_event){ RI_MOUSE_MOTION, 0, 0, mdx, mdy };
        mdx = mdy = 0;
        return 1;
    }
    if (qhead == qtail)
        return 0;
    *ev = Q[qhead];
    qhead = (qhead + 1) % QSIZE;
    return 1;
}

/* A report is some milliseconds old when the page gets it (the system, the
 * browser): the youngest seen lately says how many. Look that much further
 * back, or the newest part of a frame's share would often still be on its
 * way. */
#define AGES 32
static double latency(double now)
{
    static double age[AGES];
    static int n;
    double least;

    if (fresh) {
        age[n++ % AGES] = now - last_t;
        fresh = 0;
    }
    if (!n)
        return 0;
    least = age[0];
    for (int i = 1; i < n && i < AGES; i++)
        least = age[i] < least ? age[i] : least;
    least += 0.0005;
    return least < 0 ? 0 : least > 0.012 ? 0.012 : least;
}

void ri_motion(float *dx, float *dy)
{
    double now = emscripten_get_now() / 1000;

    motion_take(&move, now - latency(now), dx, dy);
    if (!smooth) {
        *dx = raw_dx;
        *dy = raw_dy;
    }
    raw_dx = raw_dy = 0;
}

int ri_mouse_hz(void)
{
    return move.ngaps >= 8 && move.period > 0 ? (int)(1.0 / move.period + 0.5) : 0;
}

int ri_device_count(void) { return 1; }
void ri_shutdown(void) {}
