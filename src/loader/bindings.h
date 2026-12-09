/*
 * bindings.h - the Controls page's keys and mouse buttons, kept in DOOM's
 * own settings file ($HOME/.doomrc): read when the menu starts, written
 * back (only the key_* and mouseb_* lines; every other line as it was)
 * when the page is left. DOOM reads the file when it starts and rewrites
 * it, with these values, when it quits.
 *
 * One key per action. A key can do one thing while playing and another
 * while the automap is up (dk_action.where); binding a key that already
 * does something in the same place takes it from the other action, which
 * is then unbound. Each mouse button does one action (or nothing), and
 * each action is on at most one button.
 */
#ifndef RDOOM_BINDINGS_H
#define RDOOM_BINDINGS_H

/* Read $HOME/.doomrc (defaults for anything it lacks). */
void bindings_init(void);
/* The key of dk_actions[i] (DOOM code; 0 = unbound). */
int  binding_key(int i);
/* Bind dk_actions[i] to key (0 unbinds). Returns the action that lost the
 * key to it, or -1. */
int  binding_set(int i, int key);
/* What mouse button b (0 left, 1 right, 2 middle) does: an index into
 * dk_mouse_actions, or -1 for nothing. */
int  mouse_button_action(int b);
/* Step button b through the actions (and nothing). */
void mouse_button_cycle(int b, int dir);
/* Everything back to the defaults. */
void bindings_reset(void);
/* Write .doomrc if anything changed: 0, or -1 if it can't be written. */
int  bindings_save(void);

#endif
