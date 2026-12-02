/*
 * video_ppm.c - host-only stand-in for video_drm.c.
 *
 * Pretends to be a panel of RDOOM_FAKE_PANEL=WxH (default 1200x1920, the
 * Touch Display 2 in its native portrait orientation) and writes frame
 * number RDOOM_FAKE_FRAME (default 1) to RDOOM_FAKE_OUT (default
 * frame.ppm). With RDOOM_FAKE_EVERY=N it keeps going and writes every Nth
 * frame after that, RDOOM_FAKE_COUNT (default 1) frames in total, and
 * RDOOM_FAKE_OUT may then contain a %d for the frame number. After the
 * last frame it raises SIGTERM so the program exits cleanly. Lets the
 * whole video path be checked on a PC with no DRM device.
 */
#include "video.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    rs_scaler sc;
    uint32_t pal[256];
    uint32_t *fb;
    int frame, target, every, remaining;
    const char *out;
} P;

void rv_default_config(rv_config *cfg, int src_w, int src_h)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->src_w = src_w;
    cfg->src_h = src_h;
    cfg->rotation = -1;
    cfg->fit = RS_FIT_ASPECT_4_3;
    const char *e;
    if ((e = getenv("RDOOM_ROTATE")) && *e)
        cfg->rotation = atoi(e);
    if ((e = getenv("RDOOM_FIT")) && *e)
        cfg->fit = strcmp(e, "square") == 0 ? RS_FIT_SQUARE : RS_FIT_ASPECT_4_3;
}

int rv_init(const rv_config *cfg)
{
    int pw = 1200, ph = 1920;
    const char *e = getenv("RDOOM_FAKE_PANEL");
    if (e)
        sscanf(e, "%dx%d", &pw, &ph);
    P.target = (e = getenv("RDOOM_FAKE_FRAME")) ? atoi(e) : 1;
    P.out = (e = getenv("RDOOM_FAKE_OUT")) ? e : "frame.ppm";
    P.every = (e = getenv("RDOOM_FAKE_EVERY")) ? atoi(e) : 0;
    P.remaining = (e = getenv("RDOOM_FAKE_COUNT")) ? atoi(e) : 1;
    if (P.remaining < 1)
        P.remaining = 1;
    int rot = cfg->rotation < 0 ? (ph > pw ? 90 : 0) : cfg->rotation;
    if (rs_setup(&P.sc, cfg->src_w, cfg->src_h, pw, ph, (rs_rotation)rot,
                 cfg->fit) < 0)
        return -1;
    P.fb = calloc((size_t)pw * ph, 4);
    if (!P.fb)
        return -1;
    rs_clear(&P.sc, P.fb, (size_t)pw * 4, 0xff000000u);
    return 0;
}

void rv_get_info(rv_info *i)
{
    memset(i, 0, sizeof(*i));
    i->phys_w = P.sc.phys_w; i->phys_h = P.sc.phys_h; i->refresh_hz = 60;
    i->log_w = P.sc.log_w; i->log_h = P.sc.log_h;
    i->scale_x = P.sc.scale_x; i->scale_y = P.sc.scale_y;
    i->off_x = P.sc.off_x; i->off_y = P.sc.off_y;
    i->rotation = P.sc.rotation;
    snprintf(i->connector, sizeof(i->connector), "FAKE-1");
}

void rv_set_palette(const uint8_t rgb[768])
{
    for (int i = 0; i < 256; i++)
        P.pal[i] = 0xff000000u | (uint32_t)rgb[i * 3] << 16 |
                   (uint32_t)rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2];
}

void rv_present(const uint8_t *src)
{
    rs_blit(&P.sc, P.fb, (size_t)P.sc.phys_w * 4, src, P.pal);
    if (++P.frame != P.target || P.remaining <= 0)
        return;
    char path[512];
    snprintf(path, sizeof(path), P.out, P.frame);
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", P.sc.phys_w, P.sc.phys_h);
        for (int i = 0; i < P.sc.phys_w * P.sc.phys_h; i++) {
            uint8_t rgb[3] = { P.fb[i] >> 16, P.fb[i] >> 8, P.fb[i] };
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
        fprintf(stderr, "video_ppm: wrote frame %d to %s\n", P.frame, path);
    }
    if (--P.remaining > 0 && P.every > 0)
        P.target += P.every;
    else
        raise(SIGTERM);
}

void rv_shutdown(void)
{
    rs_free(&P.sc);
    free(P.fb);
    P.fb = NULL;
}
