#!/usr/bin/env bash
# Builds everything of the PS5 title that is not the game: the runtime, PCSX2's Vulkan renderer, RADV and the title's host.
# Ubuntu 24.04 with: clang-18 lld-18 llvm-18-dev cmake ninja-build rsync wget unzip bison flex glslang-tools spirv-tools pkg-config
#   libelf-dev zlib1g-dev python3-mako python3-ply python3-yaml mingw-w64 libz-mingw-w64-dev, and "pip install 'meson>=1.4,<1.9'".
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
deps=${AB_DEPS:-$root/.deps}; S=$deps/simpsons-builder; mkdir -p "$deps" "$root/build"
get() {  # folder, address, revision
  [ -d "$1" ] || { git init -q "$1"; git -C "$1" remote add origin "$2"; GIT_LFS_SKIP_SMUDGE=1 git -C "$1" fetch -q --depth 1 origin "$3"; git -C "$1" checkout -q FETCH_HEAD; }
}
get "$S" https://github.com/LoZazaMastro/TheSimpsonsGame-PS5-Builder.git 59e7086b
get "$deps/glslang" https://github.com/KhronosGroup/glslang.git refs/tags/15.1.0
[ -d "$deps/llvm-mingw-20240619-ucrt-x86_64" ] || {
  wget -qO "$deps/llvm-mingw.zip" https://github.com/mstorsjo/llvm-mingw/releases/download/20240619/llvm-mingw-20240619-ucrt-x86_64.zip
  unzip -q "$deps/llvm-mingw.zip" -d "$deps"; rm "$deps/llvm-mingw.zip"
}
[ -f "$S/.deps/prospero/environment.sh" ] || bash "$S/prospero/bootstrap.sh"  # the PS5 SDK and the Vulkan driver, pinned there
. "$S/.deps/prospero/environment.sh"
bash "$root/ps5/radv/build.sh" "$S/.deps/prospero" "$root/build/radv"  # the driver with submissions on a thread of their own
export RADV_ARCHIVE=$root/build/radv/libvulkan_radeon.ps5.a
cmake -S "$root/ps5" -B "$root/build" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$root/ps5/prospero/ps5-toolchain.cmake" -DCMAKE_BUILD_TYPE=Release -DGLSLANG="$deps/glslang"
cmake --build "$root/build"
# The builder links the game on the player's PC. A link without it here only makes the command files and the small objects that link needs.
stub=$root/build/no-game; mkdir -p "$stub"
printf 'void register_generated_code(){}\nvoid register_generated_vu(){}\n' > "$stub/none.cpp"
clang++-18 --target=x86_64-sie-ps5 -fPIC -c "$stub/none.cpp" -o "$stub/none.o"
bash "$root/ps5/prospero/link.sh" -Wl,--whole-archive "$root/build/libps2native.a" "$root/build/libps2host.a" "$stub/none.o" -Wl,--no-whole-archive \
  "$root/build/libps2runtime.a" "$root/build/libps2gs.a" "$root/build/libps2glsl.a" -o "$root/build/link"
echo "Now: scripts/build_kit.sh"
