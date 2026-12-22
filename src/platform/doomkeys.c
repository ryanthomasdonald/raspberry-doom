/*
 * doomkeys.c - see doomkeys.h. (Was DOOM's i_keymap_rdoom.c; now shared
 * with the boot menu, which captures keys for the Controls page.)
 */
#include <linux/input-event-codes.h>
#include <stdio.h>

#include "doomkeys.h"

//
// Printable keys map to their lowercase ASCII, which is what the menus and
// cheat codes expect. Returns 0 for keys DOOM has no use for.
//
int RDOOM_TranslateKey (int code)
{
    static const char letters[] = "qwertyuiop" "asdfghjkl" "zxcvbnm";
    static const int letter_codes[] = {
	KEY_Q, KEY_W, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U, KEY_I, KEY_O, KEY_P,
	KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_H, KEY_J, KEY_K, KEY_L,
	KEY_Z, KEY_X, KEY_C, KEY_V, KEY_B, KEY_N, KEY_M,
    };
    unsigned i;

    for (i = 0; i < sizeof(letter_codes) / sizeof(letter_codes[0]); i++)
	if (code == letter_codes[i])
	    return letters[i];

    if (code >= KEY_1 && code <= KEY_9)
	return '1' + (code - KEY_1);
    if (code >= KEY_F1 && code <= KEY_F10)
	return (0x80 + 0x3b) + (code - KEY_F1);	// KEY_F1..KEY_F10 in doomdef.h

    switch (code)
    {
      case KEY_0:		return '0';
      case KEY_ESC:		return 27;		// doomdef KEY_ESCAPE
      case KEY_ENTER:
      case KEY_KPENTER:		return 13;		// KEY_ENTER
      case KEY_TAB:		return 9;		// KEY_TAB
      case KEY_BACKSPACE:	return 127;		// KEY_BACKSPACE
      case KEY_SPACE:		return ' ';
      case KEY_MINUS:
      case KEY_KPMINUS:		return 0x2d;		// KEY_MINUS
      case KEY_EQUAL:
      case KEY_KPPLUS:		return 0x3d;		// KEY_EQUALS
      case KEY_COMMA:		return ',';
      case KEY_DOT:		return '.';
      case KEY_SLASH:		return '/';
      case KEY_SEMICOLON:	return ';';
      case KEY_APOSTROPHE:	return '\'';
      case KEY_GRAVE:		return '`';
      case KEY_LEFTBRACE:	return '[';
      case KEY_RIGHTBRACE:	return ']';
      case KEY_BACKSLASH:	return '\\';
      case KEY_UP:		return 0xad;		// KEY_UPARROW
      case KEY_DOWN:		return 0xaf;		// KEY_DOWNARROW
      case KEY_LEFT:		return 0xac;		// KEY_LEFTARROW
      case KEY_RIGHT:		return 0xae;		// KEY_RIGHTARROW
      case KEY_F11:		return 0x80 + 0x57;	// KEY_F11
      case KEY_F12:		return 0x80 + 0x58;	// KEY_F12
      case KEY_PAUSE:		return 0xff;		// KEY_PAUSE
      case KEY_LEFTSHIFT:
      case KEY_RIGHTSHIFT:	return 0x80 + 0x36;	// KEY_RSHIFT
      case KEY_LEFTCTRL:
      case KEY_RIGHTCTRL:	return 0x80 + 0x1d;	// KEY_RCTRL
      case KEY_LEFTALT:
      case KEY_RIGHTALT:	return 0x80 + 0x38;	// KEY_RALT
      default:			return 0;
    }
}

//
// DOOM's mouse button bitmask: 1 = left, 2 = right, 4 = middle.
//
int RDOOM_MouseButtonBit (int code)
{
    switch (code)
    {
      case BTN_LEFT:	return 1;
      case BTN_RIGHT:	return 2;
      case BTN_MIDDLE:	return 4;
      default:		return 0;
    }
}

/* ---- names ---- */

const char *dk_name(int key)
{
    static char buf[2][16];
    static int which;
    char *b = buf[which ^= 1];
    switch (key) {
    case 0:             return "---";
    case DK_RIGHTARROW: return "RIGHT ARROW";
    case DK_LEFTARROW:  return "LEFT ARROW";
    case DK_UPARROW:    return "UP ARROW";
    case DK_DOWNARROW:  return "DOWN ARROW";
    case DK_ESCAPE:     return "ESCAPE";
    case DK_ENTER:      return "ENTER";
    case DK_TAB:        return "TAB";
    case DK_BACKSPACE:  return "BACKSPACE";
    case DK_PAUSE:      return "PAUSE";
    case DK_RSHIFT:     return "SHIFT";
    case DK_RCTRL:      return "CTRL";
    case DK_RALT:       return "ALT";
    case ' ':           return "SPACE";
    case '-':           return "MINUS";
    case '=':           return "EQUALS";
    case ',':           return "COMMA";
    case '.':           return "PERIOD";
    case '/':           return "SLASH";
    case ';':           return "SEMICOLON";
    case '\'':          return "APOSTROPHE";
    case '`':           return "BACKQUOTE";
    case '[':           return "LEFT BRACKET";
    case ']':           return "RIGHT BRACKET";
    case '\\':          return "BACKSLASH";
    case DK_F11:        return "F11";
    case DK_F12:        return "F12";
    default:
        break;
    }
    if (key >= DK_F1 && key <= DK_F10)
        snprintf(b, 16, "F%d", key - DK_F1 + 1);
    else if (key >= 'a' && key <= 'z')
        snprintf(b, 16, "%c", key - 'a' + 'A');
    else if (key > ' ' && key < 127)
        snprintf(b, 16, "%c", key);
    else
        snprintf(b, 16, "KEY %d", key);
    return b;
}

int dk_reserved(int key)
{
    return key == DK_ESCAPE || key == DK_PAUSE || (key >= DK_F1 && key <= DK_F10)
        || key == DK_F11 || key == DK_F12;
}

/* ---- the actions (defaults: DOOM's m_misc.c, the RDOOM layout) ---- */

const dk_action dk_actions[] = {
    { "key_up",             "MOVE FORWARD",     'w',            DK_PLAY },
    { "key_down",           "MOVE BACK",        's',            DK_PLAY },
    { "key_strafeleft",     "STRAFE LEFT",      'a',            DK_PLAY },
    { "key_straferight",    "STRAFE RIGHT",     'd',            DK_PLAY },
    { "key_left",           "TURN LEFT",        DK_LEFTARROW,   DK_PLAY },
    { "key_right",          "TURN RIGHT",       DK_RIGHTARROW,  DK_PLAY },
    { "key_fire",           "FIRE",             DK_RCTRL,       DK_PLAY },
    { "key_use",            "USE",              'e',            DK_PLAY },
    { "key_speed",          "RUN (HOLD)",       DK_RSHIFT,      DK_PLAY },
    { "key_strafe",         "STRAFE (HOLD)",    DK_RALT,        DK_PLAY },
    { "key_weapon1",        "FIST / CHAINSAW",  '1',            DK_PLAY },
    { "key_weapon2",        "PISTOL",           '2',            DK_PLAY },
    { "key_weapon3",        "SHOTGUN",          '3',            DK_PLAY },
    { "key_weapon4",        "CHAINGUN",         '4',            DK_PLAY },
    { "key_weapon5",        "ROCKET LAUNCHER",  '5',            DK_PLAY },
    { "key_weapon6",        "PLASMA GUN",       '6',            DK_PLAY },
    { "key_weapon7",        "BFG 9000",         '7',            DK_PLAY },
    { "key_weapon8",        "CHAINSAW",         '8',            DK_PLAY },
    { "key_screen_smaller", "SCREEN SMALLER",   DK_MINUS,       DK_PLAY },
    { "key_screen_larger",  "SCREEN LARGER",    DK_EQUALS,      DK_PLAY },
    { "key_chat",           "CHAT",             't',            DK_BOTH },
    { "key_map_toggle",     "AUTOMAP",          DK_TAB,         DK_BOTH },
    { "key_map_zoomin",     "MAP ZOOM IN",      DK_EQUALS,      DK_MAP },
    { "key_map_zoomout",    "MAP ZOOM OUT",     DK_MINUS,       DK_MAP },
    { "key_map_maxzoom",    "MAP WHOLE LEVEL",  '0',            DK_MAP },
    { "key_map_follow",     "MAP FOLLOW",       'f',            DK_MAP },
    { "key_map_grid",       "MAP GRID",         'g',            DK_MAP },
    { "key_map_mark",       "MAP MARK",         'm',            DK_MAP },
    { "key_map_clearmark",  "MAP CLEAR MARKS",  'c',            DK_MAP },
    { "key_map_up",         "MAP PAN UP",       DK_UPARROW,     DK_MAP },
    { "key_map_down",       "MAP PAN DOWN",     DK_DOWNARROW,   DK_MAP },
    { "key_map_left",       "MAP PAN LEFT",     DK_LEFTARROW,   DK_MAP },
    { "key_map_right",      "MAP PAN RIGHT",    DK_RIGHTARROW,  DK_MAP },
};
const int dk_nactions = (int)(sizeof(dk_actions) / sizeof(dk_actions[0]));

const dk_mouse_action dk_mouse_actions[] = {
    { "mouseb_fire",    "FIRE",             0 },
    { "mouseb_strafe",  "STRAFE (HOLD)",    1 },
    { "mouseb_forward", "MOVE FORWARD",     2 },
    { "mouseb_use",     "USE",              -1 },
    { "mouseb_speed",   "RUN (HOLD)",       -1 },
};
const int dk_nmouse_actions = (int)(sizeof(dk_mouse_actions) / sizeof(dk_mouse_actions[0]));

const char *const dk_button_names[3] = { "LEFT BUTTON", "RIGHT BUTTON", "MIDDLE BUTTON" };
