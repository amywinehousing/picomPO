# picomPO

A Picom v13 build for mixed-refresh X11 desktops, based on upstream commit
`244c7957`. The modified XRender backend uses X Present to schedule updates
separately for each display controller. The desktop is still composited as one
scene. The tested layout uses a 60 Hz Samsung on the left and a 144 Hz MSI on
the right, both at 1920×1080.

## Run the included build

The executable in `bin/picom` was built on x86-64 Void Linux with glibc.
It uses shared libraries. Run `ldd ./bin/picom` to check for missing libraries
on another machine. The daily launcher also needs Python 3, libX11 and
`nvidia-settings` for the tested NVIDIA setup.

From the folder containing this README, run these commands as your desktop user
in an X11 session with no other compositor active.

```sh
./bin/picom --version
./picom-daily --check
./picom-daily
```

The check previews the selected command and NVIDIA mode without applying changes.
For the tested layout, look for `PICOM_DEBUG=per_output_present` and the path to
this folder's `bin/picom`. If the check reports an active compositor, exit it
before starting picomPO.

The launcher temporarily enables NVIDIA ForceCompositionPipeline on both
displays, preserves the selected refresh rates and runs Picom in the foreground.
It reads your usual Picom configuration and overrides the backend and VSync
settings on the command line. Press **Ctrl+C** to stop. The launcher restores
the previous NVIDIA mode on exit if the applied mode is still active.

The launcher checks for two 1920×1080 displays at offsets +0+0 and +1920+0.
If the layout does not match, NVIDIA mode information is unavailable or the
local binary is missing, the launcher falls back to `/usr/bin/picom`. Keep
system Picom installed if you want that fallback.

### Run without changing NVIDIA settings

Use the following command to run the local build directly on X11. This also
works for trying other layouts. Tearing can still occur with the NVIDIA
composition pipeline disabled.

```sh
PICOM_DEBUG=per_output_present ./bin/picom --backend xrender --vsync --log-level info
```

Look for a separate `Per-output Present CRTC` line for each display controller.
If the server cannot support this mode, Picom can fall back to ordinary XRender.

### Start with dwm

If this folder is at `~/Documents/investigation/picomPO`, replace the current
Picom launch and following PID tracking line in `~/src/rice/post/session`
with the following two lines. Keep the preceding `wm=$!` line.

```sh
"$HOME/Documents/investigation/picomPO/picom-daily" --log-file "$state_dir/picom.log" &
pids="$pids $wm $!"
```

Adjust the path if you move the folder. Keep only one compositor startup entry.
To switch back, restore the previous two lines and start a new session.

## Build from source

The patched source and Meson files are in `source/`. No Git checkout or
separate patch is required. On Void Linux, install the build dependencies
once with an account that can use doas.

```sh
doas xbps-install -S base-devel meson ninja pkg-config python3 xorgproto \
  libX11-devel libxcb-devel xcb-util-devel xcb-util-image-devel \
  xcb-util-renderutil-devel pixman-devel libev-devel libconfig-devel \
  libepoxy-devel pcre2-devel dbus-devel uthash
```

Run the build as your normal user from the folder containing this README.

```sh
./build.sh
./bin/picom --version
```

The script builds an optimized, stripped executable in a temporary directory
and replaces only `bin/picom` in this folder. It uses four compile jobs by
default. Use `JOBS=2 ./build.sh` to lower memory usage. The build does not
install system files, edit session startup or restart a running compositor.
Restart the launcher when you want to use the new executable.

## Run the unit tests

```sh
meson setup build-tests source --wrap-mode=nodownload -Dunittest=true -Dcompton=false
meson test -C build-tests --print-errorlogs
```

The tests include damage crossing the monitor boundary and stale presentation
events. Checking visible tearing and actual refresh cadence requires real displays.

## Source and credits

The per-display implementation is in `source/src/backend/xrender/output_present.c`
and `output_present.h` alongside the XRender backend. See [COPYING](source/COPYING),
[LICENSES](source/LICENSES/) and [CONTRIBUTORS](source/CONTRIBUTORS) for Picom's
license texts and credits. Upstream code references include
[RTKit](https://github.com/heftig/rtkit/blob/master/rtkit.c),
[Mozilla's Bézier implementation](https://searchfox.org/mozilla-central/rev/5da2d56d12/servo/components/style/bezier.rs)
and [shader dithering](https://www.shadertoy.com/view/7sfXDn).
