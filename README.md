# The Dawn of Time

The source code for The Dawn of Time, a historical role-playing game about one soul living life after life. It starts in the Stone Age. Made by Joseph Sack in Unreal Engine 5.8.

**Status: early development.** The Stone Age part is being built now. You can read, change and reuse the code today, but this is not a ready-to-play download.

## What works in the code so far

- Gathering branches, stones and dry grass
- Building a fire pit, lighting it and keeping warm
- Making a stone spear, a stone knife and a carrying basket
- Hunting buffalo that notice you, run, charge and get hurt
- Cooking and eating meat
- Warmth, health, burns, and day and night

## What is in here

| Folder | What it is |
|---|---|
| `Source/` | The game code (C++) |
| `SimulationCore/` | The rebirth system: how one life is judged and shapes the next. An early version that is not connected to the 3D game yet |
| `Config/` | Project settings |
| `ASSETS.md` | The 3D models, sounds and other art the code expects, and why they are not included |
| `CREDITS.md` | Credit for other people's work |

## Trying it

1. Install Unreal Engine 5.8 and Visual Studio with C++ game tools.
2. Download this folder and open `DawnOfTime.uproject`. Let Unreal build the code.
3. Add the art listed in `ASSETS.md`, or your own under the same names. Without it there is no level or character to play.

## Main keys

| Key | What it does |
|---|---|
| V | Pick up a branch or stone |
| Q | Gather dry grass |
| B | Put down grass or wood, build the fire |
| N | Place a stone around the fire |
| E | Light the fire |
| C | Craft |
| P / U | Make a basket and store an item / take an item out |
| T | Throw |
| F | Cook meat, or collect it |
| R | Eat |
| X | Drop what you are holding |

## License

The code is under the [Mozilla Public License 2.0](LICENSE). In plain words:

- You can use it, change it and share it for free.
- If you share a changed version of one of these files, you have to share your changes to that file too, under the same license.

The license covers the files in this repository. It does not cover Unreal Engine, or the art listed in `ASSETS.md`.

The Dawn of Time uses Unreal® Engine. Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere. Unreal® Engine, Copyright 1998 – 2026, Epic Games, Inc. All rights reserved. To use Unreal Engine you have to accept [Epic's own license](https://www.unrealengine.com/eula/unrealengine).

Part of [Creatorcopia](https://creatorcopia.com).
