#!/usr/bin/env bash
# Puts the Windows release together: the builder and its toolchain/ folder. Run after scripts/build_ps5.sh.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
deps=${AB_DEPS:-$root/.deps}; S=$deps/simpsons-builder; P=$S/.deps/prospero; R=$P/src/sonic-reference
LL=$deps/llvm-mingw-20240619-ucrt-x86_64; win=x86_64-w64-mingw32
out=${1:-$root/dist/ProjectAlteredBeast-PS5-Builder}; kit=$out/toolchain
rm -rf "$out"; mkdir -p "$kit"/{bin,lib,stubs,agc,include/sdk,include/ps2,title/sce_sys,title/sce_module}
# Clang and LLD (llvm-mingw's LLVM 18.1.8, the version the PS5 libraries were built with)
cp "$LL"/bin/{libLLVM-18.dll,libclang-cpp.dll,libc++.dll,libunwind.dll,libwinpthread-1.dll,ld.lld.exe} "$kit/bin/"
cp "$LL/bin/clang-18.exe" "$kit/bin/clang++.exe"
mkdir -p "$kit/lib/clang/18"; cp -r "$LL/lib/clang/18/include" "$kit/lib/clang/18/"
cp -rL "$P/sdk/target/include/." "$kit/include/sdk/"
cp "$root"/port/runtime/include/ps2/*.hpp "$kit/include/ps2/"
# every library of the title except the game's own code; names of debug information removed
for lib in native host runtime gs glsl; do llvm-strip-18 -g -o "$kit/lib/libps2$lib.a" "$root/build/libps2$lib.a"; done
llvm-strip-18 -g -o "$kit/lib/libradv.a" "${AB_RADV:-$root/build/radv/libvulkan_radeon.ps5.a}"
for lib in c++ c++abi unwind ps5platform; do cp "$P/sdk/target/lib/lib$lib.a" "$kit/lib/"; done
for lib in pthread m dl rt c; do for e in a so; do [ ! -e "$P/sdk/target/lib/lib$lib.$e" ] || cp -L "$P/sdk/target/lib/lib$lib.$e" "$kit/lib/"; done; done  # named inside the C++ libraries
cp "$R/vendor/ps5/sdk/libclang_rt.builtins-x86_64.a" "$kit/lib/libbuiltins.a"
link=$root/build/link.link
cp "$link/link_support.o" "$link/sdk_setjmp.o" "$link/local-symbols.map" "$kit/lib/"
cp "$R/tooling/psbc/ps5-pie-unwind.ld" "$R/tooling/native/ps5-pie.ld" "$kit/lib/"
cp "$link"/stubs/*.so "$kit/agc/"
for so in "$P"/sdk/target/lib/*.so; do cp -L "$so" "$kit/stubs/"; done
cat > "$kit/clang.rsp" <<'RSP'
--target=x86_64-sie-ps5 -nostdinc++ -isystem include/sdk/c++/v1 -isystem lib/clang/18/include -isystem include/sdk
-fexceptions -fcxx-exceptions -frtti -fPIC -fno-plt -fno-stack-protector -femulated-tls -fvisibility-nodllstorageclass=default
-fdenormal-fp-math=ieee -D__PROSPERO__ -O3 -DNDEBUG -std=gnu++20 -march=znver2 -mno-vzeroupper -ffunction-sections -fdata-sections -w -Iinclude
RSP
python3 - "$link/link.rsp" "$kit" <<'PY'
import pathlib, re, sys
lines = [l.strip().strip('"') for l in open(sys.argv[1])]
kit = pathlib.Path(sys.argv[2])
flags = [l for l in lines if l.startswith(('--wrap=', '--defsym='))]
stubs = ['stubs/' + pathlib.Path(l).name for l in lines if l.endswith('.so') and 'libSceAgc' not in l]
assert len(stubs) > 20
start = ['-m', 'elf_x86_64', '-pie', '-T', 'lib/ps5-pie-unwind.ld', '-z', 'max-page-size=0x4000', '-mllvm', '-emulated-tls', '--hash-style=gnu', '--strip-debug',
         '-L', 'lib', '--eh-frame-hdr', '--no-dynamic-linker', '--exclude-libs=ALL', '--version-script', 'lib/local-symbols.map', '-e', '_start',
         *flags, 'lib/link_support.o', 'lib/sdk_setjmp.o', '--start-group', '--whole-archive', 'lib/libps2native.a', 'lib/libps2host.a', '--no-whole-archive']
end = ['lib/libps2runtime.a', 'lib/libps2gs.a', 'lib/libps2glsl.a', '--whole-archive', 'lib/libradv.a', '--no-whole-archive', 'lib/libc++.a', 'lib/libc++abi.a',
       'lib/libunwind.a', 'lib/libbuiltins.a', 'lib/libps5platform.a', '--end-group', '--as-needed', 'agc/libSceAgc.so', 'agc/libSceAgcDriver.so', *stubs]
(kit / 'link.rsp').write_text('\n'.join('"%s"' % f for f in start) + '\n')
(kit / 'link-end.rsp').write_text('\n'.join('"%s"' % f for f in end) + '\n')
PY
# the translators and the ELF/SELF converter for Windows
cx=("$win-g++" -std=c++20 -O2 -static -s)
# Their headers use Clang's builtins. Thread-local storage has to be the emulated kind, as in the GCC runtime they are linked with: Clang's
# default reads a slot of the system's that this program never asked for, which ends it on Windows (and by luck not in Wine).
cl=(clang++-18 --target=$win -femulated-tls -std=c++20 -O2 -static -s -w)
"${cl[@]}" -I"$root/port/runtime/include" "$root"/port/recomp/{main,r5900,elf,analysis,codegen,eerecomp_gen,snr2}.cpp -o "$kit/eerecomp.exe"
"${cl[@]}" -I"$root/port/runtime/include" "$root"/port/recomp/{vurecomp,vurecomp_gen}.cpp -o "$kit/vurecomp.exe"
at9=()  # the home screen's music: the encoder uses LibAtrac9's tables
for f in "$R"/thirdparty/libatrac9/src/*.c; do o=$root/build/at9_$(basename "$f" .c).o; clang-18 --target=$win -femulated-tls -O2 -w -c "$f" -o "$o"; at9+=("$o"); done
# Quiet passages keep at least ten bands: some decoders find faults in superframes with fewer
sed 's/int band = selectActiveBand(specs, masks, maxBand);/int band = std::max(selectActiveBand(specs, masks, maxBand), std::min(10, maxBand));/' "$R/tools/wav_to_at9/wav_to_at9.cpp" > "$R/tools/wav_to_at9/wav_to_at9.ab.cpp"
grep -q 'std::min(10, maxBand)' "$R/tools/wav_to_at9/wav_to_at9.ab.cpp"
"${cl[@]}" "$R/tools/wav_to_at9/wav_to_at9.ab.cpp" "${at9[@]}" -o "$kit/wav_to_at9.exe"
mkdir -p "$out/licenses"; cp "$R/thirdparty/libatrac9/LICENSE" "$out/licenses/LibAtrac9.txt"
python3 "$S/prospero/tools/build_native_tool.py" --reference "$R" --output "$root/build/ps5-native-tool.exe" --compiler "$root/scripts/mingw-static.sh"
cp "$root/build/ps5-native-tool.exe" "$kit/"
# the title's own files
cp "$root"/ps5/sce_sys/{param.json,icon0.png,pic0.dds,pic1.dds} "$kit/title/sce_sys/"
cp "$R/runtime/libc.prx" "$kit/title/sce_module/"
"$win-windres" -I "$root/builder" "$root/builder/builder.rc" -o "$root/build/builder.res.o"
"${cl[@]}" -municode -mwindows "$root/builder/builder.cpp" "$root/build/builder.res.o" -o "$out/ProjectAlteredBeast-PS5-Builder.exe" -ld2d1 -ldwrite -ldwmapi -lole32 -luuid -lshell32 -lbcrypt -lwinmm
cp "$root/port/pcsx2-gs/pcsx2/GS/Renderers/Vulkan/ps5sx2/framegen/LICENSE.txt" "$out/licenses/FSR3-FRAMEGEN-MIT.txt"
for f in "$out"/*.exe "$kit"/*.exe; do
  if llvm-objdump-18 -d --no-show-raw-insn "$f" | grep -qE '%gs:(0x58|88)'; then echo "$f reads the system's thread-local slots" >&2; exit 1; fi
done
mkdir -p "$out/licenses"; cp "$root/LICENSE" "$out/"; cp "$root/CREDITS.md" "$root/LEGAL.md" "$root"/README*.md "$out/"; cp "$S"/prospero/builder/Assets/licenses/* "$out/licenses/"
cp "$root/builder/upscale-LICENSE.txt" "$out/licenses/Real-ESRGAN-BSD-3-CLAUSE.txt"
du -sh "$out"
