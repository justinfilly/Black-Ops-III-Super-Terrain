# Black Ops III Super Terrain Toolset

Version 1.0.16, by JustinFilly

Super Terrain is a plugin for Radiant, the Black Ops III level editor. Sculpt and paint a landscape in the 3D view, and it writes the result into your map as ordinary terrain patches, models, FX and reflection probes.

- Layered terrain: noise, mountains, erosion, heightmaps, splines for roads and rivers, and eight sculpting brushes
- Blend materials, clutter and FX that you paint, or that place themselves by slope, height and 14 kinds of rule
- Biomes: save a whole look and paint it in any map
- Reflection probes placed over the terrain with one button
- A Workspace with a material editor, a node graph for rules, a material library and an FX browser
- Optional tessellated ground through Blakintosh Shaders

## I just want to use it

You do not need this source code. Download the release zip from the Releases page, install [MTPlugins](https://github.com/Aidan601/MTPlugins/releases) 1.1.3 or newer, optionally run the [Blakintosh Shaders](https://github.com/Blakintosh/bo3-shaders/releases) setup with Tessellation ticked for tessellated ground, and drag the `bin` folder from the zip onto your `Call of Duty Black Ops III` folder. Start Radiant, press Ctrl+Shift+P and tick Super Terrain.

Two guides are in [`docs`](docs):

- **Super Terrain Quick Guide**: every tool and what it does
- **Super Terrain Workflow**: a step by step workbook, from creating a map to a blockout playtest

## Build it

You need Windows 10 or 11, the Black Ops III Mod Tools, MTPlugins, and Visual Studio 2022 or newer with **Desktop development with C++**. The free Community edition is fine.

1. Close Radiant.
2. Double-click `build.bat`. It finds Visual Studio, builds `out\SuperTerrain.dll` and copies it into the game's `bin\plugins\SuperTerrain`. If it cannot find the game it asks for the folder.
3. Start Radiant, press Ctrl+Shift+P and tick Super Terrain.

To work in Visual Studio, open `SuperTerrain.vcxproj`, choose Release and x64, and build. It copies the plugin into the game as well. While Radiant is open, untick the plugin first.

## What is in here

| File | What it is |
| --- | --- |
| `SuperTerrain.cpp` | The plugin: panel, brushes, building into the map, clutter, probes |
| `st_core.cpp`, `st_core.h` | Layers, rules, node graph, splines, biomes, file format. No Windows or Radiant code |
| `st_material.cpp`, `st_material.h` | GDT reading and writing, `_tess` materials, height maps |
| `st_graph.cpp`, `st_graph.h` | The Rules graph canvas |
| `st_workspace.inc` | The Workspace window |
| `st_draw_win.cpp`, `st_qtx.inc` | Drawing and styling helpers |
| `modtools_plugin.h`, `modtools_plugin.hpp` | The MTPlugins SDK, by Figglebottom |
| `tests` | Tests. `test_core` and `test_material` build with Visual Studio; `test_plugin` needs a Linux compiler |
| `extras\linker.json` | Turns off bullet collision on tessellated relief for one map, see below |
| `docs` | The two guides, and the script that writes them |

## Known limits

- The colour side of the Rules graph has not been checked in game.
- Ctrl+Shift+T is also used by MTPlugins' Team Create. Use the tick box or the menu if they clash.
- On a large tessellated terrain, the bullet collision patch that comes with Blakintosh Shaders can stop the compile with `ASSERTION FAILURE (tot_faces == triCount)`. Copy `extras\linker.json` to `usermaps\<map>\linker.json` and compile again. Bullets then hit the flat surface.
- The `_tess` copies of blend materials name parallax decal shaders that are not included. They work as the source for "One tessellated surface", not directly on a patch.

## Problems

In Radiant choose Plugins > Report a problem, and attach the zip to an issue here. It can hold your Windows user name and map names, so look through it first.

## Credits and licence

Super Terrain by JustinFilly, under the GNU General Public License, version 3. See `LICENSE.txt`.

Built with the plugin SDK of [MTPlugins](https://github.com/Aidan601/MTPlugins) by Figglebottom, under the licence in `MTPlugins-LICENSE.txt`. The optional tessellation uses [Blakintosh Shaders](https://github.com/Blakintosh/bo3-shaders) by Blakintosh, which is a separate download.

Not affiliated with or endorsed by Activision or Treyarch.
