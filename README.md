# gothic-union-visuals

Light, weather, water and plants for *Gothic I*, *Gothic II: Night of the Raven* and *The Chronicles of Myrtana: Archolos*. A Union plugin; no texture of the game is replaced.

[![Archolos without the plugin (left) and with it (right)](docs/demo.webp)](docs/demo.mp4)

- Shadows of the sun, of people and of nearby fires
- Nights in which you can see something
- Clouds, sea waves, waterfalls, puddles after rain
- Grass, ferns, leaves, trees that move in the wind. You set how far away grass is drawn
- Stone, walls and ground with depth
- Wounds where a weapon hits: cuts, holes, burns and frost
- Fights that leave traces: bloody, burnt and frozen grass, blood on stone, torn ground, burning meadows
- Blows with weight: the blade stops in the body. If you want, swords lock in a parry and steel throws sparks
- Small animals that live where they belong and flee from you
- Gothic I: the whole map can be seen, and the magic barrier stays in the sky

**F7** opens the settings, with a slider for each effect and one for the hour of the day, and buttons for the weather. **F8** switches everything off and on.

![A bridge, without and with the plugin](docs/bridge.jpg)

## Install

1. Choose a renderer. **Vulkan DXVK 1.10.3** of GLegacyAltRenderer (`Renderer = 5` in `legacyaltrenderer.ini`) shows everything. **GD3D11** shows most of it, see [below](#with-gd3d11).
2. Close the game and unpack the package from the [latest release](https://github.com/Mimikkk/gothic-union-visuals/releases/latest) or [Nexus Mods](https://www.nexusmods.com/gothic2/mods/194) into its folder.

| Game | Package |
|---|---|
| Archolos | `-Gothic2-Archolos.zip` |
| Gothic II: Night of the Raven 2.6 with [Union](https://worldofplayers.ru/threads/40376/) | `-Gothic2-Archolos.zip` |
| Gothic I 1.08k_mod with Union | `-Gothic1.zip` |

To uninstall, delete `System\Autorun\zVisuals.dll`. Saves still work without it. A folder of a save may hold a small extra file, `ZVISUALS.SAV`, with the traces of fights.

## With GD3D11

Since 0.12. Materials, wounds, water, clouds, grass, shade in corners, light of the surroundings, beams of light and the colors work as with DXVK.

These stay with GD3D11, which has its own: shadows, light of the sun and of lamps, fog and wind.

These are missing: waterfalls, shadows of fires, rocks and people with a finer shape (wounds are painted on, but do not dent the body), `SmoothOverTime` and `RenderScale`.

Tested with the GD3D11 of the Steam Workshop on an AMD card.

## Good to know

- It costs 3 to 4 ms per picture in Archolos (RTX 3060 Laptop, 1920 x 1080, MSAA x2, measured with 0.10). Gothic I and II were not measured.
- When the game runs low on memory the effects switch themselves off for a while, which makes crashes less likely.
- Tested on one PC. Nobody has played through a whole game with it yet.
- Something looks wrong? Open an issue with `System\zVisuals.log`.
- "Device Removed" with GD3D11? `System\zVisuals-hang.txt` says what the graphics card was doing. Do the same once more: the second start is slower and finds the exact place. Then open an issue with that file.

[All settings](docs/SETTINGS.md)

## Build

`. tools\common.ps1; Invoke-Build` for Archolos and Gothic II. For Gothic I run CMake with `-DENGINE=G1 -B build-g1` in a Visual Studio prompt for x86.
