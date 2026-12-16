<!-- ChihiroStation's README: the README.md of the ChihiroStation repository (release-station.sh copies it there; its paths
     are from the repository's root). -->
<p align="center"><img src="systems/chihiro/art/station-logo.png" width="240" alt="ChihiroStation logo"></p>

# ChihiroStation-PS5

**Sega Chihiro arcade games on a jailbroken PS5**, by JJBurtenshaw, with
[xbased](https://github.com/crazyriddler/xbased)'s Chihiro emulation as the emulator and the arcade shelf of
[Supermodel-PS5](https://github.com/JJBurtenshaw/Supermodel-PS5) and NaomiStation: each game standing as its title
screen, its versions in one menu.

The interface is [SwanStationPS5](https://github.com/darkxex/SwanStationPS5)'s, by AngelXex, as the Station apps
share it: each app is a profile of the same code, chosen when building (`make SYSTEM=chihiro`, `naomi`, `saturn`...).

> **Work in progress: no game plays yet.** The app, its shelf, game list, settings and help are in; xbased's core is
> being ported to the PS5 ([`docs/CHIHIRO.md`](docs/CHIHIRO.md) has the plan). Until it is in, starting a game runs the
> Station apps' built-in test core.

> **No games are included.** You need your own dumps of games you own.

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
xbased's list of the games it knows. Settings > Library > Hide non-games hides the firmware, update and region discs.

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
| Touchpad press (alone) | insert coin |
| Options | start |
| D-pad up, held 2 seconds | test (the operator menu) |
| R3 | service |

The gun games (The House of the Dead III, Virtua Cop 3, Ghost Squad) are aimed with the controller's motion sensor
(Settings > Controls > Gyro aiming), as on Supermodel-PS5. As each game starts, its buttons show at the bottom left for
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
├── logs/                     the session log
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

## Credits

- **ChihiroStation-PS5**: JJBurtenshaw.
- **[xbased](https://github.com/crazyriddler/xbased)**, the emulator (GPL-3.0): crazyriddler.
- **[SwanStationPS5](https://github.com/darkxex/SwanStationPS5)**, the interface: AngelXex.
- Everything else, with its licence: [`systems/chihiro/THIRD-PARTY.txt`](systems/chihiro/THIRD-PARTY.txt).
