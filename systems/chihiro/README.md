<!-- ChihiroStation's README: the README.md of the ChihiroStation repository (release-station.sh copies it there; its paths
     are from the repository's root). -->
<p align="center"><img src="systems/chihiro/assets/logo.png" width="720" alt="ChihiroStation for PlayStation 5"></p>

# ChihiroStation-PS5

**Sega Chihiro arcade games on a jailbroken PS5**, by JJBurtenshaw, with
[xbased](https://github.com/crazyriddler/xbased)'s Chihiro emulation as the emulator and the arcade shelf of
[Supermodel-PS5](https://github.com/JJBurtenshaw/Supermodel-PS5): each game standing as its title
screen, its versions in one menu.

The interface is [SwanStationPS5](https://github.com/darkxex/SwanStationPS5)'s, by AngelXex, as the Station apps
share it: each app is a profile of the same code, chosen when building (`make SYSTEM=chihiro`).

**The games that play**, the nine xbased plays: The House of the Dead III, Crazy Taxi High Roller, Virtua Cop 3,
OutRun 2, OutRun 2 Special Tours, Ollie King, Wangan Midnight Maximum Tune, Maximum Tune 2 and Ghost Squad. The other
Chihiro sets don't play yet: the Gundam Card Builders and Quest of D (DVD-ROM games xbased doesn't run), and the cabinet
games that wait for a touch panel or the shop's network of cabinets (the Sega Golf Clubs, the Mahjong MJs, Gundam
Battle Operating Simulator). Settings > Library > Hide non-games (on at first) leaves them off the shelf.

### What's in

- **xbased on the PS5**: its x86 JIT, its Vulkan renderer through the app's screen, the media board and JVS I/O, the
  games' own save data kept in `saves/`.
- **Quick starts**: the disc is read at the media board's pace, not an Xbox drive's, and its folders are kept in memory:
  a game's first picture comes in a few seconds instead of about 15, a loading card at the bottom until then.
- **Sharp on a 4K TV**: Settings > Display > Internal resolution draws the 3D at 2, 3 or 4 times the games' 640x480.
  Auto (the default) picks 4x on 4K, 3x on 1440p and 2x on 1080p; each game can keep its own.
- **Coins, as on a cabinet**: the touchpad puts a coin in, Options starts. Settings > Controls > Free play plays every
  game without coins.
- **Rumble from the racers' force feedback**: OutRun 2 and OutRun 2 SP (hits, rough ground, road changes, spins, on
  the side they come from) and both Wangan Midnight Maximum Tunes (crashes, scraping a wall). The other games send
  none. Settings > Controls > Vibration and Rumble feel set it.
- **The game pauses** under the game menu and the other screens over it.
- **Savestates** from the game menu. xbased loads a state only as its game boots, so loading one (or Reset) starts
  the app again with the game: a few seconds of black, then the game where it was saved.
- **Each game's own Buttons** in the game menu, as Supermodel-PS5's: only its cabinet's controls (Accelerate, Brake,
  Shift up..., or Trigger, Reload, Pedal...), each on the PS5 button you choose, kept for the game.
- **Light guns** aimed with the controller's motion sensor (Gyro aiming), or the left stick; L3 centres the sight.
- **Analog pedals** from L2 and R2, at rest until first pressed.
- **The test menu** from the game menu's Enable Test Menu: then D-pad up is Test and down is Service.

> **No games are included.** You need your own dumps of games you own.

<p align="center">
  <img src="systems/chihiro/docs/screenshots/shelf.jpg" width="49%" alt="The shelf: each Chihiro game standing as its title screen">
  <img src="systems/chihiro/docs/screenshots/details.jpg" width="49%" alt="OutRun 2's details: its board, maker, year, versions and a gameplay picture">
  <img src="systems/chihiro/docs/screenshots/game-menu.jpg" width="49%" alt="The game menu over The House of the Dead III">
  <img src="systems/chihiro/docs/screenshots/gameplay.jpg" width="49%" alt="Virtua Cop 3 in play">
</p>

## What you need

- **A jailbroken PS5** with [etaHEN](https://github.com/etaHEN/etaHEN) and kstuff loaded.
- **[ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus)**, loaded at every boot: it puts ChihiroStation on the
  home screen from `/data/homebrew/PPSA98662/`.
- **An FTP client**, such as etaHEN's FTP server on port 2121 with FileZilla.
- **Your own game dumps, as MAME's Chihiro sets.** No BIOS is needed: xbased stands in for the board's kernel.

## Games

Only Sega Chihiro games are on the shelf. Each one is its MAME zip (the PIC chip that holds the disc's key) with its
disc's `.chd` in a folder named after the zip, as MAME keeps them:

```text
/data/ChihiroStation/games/
├── outr2.zip              OutRun 2: the zip...
├── outr2/
│   └── gdx-0004a.chd      ...and its GD-ROM
├── hotd3.zip              The House of the Dead III
└── hotd3/
    └── gdx-0001.chd
```

The shelf names each game from its set (`outr2.zip` is *OutRun 2*, Sega, 2003), with pills for its media board (Type 1
or Type 3), what it came on and its cabinet's controls (steering wheel, light guns, twin levers...). A game's other sets
(its revisions and regions: `outr2stj.zip` beside `outr2st.zip`) are one game on the shelf, offered as it starts. The
list is `src/core/chihiro_games.inc`, made by `tools/make-chihiro-games.py` from MAME's `chihiro.cpp` (41 sets) and
xbased's list of the games it knows. Settings > Library > Hide non-games hides the firmware, update and region discs,
and the games that don't play yet.

Each game stands as its title screen, as on Supermodel's shelf: Skraper's `media/screenshottitle/<set>.png` beside the
games (or `media/screenshot/`), or a picture picked in Details with Square. With none, it gets a poster with its name,
maker and year.

### A whole MAME ROMs folder

ChihiroStation can use MAME's own folders as they are: add two NFS shares, the ROMs folder and the CHDs folder beside
it (`nfs://nas/games/mame/roms` and `nfs://nas/games/mame/chds`). The shelf shows only the Chihiro sets, and leaves
`chihiro.zip` (MAME's BIOS set) and the disc folders off it.

## Controls

| DualSense | Arcade |
|---|---|
| Touchpad press (alone), or Insert coin in the game menu | insert coin (none needed with Settings > Controls > Free play) |
| Options | start |
| D-pad up, with Enable Test Menu on (game menu) | test (the operator menu) |
| D-pad down, with Enable Test Menu on | service |
| Cross, Circle, Square, Triangle, L1, R1, L2, R2 | the game's own buttons: see the game menu's Buttons |

The gun games (The House of the Dead III, Virtua Cop 3, Ghost Squad) are aimed with the controller's motion sensor
(Settings > Controls > Gyro aiming), as on Supermodel-PS5, or with the left stick; L3 centres the sight. R2 fires by
default; a shot off the screen (or with L2 or Square held) reloads. As each game starts, its buttons show at the bottom left for
a few seconds (Settings > Controls > Help when a game starts). The game menu (save states, settings) opens with the
buttons chosen in Settings > Controls > Game menu.

## Getting started

1. **Build it** (see *Building from source*): `dist/PPSA98662/`.
2. **Install the app**: copy the `PPSA98662` folder to `/data/homebrew/` over FTP, then set its permissions to `777`
   (in FileZilla: right-click the folder → *File permissions* → `777`, recurse into subdirectories).
3. **Restart ShadowMountPlus** (or the console), and start ChihiroStation once: it creates `/data/ChihiroStation/`.
4. **Copy your games** in as above, and restart ChihiroStation.

### Folders

```text
/data/homebrew/PPSA98662/     the app
/data/ChihiroStation/
├── games/                    the games: MAME zips and their disc folders
├── saves/                    each game's saved data
├── states/                   save states
├── covers/                   your own title screens
├── buttons/                  each game's Buttons
├── logs/                     the session log (and a crash's details)
├── xbased.log                the emulator's own log
└── ChihiroStation.ini        settings
```

## Building from source

On Linux or WSL (Ubuntu 24.04):

```bash
sudo apt install clang-18 lld-18 llvm-18 libclang-rt-18-dev make ninja-build ccache pkg-config python3 python3-venv \
  tar unzip wget curl cmake zstd
git submodule update --init --recursive third_party/rcheevos
git submodule update --init third_party/swanstation      # its libretro headers
SYSTEM=chihiro bash tools/station/build-one.sh            # -> dist/PPSA98662/ and ChihiroStation-PS5-v<version>.zip
```

The build fetches xbased 1.3.9 (`XBASED_SOURCE`, default `~/xbased`) and its third-party sources, and applies
`cores/xbased/patches/0001-ps5-host.patch`, the PS5 port.

## Credits

- **ChihiroStation-PS5**: JJBurtenshaw.
- **[xbased](https://github.com/crazyriddler/xbased)**, the emulator (GPL-3.0): crazyriddler.
- **[SwanStationPS5](https://github.com/darkxex/SwanStationPS5)**, the interface: AngelXex.
- Everything else, with its licence: [`systems/chihiro/THIRD-PARTY.txt`](systems/chihiro/THIRD-PARTY.txt).

## Licence

ChihiroStation is free software under the GNU General Public License, version 3 or later, as SwanStationPS5 and xbased
are. The release zip carries the licences (`licenses/` in the app folder), xbased's PS5 patch and `SOURCE.txt`, which
says where the source of the build is.
