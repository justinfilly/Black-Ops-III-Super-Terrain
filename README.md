<div align="center">

# Black Ops III Super Terrain Toolset

**Sculpt, paint and populate landscapes inside Radiant.**

A plugin for the Call of Duty: Black Ops III Mod Tools, by JustinFilly

[**Download**](../../releases/latest) · [Features](#features) · [Install](#install) · [Guides](#guides)

<img src="images/super-terrain-radiant.png" alt="A forest in Radiant's 3D view, with the Super Terrain layer panel beside it" width="100%">

</div>

Super Terrain adds a layer-based terrain editor to Radiant. Shape the ground, blend materials, paint clutter with or without clipping, and even automatic reflection probe placement for quick work and iterating during blockout.

## Features

| | |
| --- | --- |
| **Layered terrain** | Stack noise, mountains, erosion, heightmaps and hand sculpting, and change any layer later. |
| **Eight brushes** | Raise, smooth, flatten, noise, clone, clay, set height and stamp, right in the 3D view. |
| **Roads, rivers and paths** | Click points on the ground and the terrain shapes itself to the line. |
| **Blend materials** | Paint up to five over the ground, or place them by slope, height and rules. |
| **Clutter and FX** | Scatter grass, rocks, trees and effects that can keep off roads and out of buildings. |
| **Biomes** | Save a whole look under one name and paint it in any map. |
| **Reflection probes** | Cover the terrain with probes in one click. |
| **Tessellation** (optional) | Give the ground real surface relief with Blakintosh Shaders. |

### Build your own rules

Decide where a material, model or effect appears by joining nodes. There are 35 to choose from, each with a small preview.

<img src="images/rules-graph.png" alt="The Rules graph: slope and noise nodes multiplied together to control where a clutter layer appears" width="100%">

### Paint whole biomes

Save your materials, clutter, FX and rules together as a biome, then paint the whole look onto the ground in one go. Biomes can be reused in any map, and you can still adjust each layer inside them.

<img src="images/biomes.png" alt="A snowy biome in Radiant, with rocks and trees placed over the snow and the biome's layers listed in the Super Terrain panel" width="100%">

## Install

1. Install the **Black Ops III Mod Tools** from Steam.
2. Close Radiant and install [MTPlugins](https://github.com/Aidan601/MTPlugins/releases) 1.1.3 or newer.
3. Optional, for tessellation: run the [Blakintosh Shaders](https://github.com/Blakintosh/bo3-shaders/releases) setup and tick **Tessellation**.
4. Download and unzip the [latest release](../../releases/latest). Open **Drag into Black Ops III folder** and drag the `bin` folder inside it onto your `Call of Duty Black Ops III` folder.
5. Open Radiant, press **Ctrl+Shift+P** and tick **Super Terrain**.

## Guides

Both come with the release download.

- **Super Terrain Quick Guide**: every tool and what it does.
- **Super Terrain Workflow**: a beginner's workbook, from creating your first map to a blockout playtest.

## Credits

Super Terrain by **JustinFilly**. Built with the [MTPlugins](https://github.com/Aidan601/MTPlugins) SDK by Figglebottom. Optional tessellation uses [Blakintosh Shaders](https://github.com/Blakintosh/bo3-shaders) by Blakintosh.

Released under the GNU General Public License v3. Not affiliated with or endorsed by Activision or Treyarch.
