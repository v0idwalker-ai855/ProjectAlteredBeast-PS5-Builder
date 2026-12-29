# Credits and licenses

ProjectAlteredBeast-PS5-Builder as a whole is under the GNU General Public License, version 3 or later (`LICENSE`).

| Part | By | License | Used for |
| --- | --- | --- | --- |
| [TheSimpsonsGame-PS5-Builder](https://github.com/LoZazaMastro/TheSimpsonsGame-PS5-Builder) | LoZazaMastro | GPL-3.0 | The model for this project; start-up code, native runtime files, link and package scripts in `ps5/prospero` |
| [ps2-native-recomp](https://github.com/exoteric33/ps2-native-recomp) | exoteric33 and contributors, Samir Nuri | GPL-3.0-or-later, earlier parts MIT | The translator and the PS2 runtime (`port`, see `port/NOTICE.txt`) |
| [PCSX2](https://github.com/PCSX2/pcsx2) | PCSX2 Dev Team | GPL-3.0-or-later | The renderer (`port/pcsx2-gs`) |
| [PS5SX2](https://github.com/Swordpdf/PS5SX2) | swordpdf | GPL-3.0-or-later | How PCSX2's Vulkan renderer runs on the PS5; `ps5/ps5_shaderc.cpp`; frame generation (`port/pcsx2-gs/pcsx2/GS/Renderers/Vulkan/ps5sx2`); fixes to RADV's waits (`ps5/radv/ps5sx2-waits.patch`) |
| [PS5_Mesa, PS5_PayloadSDK](https://github.com/mihawk-99) | Mihawk-99, the Mesa authors | MIT; SDK GPL-3.0-or-later | RADV, the Vulkan driver; the PS5 SDK |
| [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) | John Törnblom and contributors | GPL-3.0-or-later | The PS5 SDK |
| ps5-native-app-boilerplate | BlackBearReloaded | GPL-3.0-or-later | Native start-up and ELF/SELF tools |
| [UnleashedRecomp-Prospero](https://github.com/Nazky/UnleashedRecomp-Prospero) | Nazky and contributors | GPL-3.0 | Build of RADV and tools |
| ReXGlue / Xenia | Tom Clay; Ben Vanik and Xenia contributors | BSD 3-clause | Headers in `ps5/inc` |
| [glslang](https://github.com/KhronosGroup/glslang) | Khronos Group and others | BSD, MIT, Apache-2.0 | Shader compiler |
| [LLVM, Clang, LLD](https://llvm.org), [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) | LLVM contributors, Martin Storsjö | Apache-2.0 with LLVM exceptions, ISC | The compiler in the release |
| [SDL2](https://www.libsdl.org) | Sam Lantinga and contributors | zlib | Headers in `ps5/sdlinc`; the library itself is not used |
| [FidelityFX Super Resolution 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR) | AMD | MIT | The upscaler (`port/pcsx2-gs/bin/resources/shaders/vulkan/fsr.glsl`) |
| [FidelityFX SDK 2.3 (FSR 3)](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) | AMD; changed by Swordpdf | MIT | Optical flow and interpolation shaders of frame generation |
| [stb](https://github.com/nothings/stb) | Sean Barrett | Public domain / MIT | Text on the console; pictures in the builder |
| [LibAtrac9](https://github.com/Thealexbarney/LibAtrac9) | Alex Barney | MIT | Tables of the encoder for the home screen's music |
| [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) | Xintao Wang and others | BSD-3-Clause | The network `realesr-general-x4v3` (`builder/upscale.bin`), which redraws the disc's picture for 4K |
| [Noto fonts](https://notofonts.github.io) | The Noto Project Authors, Adobe | SIL Open Font License 1.1 | Letters on the console (`ps5/text_data.inc`, cut down to the glyphs used) |

What was changed in `port`: search for `__PROSPERO__`, `ORBIS_VULKAN` and `AB_SETTINGS`.

Altered Beast is a trademark of SEGA. PlayStation, PS2 and PS5 are trademarks of Sony Interactive Entertainment. This project is not affiliated
with either.
