/*
 * doomkeys.h - DOOM's key codes, shared by the game and the boot menu:
 * Linux evdev codes to DOOM's, a key's name for the screen, and every
 * rebindable action with its .doomrc name and default (the Controls page
 * edits them; DOOM's m_misc.c holds the same defaults, and host-regress
 * checks that the two agree).
 *
 * DOOM's codes: printable keys are their lowercase ASCII; the others are
 * doomdef.h's KEY_* values, here as DK_* (doomdef.h and
 * <linux/input-event-codes.h> both define KEY_ENTER, KEY_TAB... with
 * different values, so neither is included here).
 */
#ifndef RDOOM_DOOMKEYS_H
#define RDOOM_DOOMKEYS_H

#define DK_RIGHTARROW   0xae
#define DK_LEFTARROW    0xac
#define DK_UPARROW      0xad
#define DK_DOWNARROW    0xaf
#define DK_ESCAPE       27
#define DK_ENTER        13
#define DK_TAB          9
#define DK_F1           (0x80 + 0x3b)
#define DK_F10          (0x80 + 0x44)
#define DK_F11          (0x80 + 0x57)
#define DK_F12          (0x80 + 0x58)
#define DK_BACKSPACE    127
#define DK_PAUSE        0xff
#define DK_EQUALS       0x3d
#define DK_MINUS        0x2d
#define DK_RSHIFT       (0x80 + 0x36)
#define DK_RCTRL        (0x80 + 0x1d)
#define DK_RALT         (0x80 + 0x38)

/* evdev key -> DOOM key (0: none DOOM uses); evdev button -> DOOM's mouse
 * button bit (1 left, 2 right, 4 middle; 0: none) */
int RDOOM_TranslateKey(int code);
int RDOOM_MouseButtonBit(int code);

/* A DOOM key's name, upper case (the HUD font has no lower case). */
const char *dk_name(int key);
/* Keys that can't be bound: Escape, F1-F12 and Pause keep their fixed
 * jobs (menus, help, save, load, quit...), so nobody can lock themselves
 * out of the menus; 0 means unbound. */
int dk_reserved(int key);

/* Where an action works, for conflicts: a key may do one thing while
 * playing and another while the automap is up (by default - and = change
 * the screen size in play and zoom the map); DK_BOTH (the map toggle)
 * may not share its key with anything. */
enum { DK_PLAY = 1, DK_MAP = 2, DK_BOTH = 3 };

typedef struct {
    const char *cfg;            /* .doomrc name, e.g. "key_up" */
    const char *label;          /* on the Controls page */
    int dflt;                   /* DOOM key code */
    int where;                  /* DK_PLAY, DK_MAP or DK_BOTH */
} dk_action;

extern const dk_action dk_actions[];
extern const int dk_nactions;

/* The mouse buttons, each doing one of these (or nothing): an action's
 * .doomrc mouseb_* value is the button (0 left, 1 right, 2 middle; -1
 * none). */
typedef struct {
    const char *cfg;            /* e.g. "mouseb_fire" */
    const char *label;          /* e.g. "FIRE" */
    int dflt;                   /* button, or -1 */
} dk_mouse_action;

extern const dk_mouse_action dk_mouse_actions[];
extern const int dk_nmouse_actions;
extern const char *const dk_button_names[3];    /* "LEFT BUTTON"... */

#endif
