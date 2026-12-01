"""Genera los stickers animados incluidos (Lottie) en src/render/stickers.

Son dibujos propios del proyecto (misma licencia GPL-3.0-or-later). La lista y sus nombres están en
`core::builtinStickers()`; una prueba comprueba que coinciden. Uso: python scripts/generar-stickers.py
"""
import json
import math
import random
from pathlib import Path

FPS = 30
SIZE = 512
C = SIZE / 2
K = 0.5522847498  # tiradores de un cuarto de círculo

RED = "#ff3d57"
YELLOW = "#ffd23f"
ORANGE = "#ff8a1f"
GREEN = "#22c26b"
BLUE = "#2e8bff"
VIOLET = "#7c6cff"
PINK = "#ff5fa8"
CYAN = "#35d6ee"
WHITE = "#ffffff"
INK = "#1b2030"


def rgb(color):
    return [round(int(color[i:i + 2], 16) / 255, 4) for i in (1, 3, 5)] + [1]


# ---- Propiedades ----

def fixed(value):
    return {"a": 0, "k": value}


def keys(frames, ease="suave"):
    """frames: [(fotograma, valor), ...]. ease: «suave», «lineal» o «salto»."""
    curve = {"suave": ((0.45, 0.0), (0.55, 1.0)), "lineal": ((0.0, 0.0), (1.0, 1.0)),
             "frena": ((0.2, 0.7), (0.4, 1.0)), "salto": None}[ease]
    out = []
    for index, (t, value) in enumerate(frames):
        k = {"t": t, "s": value if isinstance(value, list) else [value]}
        if index + 1 < len(frames):
            if curve is None:
                k["h"] = 1
            else:
                (ox, oy), (ix, iy) = curve
                k["o"] = {"x": [ox], "y": [oy]}
                k["i"] = {"x": [ix], "y": [iy]}
        out.append(k)
    return {"a": 1, "k": out}


def prop(value):
    return value if isinstance(value, dict) else fixed(value)


def transform(p=(0, 0), a=(0, 0), s=100, r=0, o=100):
    scale = s if isinstance(s, dict) else fixed([s, s] if not isinstance(s, (list, tuple)) else list(s))
    return {"p": p if isinstance(p, dict) else fixed(list(p)), "a": fixed(list(a)), "s": scale, "r": prop(r), "o": prop(o)}


# ---- Formas ----

def path(points, closed=True):
    """points: [(x, y) o (x, y, inX, inY, outX, outY)]."""
    full = [tuple(p) + (0,) * (6 - len(p)) for p in points]
    return {"ty": "sh", "ks": fixed({"c": closed, "v": [[p[0], p[1]] for p in full], "i": [[p[2], p[3]] for p in full],
                                     "o": [[p[4], p[5]] for p in full]})}


def ellipse(w, h=None, at=(0, 0)):
    return {"ty": "el", "p": fixed(list(at)), "s": prop([w, h if h is not None else w])}


def rect(w, h, r=0, at=(0, 0)):
    return {"ty": "rc", "p": fixed(list(at)), "s": fixed([w, h]), "r": fixed(r)}


def star(points, outer, inner, roundness=0):
    return {"ty": "sr", "sy": 1, "pt": fixed(points), "p": fixed([0, 0]), "r": fixed(0), "or": fixed(outer),
            "ir": fixed(inner), "os": fixed(roundness), "is": fixed(roundness)}


def fill(color, opacity=100):
    return {"ty": "fl", "c": fixed(rgb(color)), "o": prop(opacity), "r": 1}


def stroke(color, width, opacity=100):
    return {"ty": "st", "c": fixed(rgb(color)), "o": prop(opacity), "w": prop(width), "lc": 2, "lj": 2}


def trim(start=0, end=100, offset=0):
    return {"ty": "tm", "s": prop(start), "e": prop(end), "o": prop(offset), "m": 1}


def group(*items, **placement):
    """Formas, luego modificadores y pinturas (el relleno antes que el contorno: queda debajo)."""
    shapes = [i for i in items if i["ty"] not in ("fl", "st")]
    paints = [i for i in items if i["ty"] in ("fl", "st")]
    # En Lottie lo primero de la lista queda encima.
    return {"ty": "gr", "it": shapes + paints[::-1] + [dict(transform(**placement), ty="tr")]}


def layer(*groups, frames, p=(C, C), a=(0, 0), s=100, r=0, o=100):
    ks = transform(p=p if isinstance(p, dict) else (p[0], p[1]), a=a, s=s, r=r, o=o)
    return {"ty": 4, "ip": 0, "op": frames, "st": 0, "ks": ks, "shapes": list(groups)[::-1]}


def animation(name, frames, layers):
    """layers: de abajo arriba."""
    ordered = layers[::-1]
    for index, item in enumerate(ordered):
        item["ind"] = index + 1
    return {"v": "5.7.0", "nm": name, "fr": FPS, "ip": 0, "op": frames, "w": SIZE, "h": SIZE, "assets": [], "layers": ordered}


# ---- Dibujos ----

def heart_points(r):
    return [(0, -0.45 * r, 0.2 * r, -0.62 * r, -0.2 * r, -0.62 * r),
            (-r, -0.36 * r, 0, -0.76 * r, 0, 0.64 * r),
            (0, r, -0.36 * r, -0.4 * r, 0.36 * r, -0.4 * r),
            (r, -0.36 * r, 0, 0.64 * r, 0, -0.76 * r)]


def corazon():
    n = 36
    beat = keys([(0, [100, 100]), (4, [118, 118]), (9, [96, 96]), (13, [112, 112]), (20, [100, 100]), (n, [100, 100])])
    heart = group(path(heart_points(190)), fill(RED), stroke(WHITE, 16))
    shine = group(path([(-130, -70, 0, 0, 10, -55), (-70, -125, -45, 8, 0, 0)], False), stroke(WHITE, 20, 75))
    return animation("Corazón", n, [layer(heart, shine, frames=n, p=(C, C - 5), s=beat)])


def me_gusta():
    n = 45
    hand = path([(-60, -20), (-5, -90), (2, -170, -6, 26, 4, -26), (45, -196, -30, 0, 34, 0), (78, -140, 0, -34, 0, 24),
                 (58, -50), (150, -50, 0, 0, 34, 0), (178, -8, 0, -26, 0, 18), (158, 28, 16, -12, 18, 14),
                 (160, 84, 22, -26, 4, 22), (132, 130, 18, -16, 2, 24), (96, 176, 30, -4, -30, 0), (-20, 170, 40, 8, 0, 0),
                 (-60, 150)])
    cuff = rect(90, 200, 16, (-120, 65))
    body = group(hand, fill(YELLOW), stroke(WHITE, 16))
    sleeve = group(cuff, fill(BLUE), stroke(WHITE, 16))
    tilt = keys([(0, 0), (8, -18), (16, 6), (22, 0), (n, 0)])
    grow = keys([(0, [100, 100]), (8, [112, 112]), (16, [96, 96]), (22, [100, 100]), (n, [100, 100])])
    return animation("Me gusta", n, [layer(sleeve, body, frames=n, p=(C - 10, C + 90), a=(-10, 90), s=grow, r=tilt)])


def cara_feliz():
    n = 60
    face = group(ellipse(380), fill(YELLOW), stroke(WHITE, 16))
    blink = keys([(0, [100, 100]), (30, [100, 100]), (33, [100, 10]), (36, [100, 100]), (n, [100, 100])])
    eyes = [group(ellipse(44, 66), fill(INK), p=(x, -55), s=blink) for x in (-70, 70)]
    mouth = group(path([(-105, 40, 0, 0, 20, 0), (105, 40, -20, 0, 0, 90), (0, 130, 68, 0, -68, 0),
                        (-105, 40, 0, 90, 0, 0)]), fill(INK))
    cheeks = [group(ellipse(60, 36), fill(ORANGE, 70), p=(x, 20)) for x in (-130, 130)]
    sway = keys([(0, -7), (15, 7), (30, -7), (45, 7), (n, -7)])
    return animation("Cara feliz", n, [layer(face, *cheeks, *eyes, mouth, frames=n, r=sway)])


def estrella():
    n = 60
    body = group(star(5, 200, 92, 8), fill(YELLOW), stroke(WHITE, 16))
    turn = keys([(0, -14), (15, 14), (30, -14), (45, 14), (n, -14)])
    grow = keys([(0, [96, 96]), (15, [108, 108]), (30, [96, 96]), (45, [108, 108]), (n, [96, 96])])
    sparks = []
    for index, (x, y) in enumerate([(-180, -165), (190, -130), (160, 180)]):
        start = index * 15
        pop = keys([(0, [0, 0]), (start, [0, 0]), (start + 10, [100, 100]), (start + 25, [0, 0]), (n, [0, 0])])
        sparks.append(layer(group(star(4, 48, 12), fill(WHITE)), frames=n, p=(C + x, C + y), s=pop))
    return animation("Estrella", n, [layer(body, frames=n, p=(C, C + 12), s=grow, r=turn)] + sparks)


def badge(name, color, strokes, n=60):
    """Círculo que aparece y un signo que se traza encima."""
    pop = keys([(0, [0, 0]), (9, [112, 112]), (14, [100, 100]), (n, [100, 100])])
    back = layer(group(ellipse(380), fill(color), stroke(WHITE, 16)), frames=n, s=pop)
    marks = []
    for index, points in enumerate(strokes):
        start = 10 + index * 8
        draw = keys([(0, 0), (start, 0), (start + 10, 100), (n, 100)], "frena")
        shown = keys([(0, 0), (start, 100), (n, 100)], "salto")
        marks.append(layer(group(path(points, False), trim(0, draw), stroke(WHITE, 44)), frames=n, o=shown))
    return animation(name, n, [back] + marks)


def visto():
    return badge("Visto bueno", GREEN, [[(-100, 5), (-30, 75), (105, -70)]])


def error():
    return badge("Equis", RED, [[(-75, -75), (75, 75)], [(75, -75), (-75, 75)]])


def atencion():
    n = 45
    triangle = path([(0, -190, -22, 0, 22, 0), (200, 150, -14, -24, 18, 30), (168, 190, 30, 0, 0, 0), (-168, 190, 0, 0, -30, 0),
                     (-200, 150, -18, 30, 14, -24)])
    sign = group(triangle, fill(YELLOW), stroke(WHITE, 16))
    mark = group(rect(48, 150, 24, (0, 0)), fill(INK))
    dot = group(ellipse(56, at=(0, 125)), fill(INK))
    shake = keys([(0, 0), (3, -10), (6, 10), (9, -8), (12, 8), (15, -4), (18, 0), (n, 0)])
    return animation("Atención", n, [layer(sign, mark, dot, frames=n, p=(C, C + 5), r=shake)])


ARROW = [(-60, -190), (60, -190), (60, 20), (150, 20), (0, 190), (-150, 20), (-60, 20)]


def flecha(name, rotation, offset):
    n = 30
    move = keys([(0, [C - offset[0], C - offset[1]]), (15, [C + offset[0], C + offset[1]]), (n, [C - offset[0], C - offset[1]])])
    body = group(path(ARROW), fill(RED), stroke(WHITE, 18))
    return animation(name, n, [layer(body, frames=n, p=move, r=rotation, s=90)])


def flecha_abajo():
    return flecha("Flecha abajo", 0, (0, 32))


def flecha_derecha():
    return flecha("Flecha derecha", -90, (32, 0))


def circulo_rojo():
    n = 75
    # Una vuelta a mano, que se pasa un poco del punto de partida.
    loop = [(40, -165, 0, 0, -120, -20), (-225, -20, 8, -110, -6, 105), (-20, 170, -125, 2, 130, -4),
            (228, 5, 2, 108, -2, -100), (10, -180, 125, 0, -70, 0), (-120, -150, 40, -16, 0, 0)]
    draw = keys([(0, 0), (24, 100), (n, 100)], "frena")
    return animation("Círculo rojo", n, [layer(group(path(loop, False), trim(0, draw), stroke(RED, 28)), frames=n)])


def campana():
    n = 45
    body = path([(0, -165, 80, 0, -80, 0), (-115, -40, 0, -80, 0, 60), (-170, 105, 30, -24, 0, 0), (-150, 130), (150, 130),
                 (170, 105, 0, 0, -30, -24), (115, -40, 0, 60, 0, -80)])
    bell = group(body, fill(YELLOW), stroke(WHITE, 16))
    knob = group(ellipse(52, at=(0, -178)), fill(ORANGE), stroke(WHITE, 12))
    clapper = group(ellipse(80, at=(0, 150)), fill(ORANGE), stroke(WHITE, 12))
    swing = keys([(0, 0), (4, 24), (9, -22), (14, 17), (19, -12), (24, 7), (29, 0), (n, 0)])
    waves = []
    for side in (-1, 1):
        arc = path([(side * 190, -120, 0, 0, side * 40, 40), (side * 215, -15, side * 8, -55, 0, 0)], False)
        shown = keys([(0, 0), (3, 100), (24, 100), (30, 0), (n, 0)])
        waves.append(layer(group(arc, stroke(WHITE, 20)), frames=n, o=shown))
    return animation("Campana", n, [layer(clapper, knob, bell, frames=n, p=(C, C - 160), a=(0, -160), r=swing)] + waves)


def reproducir():
    n = 45
    ring = layer(group(ellipse(300), stroke(RED, 18)), frames=n, s=keys([(0, [100, 100]), (n, [165, 165])], "frena"),
                 o=keys([(0, 90), (n, 0)], "lineal"))
    button = group(ellipse(300), fill(RED), stroke(WHITE, 16))
    triangle = group(path([(-45, -80, -2, -14, 14, 6), (95, -8, -12, -8, 12, 8), (-45, 80, 14, -6, -2, 14)]), fill(WHITE))
    pulse = keys([(0, [100, 100]), (8, [111, 111]), (18, [100, 100]), (n, [100, 100])])
    return animation("Reproducir", n, [ring, layer(button, triangle, frames=n, s=pulse)])


def clic():
    n = 36
    ripple = layer(group(ellipse(150), stroke(WHITE, 18)), frames=n, p=(C - 60, C - 70),
                   s=keys([(0, [0, 0]), (10, [0, 0]), (30, [180, 180]), (n, [180, 180])], "frena"),
                   o=keys([(0, 0), (10, 100), (30, 0), (n, 0)], "lineal"))
    cursor = path([(0, 0), (0, 235), (58, 182), (98, 272), (146, 250), (106, 162), (182, 158)])
    press = keys([(0, [C + 20, C + 20]), (9, [C - 60, C - 70]), (13, [C - 60, C - 70]), (26, [C + 20, C + 20]),
                  (n, [C + 20, C + 20])])
    size = keys([(0, [100, 100]), (9, [100, 100]), (11, [86, 86]), (15, [100, 100]), (n, [100, 100])])
    return animation("Clic", n, [ripple, layer(group(cursor, fill(WHITE), stroke(INK, 16)), frames=n, p=press, s=size)])


def grabando():
    n = 40
    ring = layer(group(ellipse(380), stroke(WHITE, 30)), frames=n)
    dot = layer(group(ellipse(270), fill(RED)), frames=n, o=keys([(0, 100), (20, 20), (n, 100)]))
    return animation("Grabando", n, [ring, dot])


def falling(x, y_from, y_to, phase, n):
    """Posición que recorre de y_from a y_to en un ciclo de n fotogramas, empezando en `phase`."""
    at = lambda t: [x, y_from + (y_to - y_from) * t]
    wrap = round(n * (1 - phase), 2)
    if wrap <= 0.5 or wrap >= n - 0.5:
        return keys([(0, at(0)), (n, at(1))], "lineal")
    frames = keys([(0, at(phase)), (wrap, at(1)), (wrap + 0.01, at(0)), (n, at(phase))], "lineal")
    return frames


def confeti():
    n = 90
    rng = random.Random(7)
    colors = [RED, YELLOW, GREEN, BLUE, VIOLET, PINK, CYAN]
    layers = []
    for index in range(70):
        x = rng.uniform(10, SIZE - 10)
        w, h = rng.uniform(12, 24), rng.uniform(8, 34)
        turns = rng.choice([-2, -1, 1, 2])
        piece = rect(w, h, 3) if index % 4 else ellipse(w)
        flip = rng.randint(2, 4)
        scale = keys([(round(n * i / (flip * 2), 2), [100 if i % 2 == 0 else 20, 100]) for i in range(flip * 2 + 1)])
        layers.append(layer(group(piece, fill(colors[index % len(colors)]), s=scale), frames=n,
                            p=falling(x, -30, SIZE + 30, rng.random(), n),
                            r=keys([(0, 0), (n, 360 * turns)], "lineal")))
    return animation("Confeti", n, layers)


def fuegos():
    n = 75
    layers = []
    for burst, (cx, cy, color, start) in enumerate([(170, 180, YELLOW, 1), (350, 240, PINK, 22), (230, 340, CYAN, 42)]):
        for ray in range(16):
            angle = 2 * math.pi * ray / 16 + burst * 0.2
            reach = 140 if ray % 2 == 0 else 100
            end = [cx + reach * math.cos(angle), cy + reach * math.sin(angle)]
            move = keys([(0, [cx, cy]), (start, [cx, cy]), (start + 30, [end[0], end[1] + 22]),
                         (n, [end[0], end[1] + 22])], "frena")
            shown = keys([(0, 0), (start, 0), (start + 1, 100), (start + 18, 100), (start + 32, 0), (n, 0)], "lineal")
            size = keys([(0, [100, 100]), (start + 12, [100, 100]), (start + 32, [30, 30]), (n, [30, 30])], "lineal")
            layers.append(layer(group(ellipse(22 if ray % 2 == 0 else 15), fill(color)), frames=n, p=move, o=shown, s=size))
    return animation("Fuegos artificiales", n, layers)


def globos():
    n = 150
    layers = []
    for x, color, phase, size in [(130, RED, 0.35, 100), (390, BLUE, 0.7, 90), (255, YELLOW, 0.05, 112)]:
        body = path([(0, -95, 52, 0, -52, 0), (-72, -15, 0, -48, 0, 55), (0, 80, -38, -8, 38, -8), (72, -15, 0, 55, 0, -48)])
        knot = path([(0, 76), (-14, 100), (14, 100)])
        string = path([(0, 100, 0, 0, 26, 30), (0, 175, -24, -24, 24, 24), (-6, 235, 18, -24, 0, 0)], False)
        shine = path([(-46, -30, 0, 0, 3, -24), (-18, -64, -20, 6, 0, 0)], False)
        sway = keys([(0, -6), (n * 0.25, 6), (n * 0.5, -6), (n * 0.75, 6), (n, -6)])
        layers.append(layer(group(string, stroke(WHITE, 6)), group(knot, fill(color)), group(body, fill(color)),
                            group(shine, stroke(WHITE, 12, 70)), frames=n, p=falling(x, SIZE + 140, -250, phase, n), s=size,
                            r=sway))
    return animation("Globos", n, layers)


def destellos():
    n = 60
    layers = []
    spots = [(150, 150, 100, 0), (370, 110, 62, 14), (400, 340, 90, 28), (170, 390, 58, 40), (270, 250, 44, 50)]
    for x, y, radius, start in spots:
        marks = [(0, 0), (18, 100), (36, 0)]
        times = {}
        for t, value in marks:
            times[(start + t) % n] = value
        # El ciclo empieza y acaba igual: se calcula lo que vale en el fotograma 0.
        def value_at(frame, begin=start):
            local = (frame - begin) % n
            return max(0, 100 * (1 - abs(local - 18) / 18)) if local < 36 else 0
        points = sorted(set([0, n] + [t for t in times]))
        scale = keys([(t, [round(value_at(t), 1)] * 2) for t in points])
        turn = keys([(0, 0), (n, 90)], "lineal")
        layers.append(layer(group(star(4, radius, radius * 0.18), fill(WHITE)),
                            group(star(4, radius * 0.55, radius * 0.1), fill(YELLOW)), frames=n, p=(x, y), s=scale, r=turn))
    return animation("Destellos", n, layers)


def ondas():
    n = 60
    layers = []
    for index in range(3):
        phase = index / 3
        def sample(t):
            local = (t / n + phase) % 1.0
            return local
        wrap = n * (1 - phase)
        grow = lambda v: [round(20 + 200 * v, 2)] * 2
        fade = lambda v: round(100 * (1 - v), 2)
        if index == 0:
            scale = keys([(0, grow(0)), (n, grow(1))], "lineal")
            alpha = keys([(0, fade(0)), (n, fade(1))], "lineal")
        else:
            scale = keys([(0, grow(phase)), (wrap, grow(1)), (wrap + 0.01, grow(0)), (n, grow(phase))], "lineal")
            alpha = keys([(0, fade(phase)), (wrap, fade(1)), (wrap + 0.01, fade(0)), (n, fade(phase))], "lineal")
        layers.append(layer(group(ellipse(220), stroke(CYAN, 16)), frames=n, s=scale, o=alpha))
    layers.append(layer(group(ellipse(70), fill(CYAN), stroke(WHITE, 12)), frames=n))
    return animation("Ondas", n, layers)


def cargando():
    n = 36
    back = layer(group(ellipse(360), stroke(WHITE, 52, 30)), frames=n)
    arc = layer(group(ellipse(360), trim(0, keys([(0, 14), (18, 62), (n, 14)])), stroke(VIOLET, 52)), frames=n,
                r=keys([(0, 0), (n, 360)], "lineal"))
    return animation("Cargando", n, [back, arc])


STICKERS = {
    "corazon": corazon, "me-gusta": me_gusta, "cara-feliz": cara_feliz, "estrella": estrella, "visto": visto, "error": error,
    "atencion": atencion, "flecha-abajo": flecha_abajo, "flecha-derecha": flecha_derecha, "circulo-rojo": circulo_rojo,
    "campana": campana, "reproducir": reproducir, "clic": clic, "grabando": grabando, "confeti": confeti, "fuegos": fuegos,
    "globos": globos, "destellos": destellos, "ondas": ondas, "cargando": cargando,
}


def main():
    out = Path(__file__).resolve().parent.parent / "src" / "render" / "stickers"
    out.mkdir(parents=True, exist_ok=True)
    for name, build in STICKERS.items():
        text = json.dumps(build(), ensure_ascii=False, separators=(",", ":"))
        (out / f"{name}.json").write_text(text + "\n", encoding="utf-8", newline="\n")
    print(len(STICKERS), "stickers en", out)


if __name__ == "__main__":
    main()
