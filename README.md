# ProjectAlteredBeast-PS5-Builder

Build **Altered Beast** (the 2005 PlayStation 2 game) as a native PS5 homebrew title from **your own PS2 disc image**.
Choose your settings on the PC, then create a complete **PPSA91988** folder ready to transfer to your console.

*[Leer en español](README.es.md)*

![Files page](docs/screenshots/files.png)

> **Status: early.** Tested on a PS5 with firmware **14.23**, where the game starts and plays. Other firmware versions have not been tested.
> Version 0.2.3 has been played on that console. Please report how it runs on yours, with your log.
>
> **New in 0.2.4**
> - The picture and the music on the PS5's home screen come from your own disc: the builder takes them from it on your PC
> - The picture is redrawn for 4K by a small neural network that is part of the builder ([Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN)). Nothing is sent anywhere
>
> **New in 0.2.3**
> - Frame generation is the one of [PS5SX2](https://github.com/Swordpdf/PS5SX2) now (FSR 3's optical flow): fewer graphics errors than before
> - Status bars, texts and icons are kept out of it, and the pictures it makes are as sharp as the game's own
> - Waits in the graphics driver no longer keep the processor busy, also from PS5SX2
> - Pictures reach the display at a more even pace
> - "Show this at the start" is on the first page of the settings screen
>
> Small things that move fast (bubbles, a foot) can still blur for an instant with frame generation. Turn it off for the game's own pictures alone.
>
> Known issue: an enemy may appear without its head.

## What is this?

*Altered Beast* (known in Japan as *Juuouki: Project Altered Beast*) came out for the PlayStation 2 in 2005 and was never released for newer
consoles. This project lets you play **your own copy** on a PS5 with homebrew.

- **It is a Windows program, not the game.** You give it your disc image and it makes a PS5 title out of it, on your PC.
- **It is not an ordinary emulator.** The game's PS2 code is translated to C++ and compiled for the PS5's processor. PCSX2's renderer draws the
  picture through Vulkan, in up to 8 times the original resolution, with FSR 1 upscaling, ultrawide views and frame generation.
- **It is not a download of the game.** Without your own disc there is nothing to play.

## No game files, no affiliation

This is an unofficial, non-commercial fan project. It is **not affiliated with, endorsed by or connected to SEGA, Sony or any other
rights holder**.

- We only share code. **No game code, graphics, sound, disc image, BIOS or encryption key is included** in this repository or its releases.
- **You need your own copy of the game.** The builder reads your disc image on your own PC and does not change it. Do not ask for one here.
- The folder it creates contains your copy of the game. It is for your own use: **do not share it**, and do not share its `eboot.bin`.

Read [LEGAL.md](LEGAL.md) before you use or share this project. Rights holders will find there how to reach us.

The builder makes the title's icon, backgrounds and home screen music from **your disc image**, on your PC. They only go into your folder: do not
add them to this repository or to a release. The drawings that are here are original ([`ps5/make_art.py`](ps5/make_art.py)).

## What you need

- Windows 10 or 11, 64-bit, with about 6 GB of free space. 8 GB of memory or more is better.
- Your own **Altered Beast for PS2, European edition (SLES-53024)**, dumped as an `.iso`. Other editions are not supported yet.
- A PS5 homebrew setup that supports native titles, using [ShadowMountPlus](https://github.com/drakmor/shadowMountPlus).

## Step by step

### 1. Prepare the builder

1. Open **[Releases](https://github.com/v0idwalker-ai855/ProjectAlteredBeast-PS5-Builder/releases)** and download the **ProjectAlteredBeast-PS5-Builder** ZIP, not the "Source code" files. Extract **all of it** and
   keep the `toolchain` folder beside the program.
2. Dump your own disc to an `.iso` file.
3. Open **ProjectAlteredBeast-PS5-Builder.exe**. It uses your system's language; change it at the bottom left.

### 2. Go through the pages

| Page | What to do |
| --- | --- |
| Files | Drop your `.iso` into the window and choose the output folder |
| Cover | Shows the picture and plays the music that the PS5's home screen gets from your disc. Nothing to choose |
| Graphics, Picture, Controls, Camera, General | The settings the game starts with. You can change them later on the console |
| Build | Press **Create PS5 folder**. Your disc's program is translated and compiled on your PC, which takes several minutes |

### 3. Copy it to the PS5

1. Start an FTP server on the console and connect to it from your PC, with FileZilla for example.
2. Copy the whole **PPSA91988** folder to **/data/homebrew/**.
3. Mount it with ShadowMountPlus. The game appears on the home screen.

### 4. Play

The settings screen opens first. Close it to start the game. Hold **L3 + R3** to open it again while playing.

### Update a title you already have

Build the folder again and replace only `eboot.bin`, `sce_sys` and `gamedata`, without `gamedata/disc.iso`: it has not changed. Keep
**userdata**, where your saves and settings are.

![Cover page](docs/screenshots/cover.png)

![Graphics page](docs/screenshots/settings.png)

![Picture page](docs/screenshots/picture.png)

## Settings on the console

The settings screen opens before the game starts. You can also open it while playing by holding **L3 + R3**.

![Settings screen on the PS5](docs/screenshots/ps5-menu.png)

| Tab | What you can change |
| --- | --- |
| Graphics and picture | Quality preset, internal resolution (1x to 8x), upscaler, aspect ratio, frame generation, 120 Hz output, VSync, anisotropic filter, FXAA, sharpening, smoother menus, cleaner videos, brightness, contrast, saturation |
| Controls | Every button of the PS2 controller |
| Camera | Sensitivity, invert up/down, invert left/right, stick dead zone, vibration |
| General | Show this screen when the game starts, the buttons that open it, language, volume, defaults |

The game's own language is chosen in the builder.

### Picture and speed

| Setting | What it does |
| --- | --- |
| Quality | **Balanced** (4x, the default), Performance (3x), Quality (6x, close to 4K) or Ultra (8x). If the game slows down, go one step lower |
| Upscaler | FSR 1 brings the picture to the PS5's 3840x2160 output. CAS or none are the other choices |
| Smooth menus and text | Redraws the game's letters, icons and status bars along their edges, and sharpens the scene's textures seen from close by. The original textures are the source: no picture is replaced |
| Aspect ratio | 4:3, 16:9, 16:10, 21:9 or 32:9. Wider ratios **show more of the scene**, they do not stretch it. The status bars and menus do get wider with the picture |
| Fill the screen | For ultrawide monitors that stretch the PS5's 16:9 signal: the wide view then has the right shape on them |
| Frame generation | The game draws 30 pictures a second, as on the PS2. This makes one picture between every two on the GPU, for 60 different ones a second; at 120 each is shown twice. It adds a little delay (about 25 to 33 ms); turn it off for the quickest response. Status bars and texts are kept out of it, so they stay still |
| 120 Hz output | Used when the display accepts it, otherwise 60 Hz. Takes effect at the next start |

What you change on the console is kept in `userdata/player.ini`, which copying the folder again does not touch. A setting you change in the builder
afterwards replaces the console's.

The builder and the console's screen are in 15 languages and start in your system's language, or in English when it is not one of them:
English, 简体中文, हिन्दी, Español, Français, العربية, বাংলা, Português, Русский, اردو, Bahasa Indonesia, Deutsch, 日本語, 한국어, Türkçe.
Except for English, no native speaker has checked them yet. Corrections are welcome in [`i18n`](i18n).

## Files

| Path inside PPSA91988 | Contents |
| --- | --- |
| eboot.bin | The title, with the code compiled from your disc |
| sce_sys/, sce_module/ | Title metadata, icon, backgrounds and runtime module |
| gamedata/ | Your disc image and what the title needs to start |
| userdata/settings.ini | Settings chosen in the builder |
| userdata/player.ini | Settings changed on the console |
| userdata/memcard.ps2 | Your saves |
| logs/game.log, logs/startup.log | Logs: attach both when you report a problem. If the title stops, a notification shows the last lines |

If the title runs from a read-only image, `userdata` and `logs` are in `/data/homebrew/PPSA91988`.
The builder's own log is `%LOCALAPPDATA%\ProjectAlteredBeast-PS5-Builder\last-build.log`.

## Problems

| What happens | What to try |
| --- | --- |
| The builder does not accept the disc | Only the European edition, SLES-53024, works for now |
| The build stops | Check the free space and that the whole ZIP was extracted. Look at `last-build.log` |
| The builder closes with a box | Report it with a picture of the box |
| The game closes on the PS5 | A notification shows the last lines of the log. Report it with `logs/game.log` and `logs/startup.log` |
| The game is slow or jerky | Choose a lower quality preset, or turn frame generation off. Then report it with `logs/game.log`: its `[waits]` lines show what it waits for |
| No music on the home screen | Check Settings > Sound > Audio Output > Home Screen Music, and mount the title again. Files made before version 0.2.1 may not play on the console: build the folder again and replace `sce_sys/snd0.at9` |
| The old cover or music is still there | Mount the title again with ShadowMountPlus |

Open an **issue** to report a problem and say which console firmware you use. Never attach the disc image, `eboot.bin` or any other game file.

## How it works

1. The builder checks your disc's program by its SHA-256 and translates its machine code to C++ with
   [ps2-native-recomp](https://github.com/exoteric33/ps2-native-recomp).
2. [`ps5/recipe.json`](ps5/recipe.json) says where that code starts and where the vector-unit programs lie. It holds addresses, not game code.
3. Clang compiles the result for the PS5. LLD links it with the runtime, PCSX2's renderer and the RADV Vulkan driver.
4. The program is converted to the console's format and put into the title folder with your disc image.

Code the translation did not cover is interpreted, because a title cannot compile code while it runs.

## Build it from source

On Ubuntu 24.04, with the packages listed at the top of [`scripts/build_ps5.sh`](scripts/build_ps5.sh):

```sh
scripts/build_ps5.sh   # the PS5 SDK, RADV, the runtime and the renderer; no game needed
scripts/build_kit.sh   # the Windows builder and its toolchain folder, in dist/
```

After changing a text in `i18n`, run `python3 scripts/make_text.py`. `ps5/tests/menu_test.cpp` draws the console's settings screen on a PC.

| Folder | Contents |
| --- | --- |
| builder | The Windows program |
| ps5 | The title: start-up, controller, sound, settings screen, art |
| port | ps2-native-recomp with the changes for the PS5 |
| i18n | Texts in 15 languages |
| scripts | Build scripts |

## Credits

**This project follows [TheSimpsonsGame-PS5-Builder](https://github.com/LoZazaMastro/TheSimpsonsGame-PS5-Builder) by LoZazaMastro.**
The idea of a PC builder, the native start-up code, the linking and the packaging come from there. Thank you!

It also stands on ps2-native-recomp by exoteric33 and contributors, PCSX2, PS5SX2 by swordpdf, and the PS5 SDK and Vulkan work of Mihawk-99,
John Törnblom, BlackBearReloaded and Nazky. The full list is in [CREDITS.md](CREDITS.md).

## License

[GPL-3.0-or-later](LICENSE). Parts by others keep their own licenses, listed in [CREDITS.md](CREDITS.md). No warranty.
