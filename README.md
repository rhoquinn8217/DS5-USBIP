# DS5-USBIP

![platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-0078D6?logo=windows&logoColor=white)
![language](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![transport](https://img.shields.io/badge/transport-USB%2FIP-2ea44f)
![fork of CTM-Bridge/CTM-USBIP](https://img.shields.io/badge/fork%20of-CTM--Bridge%2FCTM--USBIP-lightgrey)

> **NOTICE:** Vibepollo can send a DualSense's audio-based rumble to clients
> built for it, but none of them runs on webOS. DS5-USBIP and
> [rhoquinn8217/aurora-tv](https://github.com/rhoquinn8217/aurora-tv) carry
> audio-based rumble and speaker audio from a webOS TV, with DS5-USBIP working
> alongside Vibepollo. Controllers need a bridging step, which can mostly be
> automated.

DS5-USBIP is a fork of [ciprianmisaila's
CTM-USBIP](https://github.com/CTM-Bridge/CTM-USBIP) that offers a DualSense
connected to a webOS TV a connection to a host PC over the network or the
internet, with native features: gyro, touchpad, **audio-based rumble** and
**speaker audio**.
This fork brings additional DualSense specific features, including
**microphone support on USB**, **DualSense Edge support** and
**[DS5Dongle](https://github.com/awalol/DS5Dongle)** support.

This fork also adds an optional host-side controller rebinder with
stick/gyro/touchpad-to-mouse pre-sets and an integrated virtual keyboard,
intended to let you drive the stream with only a controller, as well as switch
controller configs mid-game.

[rhoquinn8217/aurora-tv](https://github.com/rhoquinn8217/aurora-tv) on a webOS
TV is required to bridge DualSense controllers to DS5-USBIP.

Some webOS TVs do not support DualSense over Bluetooth. Use a USB port on
those, or a [DS5Dongle](https://github.com/awalol/DS5Dongle) to stay wireless.

## Start up guide

**Prerequisites**

| Requirement | Notes |
|:---|:---|
| **DualSense** | Your controller |
| **Windows** | Your host machine's operating system |
| **Moonlight-compatible host** | Streaming software on that Windows machine:<br>[Sunshine](https://github.com/LizardByte/Sunshine), [Apollo](https://github.com/ClassicOldSong/Apollo), [Vibepollo](https://github.com/Nonary/Vibepollo), [Vibeshine](https://github.com/Nonary/vibeshine), [Rubylight](https://github.com/RamazanKara/Rubylight), etc. |
| **[rhoquinn8217/aurora-tv](https://github.com/rhoquinn8217/DS5-USBIP/releases)** | The streaming client for your webOS TV/monitor |

**Set up rhoquinn8217/aurora-tv**

1. Set up your streaming host ([Vibepollo](https://github.com/Nonary/Vibepollo), [Rubylight](https://github.com/RamazanKara/Rubylight), [Vibeshine](https://github.com/Nonary/vibeshine), [Apollo](https://github.com/ClassicOldSong/Apollo) or [Sunshine](https://github.com/LizardByte/Sunshine)).
2. Download the rhoquinn8217/aurora-tv client `.ipk` from the [DS5-USBIP releases page](https://github.com/rhoquinn8217/DS5-USBIP/releases) and [install it on your webOS TV/monitor](https://www.reddit.com/r/MoonlightStreaming/comments/1s1cfb7/lg_tv_4k_120_fps_hdr_tutorial/).
3. Open rhoquinn8217/aurora-tv on your webOS TV then [pair and confirm your pin with your streaming host](https://www.joeysretrohandhelds.com/guides/vibepollo-setup-guide/).

**Set up DS5-USBIP**

1. Download the installer from the same [releases page](https://github.com/rhoquinn8217/DS5-USBIP/releases).
2. Run the installer.<br>
   *Note: installation includes the required
   [usbip-win2](https://github.com/vadimgrn/usbip-win2/releases) driver and will
   require a restart.*
3. Start DS5-USBIP. (It lives in the tray.)

**Stream, bridge and play**

1. Connect a DualSense to the television: via Bluetooth or USB port.
2. Start rhoquinn8217/aurora-tv on the television.
3. Start the stream to the host.
4. Your DualSense will bridge to the host automatically when the stream starts (after signing in if your PC starts locked).

> **Your DualSense is now natively connected to your host PC with gyro, adaptive triggers, speaker audio and audio-based haptics (mic supported if connected via USB).**

**(Optional) Set up DS5-USBIP controller rebind pre-sets**

1. Open DS5-USBIP in the tray and select **Open Controller Configs**.
2. Go through the tutorial or skip it.
3. Create a new **touchpad-to-mouse (DS5|DS4)** pre-set.
4. Drive Windows with only a controller.

*Note: DS5-USBIP can be set up, stopped and started through the same stream.*

## DS5-USBIP's Controller Configs

Controller configs have two uses: driving the Windows desktop with only the
controller, and custom button configurations for games. A config is a set of
rebinds for the buttons, sticks and touchpad. For the desktop, start from a
pre-set that moves the mouse with the stick, gyro or touchpad. Buttons can also
be set to shortcuts to bring up a virtual keyboard or switch between windows.
For games, make your own configs and switch between them with Quick Mode, before
or during a game.

Ways to open the Controller Configs window:

- **Select "Open Controller Configs" in the tray icon menu.**
- **Press the DualSense touchpad with two fingers, then keep one finger on
  it.**<br>
  Quick Mode opens and stays up while that finger rests there. Swipe your
  other finger up or down to change config. Lift off and it goes away.
- **Press the DualSense touchpad twice with two fingers.**<br>
  The window stays open after you lift off and switches to the mode you were
  using last.
- **Use the DS5-USBIP card in rhoquinn8217/aurora-tv's stream menu.**

## What this fork adds

In [ciprianmisaila](https://github.com/ciprianmisaila)'s Bluetooth path, report
packets are tunnelled over the network and straight to the controller, bypassing
the TV's own audio pathways, so a DualSense reaches the PC with its speaker,
rumble and adaptive triggers. ciprianmisaila's Bluetooth solution works cleanly
with the exception of the microphone, which is a limitation of webOS rather than
anything in that design.

This fork's goal is to build out the USB path, expand DualSense support and
provide a controller rebinder that gives you the ability to drive the stream
with only a controller.

| Addition | &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp; What it does |
|:---|:---|
| **DualSense audio over the TV's USB port** | A DualSense's speaker, audio-based rumble and microphone travel as isochronous audio on the controller's own audio interfaces, not as HID traffic. Bluetooth carries input and audio in one report stream that can be forwarded whole; USB splits the audio onto endpoints of its own. This fork rebuilds the pad as the composite device presenting those interfaces and carries the streams both ways, so the speaker, rumble and microphone behave as they would on a cable. |
| **DualSense Edge support** | The Edge's product ID was already recognised when listing devices, but DS5-USBIP rebuilt every DualSense from the same descriptor, so Windows saw a plain DualSense. The Edge differs by more than its product ID: a larger HID report descriptor, extra feature reports and different endpoint polling. This fork adds a descriptor for it, captured from the hardware's own kernel descriptor files, so Windows sees a DualSense Edge. |
| **DS5Dongle support** | A DS5Dongle presents itself over USB as a DualSense or DualSense Edge, so a wireless controller still reaches the PC with its speaker, rumble, adaptive triggers and microphone. Using a DS5Dongle is also an alternative to a wireless DualSense connected over Bluetooth; the difference is that over Bluetooth the microphone doesn't work, while through a DS5Dongle it does, since it connects through the TV's USB path. You also have access to the DS5Dongle features from various [community forks](https://github.com/awalol/DS5Dongle#community-fork). |
| **DS4Dongle support** | A [DS4Dongle](https://github.com/snipem/DS4Dongle) presents the DS4 paired to it over USB as a wired DS4 (CUH-ZCT2), so a wireless DS4 of either model reaches the PC with its speaker and headset audio. Identity comes from the controller's MAC address, so Auto Bridge and auto link follow the same controller whether it is connected via Bluetooth or with the DS4Dongle. Audio plays through the headset or the speaker without extra setup. |
| **Optional: controller rebinder and virtual keyboard** | A controller rebinder with stick, gyro and touchpad to mouse pre-sets. The pre-sets can be modified and saved, and a built-in virtual keyboard is available to the controller. The rebinder and the virtual keyboard both isolate the controller's input so a game does not receive it at the same time. |

> The webOS limitation: its input driver reads Bluetooth microphone audio from the
> DualSense as controller button inputs. The captured audio produces a flood of
> random inputs that can reach the host during a stream. The driver is
> system-locked, so a permanent fix needs root-level access. The USB path does
> not have this problem: microphone audio arrives on its own isochronous
> endpoint rather than inside the report stream, so nothing reads it as button
> presses.

## Why this exists

Before ciprianmisaila's ctm-bridge-webos/CTM-USBIP, a DualSense connected to a
USB port on a webOS TV could already send its input to a PC through the
streaming software, and Windows saw it as a device with gyro, touchpad and
adaptive triggers.
However, from a webOS TV it was limited in that it did not support audio-based
rumble, speaker audio or microphone.

USB/IP allows devices to fully connect to a host over a network or the internet,
providing the DualSense's audio features that currently no Moonlight client on webOS
has. However, a USB/IP client has to reach out over the network or internet to
the server that presents the device, but reaching out to a webOS TV is
difficult, especially over the internet.

DS5-USBIP resolves this issue by being a relay that runs on the host, waiting
for a webOS TV to make the request to connect a DualSense to it. It then uses
USB/IP to present the DualSense to the host as a native device, with gyro,
touchpad, audio-based rumble and speaker audio as if connected
directly to the PC.

Being a relay also made the controller rebinder and Controller Configs cheap to
add. Every report already passes through DS5-USBIP, so rebinding needed no new
plumbing. Having it run on the Windows host machine meant custom controller
rebindings could be stored and managed.

## Reporting problems

Report a bug in [Issues](https://github.com/rhoquinn8217/DS5-USBIP/issues), with
the form there. Questions, setup help and ideas go to
[Discussions](https://github.com/rhoquinn8217/DS5-USBIP/discussions).

## Screenshots

### Window modes

**Advanced Mode**

<a href="docs/images/ds5usbip-mode-advanced.png"><img src="docs/images/ds5usbip-mode-advanced.png" alt="Advanced mode" width="498"></a> <a href="docs/images/ds5usbip-section-gyro.png"><img src="docs/images/ds5usbip-section-gyro.png" alt="Advanced mode, the Gyro settings" width="498"></a>

**Simple Mode and Quick Mode**

<a href="docs/images/ds5usbip-mode-simple.png"><img src="docs/images/ds5usbip-mode-simple.png" alt="Simple mode" width="531"></a> <a href="docs/images/ds5usbip-mode-quick.png"><img src="docs/images/ds5usbip-mode-quick.png" alt="Quick mode" width="465"></a>

**Config preview**

<a href="docs/images/ds5usbip-simple-preview.png"><img src="docs/images/ds5usbip-simple-preview.png" alt="Simple mode with the config preview beside it" width="996"></a>

### Pre-sets and controller settings

<a href="docs/images/ds5usbip-preset-gyro.png"><img src="docs/images/ds5usbip-preset-gyro.png" alt="gyro-to-mouse pre-set" width="500"></a> <a href="docs/images/ds5usbip-controller-settings.png"><img src="docs/images/ds5usbip-controller-settings.png" alt="A controller's settings, with Device tag and Reset" width="496"></a>

### Tray icon menu

<a href="docs/images/ds5usbip-tray-devices.png"><img src="docs/images/ds5usbip-tray-devices.png" alt="Tray icon menu, Devices expanded" width="600"></a>

### Tutorial

<a href="docs/images/ds5usbip-tutorial-simple.png"><img src="docs/images/ds5usbip-tutorial-simple.png" alt="Simple tutorial" width="475"></a> <a href="docs/images/ds5usbip-tutorial-quick.png"><img src="docs/images/ds5usbip-tutorial-quick.png" alt="Quick tutorial" width="521"></a>

## Clean-room

**Load-bearing, not a formality.** All controller protocol here is derived from
this project's own observation (sysfs reads and on-wire captures), **not** from
third-party or kernel driver sources. ciprianmisaila's CTM-USBIP holds the same
line, and this fork continues it.

## Acknowledgements

- **[ciprianmisaila](https://github.com/ciprianmisaila)**: [CTM-USBIP](https://github.com/CTM-Bridge/CTM-USBIP)
  and [ctm-bridge-webos](https://github.com/CTM-Bridge/ctm-bridge-webos), which
  this is built on. The bridge itself, the map-driven translation pipeline, the
  USB/IP hosting and the DualSense audio work over Bluetooth are all
  ciprianmisaila's.
- **[usbip-win2](https://github.com/vadimgrn/usbip-win2)** by **vadimgrn**: the
  USB/IP client for Windows and its signed virtual host-controller driver.
- **[GamepadMotionHelpers](https://github.com/JibbSmart/GamepadMotionHelpers)** by
  **Jibb Smart** (MIT): the motion maths behind the gyro-to-mouse pre-sets,
  bundled in `third_party/`.
- **[DS5Dongle](https://github.com/awalol/DS5Dongle)** by **awalol**: the
  on-hardware reference the gyro report offsets and gate logic were ported from.

## License

[GNU General Public License v3.0](LICENSE) (GPL-3.0-or-later).

Copyright (C) 2026 Ciprian Teodor Misaila. Fork additions copyright (C) 2026
rhoquinn8217, under the same license.
