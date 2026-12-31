#!/usr/bin/env python3
"""Dessine le jeu de cartes (style Art déco) en SVG.

Usage : cards.py <dossier_sortie>
Produit deux pages HTML (couleur + masque de dorure) et les icônes d'interface ;
`build_assets.sh` les rasterise avec Chromium puis `pack_cards.py` fusionne le
masque dans le canal alpha (alpha = 1 - dorure), lu par le shader des cartes.
"""
import math
import pathlib
import sys

W, H = 240, 335                 # boîte de dessin d'une carte (63 x 88 mm)
CELL_W, CELL_H = 384, 536       # taille dans l'atlas
COLS, ROWS = 8, 5
RANKS = [7, 8, 9, 10, 11, 12, 13, 1]
LABEL = {1: "A", 11: "V", 12: "D", 13: "R"}
FONT = (pathlib.Path(__file__).parent.parent / "assets/fonts/AbrilFatface-Regular.ttf").resolve()

MASK = False                    # vrai pendant le rendu du masque de dorure

SUIT_PATH = {
    "H": "M0,.47C-.1,.3-.5,.08-.5-.2C-.5-.38-.37-.46-.25-.46C-.12-.46-.03-.38,0-.27"
         "C.03-.38,.12-.46,.25-.46C.37-.46,.5-.38,.5-.2C.5,.08,.1,.3,0,.47Z",
    "D": "M0-.52C.1-.32,.24-.14,.4,0C.24,.14,.1,.32,0,.52C-.1,.32-.24,.14-.4,0C-.24-.14-.1-.32,0-.52Z",
    "S": "M0-.5C.1-.3,.47-.1,.47,.15C.47,.31,.35,.38,.25,.38C.14,.38,.06,.32,.03,.24"
         "C.04,.37,.09,.45,.18,.5L-.18,.5C-.09,.45-.04,.37-.03,.24C-.06,.32-.14,.38-.25,.38"
         "C-.35,.38-.47,.31-.47,.15C-.47-.1-.1-.3,0-.5Z",
    "C": "M0-.5A.225,.225,0,0,1,.16-.115A.225,.225,0,1,1,.03,.2C.04,.36,.09,.45,.18,.5L-.18,.5"
         "C-.09,.45-.04,.36-.03,.2A.225,.225,0,1,1-.16-.115A.225,.225,0,0,1,0-.5Z",
}
SUITS = ["C", "D", "H", "S"]     # même ordre que cardgame::Suit

PAL = {
    "paper": "#f7f1e3", "ink": "#1d1a20", "gold": "#c99b3f",
    "skin": "#f2d5b5", "skin2": "#dfb48d", "lip": "#a8323a", "white": "#fdf9ef",
}
TH = {
    "C": dict(pip="#17201d", a="#1d5b46", b="#0f3529", c="#8fb39a", hair="#4a2f20", hair2="#2f1c12", bg="#e4eadb"),
    "D": dict(pip="#c23326", a="#c8552f", b="#1f4a5a", c="#efc58d", hair="#c98f3c", hair2="#9a6622", bg="#f6e3cd"),
    "H": dict(pip="#b5202f", a="#a3203a", b="#5c1026", c="#e9a9a0", hair="#8a3d1f", hair2="#5d2511", bg="#f6ddd3"),
    "S": dict(pip="#171923", a="#2a3c69", b="#151f3c", c="#9aa9cf", hair="#26222b", hair2="#100e14", bg="#dde1ea"),
}


def col(c):
    if c == "none":
        return "none"
    if MASK:
        return "#fff" if c == "gold" else "#000"
    return PAL.get(c, c)


def path(d, fill="none", stroke="none", sw=1.3, extra=""):
    return (f'<path d="{d}" fill="{col(fill)}" stroke="{col(stroke)}" stroke-width="{sw}" '
            f'stroke-linejoin="round" stroke-linecap="round" {extra}/>')


def circ(x, y, r, fill="none", stroke="none", sw=1.3):
    return f'<circle cx="{x}" cy="{y}" r="{r}" fill="{col(fill)}" stroke="{col(stroke)}" stroke-width="{sw}"/>'


def rect(x, y, w, h, fill="none", stroke="none", sw=1.3, rx=0):
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{col(fill)}" '
            f'stroke="{col(stroke)}" stroke-width="{sw}"/>')


def pip(s, x, y, size, fill, rot=0, stroke="none", sw=0.0):
    return (f'<path transform="translate({x} {y}) rotate({rot}) scale({size})" d="{SUIT_PATH[s]}" '
            f'fill="{col(fill)}" stroke="{col(stroke)}" stroke-width="{sw / size}"/>')


def mirror(g):
    """Double un groupe par symétrie gauche/droite."""
    return g + f'<g transform="scale(-1 1)">{g}</g>'


def rays(cx, cy, r0, r1, a0, a1, n, sw=0.8, c="gold"):
    d = ""
    for i in range(n):
        a = math.radians(a0 + (a1 - a0) * i / (n - 1))
        d += f"M{cx + r0 * math.cos(a):.2f},{cy + r0 * math.sin(a):.2f}L{cx + r1 * math.cos(a):.2f},{cy + r1 * math.sin(a):.2f}"
    return path(d, "none", c, sw)


# ---------------------------------------------------------------- éléments communs

def frame():
    k = 13
    def ring(i, r):
        return (f"M{i + r},{i}H{W - i - r}A{r},{r},0,0,0,{W - i},{i + r}V{H - i - r}"
                f"A{r},{r},0,0,0,{W - i - r},{H - i}H{i + r}A{r},{r},0,0,0,{i},{H - i - r}V{i + r}"
                f"A{r},{r},0,0,0,{i + r},{i}Z")
    return path(ring(7, k), "none", "gold", 1.5)


def index(s, r):
    t = LABEL.get(r, str(r))
    c = TH[s]["pip"]
    size, extra = (41, "") if t != "10" else (36, 'letter-spacing="-3.5"')
    x = 31 if t != "10" else 29.5
    one = (f'<text x="{x}" y="50" text-anchor="middle" font-family="Abril" font-size="{size}" '
           f'fill="{col(c)}" {extra}>{t}</text>' + pip(s, 31, 71, 25, c))
    return one + f'<g transform="rotate(180 {W / 2} {H / 2})">{one}</g>'


def pips(s, r):
    c = TH[s]["pip"]
    X, a = (37, 92) if r < 9 else (40, 95)
    size = 40 if r < 9 else 35
    b = a / 3
    layout = {
        7: [(-X, -a), (X, -a), (-X, 0), (X, 0), (-X, a), (X, a), (0, -a / 2)],
        8: [(-X, -a), (X, -a), (-X, 0), (X, 0), (-X, a), (X, a), (0, -a / 2), (0, a / 2)],
        9: [(-X, -a), (X, -a), (-X, -b), (X, -b), (-X, b), (X, b), (-X, a), (X, a), (0, 0)],
        10: [(-X, -a), (X, -a), (-X, -b), (X, -b), (-X, b), (X, b), (-X, a), (X, a),
             (0, -2 * b), (0, 2 * b)],
    }[r]
    g = "".join(pip(s, x, y, size, c, 180 if y > 0 else 0) for x, y in layout)
    return f'<g transform="translate({W / 2} {H / 2})">{g}</g>'


def ace(s):
    c, t = TH[s]["pip"], TH[s]
    g = rays(0, 0, 60, 80, 0, 360, 61, 1.3) + rays(0, 0, 60, 92, 0, 360, 13, 2.2)
    g += circ(0, 0, 57, t["bg"], "gold", 2.4) + circ(0, 0, 52, "none", "gold", .9)
    g += pip(s, 0, 1, 78, c)
    g += pip(s, 0, 1, 60, "none", 0, "gold", 1.2)
    for sg in (1, -1):
        y = 112 * sg
        g += path(f"M-34,{y}H-9M9,{y}H34", "none", "gold", 1.4) + pip("D", 0, y, 11, "gold")
        g += path(f"M-22,{y + 5 * sg}H-7M7,{y + 5 * sg}H22", "none", "gold", .9)
    return f'<g transform="translate({W / 2} {H / 2})">{g}</g>'


# ---------------------------------------------------------------- figures (V, D, R)
# Repère local : (0,0) = centre de la carte, la demi-figure occupe y in [-128, 0].

def face(t, y=-76, brow="hair2", female=False):
    w = 17 if female else 18.5
    chin = 25 if female else 27
    outline = f"M{-w},{y - 12}C{-w},{y + 8},{-w + 5},{y + chin - 5},0,{y + chin}C{w - 5},{y + chin - 5},{w},{y + 8},{w},{y - 12}C{w - 2},{y - 27},{-w + 2},{y - 27},{-w},{y - 12}Z"
    shade = f"M0,{y - 24}C{w - 2},{y - 26},{w},{y - 16},{w},{y - 12}C{w},{y + 8},{w - 5},{y + chin - 5},0,{y + chin}L0,{y + 13}L4.2,{y + 9}L0,{y - 4}Z"
    g = path(outline, "skin", "ink", 1.3) + path(shade, "skin2")
    eye = (path(f"M-13,{y - 2.5}Q-8,{y - 7.5}-3.2,{y - 2}Q-8,{y + 1}-13,{y - 2.5}Z", "white", "ink", .9)
           + circ(-7.9, y - 3, 2.1, "ink")
           + path(f"M-13.6,{y - 3}Q-8,{y - 8.6}-3,{y - 2.4}", "none", "ink", 1.7))
    bw = 1.5 if female else 2.4
    eye += path(f"M-14,{y - 9}Q-8,{y - 14 if female else y - 12.5}-3,{y - 8.6}", "none", t[brow], bw)
    g += mirror(eye)
    g += path(f"M-1.4,{y - 6}L-3.4,{y + 8}Q-1,{y + 10.4},2.6,{y + 8.6}", "none", "ink", 1)
    ly = y + 15.2
    if female:
        g += path(f"M-5.6,{ly}Q-2.6,{ly - 3.2},0,{ly - 1.6}Q2.6,{ly - 3.2},5.6,{ly}Q0,{ly + 5}-5.6,{ly}Z", "lip")
        g += circ(-10.5, y + 7.5, 3.2, "#e79a86") + circ(10.5, y + 7.5, 3.2, "#d98570")
    else:
        g += path(f"M-5.4,{ly}Q0,{ly - 2.2},5.4,{ly}Q0,{ly + 3}-5.4,{ly}Z", "lip")
    return g


def robe(t, collar="v"):
    """Buste évasé, facettes déco et galon doré."""
    g = path("M-74,2C-72,-26-52,-42-26,-47L26,-47C52,-42,72,-26,74,2Z", t["a"], "ink", 1.4)
    g += path("M0,2L26,-47C52,-42,72,-26,74,2Z", t["b"])
    side = ""
    for i in range(4):
        x = 32 + i * 10.5
        side += path(f"M{x},2C{x - 1},{-18 + i * 4},{x - 7},{-34 + i * 4.4},{x - 15},{-43 + i * 3}", "none", "gold", 1.1)
    g += mirror(side)
    return g


def king(s):
    t = TH[s]
    g = robe(t)
    # cheveux longs
    g += mirror(path("M12,-98C27,-96,29,-78,27,-62C26,-52,32,-48,35,-45C27,-40,17,-44,14,-54Z", t["hair"], "ink", 1.2)
                + path("M18,-88C23,-76,20,-62,26,-49M22,-88C26,-76,24,-62,30,-48", "none", t["hair2"], 1.1))
    # col d'hermine
    g += path("M-38,-45Q0,-24,38,-45L46,-36Q0,-8-46,-36Z", "white", "ink", 1.3)
    for x, y in [(-34, -36), (-20, -29), (-6, -25.5), (8, -25.5), (22, -29.6), (35, -36.5)]:
        g += path(f"M{x},{y - 3}l2,5.5l-2,-1.2l-2,1.2Z", "ink")
    # pectoral
    g += path("M-12,-17L0,-6L12,-17L12,2L-12,2Z", "gold", "ink", 1) + pip(s, 0, -4.5, 13, t["pip"])
    g += face(t)
    # barbe à boucles géométriques
    b = "M-18.6,-74C-18,-60-19,-48-11,-38L0,-29L11,-38C19,-48,18,-60,18.6,-74C15,-66,11,-65.5,7,-66.4Q0,-69.6-7,-66.4C-11,-65.5-15,-66-18.6,-74Z"
    g += path(b, t["hair"], "ink", 1.2)
    g += path("M0,-29L11,-38C19,-48,18,-60,18.6,-74C15,-66,11,-65.5,7,-66.4L0,-56Z", t["hair2"])
    g += path("M-6.4,-61.4Q0,-64,6.4,-61.4Q0,-56.6-6.4,-61.4Z", "lip")
    g += mirror(path("M12,-60C12,-50,8,-44,3,-38M7.6,-55C7.6,-48,5,-44,1.8,-41", "none", t["c"], .9))
    # couronne
    g += path("M-21,-94L-27,-117L-14,-106L-9,-122L0,-108L9,-122L14,-106L27,-117L21,-94Q0,-101-21,-94Z", "gold", "ink", 1.3)
    g += path("M-20,-96Q0,-103,20,-96L20.6,-91Q0,-98-20.6,-91Z", t["a"], "ink", 1)
    for x, y, r in [(-27, -118.5, 2.7), (-9, -123.5, 2.7), (9, -123.5, 2.7), (27, -118.5, 2.7)]:
        g += circ(x, y, r, t["a"], "ink", .9)
    g += pip("D", 0, -106, 9, t["a"])
    # sceptre + main
    g += path("M54,3L59,-92", "none", "ink", 5.2) + path("M54,3L59,-92", "none", "gold", 3)
    g += circ(59.4, -99, 8, "gold", "ink", 1.2) + pip(s, 59.4, -99, 9.5, t["pip"])
    g += circ(59.8, -109.6, 2.8, "gold", "ink", 1)
    g += path("M47,-19q8,-5,16,-1q2,4-1,6q2,3-2,5q-7,3-14,0Z", "skin", "ink", 1.2)
    g += path("M48,-14h13M47.4,-9.4h12.6", "none", "ink", .8)
    g += path("M42,-10q7,2,20,2l3,11h-26Z", "gold", "ink", 1.1)
    return g


def queen(s):
    t = TH[s]
    # collerette Médicis en éventail
    g = path("M-46,-40C-62,-70-44,-98-30,-100L30,-100C44,-98,62,-70,46,-40Z", t["c"], "ink", 1.3)
    g += rays(0, -46, 26, 57, 188, 352, 23, 1.1)
    g += path("M-46,-40C-62,-70-44,-98-30,-100M30,-100C44,-98,62,-70,46,-40", "none", "gold", 2.6)
    g += robe(t)
    # décolleté
    g += path("M-24,-48L0,-14L24,-48Z", "skin", "ink", 1.2) + path("M0,-14L24,-48L5,-48Z", "skin2")
    g += path("M-28,-48L0,-9L28,-48", "none", "gold", 3)
    g += path("M-7,-56L-8,-44Q0,-37,8,-44L7,-56Z", "skin2", "ink", 1)
    # chevelure : chignons et crans
    g += path("M-20,-70C-27,-96-14,-107,0,-107C14,-107,27,-96,20,-70Z", t["hair"], "ink", 1.2)
    g += mirror(circ(23, -72, 9.6, t["hair"], "ink", 1.2) + circ(23, -72, 6, "none", t["hair2"], 1.3)
                + circ(23, -72, 2.2, t["hair2"]))
    g += face(t, -75, female=True)
    g += path("M-18.4,-80C-18,-94-8,-98,0,-98C8,-98,18,-94,18.4,-80C13,-90,7,-92.5,0,-88C-7,-92.5-13,-90-18.4,-80Z", t["hair"], "ink", 1.1)
    g += mirror(path("M15,-87C11,-94,5,-94,1,-91", "none", t["hair2"], 1.1))
    # diadème
    g += path("M-19,-98Q0,-108,19,-98L15,-107L10,-106L6,-116L0,-110L-6,-116L-10,-106L-15,-107Z", "gold", "ink", 1.2)
    g += pip("D", 0, -120, 10, t["a"], 0, "ink", .8) + circ(-6.4, -117.4, 1.9, t["a"]) + circ(6.4, -117.4, 1.9, t["a"])
    # boucles d'oreilles, collier
    g += mirror(circ(19.4, -59.6, 2.2, "gold", "ink", .8) + path("M19.4,-57l2,5l-2,4l-2,-4Z", "gold", "ink", .7))
    g += path("M-11,-42Q0,-30,11,-42", "none", "gold", 1.8) + pip(s, 0, -29.6, 11, t["pip"])
    # rose tenue à gauche
    g += path("M-52,2C-58,-22-55,-40-59,-60", "none", "#2d6a4a", 2.6)
    g += path("M-57,-34q-12,-3-13,-13q11,1,13,13Z", "#2d6a4a", "ink", .9)
    g += circ(-59, -67, 10, t["a"], "ink", 1.2)
    g += path("M-66,-69q7,-8,14,0q-1,9-7,9q-6,-1-7,-9M-62,-69q3,-4,7,0q-1,4-3.5,4q-3,-.4-3.5,-4", "none", "gold", 1.2)
    g += path("M-63,-14q7,-6,15,-2q2,4,0,6q1,4-3,5q-7,2-12,-1Z", "skin", "ink", 1.2) + path("M-62,-9.6h13", "none", "ink", .8)
    g += path("M-66,-5q10,3,20,1l3,7h-26Z", "gold", "ink", 1.1)
    return g


def jack(s):
    t = TH[s]
    # hallebarde
    g = path("M-56,3L-60,-98", "none", "ink", 5) + path("M-56,3L-60,-98", "none", t["hair"], 2.8)
    g += path("M-60.4,-126L-56,-104L-65,-104Z", "gold", "ink", 1.1)
    g += path("M-62,-101C-76,-108-76,-82-61,-88Z", "gold", "ink", 1.1) + path("M-58,-101L-47,-97L-58,-91Z", "gold", "ink", 1.1)
    g += robe(t)
    # tunique mi-partie à losanges
    g += path("M-22,-46L-16,2L0,2L0,-46Z", t["c"], "ink", 1) + path("M22,-46L16,2L0,2L0,-46Z", "white", "ink", 1)
    for y in (-26, -12):
        g += pip("D", 0, y, 13, "gold", 0, "ink", .8)
    g += path("M-22,-46L-16,2M22,-46L16,2", "none", "gold", 2.2)
    # cheveux au carré
    g += path("M-19,-96C-29,-84-27,-62-27,-52Q-20,-48-13,-52L13,-52Q20,-48,27,-52C27,-62,29,-84,19,-96Z", t["hair"], "ink", 1.2)
    g += mirror(path("M22,-86C24,-74,23,-64,23,-52", "none", t["hair2"], 1.2))
    g += path("M-8,-56L-8,-44L8,-44L8,-56Z", "skin2", "ink", 1)
    # fraise
    g += path("M-26,-46Q0,-58,26,-46Q30,-41,25,-37Q0,-26-25,-37Q-30,-41-26,-46Z", "white", "ink", 1.2)
    g += rays(0, -62, 21, 32, 38, 142, 11, .9, "ink")
    g += face(t, -76)
    g += path("M-18.8,-82C-18,-92-10,-96,0,-96C10,-96,18,-92,18.8,-82Q9,-88,0,-87Q-9,-88-18.8,-82Z", t["hair"], "ink", 1)
    # béret + plume
    g += path("M-23,-93C-31,-106-14,-117,4,-115C25,-113,32,-102,23,-92Q0,-101-23,-93Z", t["a"], "ink", 1.3)
    g += path("M4,-115C25,-113,32,-102,23,-92Q12,-97,3,-97.6Z", t["b"])
    g += path("M-23,-93Q0,-101,23,-92L23,-88Q0,-96.6-23,-88.6Z", "gold", "ink", 1)
    g += path("M13,-98C26,-126,48,-128,62,-114C48,-116,44,-108,32,-106C26,-105,20,-100,17,-95Z", t["c"], "ink", 1.2)
    g += path("M15,-97C28,-114,42,-120,58,-115M26,-109l-1,-7M34,-114l-1,-7M42,-117l0,-6M31,-111l5,3M39,-115l5,3", "none", "ink", .9)
    g += circ(14, -96, 4, "gold", "ink", 1)
    # main
    g += path("M-65,-22q8,-5,15,-1q2,4,0,6q1,4-3,5q-7,2-12,-1Z", "skin", "ink", 1.2) + path("M-64,-17.4h13M-64,-13h12", "none", "ink", .8)
    g += path("M-68,-10q11,3,21,1l4,11h-29Z", "gold", "ink", 1.1)
    return g


def court(s, r):
    t = TH[s]
    fig = {11: jack, 12: queen, 13: king}[r](s)
    x0, y0, w, h = 50, 25, 140, 285
    half = (rays(0, 0, 20, 190, 180, 360, 37, .8) + f'<g transform="translate(0 -4)">{fig}</g>'
            + pip(s, -54 if r == 13 else 54, -121, 24, t["pip"]))
    g = f'<clipPath id="u{s}{r}"><rect x="-70" y="-142.5" width="140" height="142.5"/></clipPath>'
    u = f'<g clip-path="url(#u{s}{r})">{half}</g>'
    g += rect(-70, -142.5, 140, 285, t["bg"]) + u + f'<g transform="rotate(180)">{u}</g>'
    # bandeau central
    g += rect(-70, -7, 140, 14, t["b"]) + path("M-70,-7H70M-70,7H70", "none", "gold", 1.8)
    for i in range(-4, 5):
        g += pip("D", i * 15, 0, 9, "gold")
    g += rect(-70, -142.5, 140, 285, "none", "ink", 1) + rect(-73, -145.5, 146, 291, "none", "gold", 1.6)
    return f'<g transform="translate({W / 2} {H / 2})">{g}</g>'


def back():
    c1, c2 = "#16233f", "#0e1730"
    g = rect(0, 0, W, H, c1)
    # écailles déco
    g += f'<clipPath id="bk"><rect x="16" y="16" width="{W - 32}" height="{H - 32}" rx="8"/></clipPath><g clip-path="url(#bk)">'
    R = 26
    for j in range(-1, 15):
        for i in range(-1, 7):
            x = 16 + i * 2 * R * .8 + (R * .8 if j % 2 else 0)
            y = H - 10 - (14 - j) * -0 - j * R * .9 + 30
            for k, rr in enumerate((R, R * .74, R * .48, R * .22)):
                g += circ(round(x, 2), round(y, 2), round(rr, 2), c2 if k % 2 == 0 else c1, "gold", 1.1 if k == 0 else .8)
    g += "</g>"
    g += rect(16, 16, W - 32, H - 32, "none", "gold", 2.4, 8) + rect(10, 10, W - 20, H - 20, "none", "gold", 1, 11)
    # médaillon
    cx, cy = W / 2, H / 2
    g += circ(cx, cy, 58, c2, "gold", 2.6) + circ(cx, cy, 53, "none", "gold", .9)
    g += rays(cx, cy, 36, 51, 0, 360, 49, 1)
    g += circ(cx, cy, 35, c1, "gold", 1.6)
    for i, s in enumerate(["S", "H", "C", "D"]):
        a = math.radians(-90 + 90 * i)
        g += pip(s, round(cx + 18.5 * math.cos(a), 2), round(cy + 18.5 * math.sin(a), 2), 15, "gold", 90 * i)
    g += pip("D", cx, cy, 8, "gold")
    return g


def card(s, r):
    body = rect(0, 0, W, H, "paper") + frame()
    body += ace(s) if r == 1 else pips(s, r) if r <= 10 else court(s, r)
    if r > 10:  # réserve de papier sous l'index
        for tr in ("", f'transform="rotate(180 {W / 2} {H / 2})"'):
            body += f'<g {tr}>' + rect(12, 14, 36.5, 74, "paper") + "</g>"
    return body + index(s, r)


def page(cells, cols, rows, cw, ch, vb, bg):
    out = [f'<!doctype html><meta charset="utf-8"><style>@font-face{{font-family:Abril;src:url("file://{FONT}")}}'
           f'*{{margin:0}}body{{width:{cols * cw}px;height:{rows * ch}px;background:{bg};overflow:hidden}}'
           f'svg{{position:absolute}}</style>']
    for i, c in enumerate(cells):
        if c:
            out.append(f'<svg style="left:{i % cols * cw}px;top:{i // cols * ch}px" width="{cw}" height="{ch}" '
                       f'viewBox="{vb}" preserveAspectRatio="none">{c}</svg>')
    return "".join(out)


def main():
    global MASK
    dst = pathlib.Path(sys.argv[1])
    dst.mkdir(parents=True, exist_ok=True)
    for MASK in (False, True):
        cells = [card(s, r) for s in SUITS for r in RANKS] + [back()]
        (dst / ("mask.html" if MASK else "color.html")).write_text(
            page(cells, COLS, ROWS, CELL_W, CELL_H, f"0 0 {W} {H}", "#000"))
    MASK = False
    icons = [f'<path transform="translate(50 50) scale(84)" d="{SUIT_PATH[s]}" fill="#fff"/>' for s in SUITS]
    (dst / "icons.html").write_text(page(icons, 4, 1, 256, 256, "0 0 100 100", "transparent"))
    # Tracés réutilisés par Blender pour les médaillons en relief.
    (dst / "suits.svg").write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="-1 -1 2 2">' + "".join(
        f'<path id="{s}" d="{SUIT_PATH[s]}"/>' for s in SUITS) + "</svg>")


main()
