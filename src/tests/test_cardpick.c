/*
 * test_cardpick.c - the sound card chosen on a Pi 4 and a Pi 5, with and
 * without a USB sound card, and the ALSA device each is opened through.
 */
#include "../platform/cardpick.h"

#include <stdio.h>
#include <string.h>

static int failures;

/* expect: the ids tried, in order, joined with ' ' ("" for none) */
static void expect(const char *what, const cp_card *c, int n, const char *want,
                   const char *ids)
{
    int order[16];
    int k = cp_order(c, n, want, order, 16);
    char got[256] = "";
    for (int i = 0; i < k; i++) {
        if (i)
            strcat(got, " ");
        strcat(got, c[order[i]].id);
    }
    int ok = strcmp(got, ids) == 0;
    printf("  %-40s -> %s%s\n", what, *got ? got : "(none)", ok ? "" : "   FAIL");
    if (!ok)
        failures++;
}

static void expect_dev(const cp_card *c, const char *dev, int resample)
{
    char got[64];
    cp_device(c, got, sizeof(got));
    int ok = strcmp(got, dev) == 0 && cp_resample(c) == resample;
    printf("  device for %-29s -> %s%s%s\n", c->id, got,
           cp_resample(c) ? " (resampling)" : "", ok ? "" : "   FAIL");
    if (!ok)
        failures++;
}

#define N(a) (int)(sizeof(a) / sizeof(a[0]))

int main(void)
{
    /* Pi 4 with an HDMI monitor: the jack, then both HDMI ports */
    const cp_card pi4[] = { { 0, "Headphones", "bcm2835_headpho" },
                            { 1, "vc4hdmi0", "vc4-hdmi" },
                            { 2, "vc4hdmi1", "vc4-hdmi" } };
    /* Pi 5: HDMI only (probe order can put port 1 first) */
    const cp_card pi5[] = { { 0, "vc4hdmi1", "vc4-hdmi" },
                            { 1, "vc4hdmi0", "vc4-hdmi" } };
    /* Pi 5 with a USB DAC */
    const cp_card pi5usb[] = { { 0, "vc4hdmi0", "vc4-hdmi" },
                               { 1, "vc4hdmi1", "vc4-hdmi" },
                               { 2, "Device", "USB-Audio" } };

    expect("Pi 4, default (unset)", pi4, N(pi4), NULL, "Headphones");
    expect("Pi 4, Headphones", pi4, N(pi4), "Headphones", "Headphones");
    expect("Pi 4, auto (no USB)", pi4, N(pi4), "auto", "vc4hdmi0 vc4hdmi1 Headphones");
    expect("Pi 4, vc4hdmi0 by name", pi4, N(pi4), "vc4hdmi0", "vc4hdmi0");
    expect("Pi 4, card 2 by number", pi4, N(pi4), "2", "vc4hdmi1");
    expect("Pi 5, auto", pi5, N(pi5), "auto", "vc4hdmi0 vc4hdmi1");
    expect("Pi 5, hdmi", pi5, N(pi5), "hdmi", "vc4hdmi0 vc4hdmi1");
    expect("Pi 5, usb (none plugged in)", pi5, N(pi5), "usb", "");
    expect("Pi 5, Headphones (no jack)", pi5, N(pi5), "Headphones", "");
    expect("Pi 5 + USB DAC, auto", pi5usb, N(pi5usb), "auto", "Device vc4hdmi0 vc4hdmi1");
    expect("Pi 5 + USB DAC, usb", pi5usb, N(pi5usb), "usb", "Device");
    expect("Pi 5 + USB DAC, hdmi", pi5usb, N(pi5usb), "hdmi", "vc4hdmi0 vc4hdmi1");
    expect("AUTO in capitals", pi5usb, N(pi5usb), "AUTO", "Device vc4hdmi0 vc4hdmi1");
    expect("no cards at all, auto", pi5, 0, "auto", "");

    expect_dev(&pi4[0], "hw:0,0", 0);
    expect_dev(&pi5[0], "hdmi:CARD=0,DEV=0", 0);
    expect_dev(&pi5usb[2], "plughw:2,0", 1);

    if (failures) {
        printf("test_cardpick: %d FAILED\n", failures);
        return 1;
    }
    printf("test_cardpick: all passed\n");
    return 0;
}
