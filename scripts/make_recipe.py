#!/usr/bin/env python3
"""ps5/recipe.json -> builder/recipe.hpp"""
import json, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
r = json.loads((root / 'ps5/recipe.json').read_text())
n = max(len(i['copies']) for i in r['vu1_images'])
o = ['// Addresses only, nothing of the game (scripts/make_recipe.py, from ps5/recipe.json).', '#pragma once', '#include <cstdint>', 'namespace recipe {',
     'constexpr char kProgram[] = "%s";' % r['program'], 'constexpr char kSha256[] = "%s";' % r['sha256'],
     'struct Copy { std::uint32_t from, to, size; };', 'struct Patch { std::uint32_t address, value; };',
     'constexpr Copy kImages[%d][%d] = {%s};' % (len(r['vu1_images']), n, ', '.join('{' + ', '.join('{%d, %d, %d}' % tuple(c) for c in i['copies']) + '}' for i in r['vu1_images'])),
     'constexpr unsigned kStarts[] = {%s};' % ', '.join(map(str, r['vu1_images'][0]['starts'])),
     'constexpr unsigned kEntries[] = {%s};' % ', '.join(map(hex, r['entries'])),
     # The camera's proportion becomes a word in memory (two loads instead of moves, and a free word), which the title sets while it runs
     'constexpr Patch kAspect[] = {%s};' % ', '.join('{0x%X, 0x%X}' % (a, v) for a, v in r['aspect']), '}']
(root / 'builder/recipe.hpp').write_text('\n'.join(o) + '\n')
