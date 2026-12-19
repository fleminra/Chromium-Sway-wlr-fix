# sway-wlr-fix

An `LD_PRELOAD` shim that prevents sway from crashing when Chrome or Chromium
triggers an out-of-bounds texture draw call in wlroots.

## The bug

On Debian 13 (trixie), with sway 1.10.1 and wlroots 0.18.2, Chrome/Chromium
running in native Wayland mode can crash sway, taking all running applications
with it. Reported triggers include right-clicking, scrolling, toggling
fullscreen, resizing windows, and loading a page with a very long title. Other
applications can trigger it too.

The crash is a hard assertion in wlroots' `render/pass.c`:

```
sway: render/pass.c:23: wlr_render_pass_add_texture:
Assertion `box->x >= 0 && box->y >= 0 &&
           box->x + box->width  <= options->texture->width &&
           box->y + box->height <= options->texture->height' failed.
```

Because this is an `assert()`, it calls `abort()` and takes down the
compositor immediately. At least two separate bugs lead to it:

1. **sway: very long window titles.** In `sway_text_node.c`, `max_width` was
   applied to the source box used for rendering, but not to the Cairo surface
   backing it. A long enough title needs a surface wider than Cairo allows, so
   `cairo_image_surface_create` fails. Sway keeps the texture of the previous,
   shorter title but has already enlarged the source box, which no longer fits
   inside that texture. Fixed by sway commit
   [`8a60f30`](https://github.com/swaywm/sway/commit/8a60f30423813f9c0938e1605939db71310c7b50),
   released in sway 1.11.
2. **wlroots: rounding with fractional scaling.** With an output scale such as
   1.25, the floating-point sum `x + width` can come out very slightly larger
   than the texture, and the assertion fails on a valid draw. Fixed by wlroots
   commit
   [`a08acfc`](https://gitlab.freedesktop.org/wlroots/wlroots/-/commit/a08acfcee0261ae9b084c217dd70dd52eea2904a),
   released in wlroots 0.19.1.

As of 2026-12-19, trixie has neither fix. See:

- https://bugs.debian.org/1132243 (the wlroots bug in trixie; open, with a patch)
- https://github.com/swaywm/sway/issues/8194
- https://github.com/swaywm/sway/issues/8932

## The fix

This shim interposes `wlr_render_pass_add_texture` from `libwlroots-0.18`
via `LD_PRELOAD`. Instead of letting the assertion fire, it validates the
bounding box first and silently drops the draw call if it is invalid, logging
a warning to syslog. The result is a rendering glitch (a window title or
surface that isn't drawn) rather than a compositor crash. It guards against
both bugs, since they reach the same assertion.

The proper fixes are the two upstream commits above. If you can rebuild the
sway and wlroots packages with them, do that instead. This shim is a stop-gap
until fixed packages are available in trixie.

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

Once trixie has both fixes (in stable updates to its sway and wlroots
packages), or after upgrading to a release with sway 1.11 or later and
wlroots 0.19.1 or later, this shim can be retired. It only applies to
`libwlroots-0.18`. Check with:

```bash
apt-cache policy sway libwlroots-0.18
apt changelog sway
apt changelog libwlroots-0.18
```

## Licence

MIT; see [LICENSE](LICENSE).
