/*
 * test_input.c - input_evdev.c when the kernel's queue for a device
 * overflows (SYN_DROPPED). At 1000 reports a second (v2.0.1) a mouse fills
 * it in some 40 ms, and DOOM doesn't read during a level load or the melt:
 * a button let go then must not stay held. Also more events at once than
 * our own queue holds, and a keyboard pulled out with keys held. The
 * device is a pipe; ioctl() is ours.
 */
#include <stdarg.h>
#include <stddef.h>
static int fake_ioctl(int fd, unsigned long req, ...);
#define ioctl fake_ioctl
#include "../platform/input_evdev.c"
#undef ioctl

static unsigned long held_now[NLONGS(KEY_MAX + 1)];    /* what EVIOCGKEY says */
static int fails, wfd;

static int fake_ioctl(int fd, unsigned long req, ...)
{
    va_list ap;
    va_start(ap, req);
    void *p = va_arg(ap, void *);
    va_end(ap);
    (void)fd;
    if (_IOC_NR(req) != _IOC_NR(EVIOCGKEY(0)))
        return -1;
    memcpy(p, held_now, _IOC_SIZE(req) < sizeof(held_now) ? _IOC_SIZE(req) : sizeof(held_now));
    return (int)sizeof(held_now);
}

static void hold(int code, int down)
{
    unsigned long bit = 1ul << (code % (8 * sizeof(long)));
    if (down)
        held_now[code / (8 * sizeof(long))] |= bit;
    else
        held_now[code / (8 * sizeof(long))] &= ~bit;
}

static void send(int type, int code, int value)
{
    struct input_event e;
    memset(&e, 0, sizeof(e));
    e.type = (unsigned short)type;
    e.code = (unsigned short)code;
    e.value = value;
    if (write(wfd, &e, sizeof(e)) != sizeof(e))
        fails++;
}

/* what ri_poll gives, as text: "B272=1 M5,0 K30=1 " */
static void check(const char *name, const char *want)
{
    char got[256] = "";
    ri_event e;
    while (ri_poll(&e)) {
        size_t l = strlen(got);
        if (e.type == RI_MOUSE_MOTION)
            snprintf(got + l, sizeof(got) - l, "M%d,%d ", e.dx, e.dy);
        else if (e.type == RI_MOUSE_BUTTON)
            snprintf(got + l, sizeof(got) - l, "B%d=%d ", e.code, e.value);
        else
            snprintf(got + l, sizeof(got) - l, "K%d=%d ", e.code, e.type != RI_KEY_UP);
    }
    int ok = strcmp(got, want) == 0;
    printf("  %-44s %s%s%s\n", name, ok ? "ok" : "FAIL: ", ok ? "" : got, ok ? "" : " wanted: ");
    if (!ok) {
        printf("    %s\n", want);
        fails++;
    }
}

int main(void)
{
    int fd[2];
    if (pipe2(fd, O_NONBLOCK) != 0)
        return 1;
    wfd = fd[1];
    I.initialised = 1;
    I.watching = 1;
    I.ndevs = 1;
    I.devs[0].fd = fd[0];

    hold(BTN_LEFT, 1);
    send(EV_KEY, BTN_LEFT, 1); send(EV_SYN, SYN_REPORT, 0);
    send(EV_REL, REL_X, 5);    send(EV_SYN, SYN_REPORT, 0);
    check("a press and a move", "B272=1 M5,0 ");

    hold(BTN_LEFT, 0);          /* let go; the kernel lost it */
    send(EV_SYN, SYN_DROPPED, 0);
    send(EV_REL, REL_X, 100);  send(EV_SYN, SYN_REPORT, 0);   /* (half a report) */
    send(EV_REL, REL_X, 7);    send(EV_SYN, SYN_REPORT, 0);
    check("let go while the queue was full", "B272=0 M7,0 ");

    hold(BTN_RIGHT, 1);         /* pressed, still held; lost too */
    send(EV_SYN, SYN_DROPPED, 0);
    send(EV_SYN, SYN_REPORT, 0);
    check("pressed while the queue was full", "B273=1 ");

    send(EV_SYN, SYN_DROPPED, 0);
    send(EV_SYN, SYN_REPORT, 0);
    check("nothing changed: nothing said", "");

    hold(BTN_RIGHT, 0);
    send(EV_KEY, BTN_RIGHT, 0); send(EV_SYN, SYN_REPORT, 0);
    check("and on as usual", "B273=0 ");

    hold(KEY_W, 1);
    send(EV_KEY, KEY_W, 1);    send(EV_SYN, SYN_REPORT, 0);
    hold(KEY_W, 0);
    send(EV_SYN, SYN_DROPPED, 0); send(EV_SYN, SYN_REPORT, 0);
    check("a keyboard's key the same", "K17=1 K17=0 ");

    /* 300 taps at once: every one, and every release */
    ri_event e;
    int downs = 0, ups = 0;
    for (int i = 0; i < 300; i++) {
        send(EV_KEY, KEY_A, 1); send(EV_SYN, SYN_REPORT, 0);
        send(EV_KEY, KEY_A, 0); send(EV_SYN, SYN_REPORT, 0);
    }
    while (ri_poll(&e)) {
        downs += e.type == RI_KEY_DOWN;
        ups += e.type == RI_KEY_UP;
    }
    int ok = downs == 300 && ups == 300;
    printf("  %-44s %s (%d down, %d up)\n", "300 taps at once", ok ? "ok" : "FAIL", downs, ups);
    fails += !ok;

    send(EV_KEY, KEY_W, 1); send(EV_SYN, SYN_REPORT, 0);
    send(EV_KEY, KEY_LEFTSHIFT, 1); send(EV_SYN, SYN_REPORT, 0);
    check("two keys held", "K17=1 K42=1 ");
    drop(0);
    check("pulled out: both let go", "K17=0 K42=0 ");

    printf(fails ? "input: %d FAILED\n" : "input: all passed\n", fails);
    return fails != 0;
}
