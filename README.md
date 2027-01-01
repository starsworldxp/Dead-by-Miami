<div align="center">
   <img width="217" height="217" src="./art/readme/icon.png" alt="Miami by Dead icon">
</div>


<div align="center">
  <h1><b>Miami by Dead</b></h1>
  <p><i>A first-person zombie survival game for the PS Vita, soaked in neon!</i></p>
</div>
<h6 align="center">

Build: [![Build VPK](https://github.com/starsworldxp/Miami-by-Dead/actions/workflows/build.yml/badge.svg)](https://github.com/starsworldxp/Miami-by-Dead/actions/workflows/build.yml) &nbsp;| &nbsp; Controls: [how to play](#controls)

</h6>

# Miami by Dead

- Miami by Dead is a homebrew first-person shooter for the PS Vita. Survive round after round of the dead, earn points, and spend them on guns, drinks and mystery boxes.
- 20 maps, from sunset Miami and a luxury trimaran to an Arctic research station, a trampoline park, a giant pinball table and a house full of cats.
- Lighting, shadows, people and sounds are worked out ahead of time on a PC, so the Vita loads quickly and spends its power on the game.
- Uses what only a Vita has: tilt to aim, tap the screen, and double-tap the back to go into VICE mode.

| | |
|:-:|:-:|
| <img src="./art/readme/miami.jpg" alt="Miami at sunset" width="400"/> | <img src="./art/readme/yacht.jpg" alt="Yacht, a three-hulled ship far out at sea" width="400"/> |
| <img src="./art/readme/neon_alley.jpg" alt="Neon Alley" width="400"/> | <img src="./art/readme/maps.jpg" alt="Choosing a map" width="400"/> |
| <img src="./art/readme/last_signal.jpg" alt="Last Signal, an Arctic research station" width="400"/> | <img src="./art/readme/trampoline.jpg" alt="The trampoline park" width="400"/> |

<sub>Pictures taken from the game's PC preview.</sub>

# Installation
**Miami by Dead comes as a single VPK file. Copy it to your Vita and install it with VitaShell.**

Updating? Install the new one over the old one. Your best rounds and settings are kept.

### Download
<table>
<tr>
<td>
Stable
</td>
<td>
<a href="https://github.com/starsworldxp/Miami-by-Dead/releases/latest/download/MiamiByDead.vpk">
   <img src="./art/readme/download.png" alt="Download .vpk" width="200"/>
</a>
</td>
</tr>
<tr>
<td>
Nightly
</td>
<td>
<a href="https://github.com/starsworldxp/Miami-by-Dead/actions/workflows/build.yml">Newest builds</a> (needs a GitHub account)
</td>
</tr>
</table>

## Requirements

- A PS Vita or PS TV that can run homebrew (HENkaku / Ensō)
   - Tilt aiming and back touch need a PS Vita
- [VitaShell](https://github.com/TheOfficialFloW/VitaShell) to install it
- `libshacccg.suprx` ([how to get it](https://samilops2.gitbook.io/vita-troubleshooting-guide/shader-compiler/extract-libshacccg.suprx))

# Features & Guides

## Controls
| Button | What it does |
|:-:|:-|
| Left stick | Move, flick forward twice to run |
| Right stick | Look |
| R / L | Fire / aim (tilt the Vita for fine aim) |
| Square | Reload, open, buy, get in |
| Triangle | Swap gun |
| Cross / Circle | Jump (hold to keep jumping, even while running) / sprint |
| D-pad up / down | Medkit / grenade |
| D-pad right / left | Knife / VICE mode, when the heat bar is full |
| Select | Floor reflections on or off (off is faster) |
| Start | Pause and options |

## VICE mode
Kills close together, headshots and knifings fill the heat bar. When it is full, double-tap the back of the Vita or press left on the D-pad: club music, double points and faster hands while it lasts.

## Guns
- Start with a pistol, or fully loaded: choose in the pause menu.
- Buy an MP7, SCAR or LMG from the neon signs on the walls. Ammo is half price once you own the gun.
- Try your luck with the mystery box for the ray gun and the RPG.
- Upgrade what you carry at the forge.

## Last Signal
A research station in the snow that stopped answering. Two floors, catwalks between every building, and more than one way up to each roof. Nowhere is out of reach: the dead climb crates and railings too. They come in from the snow and the back rooms, never where you are looking.

## Trampoline park
- Hold Cross to bounce. Press it just as you land and each bounce goes higher, up to twice as high.
- Foam pits catch you softly; hold Cross to jump back out.
- Chain the trampolines to the high ledges. There is a reward at the top.

## Bars
- **Iron Rum**: double health
- **Quick Mix**: fast reload
- **Hot Espresso**: faster feet
- **Last Call**: one second chance

## Postcards
Every game ends with a postcard from wherever they got you. Reach rounds 5, 10 and 15 to stamp a map bronze, silver and gold.

<img src="./art/readme/postcard.jpg" alt="Game over postcard from Miami" width="400"/>

## Options
Gun finish, real or blocky people, round or square minimap, field of view, tilt aiming, graphics (best, faster or fastest), and a steady 30 frames.

## Speed check
Not a setting, just a measurement: pick Speed check in the pause menu and the game spends 24 seconds on the spot among 24 zombies, then tells you how many frames a second that map runs at. To make the game faster, change Graphics in the same menu.

# Building
Needs Docker and a C compiler. The first step works out the lighting, people and sounds; the second makes `build/MiamiByDead.vpk`.

```sh
sh tools/bake/run.sh 0.3
docker run --rm -v "$PWD:/workspace" -w /workspace vitasdk/vitasdk:2026.08 sh -c '
  git clone https://github.com/Rinnegatamante/vitaGL.git /tmp/vitaGL && make -C /tmp/vitaGL install &&
  cmake -S . -B build && cmake --build build'
```

## License
No license has been chosen for the game yet. The zombie voices keep their own: see [their credits](./tools/bake/voices/CREDITS.txt).

## Credits
- [vitaGL](https://github.com/Rinnegatamante/vitaGL) by Rinnegatamante: [LGPL v3.0](https://github.com/Rinnegatamante/vitaGL/blob/master/COPYING.LESSER)
- [VitaSDK](https://vitasdk.org) for the tools that make Vita homebrew possible
- [Flare](https://flarerpg.org) for some of the zombie voices: [CC-BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/)
- [Freedoom](https://freedoom.github.io) for the other zombie voices: BSD-3-Clause
- [Barlow Condensed](https://github.com/jpt/barlow) lettering on the map screen: [SIL Open Font License 1.1](./art/fonts/OFL.txt)
- stb_dxt for picture compression: MIT license / public domain
