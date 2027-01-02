# Settings of zVisuals

In the game: **F7**. In a file: `System\Gothic.ini`, section `[VISUALS]`, after the first start. 0 = off, 100 = normal, up to 200.

| Entry | |
|---|---|
| `NightLight` | Cool moonlight outdoors. In the original night red and green are almost gone and shadows are black |
| `Shadows` | Lifts dark areas as a whole, so that the contrast inside of them stays |
| `Clarity`, `Sharpness` | Things stand out more from what is around them |
| `Colors` | Stronger pale colors, warm lights and cool shadows by day |
| `Glow` | A soft shine around lights |
| `SmoothEdges` | Mixes the steps of edges |
| `AmbientOcclusion` | Contact shadows where things stand on the ground, and soft shade in corners |
| `LampLight` | Lamps, torches and fires light everything around them, pixel by pixel. Fires reach further than in the original |
| `GlowingAir` | The air around torches, fires and spells glows, with smoke and dust in it (volumetric light) |
| `Sparks` | Sparks rise from fires and torches, spells have glitter around them |
| `Dust` | Dust in the light of lamps and in the sun |
| `Fireflies` | At night in forests, when it does not rain. They stay close to the ground and light it |
| `HeatHaze` | The air above fires shimmers |
| `FireShadows` | The three nearest fires throw shadows that dance with the flames |
| `InsideLight` | Caves and houses are a little brighter |
| `ReflectedLight` | Surfaces throw their color on what is next to them (global illumination, as far as the picture shows it) |
| `Water` | The sea has waves with crests, surf and foam. Lakes and rivers are a mirror that never stands quite still. Soft reflections, a color that depends on the depth |
| `WetGround` | Rain makes the ground dark and leaves puddles that reflect. They dry in a few minutes |
| `MorningMist` | Low mist from four to nine in the morning, and a little after rain |
| `SoftTalks` | The background gets soft during a talk |
| `Wind` | Gusts run over the land. Branches sway, leaves tremble, bushes and ferns give way to people |
| `ValleySky` | Gothic I: the sky of the game with its magic barrier. When it rains the clouds have volume. 0 = the clouds of zVisuals all the time |
| `SaveMemory` | 1 = the stacks of threads get smaller, which gives the graphics driver 200 to 300 MB more room (fewer crashes after Alt+Tab). Counts from the next start |
| `Clouds` | Clouds with volume, lit by the sun, instead of the flat ones of the game. Rain covers the sky |
| `Relief` | Stones, planks and ground get depth (parallax occlusion), bumps and small shadows. The heights are made from each texture while playing, so texture mods work as well |
| `SunShadows` | Real shadows of trees, houses and people |
| `Gloss` | Metal and wet stone shine a little |
| `SoftSky` | A sky without hard patches, and brighter stars |
| `SunRays` | Rays of the sun, and faint ones of the moon |
| `SunnyAir` | The air takes the color of the sun: gold in the evening |
| `SunBeams` | Beams of light between trees and houses, where their shadows cross the haze |
| `Exposure` | The eye gets used to dark and bright places. Off at first (0), because it makes the picture brighter |
| `SmoothOverTime` | Smooths edges with the pictures before (temporal anti-aliasing). Fine lines stop flickering |
| `SurfaceDetail` | Fine grain of stone, wood, soil and sand, seen from close by |
| `ViewDistance` | Gothic I: how far the world is drawn. 0 as in the game, 100 the whole map. Less also means more fog |
| `RockShape` | Cliffs, walls, roofs and planks are not flat any more. Their surface follows their texture by a few centimeters |
| `Grass` | Grass on the ground, in the color of the ground. It moves with the wind, and bends away from feet and from items that lie there. Ferns, flowers, broad leaves and nettles stand between it |
| `GrassDistance` | How far away grass is drawn. 100 is about 90 m, 200 about 180 m. More takes memory and time |
| `GroundCover` | Small stones and leaves on the ground, rubble at the foot of rocks, and leaves that fall in forests |
| `RenderScale` | Below 100 the world has fewer pixels and is made sharp again: more frames. At least 50 |
| `ContactShadows` | Belts, hilts and blades of grass throw shadows |
| `ValleyFog` | Fog lies in low places, smoke in rooms, and lamps light them |
| `Waves` | Open waves, and rings that run away from swimmers and rain |
| `Clutter` | Ferns, bushes, mushrooms, ivy, reeds, dripstone, footprints |
| `Life` | Small animals that live where they belong and flee: butterflies, moths, birds, crabs, frogs, hares, bats and more |
| `GroundShape` | Meadows, sand and paths have bumps and hollows |
| `RoundBodies` | People, animals and trunks close by lose their corners |
| `Materials` | Steel, leather, wood and wet stone shine in their own way |
| `Skin` | Light goes a little way into skin, and shines around the edges of people |
| `Wounds` | Blows leave wounds, fire burns and cold freezes. The last blow of a blade can take off a limb: of animals, and of people who die in a fight. Whoever is only knocked down keeps all of them |
| `Marks` | Traces of a fight. Grass and plants get bloody, burnt or white with frost, and so do ground and walls. Red footprints. A save keeps them, and wounds as well |
| `GroundDamage` | Craters, furrows and footprints. Fire spreads through meadows |
| `Impact` | Splinters, dust, embers, cut grass and flashes |
| `HitFeel` | The blade stops in the body, and whoever is hit gives way |
| `Parry` | 1 = blades lock for a moment in a parry, and steel throws sparks. Off at first (0) |
| `Shader` | 0 = only the light of the night |
| `DriverThreads` | Only GD3D11. 1 = the driver of the graphics card may use threads of its own, 0 = it may not. Without this entry NVIDIA gets 1, which is a lot faster there, and all other cards 0, because AMD needs that |
| `PanelLanguage` | Language of the panel. -1 = as the game speaks, 0 = English, 1 = Polish |
| `PanelCosts` | 1 = the costs of a picture stand next to the settings, 0 = only a button for them |

## Presets

At the top of the panel (**F7**). *Everything* sets all effects to 100, *Only grass* leaves the game as it was and adds grass, *Default* is how zVisuals starts. The arrows go through the list, and your own settings stay in it until you close the panel. If you close it with another preset, your old settings are written into `Previous.ini`.

*Write into a file* puts your settings into `System\zVisuals-presets\Preset 1.ini`. The name of the file is the name in the list, so you may rename it. To share it, send the file. To use one that you got, put it into the same folder and open the panel again. It looks like the section of `Gothic.ini`:

```ini
[VISUALS]
Grass=100
Water=60
```

What a file does not name gets its usual value.

## With GD3D11

With GD3D11 these do nothing: `SunShadows` (only for beams and dust), `FireShadows`, `LampLight`, `ValleyFog`, `RockShape`, `RoundBodies`, `SmoothOverTime`, `RenderScale`. GD3D11 has its own shadows, lamps, fog and wind.

When the graphics card stops with GD3D11 ("Device Removed"), `System\zVisuals-hang.txt` says what was drawn then. The next start is slower and finds the exact place.

`System\zVisuals.hlsl`, if you put one there, replaces the built-in shader `src/Shader.hlsl`.
