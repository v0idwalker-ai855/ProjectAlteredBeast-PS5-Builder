#!/usr/bin/env python3
"""Draws the title's own icon and backgrounds: a moon, a ruined temple, three claw marks. Original art, nothing of the game's."""
import math, random, sys
import cairocffi as c

def draw(w, h, path, text=True, icon=False):
    s = c.ImageSurface(c.FORMAT_ARGB32, w, h); g = c.Context(s); u = h / 1000
    p = c.LinearGradient(0, 0, 0, h); p.add_color_stop_rgb(0, .05, .02, .09); p.add_color_stop_rgb(.62, .30, .05, .08); p.add_color_stop_rgb(1, .06, .01, .03)
    g.set_source(p); g.paint()
    mx, my, r = (w * .5, h * .40, 300 * u) if icon else (w * .70, h * .40, 290 * u)
    p = c.RadialGradient(mx, my, r * .8, mx, my, r * 2.1); p.add_color_stop_rgba(0, 1, .55, .2, .55); p.add_color_stop_rgba(1, 1, .3, .1, 0); g.set_source(p); g.paint()
    p = c.RadialGradient(mx - r * .3, my - r * .3, r * .1, mx, my, r); p.add_color_stop_rgb(0, 1, .93, .74); p.add_color_stop_rgb(1, .93, .56, .25)
    g.arc(mx, my, r, 0, 2 * math.pi); g.set_source(p); g.fill()
    rnd = random.Random(7)
    g.set_source_rgba(.6, .3, .12, .22)
    for _ in range(11):
        a, d, q = rnd.uniform(0, 6.28), rnd.uniform(0, r * .7), rnd.uniform(r * .04, r * .15); g.arc(mx + math.cos(a) * d, my + math.sin(a) * d, q, 0, 6.29); g.fill()
    g.set_source_rgb(.035, .012, .03)
    base = h * .80
    g.move_to(0, h); g.line_to(0, base + 30 * u)
    x = 0
    while x < w: x += 60 * u; g.line_to(x, base + rnd.uniform(-14, 26) * u)
    g.line_to(w, h); g.fill()
    n = 5 if icon else 11
    for i in range(n):
        x = w * (i + .5) / n; top = base - rnd.uniform(120, 330) * u; ww = 34 * u
        g.rectangle(x - ww, top, 2 * ww, base - top + 40 * u); g.fill()
        if rnd.random() < .6: g.rectangle(x - ww * 1.5, top - 26 * u, ww * 3, 30 * u); g.fill()
        else: g.move_to(x - ww, top + 1); g.line_to(x - ww * .2, top - 30 * u); g.line_to(x + ww * .3, top - 8 * u); g.line_to(x + ww, top + 1); g.fill()
    for i in (-1, 0, 1):  # claw marks over the moon
        cx = mx + i * r * .42; g.move_to(cx + r * .34, my - r * .95); g.curve_to(cx + r * .1, my - r * .3, cx - r * .1, my + r * .3, cx - r * .36, my + r * .98)
        g.curve_to(cx + r * .02, my + r * .35, cx + r * .24, my - r * .25, cx + r * .34, my - r * .95); g.set_source_rgb(.16, .02, .05); g.fill()
    if text:
        g.select_font_face('Poppins', c.FONT_SLANT_NORMAL, c.FONT_WEIGHT_BOLD)
        for line, size, y in (('PROJECT', 58, .875), ('ALTERED BEAST', 92, .965)) if icon else (('PROJECT', 60, .40), ('ALTERED', 150, .54), ('BEAST', 150, .68)):
            g.set_font_size(size * u * (1.0 if icon else 1)); e = g.text_extents(line); tx = (w - e[2]) / 2 - e[0] if icon else w * .07
            g.move_to(tx + 5 * u, h * y + 5 * u); g.set_source_rgba(0, 0, 0, .7); g.show_text(line); g.move_to(tx, h * y); g.set_source_rgb(1, .86, .62); g.show_text(line)
    s.write_to_png(path)

out = sys.argv[1]
draw(512, 512, out + '/icon0.png', icon=True)
draw(3840, 2160, out + '/pic0.png', text=False)
draw(3840, 2160, out + '/pic1.png')
