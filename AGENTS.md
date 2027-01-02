# gothic-union-visuals

A Union plugin, `zVisuals.dll`: light, weather, water, grass, animals, wounds. Gothic I, Gothic II and Archolos.

| Path | What it is |
|---|---|
| `src\Scene.h` | What the parts know about the picture that is being drawn. Also the version |
| `src\Post.cpp` | Direct3D 9: DXVK and every other renderer that turns Direct3D 7 into 9 |
| `src\Post11.cpp`, `Device11.cpp` | GD3D11: its own order of drawing, and Direct3D 9 on top of Direct3D 11 |
| `src\Shader.hlsl` | All shaders for both, one source. `Source11.cpp` turns its text into the one for Direct3D 11, by its words and braces |
| `src\Grass.cpp`, `Ground.cpp`, `Waves.cpp`, ... | One thing each, explained at its top |
| `src\Panel.cpp` | The window with the sliders, F7. Every switch has to work without the others |
| `tests\shaders.cpp` | Compiles all shaders for both and says a number for each. The same number = the same machine code |
| `art\` | Pictures from `cargo xtask texture` |

- **Two renderers, two ways.** A change in `Post.cpp` nearly always needs its counterpart in `Post11.cpp`. Look at pictures of both: `tests\play\places.toml`.
- The game has 2 GB of addresses. What is not needed is given back, see `Memory.cpp`. Look at the memory that `play` reports.
- Nothing of it is ever in a save of the game. What lasts has a file next to the save, `Traces.cpp`.
- After a change that should not be seen: `build\shaders.exe src\Shader.hlsl` before and after gives the same numbers.

## Rules

They are the same for all plugins and stand in [gothic-union-root](https://github.com/Mimikkk/gothic-union-root): `AGENTS.md`, `.claude\rules\` (languages of the players, renderers, Rust, C++, tests) and
`.claude\skills\`. Work there when you can, this repository is its `addons\gothic-union-visuals`. The most important ones:

- Every text for players in **Polish and English**, in the same commit.
- It has to work with **GD3D11 of SaiyansKing** (the default of Archolos) and with **DXVK**.
- Only Rust, C++ and HLSL. What a script would do is a command of `cargo xtask`, which also works in this folder alone.
- `cargo xtask lint`, `build --strict` (every engine) and `check` before a commit. The game only in test copies, `cargo xtask play`.
