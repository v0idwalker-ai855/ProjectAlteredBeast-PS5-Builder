#!/usr/bin/env bash
# RADV as TheSimpsonsGame-PS5-Builder builds it, with a few objects made again from two patches. build.sh <.deps/prospero of that project> <output folder>
#   radv-submit-thread.patch  work is handed to the console by a thread of its own, so that the renderer does not wait for the GPU
#   ps5sx2-waits.patch        from PS5SX2 (Swordpdf, ps5/radv/ps5sx2-radv.patch): timed waits that sleep instead of spinning with their lock, and new
#                             memory cleared in one pass
set -euo pipefail
P=$1 out=$2 here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd); W=$P/radv-display-work; mkdir -p "$out"
old=$P/radv-display/libvulkan_radeon.ps5.a; new=$out/libvulkan_radeon.ps5.a
platform=src/amd/vulkan/winsys/ps5/radv_ps5_platform.c
grep -q RADV_PS5_KICKS "$W/mesa-src/$platform" || patch -s "$W/mesa-src/$platform" "$here/radv-submit-thread.patch"
grep -q radv_ps5_cnd_deadline "$W/mesa-src/$platform" || patch -s -p1 -d "$W/mesa-src" < "$here/ps5sx2-waits.patch"
python3 - "$old" "$new" "$W/mesa-build" <<'PY'
import hashlib, json, shutil, subprocess, sys
old, new, build = sys.argv[1:]
want = ('winsys/ps5/radv_ps5_platform.c', 'winsys/ps5/radv_ps5_sync.c', 'winsys/ps5/radv_ps5_bo.c', 'vulkan/wsi/wsi_common_videoout.c')
objects = []
made = [t.split(':')[0] for t in subprocess.check_output(['ninja', '-C', build, '-t', 'targets', 'all'], text=True).splitlines() if t.split(':')[0].endswith('.h') and t.startswith(('src/amd/common/', 'src/amd/vulkan/', 'src/amd/compiler/', 'src/vulkan/util/', 'src/vulkan/runtime/'))]
subprocess.run(['ninja', '-C', build, *made], check=True, stdout=subprocess.DEVNULL)  # headers made on demand
for c in json.load(open(build + '/compile_commands.json')):
    if c['file'].endswith(want):
        subprocess.run(c['command'], shell=True, cwd=c['directory'], check=True)
        objects.append(build + '/' + c['output'])
assert len(objects) == len(want), objects
members = subprocess.check_output(['llvm-ar-18', 't', old], text=True).split()
for o in objects: assert members.count(o.rsplit('/', 1)[1]) == 1, o
shutil.copy(old, new)
subprocess.run(['llvm-ar-18', 'r', new, *objects], check=True)
d = json.load(open(old + '.build.json'))  # link.sh checks the archive against this
d.update(archive_sha256=hashlib.sha256(open(new, 'rb').read()).hexdigest(), archive_path=new, unchanged_member_count=d['member_count'] - len(want))
d['also_replaced'] = {'patches': ['radv-submit-thread.patch', 'ps5sx2-waits.patch'], 'objects': [o.rsplit('/', 1)[1] for o in objects]}
json.dump(d, open(new + '.build.json', 'w'), indent=1)
PY
