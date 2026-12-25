# PokeDaisy for Switch 2

Based on PokeDaisy by Lidor Itzhari - https://pokedaisy.com

An unofficial Switch 2 homebrew port of [PokeDaisy 1.7.2](https://pokedaisy.com/releases/v1.7.2/).
This repository contains the source changes for the Switch 2 port. The build downloads the upstream
release and emulator sources, verifies their SHA-256 checksums, then applies the files
under `overlay/`. No ROMs, saves, BIOS files, or console software are included.

## Install on Switch 2

Start with a Switch 2 that already runs [kaiHEN](https://github.com/ouncebrew/kaihen).

1. Open [Releases](https://github.com/ffsmusher/pokedaisy-switch2/releases/latest) and download **`pokedaisy.nro`** under **Assets**.
2. On your SD card, create `/switch/pokedaisy/` and copy the NRO into it.
3. Inside that same folder, create `DATA/roms/` if it doesn't already exist.

## Add ROMs

Copy your own game dumps to **`/switch/pokedaisy/DATA/roms/`**. PokeDaisy looks for `DATA` beside the NRO, so keep them together.

```text
SD card root
└── switch/
    └── pokedaisy/
        ├── pokedaisy.nro
        └── DATA/
            └── roms/
                ├── Example Game.gba
                └── Example DS Game.nds
```

Supported files include Game Boy (`.gb`), Game Boy Color (`.gbc`), Game Boy Advance (`.gba`) and Nintendo DS (`.nds`). You can also copy a `.zip` or `.7z` directly into the same folder. Use one game per archive. For faster first launches, extract large DS games on your computer and copy the `.nds` file instead.

## Launch PokeDaisy

1. Safely eject the SD card and put it back in your powered-off Switch 2.
2. With kaiHEN running, hold **R** while launching a game to open the Homebrew Menu.
3. Select **PokeDaisy S2**, then choose a game from the list.

If the list is empty, check that the ROMs are in `DATA/roms/` beside the NRO you launched. If you previously chose a custom ROM folder, check that folder instead. Close and reopen PokeDaisy after adding files.

### Updating an older installation

Back up your existing `DATA` folder first. If your old app folder has a revision suffix and `/switch/pokedaisy/` does not exist, rename the old folder to `pokedaisy`. Replace the old NRO with `pokedaisy.nro` and keep `DATA` in place. If both folders exist, keep both backups and check your saves before merging them. Future updates only require replacing the NRO.

## Randomizer

Open **Tools > Randomizer**, choose a game, and use A or Left/Right to change options. X rolls a new seed. Press + to review, then + again to create the copy. Keep enough free space for the uncompressed game. The copy appears beside the source as `<game> - Random <seed>.<extension>`. Existing files and saves are left alone.

Use original English releases of Red, Blue, Yellow, Gold, Silver, Crystal, Ruby and Sapphire (revision 2), FireRed and LeafGreen (revision 1), Emerald, Platinum (revision 1), HeartGold, SoulSilver, Black, White, Black 2 or White 2. Yellow requires random starters to stay off.

Options include wild encounters, trainers, levels, starters, base stats and abilities where available. This native port implements a subset of the desktop options. Seeds can produce different results on Windows.

## Experimental DS graphics on Switch 2

Select a DS game and press **B** to open its ROM options. Choose **JIT + Software**, **JIT + GPU**, **Interpreter + Software**, or **Interpreter + GPU**. Each choice runs once at native resolution without changing saved settings. Regular **Play** uses the saved resolution (software at Original, GPU at higher resolutions) and requests JIT.

Check `DATA/host.log` for `NX2: selected launch`, `DS mode` (0 interpreter, 1 JIT), and `NX2: active renderer`. GPU setup can fall back to software. Both renderers use OunceVK for presentation. Fault-based FastMem remains disabled.

DS fast-forward shows one picture per batch of emulated frames. **MAX** adjusts the batch size based on recent emulation time. Fixed speed settings request a batch size, so actual speed depends on the game. **SMART** returns to normal speed when the game is waiting for input. Check `NX2: FF active` in `DATA/host.log` for game speed and display FPS during fast-forward.

DS fast-forward supports regular audio or mute with JIT. Steady Music requires an interpreter launch because its second DS instance would compete for the single JIT code buffer.

## Compatibility

- Game Boy, Game Boy Color and Game Boy Advance use mGBA.
- Nintendo DS uses [melonDS NX2 3.0](https://github.com/Clutch0011/melonDS-NX2/tree/v3.0) with kaiHEN JIT. Use in-game saves when upgrading because older save states may be incompatible. A failed JIT startup can trigger interpreter fallback.
- ZIP and 7z archives are supported. Use one game per archive. Encrypted files
  are unsupported. The ROM and its 7z solid block must each fit within 512 MiB.
- The port uses the ARM64 LZMA decoder and overlaps extraction and SD writes where possible.
  Check `DATA/host.log` for timing and JIT status. Logs may include game names and paths.
  Review them before posting publicly.

Earlier builds ran GBA and DS games on hardware. R7 archive handling has been
tested on a development machine. Switch 2 performance and stability still need testing.

## Build

Install Python 3.9 or newer and Docker with Linux containers. Build the
[ounce-devkit image](https://github.com/ouncebrew/ounce-devkit) locally as
`ounce-devkit:latest`. Run the following from the repository root.

```sh
python build.py
```

The NRO lands in `dist/switch/pokedaisy/pokedaisy.nro`. Set `OUNCE_IMAGE`
to select another local image or `JOBS` to change the default of six build jobs.
Downloads are cached in `.cache/`. The compilation container runs offline.
The devkit image is selected by tag, so different image versions can produce different results.

If you built from source, copy the contents of `dist/switch/` into `/switch/` on your SD card, then follow [Add ROMs](#add-roms).

## Credits and license

Based on PokeDaisy by Lidor Itzhari - https://pokedaisy.com

See [LICENSE](LICENSE) and [NOTICE](NOTICE) for the GNU GPL v3 and the upstream
attribution term. The [original source](https://gitlab.com/pokedaisy/pokedaisy)
and pinned components are identified in [sources.json](sources.json) and
[SUBMODULES.txt](SUBMODULES.txt). The 7z decoder uses Igor Pavlov's
[LZMA SDK 26.06](https://github.com/ip7z/7zip/releases/tag/26.06), with changes
to report decoded data to the background writer. Third-party files retain their
own notices. This independent port is unaffiliated with Nintendo and the original project.

## Automated builds and releases

[GitHub Actions](https://github.com/ffsmusher/pokedaisy-switch2/actions/workflows/nro.yml) builds every push to main. Each successful main push publishes a new release tagged `<PokeDaisy version>-nx2-<run number>` at the exact commit built, with only `pokedaisy.nro` attached. For example, workflow run 13 with PokeDaisy 1.7.2 produces `1.7.2-nx2-13`. The version comes from `sources.json`. Manual builds without a release tag produce artifacts only. Download the PokeDaisy-Switch2 artifact from a successful run for the standalone NRO, SD-ready ZIP and SHA-256 checksums.

For a named version, push a new tag in the same format using the pinned PokeDaisy version to publish only the standalone NRO to [Releases](https://github.com/ffsmusher/pokedaisy-switch2/releases) after the build passes. Existing releases are never overwritten.
If a tag build fails while its main build succeeded, run the workflow manually on main and enter the existing tag in release_tag. It will reuse the successful main push artifact for that exact commit. Leave release_tag blank for a new build.
