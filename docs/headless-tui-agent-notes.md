# Headless/TUI Agent Notes

This document describes the rework done on branch `headless-tui` relative to upstream `master` (`f5be6cd10c`), focused on a hosted headless target with terminal UI and non-SDL audio output options.

## Scope

- Add a hosted `headlessapp` target and build wiring.
- Keep Rockbox core playback pipeline (`codec -> dsp -> pcmbuf`) intact.
- Add terminal-driven TUI for list/menu and WPS views.
- Add keyboard input backend for hosted headless runtime.
- Add file/browser startup and audio output runtime controls via environment variables.

## Branch/Commits

- `16c462eaf0`: initial hosted headless target with autoplay and WAV backend.
- `eb531f6397`: playback control and install workflow improvements.
- `944a809130`: headless playback defaults and buffer tuning.
- `b8cf6c133f`: TUI mode with menu and WPS controls.
- `917735a53b`: auto-`aplay` output mode and default restoration.

## Major Runtime Behavior Changes

- `ROCKBOX_HEADLESS_TUI=1` switches from autoplay loop into interactive root menu flow.
- Terminal keyboard events are translated into Rockbox button events.
- List/menu screens render as text in terminal.
- WPS has a dedicated text view with status/title/artist/album/progress.
- Optional audio output modes:
- default WAV file output.
- raw PCM to file/FIFO via `ROCKBOX_HEADLESS_PCM_PIPE`.
- auto-spawn `aplay` via `ROCKBOX_HEADLESS_APLAY=1`.
- `ROCKBOX_HEADLESS_START_DIR` sets initial file browser directory at startup.

## Key Bindings (Headless TUI)

- Navigation:
- `j/k` or arrows: down/up.
- `h` or left: back/cancel.
- `l` or right: enter/ok.
- `Enter` or `Space`: select.
- `m`: menu/context.
- `q`: back.
- Global shortcut:
- `x`: jump to WPS (`ACTION_TREE_WPS`) from non-WPS contexts.
- WPS:
- `Space`/`Enter`: play/pause.
- `h/l` (left/right): prev/next (seek on repeat path).
- `n/p`: volume up/down.
- `q`: browse/back from WPS.
- `m`: WPS menu.
- `x`: WPS context menu.

## Environment Variables

- `ROCKBOX_HEADLESS_TUI`
- `1` enables interactive text UI.
- `ROCKBOX_HEADLESS_PLAYLIST`
- playlist path for autoplay mode (non-TUI mode).
- `ROCKBOX_HEADLESS_MP3`
- single-file fallback for autoplay mode.
- `ROCKBOX_HEADLESS_START_DIR`
- initial file browser directory in TUI mode.
- `ROCKBOX_HEADLESS_STATS`
- periodic playback/buffer diagnostics.
- `ROCKBOX_HEADLESS_WAV`
- output WAV path (default mode).
- `ROCKBOX_HEADLESS_PCM_PIPE`
- raw PCM output destination (`-`, file, or FIFO path).
- `ROCKBOX_HEADLESS_APLAY`
- `1` auto-spawns `aplay` and streams raw PCM to it.
- `ROCKBOX_HEADLESS_KEY_DEBUG`
- key decoding logs to stderr for input debugging.

## Files Changed vs `master`

- `apps/SOURCES`
- `apps/codec_thread.c`
- `apps/gui/bitmap/list.c`
- `apps/gui/skin_engine/skin_display.c`
- `apps/keymaps/keymap-headless.c`
- `apps/main.c`
- `firmware/SOURCES`
- `firmware/export/config.h`
- `firmware/export/config/headlessapp.h`
- `firmware/target/hosted/filesystem-app.c`
- `firmware/target/hosted/headless/app/adc-target.h`
- `firmware/target/hosted/headless/app/button-target.h`
- `firmware/target/hosted/headless/app/powermgmt-target.h`
- `firmware/target/hosted/headless/app/system-target.h`
- `firmware/target/hosted/headless/button-headless.c`
- `firmware/target/hosted/headless/headless.make`
- `firmware/target/hosted/headless/lcd-headless.c`
- `firmware/target/hosted/headless/pcm-headless.c`
- `firmware/target/hosted/headless/system-headless.c`
- `tools/configure`
- `tools/headless/headless.c`
- `tools/headless/headless.make`
- `tools/headless/headless_stubs.c`
- `tools/headless/kernel-headless.c`
- `tools/root.make`

## Current Known Limitations

- Database/tagcache is currently disabled again in `headlessapp` config.
- The "Start File Browser at" setting is not intended to be edited interactively in this TUI flow; use `ROCKBOX_HEADLESS_START_DIR`.
- TUI rendering is intentionally minimal and does not attempt skin/theme parity with bitmap UI.

## Quick Start

Build:

```sh
cd /home/mp/codex/rockbox/build
make -j"$(nproc)"
```

Run with TUI + auto aplay:

```sh
ROCKBOX_HEADLESS_TUI=1 ROCKBOX_HEADLESS_APLAY=1 ./rockbox-headless
```

Run with TUI + specific file browser start directory:

```sh
ROCKBOX_HEADLESS_TUI=1 \
ROCKBOX_HEADLESS_START_DIR="/home/mp/Musik/The Marvelous Real" \
./rockbox-headless
```
