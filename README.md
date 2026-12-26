# PokeDaisy for Switch 2

This is an **unofficial Switch 2 homebrew port**.

Based on PokeDaisy by Lidor Itzhari - https://pokedaisy.com

## Install on Switch 2

You’ll need a Switch 2 running [kaiHEN](https://github.com/ouncebrew/kaihen) and your own ROMs.

1. Download **`pokedaisy.nro`** from the [latest release](https://github.com/ffsmusher/pokedaisy-switch2/releases/latest).
2. Copy it to `/switch/pokedaisy/` on your SD card.
3. Create `/switch/pokedaisy/DATA/roms/` and copy your ROMs there.
4. Hold **R** while launching a game to open the Homebrew Menu. Select **PokeDaisy**, then choose a ROM.

```text
SD card
└── switch/
    └── pokedaisy/
        ├── pokedaisy.nro
        └── DATA/
            └── roms/
                ├── Example.gba
                └── Example.nds
```

Supported ROMs include `.gb`, `.gbc`, `.gba`, and `.nds`. You can also use `.zip` or `.7z` archives with one game per archive.

**Updating?** Back up `DATA/`, then replace only `pokedaisy.nro` to keep your games, saves, and settings.

## Build from source

Install Python 3.9+ and Docker with Linux containers. Build the [ounce-devkit image](https://github.com/ouncebrew/ounce-devkit) locally as `ounce-devkit:latest`, then run this from the repository root.

```sh
python build.py
```

The build writes `dist/switch/pokedaisy/pokedaisy.nro`.
