# Niri trackpad curves

Speed-dependent cursor movement and vertical two-finger scrolling for Niri on
Linux. Slow finger movements stay precise; fast movements travel farther. The
two curves can be tuned and disabled independently. This approximates a
MacBook-like response; it is not Apple's proprietary transfer function.

This project uses a small libinput adapter loaded **only into Niri**. It
changes pointer-motion and vertical finger-scroll deltas for the touchpad named
in `curve.conf`. Buttons, taps, palm rejection, horizontal scroll, mouse wheels,
other devices, and libinput's scroll end markers pass through unchanged. No
system library or Niri binary is replaced.

Tested on Fedora 44, Niri 26.04, and libinput 1.31 with a Lenovo Yoga Slim 7
14ILL10. It requires a Linux system with a systemd user `niri.service`,
Niri, libinput, GCC, and Make. Other hardware needs its own `device_name` and
usually its own `units_per_mm` value.

## At a glance

```mermaid
flowchart TD
  TP["Touchpad"] --> LI["libinput"]
  LI --> AD["curve adapter · C<br/>preloaded only into niri.service"]
  CF["curve.conf · scroll.conf"] --> AD
  AD -->|"pointer motion: speed curve"| NI["Niri"]
  AD -->|"vertical two-finger scroll: curve"| NI
  AD -.->|"taps, buttons, wheels, other devices: unchanged"| NI
```

## Install

Review the source and installer before running them. Install as your desktop
user; **do not use sudo**.

```sh
git clone https://github.com/F-N-LL/trackpad-curve.git
cd trackpad-curve
make test
./install.sh
```

The installer builds from source, checks for a systemd user Niri service,
installs into your home directory, preserves existing live config, and reloads
the systemd user manager. It never restarts Niri or logs you out. The library
is replaced atomically so a running session keeps its previous copy until
your next login.

Before logging out, edit `~/.config/niri/trackpad-curve.conf`:

```ini
device_name=SYNA2BA6:00 06CB:CFD8 Touchpad
units_per_mm=12
```

Set `device_name` to the exact `Device:` name shown by `libinput list-devices`
for your touchpad. You may need `sudo` **only for that read-only device query**;
the installer itself never needs it. The default name matches the machine used
to develop this project, so other devices will retain native movement until
configured. `units_per_mm` is the touchpad's X-axis coordinate resolution,
not screen DPI. The default `12` is correct for that machine. On another
touchpad, inspect `ABS_X` resolution with a device diagnostic tool such as
`evtest`, or tune it experimentally. A wrong value affects the curve's physical
speed calibration. The same target name controls both cursor and scroll.

Log out and back into Niri to load the adapter. You can then edit the live
config files; changes are read within about one second without another login.

## Tune and revert

Cursor settings are in `~/.config/niri/trackpad-curve.conf`. The defaults use
5 logical pixels/mm at slow speed and 28 at fast speed, transitioning between
10 and 150 mm/s. Vertical scroll settings are in
`~/.config/niri/trackpad-scroll.conf`. Its default multiplier rises from
0.25× native travel at slow speed to 0.9× at fast speed. Scroll thresholds
use native relative scroll units/second, not physical millimetres/second.

```sh
trackpad-curve status
trackpad-curve off
trackpad-curve on
trackpad-curve scroll-off
trackpad-curve scroll-on
```

`off` and `scroll-off` restore native behavior for just that curve. A missing
or invalid config also restores native behavior. To stop loading the adapter
at future logins, remove only
`~/.config/systemd/user/niri.service.d/20-trackpad-curve.conf`, run
`systemctl --user daemon-reload`, and log out and back in. Keep a keyboard or
mouse available when first testing a custom pointer curve.

## Development

```sh
make test
```

Tests cover the same-distance slow/fast response, device isolation, event
reuse, scroll end markers, reversal, live config changes, and config errors.
The C adapter resolves public libinput symbols at runtime and needs no
libinput development package. It uses `LD_PRELOAD` because Niri currently
exposes adaptive and flat acceleration profiles, but no custom curve setting.
Its constructor removes only this adapter from `LD_PRELOAD` before Niri starts
child applications; other preloads are preserved.

The installer assumes the Fedora-style `niri.service` session. Other Niri
launch arrangements need a different wrapper integration. Public API details:
[libinput pointer events](https://wayland.freedesktop.org/libinput/doc/latest/api/group__event__pointer.html)
and [Niri input configuration](https://niri-wm.github.io/niri/Configuration:-Input.html).

## Security

The installer runs without root, downloads no code, and writes only to the
current user's config and local directories. The adapter is native code loaded
into the compositor, so review updates and test them before installing. To
report a vulnerability privately, see [SECURITY.md](SECURITY.md).

Licensed under the [MIT License](LICENSE).
