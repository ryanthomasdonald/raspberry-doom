// Emacs style mode select   -*- C++ -*-
//-----------------------------------------------------------------------------
//
// DESCRIPTION:
//	RDOOM: Linux evdev key/button codes -> DOOM key codes.
//
//	Deliberately includes no DOOM headers: <linux/input-event-codes.h>
//	and doomdef.h both define KEY_ENTER, KEY_TAB, KEY_F1... with
//	different values. DOOM's codes are therefore written as numbers
//	here, each annotated with its doomdef.h name.
//
//-----------------------------------------------------------------------------

#include <linux/input-event-codes.h>

int RDOOM_TranslateKey (int code);
int RDOOM_MouseButtonBit (int code);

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
