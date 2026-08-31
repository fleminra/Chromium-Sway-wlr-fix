/*
 * sway_wlr_fix.c
 *
 * LD_PRELOAD shim to prevent sway from crashing when wlroots' render pass
 * receives an out-of-bounds texture draw call (e.g. triggered by Chrome/
 * Chromium on wlroots 0.18 / sway 1.10.x).
 *
 * The upstream assert in render/pass.c:
 *   assert(box->x >= 0 && box->y >= 0 &&
 *          box->x + box->width  <= options->texture->width &&
 *          box->y + box->height <= options->texture->height)
 *
 * ...is replaced here with a guard that drops the draw call and logs a
 * warning via syslog instead of aborting the compositor.
 *
 * Build:
 *   gcc -O2 -shared -fPIC -o sway_wlr_fix.so sway_wlr_fix.c -ldl
 *
 * Use:
 *   LD_PRELOAD=/path/to/sway_wlr_fix.so sway
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <stddef.h>
#include <stdint.h>
#include <syslog.h>

/* Minimal struct mirrors matching wlroots 0.18 layout. */

struct wlr_texture_impl;  /* opaque */
struct wlr_renderer;      /* opaque */
struct wlr_render_pass;   /* opaque */

struct wlr_texture {
    const struct wlr_texture_impl *impl;
    uint32_t width, height;
    struct wlr_renderer *renderer;
};

struct wlr_fbox {
    double x, y, width, height;
};

struct wlr_box {
    int x, y, width, height;
};

struct wlr_render_texture_options {
    struct wlr_texture *texture;
    struct wlr_fbox src_box;
    struct wlr_box dst_box;
    /* remaining fields omitted; we only inspect the above */
};

void wlr_render_pass_add_texture(struct wlr_render_pass *render_pass,
        const struct wlr_render_texture_options *options) {
    static void (*real)(struct wlr_render_pass *,
                        const struct wlr_render_texture_options *) = NULL;
    if (!real) {
        real = dlsym(RTLD_NEXT, "wlr_render_pass_add_texture");
    }

    const struct wlr_texture *tex = options->texture;
    const struct wlr_fbox *src = &options->src_box;

    /* Mirror the upstream assertion (render/pass.c:23) as a guard: drop
     * invalid draw calls instead of aborting the compositor.
     *
     * wlroots only validates src_box when it is non-empty (width > 0 &&
     * height > 0); an all-zero src_box means "use the full texture" and
     * is passed through without checking.  dst_box holds screen coordinates
     * and is unrelated to the texture dimensions — do not check it here. */
    if (src->width > 0 && src->height > 0) {
        if (!(src->x >= 0 && src->y >= 0 &&
              src->x + src->width  <= (double)tex->width &&
              src->y + src->height <= (double)tex->height)) {
            syslog(LOG_WARNING,
                   "sway-wlr-fix: dropping out-of-bounds texture draw "
                   "(src_box=%.0f,%.0f %.0fx%.0f  texture=%ux%u)",
                   src->x, src->y, src->width, src->height,
                   tex->width, tex->height);
            return;
        }
    }

    real(render_pass, options);
}
