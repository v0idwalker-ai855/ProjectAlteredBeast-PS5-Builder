#!/usr/bin/env python3
"""Makes the C++ of Altered Beast from the player's own disc. Nothing of the game is in this repository.

prepare_game.py <disc.iso or SLES_530.24> <work folder> <eerecomp> <vurecomp> [--widescreen]
Writes <work>/gen (C++), <work>/SLES_530.24 (the program, patched when asked) and <work>/patches.txt.
recipe.json holds addresses only: where the translator should start, and where in the player's program the vector-unit code lies.
"""
import hashlib, json, pathlib, shutil, struct, subprocess, sys

HERE = pathlib.Path(__file__).resolve().parent


def from_iso(path, wanted):
    """A file of the disc's top folder (ISO 9660)."""
    with open(path, 'rb') as f:
        f.seek(16 * 2048)
        pvd = f.read(2048)
        if pvd[1:6] != b'CD001':
            raise SystemExit('ERROR: this is not a PS2 disc image (.iso)')
        lba, size = struct.unpack_from('<I', pvd, 158)[0], struct.unpack_from('<I', pvd, 166)[0]
        f.seek(lba * 2048)
        table, at = f.read(size), 0
        while at < len(table):
            n = table[at]
            if n == 0:
                at = (at // 2048 + 1) * 2048
                continue
            name = table[at + 33:at + 33 + table[at + 32]].decode('latin1').split(';')[0]
            if name.upper() == wanted:
                f.seek(struct.unpack_from('<I', table, at + 2)[0] * 2048)
                return f.read(struct.unpack_from('<I', table, at + 10)[0])
            at += n
    return None


def file_offset(elf, address):
    phoff, count = struct.unpack_from('<I', elf, 28)[0], struct.unpack_from('<H', elf, 44)[0]
    for i in range(count):
        kind, offset, vaddr, _, filesz = struct.unpack_from('<5I', elf, phoff + i * 32)
        if kind == 1 and vaddr <= address < vaddr + filesz:
            return offset + address - vaddr
    raise SystemExit('ERROR: patch address %08X is not in the program' % address)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    source, work, ee, vu = pathlib.Path(args[0]), pathlib.Path(args[1]), args[2], args[3]
    recipe = json.loads((HERE / 'recipe.json').read_text())
    name = recipe['program']
    elf = source.read_bytes() if source.suffix.lower() != '.iso' else from_iso(source, name)
    if elf is None:
        raise SystemExit('ERROR: the disc has no %s. This builder is for the European Altered Beast (SLES-53024).' % name)
    if hashlib.sha256(elf).hexdigest() != recipe['sha256']:
        raise SystemExit('ERROR: %s is not the original program of SLES-53024 (modified or damaged image).' % name)
    shutil.rmtree(work, ignore_errors=True)
    for folder in ('gen', 'vu1', 'vu0'):
        (work / folder).mkdir(parents=True)
    for i, image in enumerate(recipe['vu1_images']):
        micro = bytearray(16384)
        for offset, to, size in image['copies']:
            micro[to:to + size] = elf[offset:offset + size]
        for start in image['starts']:
            (work / 'vu1' / ('%016X_%04X.bin' % (i * 65536 + start, start))).write_bytes(micro)
    program = bytearray(elf)
    if '--widescreen' in sys.argv:
        for address, _, value in recipe['widescreen']:
            struct.pack_into('B', program, file_offset(elf, address), value)
        (work / 'patches.txt').write_text(''.join('%d %08X %d %X\n' % (1, a, s, v) for a, s, v in recipe['widescreen']))
    (work / name).write_bytes(program)
    (work / 'entries.txt').write_text(''.join('%x\n' % e for e in recipe['entries']))
    subprocess.run([ee, str(work / name), '--entries', str(work / 'entries.txt'), '--out', str(work / 'gen')], check=True)
    subprocess.run([vu, str(work / 'vu1'), str(work / 'gen'), '--vu0-dir', str(work / 'vu0'), '--elf', str(work / name)], check=True)
    shutil.rmtree(work / 'vu1')
    print('OK: %d C++ files' % len(list((work / 'gen').glob('*.cpp'))))


if __name__ == '__main__':
    main()
