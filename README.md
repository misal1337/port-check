# Port Check v1.2

Shows what is plugged into a Windows PC over USB, Thunderbolt, USB4, DisplayPort and HDMI: the standard and speed
each link really runs at, what it could do, and whether the cable looks bad. One small exe, no installation, no
administrator rights. The list follows what is plugged in and out by itself. The app goes online only when you ask it to:
the update button asks GitHub for the newest release, and another button can fetch Apple's driver.

**[Download the newest version](https://github.com/misal1337/port-check/releases/latest)** (Windows 10 or 11, 64-bit; code-signed)

<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/screenshot-light.png">
  <img src="docs/screenshot-dark.png" width="560" alt="Port Check: a Thunderbolt network adapter, a keyboard, a mouse and a monitor, each with its standard and link speed">
</picture>

## What it reads

| | Speed shown | Where from |
|---|---|---|
| USB 1.1 to USB 3.2 Gen 2x2 | the live link: lane speed and lane count | Windows' USB hub driver, the device's own descriptors |
| Network adapters over USB and Thunderbolt | the live network link, beside the cable's own; the chip inside | Windows, the USB or PCI ID |
| Thunderbolt 1 to 5, USB4 | the most both ends can do ("up to"); Windows has no documented way to read the live rate | controller and bridge chips, Windows 11's USB4 devices |
| DisplayPort, also over USB-C | the live link with NVIDIA and Intel graphics; otherwise the least that carries the picture | NVAPI, Intel's control library, Windows |
| HDMI | the live link where the monitor's status registers can be read (NVIDIA); otherwise worked out from the picture | SCDC, EDID, Windows |
| Compression (DSC) | whether a DisplayPort or HDMI picture is compressed: read from the monitor with Intel graphics on DisplayPort, otherwise worked out from the picture and the link; not shown with AMD graphics | DPCD, NVAPI, SCDC |

iPhones and iPads that trust the PC also show the current and voltage arriving over the cable, read every five seconds
through Apple's own driver. If that is missing, a button in the phone's row downloads it from Apple (40 MB, checked against
a known fingerprint) and installs just that, not iTunes. They also show battery health, and who made the
battery and the screen: that goes by the first letters of the part's serial number, from lists repairers and owners have
collected, as Apple doesn't publish them. Nothing on the phone is changed.

The round half-filled button has a setting that blurs the last five characters of serial numbers, for screenshots.
Copied reports always cut them short.

## The cable test

Software can't measure a wire. The test keeps every link busy for ten seconds while you wiggle the cables, and looks
for what bad ones cause: dropouts, failed or changed answers, a link falling back to a slower speed, a monitor losing
its lock or counting errors. For USB drives it also reads a large file twice and compares it. Nothing is written.

Without any test, it points out devices that run slower than they can, that Windows can't identify, that draw too
much power, or that keep dropping out.

## Command line

`--report[=file]` writes the report as text; add `--test` to run the cable test first.
`--snap=folder [--dpi=N] [--demo]` saves pictures of the window.

## Building

`Source\build.ps1` (Zig as the C compiler) puts the exe in `release\unsigned`. `Source\test.ps1` runs the checks.

## Credits

Battery codes: the table in [mac-performance-monitor](https://github.com/Zesty0wl/mac-performance-monitor) (MIT), checked where
possible against Macs that name their battery's maker. Screen codes: [iDescriptor](https://github.com/iDescriptor/iDescriptor/pull/161)
and owners' reports on MacRumors and Chinese repair sites.
Model names of older devices: [Expo](https://github.com/expo/expo) (MIT).
Network chips: the [PCI ID database](https://pci-ids.ucw.cz/) (3-clause BSD).
Their licences are in [THIRD-PARTY.md](THIRD-PARTY.md).

Not affiliated with or endorsed by Apple, Intel or NVIDIA.

## How it's made

Written with Claude, Anthropic's AI assistant.

## Licence

[MIT](LICENSE)
