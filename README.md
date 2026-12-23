# PokeDaisy for Switch 2

Based on PokeDaisy by Lidor Itzhari - https://pokedaisy.com

An unofficial Switch 2 homebrew port of [PokeDaisy 1.7.2](https://pokedaisy.com/releases/v1.7.2/).
This repository contains the source changes for R7. The build downloads the upstream
release and emulator sources, verifies their SHA-256 checksums, then applies the files
under `overlay/`. No ROMs, saves, BIOS files, or console software are included.

## Build

Install Python 3.9 or newer and Docker with Linux containers. Build the
[ounce-devkit image](https://github.com/ouncebrew/ounce-devkit) locally as
`ounce-devkit:latest`. Run the following from the repository root.

```sh
python build.py
```

The NRO lands in `dist/switch/pokedaisy-r7/pokedaisy-r7.nro`. Set `OUNCE_IMAGE`
to select another local image or `JOBS` to change the default of six build jobs.
Downloads are cached in `.cache/`. The compilation container runs offline.
The devkit image is selected by tag, so different image versions can produce different results.

## Use

Copy the contents of `dist/` to your SD card. On a Switch 2 already running
[kaiHEN](https://github.com/ouncebrew/kaihen), hold R when launching a game to
open the Homebrew Menu. Start **PokeDaisy S2 R7**. Put your own game dumps in
`switch/pokedaisy-r7/DATA/roms/`. R7 keeps its data separate from earlier builds.
Back up saves before moving them between versions.

- Game Boy, Game Boy Color and Game Boy Advance use mGBA.
- Nintendo DS uses melonDS with kaiHEN JIT and fast memory disabled. Hold L when
  opening a DS game to use the interpreter. A failed JIT startup can also trigger this fallback.
- ZIP and 7z archives are supported. Use one game per archive. Encrypted files
  are unsupported. The ROM and its 7z solid block must each fit within 512 MiB.
- R7 uses the ARM64 LZMA decoder and overlaps extraction and SD writes where possible.
  Check `DATA/host.log` for timing and JIT status. Logs may include game names and paths.
  Review them before posting publicly.

Earlier builds ran GBA and DS games on hardware. R7 archive handling has been
tested on a development machine. Switch 2 performance and stability still need testing.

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

[GitHub Actions](https://github.com/ffsmusher/pokedaisy-switch2/actions/workflows/nro.yml) builds each push to main and supports manual runs. Download the PokeDaisy-Switch2 artifact from a successful run for the standalone NRO, SD-ready ZIP and SHA-256 checksums.

Push a new tag starting with `v` (for example `v1.7.2-r7`) to publish only the standalone NRO to [Releases](https://github.com/ffsmusher/pokedaisy-switch2/releases) after the build passes. Existing releases are never overwritten.
If a tag build fails while its main build succeeded, run the workflow manually on main and enter the existing tag in release_tag. It will reuse the successful main push artifact for that exact commit. Leave release_tag blank for a new build.
