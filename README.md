# sway-wlr-fix

An `LD_PRELOAD` shim that prevents sway from crashing when Chrome or Chromium
triggers an out-of-bounds texture draw call in wlroots.

## The bug

Sway 1.10.x (with wlroots 0.18) crashes when Chrome/Chromium — running in
native Wayland mode — performs certain operations: right-clicking, toggling
fullscreen, resizing windows, or loading a page with a very long title. The
crash kills the entire compositor, taking all running applications with it.

The root cause is in `sway_text_node.c`: `max_width` was applied to the source
box used for rendering, but not to the Cairo surface backing it. This allows
the Cairo surface to grow to arbitrarily large dimensions, which then causes
`cairo_image_surface_create` to fail. Sway proceeds to use the resulting
invalid surface as a texture, and wlroots catches the inconsistency with a
hard assertion in `render/pass.c`:

```
sway: render/pass.c:23: wlr_render_pass_add_texture:
Assertion `box->x >= 0 && box->y >= 0 &&
           box->x + box->width  <= options->texture->width &&
           box->y + box->height <= options->texture->height' failed.
```

Because this is an `assert()`, it calls `abort()` and takes down the
compositor immediately.

The fix was committed to sway upstream (commit `8a60f30`) and released in
sway 1.12. Debian trixie ships sway 1.10.1 and, as a now-stable release, is
unlikely to receive a package update to 1.12. A targeted patch to 1.10.1 is
possible via the stable-updates process, but there is no sign of that
happening promptly either. See:

- https://github.com/swaywm/sway/issues/8194
- https://github.com/swaywm/sway/issues/8932
- https://bugs.debian.org/1115160

## The fix

This shim interposes `wlr_render_pass_add_texture` from `libwlroots-0.18`
via `LD_PRELOAD`. Instead of letting the assertion fire, it validates the
bounding box first and silently drops the draw call if it is invalid, logging
a warning to syslog. The result is at worst a momentary rendering glitch
rather than a compositor crash.

The fix belongs in sway/wlroots, not here. This shim is a stop-gap until a
fixed package is available in trixie.

## Files

```
sway_wlr_fix.c    source
sway-launch.sh    wrapper script: sets LD_PRELOAD and execs sway
```

`sway_wlr_fix.so` is the compiled shim. It is not checked in — build it
locally (see below) and rebuild it if wlroots is upgraded.

## Build

```bash
gcc -O2 -shared -fPIC -o sway_wlr_fix.so sway_wlr_fix.c -ldl
```

Requires no special headers. If you want to rebuild against the installed
wlroots headers for verification, install `libwlroots-0.18-dev` first (you
may also need `libgbm-dev` from trixie-backports to satisfy its dependencies).

## Usage

Replace your usual sway invocation with the wrapper:

```bash
./sway-launch.sh
```

The wrapper does nothing more than:

```sh
exec env LD_PRELOAD=sway_wlr_fix.so sway "$@"
```

All arguments and redirections work as normal.

To confirm the shim is loaded in a running sway session:

```bash
grep -c sway_wlr_fix /proc/$(pidof sway)/maps
```

When an invalid draw call is intercepted, a line like this appears in the
journal:

```
sway-wlr-fix: dropping out-of-bounds texture draw (src_box=0,0 1920x24  texture=0x0)
```

Check with: `journalctl -f`

## When to remove this

Once a fixed sway package is available in trixie (either a 1.10.x stable
update or a 1.12 backport), this shim can be retired. Check with:

```bash
apt-cache policy sway
```
