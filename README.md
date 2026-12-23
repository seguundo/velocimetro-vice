# Vice Speedometer for GTA VI

A speedometer with **speed, RPM and current gear**, in three styles you can switch in game.

> **Requires [Kerosene](https://github.com/ACDevkit/Kerosene).** This is a Kerosene addon and does nothing on its own.

**[Download the latest version](https://github.com/seguundo/velocimetro-vice/releases/latest)** · [Português](README.pt-BR.md)

![The three styles: Classic Gauges, 80s Digital and Minimalist](visuais.png)

*Illustration: the gauges are the mod's own, drawn over a simulated scene.*

## Styles

| Style | Look |
|---|---|
| **Classic Gauges** (default) | Two needle dials: speed on the big one, RPM and gear on the small one |
| **80s Digital** | Rising RPM bars and segment digits, like a dashboard from the era |
| **Minimalist** | No background: a big number, the gear and a thin RPM bar |

- **Four color themes:** Vice, Neon Blue, Classic White and Sport Red, in any style.
- **Damage light:** an engine icon that turns yellow, then red.
- **Shift lights**, and RPM that turns red near each vehicle's own redline.
- **Vehicle panels:** big tachometer on bikes, compass on boats, altimeter on aircraft.
- **Records:** top speed and best 0-100 km/h (0-60 mph) per model, kept until you close the game.
- **Startup sweep** when you get in.
- km/h or mph.
- Menu in English or Portuguese, following Kerosene's language.
- Shows when you get in a vehicle, hides on foot and in the pause menu.

## Requirements

- **Kerosene 0.13.5 or newer** (tested on 0.14.5-alpha)
- **GTA VI 1.0.2.1**. On any other game version, RPM and gear don't show.
- Tested on **Vodka**. Not tested yet on the other emulators Kerosene supports.

## Install

1. Install Kerosene and check that its menu opens in game.
2. Close the game.
3. Download the zip from [Releases](https://github.com/seguundo/velocimetro-vice/releases/latest) and copy `VelocimetroVice.asi` into the `mods` folder, next to `Kerosene.asi`.
4. Start the game and get in a vehicle.

To remove it, close the game and delete `VelocimetroVice.asi`.

## Settings

In the Kerosene menu:

- **Addons > Vice Speedometer:** style, colors, units, and a switch for each feature.
- **Settings > HUD Widgets:** position, size and opacity.

## Build

You only need [Zig](https://ziglang.org/download/) (built with 0.17.1). With `zig` on your PATH, run `compilar.bat`.

## License and credits

[MIT](LICENSE). Uses the addon API and parts of [Kerosene](https://github.com/ACDevkit/Kerosene), also MIT ([license](LICENCA-Kerosene.txt)). Pause detection uses addresses documented by [GTA-VI-Minimap-Speedometer](https://github.com/nvianin/GTA-VI-Minimap-Speedometer) (MIT). Made with help from Claude Code.

A fan project, not affiliated with Rockstar Games, Take-Two or the Kerosene authors.
