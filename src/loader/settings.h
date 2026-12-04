/*
 * settings.h - the boot menu's Options pages: what each option is, which
 * RDOOM_* variable it sets, its choices, and loading/saving.
 *
 * Current values come from the environment (rdoom-launch exports
 * rdoom.env, then the menu's own settings file on top). Changes are saved
 * to RDOOM_LOADER_SETTINGS (default /boot/rdoom/settings.env) as shell
 * assignments, which the launcher reads before starting DOOM.
 */
#ifndef RDOOM_SETTINGS_H
#define RDOOM_SETTINGS_H

#include <stddef.h>

typedef enum { OPT_CHOICE, OPT_RANGE } opt_kind;

typedef struct {
    const char *label;          /* e.g. "FRAME RATE" (HUD font: upper case) */
    const char *env;            /* e.g. "RDOOM_UNCAPPED" */
    opt_kind kind;
    /* OPT_CHOICE: n values written to env, and their names on screen */
    int n;
    const char **values;
    const char **names;
    /* OPT_RANGE: lo..hi in steps of step, shown as "%+d DB" or "%d%%" */
    int lo, hi, step;
    int show_sign;              /* "+3 DB" */
    const char *unit;
    int dflt;                   /* choice index or range value */
    int dep;                    /* index of the option on the same page this
                                 * one needs "on" (choice 0 = on), or -1 */
    int cur;                    /* choice index or range value */
} setting;

enum { PAGE_VIDEO, PAGE_AUDIO, PAGE_BINDINGS, PAGE_COUNT };

/* Read the current values (environment) and list the soundfonts. */
void settings_init(void);
/* The editable options of a page. */
setting *settings_page(int page, int *n);
/* Text for the value. */
void setting_text(const setting *s, char *buf, size_t n);
/* Step the value (dir -1 or +1; choices wrap, ranges stop at the ends).
 * Returns 1 if it changed. */
int  setting_change(setting *s, int dir);
/* Is the option usable (all options it depends on are "on")? */
int  setting_active(const setting *page, int i);
/* Write the settings file if anything changed. Returns 0 or -1. */
int  settings_save(void);

#endif
