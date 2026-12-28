#!/usr/bin/env python3
"""i18n/*.txt -> ps5/text_data.inc (shaped glyph runs and small fonts for the console's menu) and builder/text_data.hpp (UTF-16 texts).
The console has no text shaping, so Arabic, Urdu, Hindi and Bengali are shaped here with HarfBuzz; the menu only places finished glyphs."""
import io, pathlib, re
import uharfbuzz as hb
from fontTools import subset
from fontTools.ttLib import TTFont

root = pathlib.Path(__file__).resolve().parent.parent
LANGS = ['en', 'zh', 'hi', 'es', 'fr', 'ar', 'bn', 'pt', 'ru', 'ur', 'id', 'de', 'ja', 'ko', 'tr']
RTL = {'ar', 'ur'}
N = '/usr/share/fonts/truetype/noto/'
C = '/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc'
FONTS = {'latin': (N + 'NotoSans-Bold.ttf', 0), 'arab': (N + 'NotoSansArabicUI-Bold.ttf', 0), 'deva': (N + 'NotoSansDevanagariUI-Bold.ttf', 0),
         'beng': (N + 'NotoSansBengaliUI-Bold.ttf', 0), 'jp': (C, 0), 'kr': (C, 1), 'sc': (C, 2)}
SCRIPT = {'zh': 'sc', 'hi': 'deva', 'ar': 'arab', 'bn': 'beng', 'ur': 'arab', 'ja': 'jp', 'ko': 'kr'}
order = list(FONTS)
keys = (root / 'i18n/keys.txt').read_text(encoding='utf-8').split('\n')[:-1]
text = {l: (root / f'i18n/{l}.txt').read_text(encoding='utf-8').split('\n')[:-1] for l in LANGS}
for l in LANGS:
    assert len(text[l]) == len(keys), l
menu = [k for k in keys if not k.startswith('b_')]

faces = {}
for name, (path, index) in FONTS.items():
    face = hb.Face(hb.Blob.from_file_path(path), index)
    faces[name] = (face, hb.Font(face), face.upem, TTFont(path, fontNumber=index))
used = {f: {0} for f in FONTS}
glyphs, seen = [], {}


def pieces(s, lang):
    """[(font, text)] in reading order; characters a font lacks go to the other one."""
    script, out = SCRIPT.get(lang), []
    for ch in s:
        font = 'latin'
        if script:
            has = ord(ch) in faces[script][3].getBestCmap()
            if ch == ' ' and out:
                font = out[-1][0]
            elif has and (script in ('jp', 'kr', 'sc') and not ch.isascii() or script not in ('jp', 'kr', 'sc') and not ch.isascii()):
                font = script
            elif ord(ch) not in faces['latin'][3].getBestCmap():
                font = script
        if ord(ch) not in faces[font][3].getBestCmap():
            raise SystemExit('no glyph for %r (%s)' % (ch, lang))
        if out and out[-1][0] == font:
            out[-1][1] += ch
        else:
            out.append([font, ch])
    return out


def shape(s, lang):
    if (s, lang) in seen:
        return seen[s, lang]
    first, x = len(glyphs), 0
    runs = pieces(s, lang)
    if lang in RTL:
        runs.reverse()
    for font, part in runs:
        _, hbfont, upem, _ = faces[font]
        buf = hb.Buffer()
        buf.add_str(part)
        buf.guess_segment_properties()
        buf.language = lang
        hb.shape(hbfont, buf)
        for info, pos in zip(buf.glyph_infos, buf.glyph_positions):
            used[font].add(info.codepoint)
            glyphs.append((order.index(font), info.codepoint, round((x + pos.x_offset) * 1000 / upem) if False else round(x + pos.x_offset * 1000 / upem), round(pos.y_offset * 1000 / upem)))
            x += pos.x_advance * 1000 / upem
    seen[s, lang] = (first, len(glyphs) - first, round(x))
    return seen[s, lang]


strings = {l: [shape(text[l][keys.index(k)], l) for k in menu] for l in LANGS}
cmap, latin = faces['latin'][3].getBestCmap(), faces['latin'][3]
ascii_ = []
for c in range(32, 127):
    g = latin.getGlyphID(cmap[c])
    used['latin'].add(g)
    ascii_.append((g, round(latin['hmtx'][cmap[c]][0] * 1000 / faces['latin'][2])))

o = ['// Made by scripts/make_text.py from i18n/*.txt. Fonts: Noto (SIL Open Font License 1.1), cut down to the glyphs used.',
     'enum Text : int { ' + ', '.join('T_' + k for k in menu) + ', T_count };', 'constexpr int kLangCount = %d;' % len(LANGS),
     'const char *const kLangCodes[] = {%s};' % ', '.join('"%s"' % l for l in LANGS), 'const bool kLangRtl[] = {%s};' % ', '.join('true' if l in RTL else 'false' for l in LANGS)]
o.append('const Glyph kGlyphs[] = {%s};' % ','.join('{%d,%d,%d,%d}' % g for g in glyphs))
o.append('const Shaped kTexts[%d][%d] = {\n%s};' % (len(LANGS), len(menu), ',\n'.join('{' + ','.join('{%d,%d,%d}' % s for s in strings[l]) + '}' for l in LANGS)))
o.append('const Ascii kAscii[] = {%s};' % ','.join('{%d,%d}' % a for a in ascii_))
for name in order:
    options = subset.Options()
    options.retain_gids, options.layout_features, options.hinting, options.notdef_outline, options.name_IDs = True, [], False, True, []
    options.drop_tables += ['GSUB', 'GPOS', 'GDEF', 'vhea', 'vmtx', 'VORG', 'BASE', 'STAT', 'DSIG']
    font = TTFont(FONTS[name][0], fontNumber=FONTS[name][1])
    s = subset.Subsetter(options)
    s.populate(gids=sorted(used[name]))
    s.subset(font)
    data = io.BytesIO()
    font.save(data)
    data = data.getvalue()
    print(name, len(used[name]), 'glyphs', len(data) // 1024, 'KB')
    o.append('alignas(16) const unsigned char kFont_%s[] = {%s};' % (name, ','.join(map(str, data))))
o.append('const unsigned char *const kFonts[] = {%s};' % ', '.join('kFont_' + n for n in order))
o.append('constexpr int kFontCount = %d;' % len(order))
(root / 'ps5/text_data.inc').write_text('\n'.join(o) + '\n')


def wide(s):
    return 'L"' + ''.join(c if c.isascii() and c not in '"\\' else ('\\' + c if c in '"\\' else '\\u%04x' % ord(c)) for c in s) + '"'


both = keys
b = ['// Made by scripts/make_text.py from i18n/*.txt.', '#pragma once', 'enum Text : int { ' + ', '.join('T_' + k for k in both) + ', T_count };',
     'constexpr int kLangCount = %d;' % len(LANGS), 'const wchar_t *const kLangCodes[] = {%s};' % ', '.join('L"%s"' % l for l in LANGS),
     'const bool kLangRtl[] = {%s};' % ', '.join('true' if l in RTL else 'false' for l in LANGS), 'const wchar_t *const kTexts[%d][T_count] = {' % len(LANGS)]
b += ['{' + ',\n '.join(wide(t) for t in text[l]) + '},' for l in LANGS] + ['};']
(root / 'builder/text_data.hpp').write_text('\n'.join(b) + '\n')
