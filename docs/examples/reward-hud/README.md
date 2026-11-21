# Reward HUD

A standalone C11 loadout screen for RMGui v0.11.2. The released library owns
layout, button input, tracks, particles and drawing. The host supplies the
font, RGBA framebuffer, clock, input events and repaint schedule.

[Download the v0.11.2 Linux native archive](https://git.youssefamahmoud.com/mindfather/rmgui/releases/download/v0.11.2/rmgui-0.11.2-native-b23c290a0694.tar.gz)
and unpack it. Pass its extracted directory as `PACKAGE`. Set `FONT` to
[Noto Sans Regular](https://git.youssefamahmoud.com/mindfather/rmgui/raw/tag/v0.11.2/assets/fonts/NotoSans-Regular.ttf)
or the repository copy at `assets/fonts/NotoSans-Regular.ttf`. Run these
commands from this directory.

## Play

```sh
sh build.sh "$PACKAGE" /tmp/reward-hud --window
/tmp/reward-hud "$FONT" --play
```

The optional window uses SDL2 and `pkg-config`. It is not needed for replay.

| Control | Result |
| --- | --- |
| Click Bolt drive | Locked: the card shakes without changing its layout. |
| Click Ion link or Nova core | Equip, pop, gain charge, then send confetti outward from several points along each card edge. Try Nova while the first meter spring is moving. |
| Left/Right or Tab/Shift+Tab; Enter/Space | Move focus; equip the focused card. |
| T | Switch between Orbital glass and Relay hardware. |
| M | Toggle reduced motion. Complete the same application action without confetti. |
| Escape | Close the window. |

## Play in a browser

On the assembled project site, open `/reward-hud/`. The browser runs the
same C HUD and painter as the SDL window, using the released Wasm archive.
Use the Face and Reduce motion controls or their keyboard shortcuts; the
browser starts with your system motion preference.

Watch **Painted frames** stop when the HUD settles. Turn on **Repaint
entire HUD** and repeat a click to compare the submitted area. The host
counts only its Canvas writes; these numbers don't measure GPU/compositor
work or frame time.

To build just the browser program, use Emscripten 6.0.9 and pass the
unpacked [v0.11.2 Wasm archive](https://git.youssefamahmoud.com/mindfather/rmgui/releases/download/v0.11.2/rmgui-0.11.2-wasm-b23c290a0694.tar.gz):

```sh
sh build-web.sh "$WASM_PACKAGE" /tmp/reward-hud-web
```

The site builder adds the HTML, font and licenses.

## Reproduce a frame

```sh
sh build.sh "$PACKAGE" /tmp/reward-hud
mkdir /tmp/hud-frames
/tmp/reward-hud "$FONT" reward.trace 1 7 /tmp/hud-frames
```

`1` is the pixel scale (`2` also works); `7` is the unsigned particle seed.
The frame directory must be empty; omit it for receipts only. A frame at
40 ms × frame number is written as numbered PPM. A `mark` prints semantic
state and a hash of the full RGBA frame at the exact marked time.

| Trace record | Meaning |
| --- | --- |
| `160 down 100 130`, `210 up 100 130` | Click at a logical pixel. `move X Y` and `leave` work too. |
| `400 right`, `480 enter` | Send a key. `left`, `theme` and `motion` use the same input handler as the window. |
| `928 resize 560 300` | Resize in logical pixels. |
| `960 focus-out`, `1024 focus-in` | Leave and return to the window. |
| `992 mark unfocused` | Print a named checkpoint. |
| `2016 end` | Stop replay. |

For a bug report, attach the trace and name the first failing mark or frame.
Include the RMGui tag, font, scale and seed. Use the same build and assets
for byte-identical CPU replay; this is not a cross-renderer pixel guarantee.
Replay also verifies that clipped repaint matches full repaint, including
at rest. The `repaints` counts describe the trace, not frame time.

To regenerate the isolated GIF from the same trace (ImageMagick 7):

```sh
sh capture.sh "$PACKAGE" "$FONT" /tmp/reward.gif
```

## Where to change it

| File | Change here |
| --- | --- |
| `hud.c` | Card charge gain, motion timing and amplitude, and confetti origins and trajectories. |
| `faces.c` | Face layers, state masks and colors. Rounded glass vs stepped hardware changes the paint recipe, not the input or layout. |
| `paint.c` | Card painting, with the confetti layer behind both card faces and labels. |
| `window.c` / `replay.c` | Live input and display vs deterministic input and pixel comparison. |
| `browser.c` / `browser.mjs` | Link the same C model to DOM input, a host clock and a dirty Canvas upload. |

The two faces are C tables. Change their colors, insets and radii there;
this example does not load themes or artwork files at runtime. The footprint
is explicit: six layout nodes, one track slot per card plus one for the
meter, and 48 particle slots. The framebuffer and loaded font have their own
allocations. No UI paint is scheduled while the window is idle.
