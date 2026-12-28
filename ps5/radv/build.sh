#!/usr/bin/env bash
# RADV as TheSimpsonsGame-PS5-Builder builds it, with one object made again from radv-submit-thread.patch: work is handed to the console by a
# thread of its own, so that the renderer does not wait for the GPU. build.sh <.deps/prospero of that project> <output folder>
set -euo pipefail
P=$1 out=$2 here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd); W=$P/radv-display-work; mkdir -p "$out"
old=$P/radv-display/libvulkan_radeon.ps5.a; new=$out/libvulkan_radeon.ps5.a
file=src/amd/vulkan/winsys/ps5/radv_ps5_platform.c; object=src/amd/vulkan/libvulkan_radeon.a.p/winsys_ps5_radv_ps5_platform.c.o
grep -q RADV_PS5_KICKS "$W/mesa-src/$file" || patch -s "$W/mesa-src/$file" "$here/radv-submit-thread.patch"
python3 - "$W/mesa-build" <<'PY'
import json, subprocess, sys
for c in json.load(open(sys.argv[1] + '/compile_commands.json')):
    if c['file'].endswith('radv_ps5_platform.c'):
        subprocess.run(c['command'], shell=True, cwd=c['directory'], check=True); break
else: raise SystemExit('no command for radv_ps5_platform.c')
PY
cp "$old" "$new"; llvm-ar-18 r "$new" "$W/mesa-build/$object"
python3 - "$old" "$new" <<'PY'  # link.sh checks the archive against this
import hashlib, json, sys
old, new = sys.argv[1:]
d = json.load(open(old + '.build.json'))
d.update(archive_sha256=hashlib.sha256(open(new, 'rb').read()).hexdigest(), archive_path=new, unchanged_member_count=d['member_count'] - 2)
d['also_replaced'] = {'winsys_ps5_radv_ps5_platform.c.o': 'radv-submit-thread.patch'}
json.dump(d, open(new + '.build.json', 'w'), indent=1)
PY
