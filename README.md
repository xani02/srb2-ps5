# Sonic Robo Blast 2 2.2.15 for PS5

(Barebones but playable release, released as-is. Entirely made with Codex so expect bugs and crashes and a really unoptimized build. This release is meant for people to pick it up and either improve on it or inspire someone to make a new repo themselves that is actually optimized, as i have zero programming knowledge. For now, here's a "better-than-nothing?" build of srb2)

This is the source for the native PS5 software-renderer port. It builds the `PPSA99233` title for an existing PS5 homebrew setup. The software renderer presents directly to 1080p VideoOut and retains SRB2's in-game resolution settings.

On a PS5 Slim running firmware 13.40, the software port was tested at 1920×1080 through Greenflower Zone and later levels. Saving and loading, browsing and loading add-ons, and quitting back to the PS5 home menu were also verified.

The source archive contains the port, the patched SRB2 engine, the native build tools, and the exFAT writer. Obtain the SRB2 2.2.15 full game-data ZIP separately. The game-data and third-party notices are in `srb2/`. The PS5 home-screen icon is the 512×512 PNG from SRB2's macOS icon at `srb2/src/sdl/macosx/Srb2mac.icns`.

## Build on Linux or WSL

Install Python 3.11 or later, Clang and LLVM 18, LLD, Make, pkg-config, binutils, wget, unzip and tar. On Ubuntu 24.04 the packages can be installed with:

```sh
sudo apt install clang-18 llvm-18 lld-18 make pkg-config binutils wget unzip tar python3
```

Run the build with the path to the official 2.2.15 game-data archive:

```sh
./build-software.sh /path/to/SRB2-v2215-Full.zip
```

The build downloads the checksum-pinned PS5 Payload SDK v0.42, PacBrew v0.40.2 and zlib 1.3.2 into `native-app/.deps/`. It rebuilds the clean-room runtime shim, cross-compiles the engine, converts the executable, and writes `dist/PPSA99233.exfat`. The packager checks the 2.2.15 game-data hashes and reads back every file it wrote to the image.

## Where to work on the port

- `srb2/src/` contains the engine and its software renderer. The SDL platform integration is in `srb2/src/sdl/`.
- `build-check/srb2-ps5-video.c` maps the indexed framebuffer to the tiled VideoOut buffers.
- `build-check/srb2-ps5-start.c` configures startup, save and add-on paths, controller mappings, and title exit.
- `build-check/srb2-ps5-dir.c` implements the Add-ons menu's native directory reader.
- `native-app/tooling/native/` contains the host tool that converts the PIE and writes the executable container.

On the console the game uses `/data/srb2` when available, with `/download0/srb2` as its fallback. The Add-ons menu looks in the `addons` subfolder by default.

## Upstream source and licenses

- The PS5 port files in `build-check/` are provided under GPL-2.0-or-later.
- SRB2 2.2.15 comes from the [SRB2_release_2.2.15 tag](https://github.com/STJr/SRB2/tree/SRB2_release_2.2.15). The engine license is in `srb2/LICENSE`.
- The PS5 startup and packaging integration uses [ps5-native-app-boilerplate](https://github.com/drakmor/ps5-native-app-boilerplate) at commit `470695e0c557f99ff2df0e36e4df713c5e636526` with local changes for the port. See `native-app/LICENSE`.
- The exFAT reader and writer are from [MkPFS](https://github.com/PSBrew/MkPFS). The included license is in `vendor/MkPFS-exfat/LICENSE`.
