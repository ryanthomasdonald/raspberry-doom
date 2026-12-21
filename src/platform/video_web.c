/*
 * video_web.c - the browser's video (Emscripten): video.h on WebGL2.
 *
 * The frame goes up as it is, 8-bit indices in a one-channel texture;
 * the palette is a 256x1 texture, and a fragment shader looks each pixel
 * up in it. DOOM's 4:3 stretch (320x200 drawn on a 4:3 screen) is the
 * shader's too: the image is the largest 4:3 box that fits the canvas,
 * centred, at whole-pixel scales when the canvas allows (the site sizes
 * the canvas). Nothing here waits: the browser's frame callback paces
 * everything (requestAnimationFrame, the display's own rate).
 *
 * The canvas is Module.canvas (the page passes it in). No true-colour
 * path: the boot menu (rv_present32) isn't part of the web build.
 */
#include "video.h"
#include <emscripten.h>
#include <stdlib.h>
#include <string.h>

static rv_config C;
static int ok;

EM_JS(int, web_gl_init, (int w, int h), {
    var canvas = Module['canvas'];
    if (!canvas)
        return -1;
    var gl = canvas.getContext('webgl2', {
        alpha: false, antialias: false, depth: false, stencil: false,
        preserveDrawingBuffer: false, powerPreference: 'high-performance'
    });
    if (!gl)
        return -2;
    var vs = '#version 300 es\n' +
        'out vec2 uv;\n' +
        'void main() {\n' +
        '  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n' +
        '  uv = vec2(p.x, 1.0 - p.y);\n' +
        '  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n' +
        '}\n';
    var fs = '#version 300 es\n' +
        'precision mediump float;\n' +
        'uniform mediump usampler2D img;\n' +
        'uniform sampler2D pal;\n' +
        'in vec2 uv;\n' +
        'out vec4 colour;\n' +
        'void main() {\n' +
        '  ivec2 size = textureSize(img, 0);\n' +
        '  ivec2 at = clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);\n' +
        '  uint i = texelFetch(img, at, 0).r;\n' +
        '  colour = texelFetch(pal, ivec2(int(i), 0), 0);\n' +
        '}\n';
    function shader(type, src) {
        var s = gl.createShader(type);
        gl.shaderSource(s, src);
        gl.compileShader(s);
        if (!gl.getShaderParameter(s, gl.COMPILE_STATUS))
            console.error('rdoom: shader: ' + gl.getShaderInfoLog(s));
        return s;
    }
    var prog = gl.createProgram();
    gl.attachShader(prog, shader(gl.VERTEX_SHADER, vs));
    gl.attachShader(prog, shader(gl.FRAGMENT_SHADER, fs));
    gl.linkProgram(prog);
    if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
        console.error('rdoom: link: ' + gl.getProgramInfoLog(prog));
        return -3;
    }
    gl.useProgram(prog);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);

    var img = gl.createTexture();
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, img);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.R8UI, w, h);
    var pal = gl.createTexture();
    gl.activeTexture(gl.TEXTURE1);
    gl.bindTexture(gl.TEXTURE_2D, pal);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, 256, 1);
    gl.uniform1i(gl.getUniformLocation(prog, 'img'), 0);
    gl.uniform1i(gl.getUniformLocation(prog, 'pal'), 1);
    gl.bindVertexArray(gl.createVertexArray());
    var g = { gl: gl, w: w, h: h, pal: new Uint8Array(1024), devW: 0, devH: 0 };
    Module['rdoomGL'] = g;
    /* The canvas's size in real screen pixels. A page may magnify it with
     * CSS zoom or transforms, which clientWidth doesn't count: the
     * observer's device-pixel box is exact (Chrome, Firefox); elsewhere
     * the rendered box times the pixel ratio. */
    if (window.ResizeObserver) {
        g.observer = new ResizeObserver(function (entries) {
            var e = entries[entries.length - 1];
            var b = e.devicePixelContentBoxSize && e.devicePixelContentBoxSize[0];
            if (b) {
                g.devW = b.inlineSize;
                g.devH = b.blockSize;
            } else {
                var rc = canvas.getBoundingClientRect();
                var dpr = window.devicePixelRatio || 1;
                g.devW = Math.round(rc.width * dpr);
                g.devH = Math.round(rc.height * dpr);
            }
        });
        try {
            g.observer.observe(canvas, { box: 'device-pixel-content-box' });
        } catch (e) {
            g.observer.observe(canvas);
        }
    }
    return 0;
});

EM_JS(void, web_gl_palette, (const uint8_t *rgb), {
    var g = Module['rdoomGL'];
    var p = g.pal;
    for (var i = 0; i < 256; i++) {
        p[i * 4] = HEAPU8[rgb + i * 3];
        p[i * 4 + 1] = HEAPU8[rgb + i * 3 + 1];
        p[i * 4 + 2] = HEAPU8[rgb + i * 3 + 2];
        p[i * 4 + 3] = 255;
    }
    var gl = g.gl;
    gl.activeTexture(gl.TEXTURE1);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 256, 1, gl.RGBA, gl.UNSIGNED_BYTE, p);
});

EM_JS(void, web_gl_present, (const uint8_t *src), {
    var g = Module['rdoomGL'];
    var gl = g.gl;
    var canvas = gl.canvas;
    /* the canvas's own pixels follow its size on the page */
    var cw = g.devW, ch = g.devH;
    if (!cw || !ch) {
        var rc = canvas.getBoundingClientRect();
        var dpr = window.devicePixelRatio || 1;
        cw = Math.round(rc.width * dpr);
        ch = Math.round(rc.height * dpr);
    }
    cw = Math.max(1, cw);
    ch = Math.max(1, ch);
    if (canvas.width !== cw || canvas.height !== ch) {
        canvas.width = cw;
        canvas.height = ch;
    }
    /* the largest 4:3 box, whole-pixel scales of 320x240 when it fits */
    var bw, bh;
    var k = Math.floor(Math.min(cw / 320, ch / 240));
    if (k >= 1 && (k + 1) * 320 > cw && (k + 1) * 240 > ch &&
        (cw - k * 320) <= cw * 0.1 && (ch - k * 240) <= ch * 0.1) {
        bw = k * 320; bh = k * 240;
    } else if (cw * 3 > ch * 4) {
        bh = ch; bw = Math.round(ch * 4 / 3);
    } else {
        bw = cw; bh = Math.round(cw * 3 / 4);
    }
    gl.viewport(0, 0, cw, ch);
    gl.clearColor(0, 0, 0, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.viewport((cw - bw) >> 1, (ch - bh) >> 1, bw, bh);
    gl.activeTexture(gl.TEXTURE0);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, g.w, g.h, gl.RED_INTEGER,
                     gl.UNSIGNED_BYTE, HEAPU8.subarray(src, src + g.w * g.h));
    gl.drawArrays(gl.TRIANGLES, 0, 3);
});

void rv_default_config(rv_config *cfg, int src_w, int src_h)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->src_w = src_w;
    cfg->src_h = src_h;
    cfg->fit = RS_FIT_ASPECT_4_3;
    cfg->vsync = 1;
}

int rv_init(const rv_config *cfg)
{
    C = *cfg;
    int r = web_gl_init(C.src_w, C.src_h);
    if (r != 0) {
        emscripten_log(EM_LOG_ERROR, "rdoom: no WebGL2 (%d)", r);
        return -1;
    }
    ok = 1;
    return 0;
}

void rv_get_info(rv_info *i)
{
    memset(i, 0, sizeof(*i));
    int w = EM_ASM_INT({ return Module['canvas'] ? Module['canvas'].width : 0; });
    int h = EM_ASM_INT({ return Module['canvas'] ? Module['canvas'].height : 0; });
    i->phys_w = i->log_w = w;
    i->phys_h = i->log_h = h;
    i->refresh_hz = 60;
    i->refresh_mhz = 60000;
    i->img_w = w;
    i->img_h = h;
    i->scale_x = i->scale_y = 1;
    i->vsync = 1;
    strcpy(i->connector, "WebGL2");
    strcpy(i->monitor, "browser");
}

void rv_set_palette(const uint8_t rgb[768])
{
    if (ok)
        web_gl_palette(rgb);
}

void rv_present(const uint8_t *src)
{
    if (ok)
        web_gl_present(src);
}

/* ---- the page's controls (exported: Module._rdoom_web_stop, ...) ----
 * stop: the window closed: no more frames, sound off, the GL context and
 * observers let go (the module can then be dropped; a new one starts a
 * new game). pause: the window minimized (1) or back (0). */
EM_JS(void, web_gl_release, (void), {
    var g = Module['rdoomGL'];
    if (!g)
        return;
    if (g.observer)
        g.observer.disconnect();
    var lose = g.gl.getExtension('WEBGL_lose_context');
    if (lose)
        lose.loseContext();
    if (document.pointerLockElement === g.gl.canvas)
        document.exitPointerLock();
    Module['rdoomGL'] = null;
});

EM_JS(void, web_audio_pause, (int paused), {
    var A = Module['rdoomAudio'];
    if (!A)
        return;
    A.paused = !!paused;
    if (paused)
        A.ctx.suspend();
    else
        A.ctx.resume();
});

extern void ra_shutdown(void);

EMSCRIPTEN_KEEPALIVE
void rdoom_web_stop(void)
{
    emscripten_cancel_main_loop();
    ra_shutdown();
    web_gl_release();
    ok = 0;
}

EMSCRIPTEN_KEEPALIVE
void rdoom_web_pause(int paused)
{
    if (paused) {
        emscripten_pause_main_loop();
        EM_ASM({
            var g = Module['rdoomGL'];
            if (g && document.pointerLockElement === g.gl.canvas)
                document.exitPointerLock();
        });
    } else {
        emscripten_resume_main_loop();
    }
    web_audio_pause(paused);
}

void rv_present32(const uint32_t *src) { (void)src; }
void rv_wait_ready(void) {}
void rv_shutdown(void) { ok = 0; }
void rv_set_overlay(const uint32_t *ov, int w, int h) { (void)ov; (void)w; (void)h; }

void rv_get_timing(rv_timing *t)
{
    memset(t, 0, sizeof(*t));
    t->bands = 1;
}
