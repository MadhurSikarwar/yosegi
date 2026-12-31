"""guide.py [OUT.pdf]: makes the user guide, docs/Yosegi-User-Guide.pdf, from docs/guide/guide.txt and the pictures beside it.
Effects with their ranges, chains, keys, models and what each command does are read from the source of Yosegi, so that the guide says what the program does.
Needs ReportLab. Says for each page how much room was left, because every page is meant to be full. The markup is explained at the top of guide.txt."""
import io, math, re, sys
from pathlib import Path
from PIL import Image
from reportlab.lib.colors import HexColor, Color
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.utils import ImageReader
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.pdfgen import canvas
from reportlab.platypus import Paragraph

ROOT = Path(__file__).resolve().parent.parent
SRC, PICS = ROOT / 'docs/guide', ROOT / 'docs/guide'
W, H = 595.28, 841.89
STRIP, LEFT, RIGHT, TOP, BOTTOM = 13, 46, 40, 56, 50
WIDTH, HEIGHT = W - LEFT - RIGHT, H - TOP - BOTTOM

# ---------- colours and type, as in src/app/Look.h ----------
C = {k: HexColor('#' + v) for k, v in dict(well='120b09', base='1b1310', raised='2d211b', line='4c392d', frame='80634e', edge='0a0605', skin='fbeccb', text='dfcfb0', dim='b8a285', faint='84705b', brass='ecae2e', red='d8432b', orange='e97b2a', green='9fb03c', blue='3aa59b', ink='1a0d0a').items()}
WOODS = ['3aa59b', 'ecae2e', 'c4619a', '5f90da', '9fb03c', 'e97b2a', 'd9c39a', 'e0454a']
WEAVES = ['measures', 'blocks', 'feathers', 'pinwheel', 'basket', 'scales', 'checker', 'hemp']
for n, f in (('Plex', 'Regular'), ('PlexM', 'Medium'), ('PlexS', 'SemiBold')): pdfmetrics.registerFont(TTFont(n, str(ROOT / f'assets/fonts/IBMPlexSansCondensed-{f}.ttf')))


def style(size, lead, colour='text', font='Plex', **k): return ParagraphStyle('s', fontName=font, fontSize=size, leading=lead, textColor=C[colour], allowWidows=0, allowOrphans=0, splitLongWords=1, **k)


BODY, INTRO, STEP, CELL, CELLB, HEAD, CAP, NOTE, SMALL = style(10.4, 14.7), style(11.8, 16.6, 'skin'), style(10.4, 14.5), style(9.2, 12.3), style(9.2, 12.3, 'skin', 'PlexM'), style(9.2, 12.3, 'brass', 'PlexS'), style(8.8, 11.6, 'dim'), style(9.8, 13.6), style(8.8, 11.5)


def rich(t):
    """**what stands on the screen**, `keys`, and {@place} for the page of a section."""
    t = t.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')
    t = re.sub(r'`([^`]+)`', lambda m: '<font name="PlexM" color="#fbeccb" backColor="#433227">&nbsp;' + m[1].replace(' ', '&nbsp;') + '&nbsp;</font>', t)
    t = re.sub(r'\*\*([^*]+)\*\*', r'<font name="PlexS" color="#fbeccb">\1</font>', t)
    t = re.sub(r'\*([^*\n]+)\*', r'<font name="PlexM" color="#fbeccb">\1</font>', t)
    def ref(m):
        p = PLACES.get(m[1]); MISSING.discard(m[1]) if p else MISSING.add(m[1]); return f'<a href="#{m[1]}" color="#ecae2e">{p[1] if p else "?"}, page {p[0] if p else 0}</a>'
    t = re.sub(r'\{@([\w-]+)\}', ref, t)
    return re.sub(r'(https?://[^\s,)]+[^\s,.)])', r'<a href="\1" color="#ecae2e">\1</a>', t)


PLACES, MISSING = {}, set()  # anchor: (page, name), from the pass before


# ---------- reading the source ----------
def cpp(text, start):
    """The value of a C++ initialiser after `start`, as lists. Calls become lists that begin with the name of what is called."""
    i = text.index(start) + len(start); i = text.index('{', i); toks = re.findall(r'"(?:[^"\\]|\\.)*"|//[^\n]*|/\*.*?\*/|-?\d+\.?\d*(?:e\d+)?f?|[A-Za-z_][\w:]*|[{}(),]', text[i:i + 90000], re.S); toks = [t for t in toks if not t.startswith(('//', '/*'))]; at = 0
    def value():
        nonlocal at; t = toks[at]; at += 1
        if t in '{(':
            out = []; end = '}' if t == '{' else ')'
            while toks[at] != end:
                if toks[at] == ',': at += 1; continue
                out.append(value())
            at += 1; return out
        if t[0] == '"':
            s = t[1:-1]
            while toks[at][0] == '"': s += toks[at][1:-1]; at += 1
            return s.encode().decode('unicode_escape').encode('latin1').decode('utf-8') if '\\x' in s else s.replace('\\"', '"')
        if re.match(r'-?\d', t): return float(t.rstrip('f'))
        if at < len(toks) and toks[at] == '(': return [t] + value()
        return t
    return value()


def source(p): return (ROOT / p).read_text(encoding='utf-8')


MODEL, HELP, DIALOGS, SEPARATE = source('src/core/Model.cpp'), source('src/app/Help.cpp'), source('src/app/Dialogs.cpp'), source('src/core/Separate.cpp')
VERSION = re.search(r'project\(Yosegi VERSION ([\d.]+)', source('CMakeLists.txt'))[1]
NOTES = cpp(source('src/core/Tempo.cpp'), 'std::vector<const char*> n ')
SPECS = {s[0].split('::')[1]: s for s in cpp(MODEL, 'static const std::vector<FxSpec> all ')}
ABOUT = {a[0].split('::')[1]: (a[1], dict((k, v) for k, v in a[2])) for a in cpp(HELP, 'static const std::vector<About> all ')}
CHAINS = cpp(MODEL, 'static const std::vector<ChainPreset> all ')
KEYS = cpp(DIALOGS, 'const std::vector<Shortcut>& shortcuts()\n{\n    static const std::vector<Shortcut> v ' if 'shortcuts()\n{' in DIALOGS else 'shortcuts()\r\n{\r\n    static const std::vector<Shortcut> v ')
MOUSE = cpp(DIALOGS[DIALOGS.index('mouseMoves()'):], 'std::vector<Shortcut> v ')
MODELS = cpp(SEPARATE, 'static const std::vector<SeparationModel> m ')


# Explanations in the source that belong to nothing on the screen any more, and two that say something else than what happens.
GONE = {'Bar 1', 'Position', 'Subfolders', 'Quality of separation', 'Add dither', 'Letters', 'Play with letters', 'Velocity', 'File, Set up extras'}
INSTEAD = {'Go to this tempo': 'Puts the playhead where this tempo begins.', 'Choose folder...': 'Where the new files go. Without one, you are asked when you start.'}


def commands():
    """What each thing on the screen does, in the groups of the source."""
    t = HELP[HELP.index('std::map<String, const char*> all {'):]; t = t[:t.index('\n    };')]; out = []
    for part in re.split(r'\n\s*// ', t)[1:]:
        name, body = part.split('\n', 1); pairs = {}
        for k, v in cpp('x {' + body + '}', 'x'):
            if k not in GONE and (len(k) > 3 or k in ('Cut', 'Pan', 'Bus')): pairs.setdefault(INSTEAD.get(k, v), []).append(k)
        out.append((name.strip(), sorted((ks, v) for v, ks in pairs.items())))
    return out


# ---------- inlay, as in src/app/Inlay.cpp ----------
def mix(a, b, k): return tuple(x + (y - x) * k for x, y in zip(a, b))
def rgb(h): return tuple(int(h[i:i + 2], 16) / 255 for i in (0, 2, 4))
def pt(c, r, a): return (c[0] + r * math.sin(a), c[1] - r * math.cos(a))


def weave(kind, s):
    """One repeat of a weave: its size, and pieces as (points, tone, shade)."""
    out = []; add = lambda p, tone, shade=0: out.append((p, tone, shade)); h = s * math.sqrt(3) / 2; w = t = s
    def tri(each):
        for j in range(2):
            y, o = j * h, s / 2 if j else 0; each([(o, y), (o + s, y), (o + s / 2, y + h)], False, j); each([(o + s * 1.5, y + h), (o + s / 2, y + h), (o + s, y)], True, j)
    mid = lambda v: (sum(p[0] for p in v) / 3, sum(p[1] for p in v) / 3)
    if kind in ('hemp', 'scales'):
        t = 2 * h
        def hemp(v, up, j):
            c = mid(v)
            for k in range(3): add([v[k], v[(k + 1) % 3], c], k, .16 if up else 0)
        def scales(v, up, j):
            add(v, (0 if j else 1) if up else 2)
            if up: c = mid(v); add([(c[0] + (p[0] - c[0]) * .42, c[1] + (p[1] - c[1]) * .42) for p in v], 1 if j else 3)
        tri(hemp if kind == 'hemp' else scales)
    elif kind in ('blocks', 'pinwheel'):
        a = s * .56; w, t = math.sqrt(3) * a, 3 * a
        for j in range(2):
            c = (w / 2 if j else 0, j * 1.5 * a); v = lambda k, r=a: pt(c, r, math.pi * k / 3)
            if kind == 'blocks': add([c, v(5), v(0), v(1)], 0); add([c, v(1), v(2), v(3)], 1); add([c, v(3), v(4), v(5)], 2)
            else:
                for k in range(6): add([v(k), v(k + 1), v(k + 1, a * .42), v(k, a * .42)], 2 if k & 1 else 1, .08 if k % 3 else 0); add([c, v(k, a * .42), v(k + 1, a * .42)], 0 if k & 1 else 3)
    elif kind == 'measures':
        for cx, cy, o in ((0, 0, 0), (s / 2, s / 2, 1)):
            for r, tone in zip((.5, .35, .2), (1, 2, 3) if o else (2, 0, 1)): q = r * s; add([(cx, cy - q), (cx + q, cy), (cx, cy + q), (cx - q, cy)], tone)
    elif kind == 'checker':
        q = s / 2
        for i in range(2):
            for j in range(2):
                x, y = i * q, j * q; a, b, c, d, m = (x, y), (x + q, y), (x + q, y + q), (x, y + q), (x + q / 2, y + q / 2)
                if (i + j) & 1: add([a, b, m], 2); add([b, c, m], 1); add([c, d, m], 2, .12); add([d, a, m], 1, .12)
                else: r = q * .27; add([a, b, c, d], 0); add([(m[0], m[1] - r), (m[0] + r, m[1]), (m[0], m[1] + r), (m[0] - r, m[1])], 2)
    elif kind == 'feathers':
        c, k = s / 2, s * .42; t = 2 * k
        for i in range(2):
            for j in range(2): x, y = i * c, j * k; m = x + c / 2; d = (-1 if i else 1) * c * .5; tone = (0 if j else 2) if i else (3 if j else 1); add([(x, y), (m, y + d), (m, y + d + k), (x, y + k)], tone); add([(m, y + d), (x + c, y), (x + c, y + k), (m, y + d + k)], tone, .2)
    else:
        q = s / 2; b = q / 3
        for i in range(2):
            for j in range(2):
                for n in range(3):
                    x, y = i * q, j * q; flat = not (i + j) & 1; r = (x, y + n * b, q, b) if flat else (x + n * b, y, b, q); add([(r[0], r[1]), (r[0] + r[2], r[1]), (r[0] + r[2], r[1] + r[3]), (r[0], r[1] + r[3])], (3 if n == 1 else 0) if flat else (1 if n == 1 else 2))
    return w, t, out


def plate(c, wood, size, dim=0):
    """The tile for a wood, kept in the file once."""
    name = f'w{wood}_{int(size * 10)}_{int(dim * 100)}'; w, t, pieces = weave(WEAVES[wood], size); known = c.__dict__.setdefault('plates', {})
    if name not in known:
        base = rgb(WOODS[wood]); tones = [mix(base, rgb('fff0d2'), .52), base, mix(base, rgb('1a0d0a'), .58), rgb('fbeccb')]; sink = lambda k, sh: Color(*mix(mix(k, (0, 0, 0), sh * .5), rgb('140d0a'), dim))
        c.beginForm(name, 0, 0, w, t); c.setFillColor(Color(*mix(rgb('150c09'), rgb('140d0a'), dim))); c.rect(-1, -1, w + 2, t + 2, stroke=0, fill=1); c.setStrokeColor(Color(*rgb('150c09'))); c.setLineWidth(max(.35, size * .018)); c.setLineJoin(1)
        for p, tone, shade in pieces:
            for ox in (-1, 0, 1):
                for oy in (-1, 0, 1):
                    q = [(x + ox * w, t - (y + oy * t)) for x, y in p]
                    if max(a for a, _ in q) < 0 or min(a for a, _ in q) > w or max(b for _, b in q) < 0 or min(b for _, b in q) > t: continue
                    c.setFillColor(sink(tones[tone], shade)); k = c.beginPath(); k.moveTo(*q[0]); [k.lineTo(*z) for z in q[1:]]; k.close(); c.drawPath(k, stroke=1, fill=1)
        c.endForm(); known[name] = (w, t)
    return name, w, t


def poly(c, pts):
    k = c.beginPath(); k.moveTo(*pts[0]); [k.lineTo(*p) for p in pts[1:]]; k.close(); return k


def inlay(c, pts, wood, size, dim=0, angle=0):
    """Fills a shape with a weave."""
    name, w, t = plate(c, wood, size, dim); c.saveState(); c.clipPath(poly(c, pts), stroke=0, fill=0); cx, cy = pts[0]; c.translate(cx, cy); c.rotate(angle); co, si = math.cos(math.radians(-angle)), math.sin(math.radians(-angle)); q = [((x - cx) * co - (y - cy) * si, (x - cx) * si + (y - cy) * co) for x, y in pts]
    for i in range(math.floor(min(x for x, _ in q) / w), math.ceil(max(x for x, _ in q) / w) + 1):
        for j in range(math.floor(min(y for _, y in q) / t), math.ceil(max(y for _, y in q) / t) + 1): c.saveState(); c.translate(i * w - .01, j * t - .01); c.doForm(name); c.restoreState()
    c.restoreState()


def mitre(x, y, w, h, k): return [(x + k * .7, y + h), (x + w, y + h), (x + w, y + k), (x + w - k * .7, y), (x, y), (x, y + h - k)]
def hexagon(x, y, r): return [pt((x, y), r, math.pi * k / 3) for k in range(6)]


def shape(c, pts, fill=None, stroke=None, width=.8):
    if fill: c.setFillColor(fill)
    if stroke: c.setStrokeColor(stroke); c.setLineWidth(width)
    c.drawPath(poly(c, pts), stroke=int(bool(stroke)), fill=int(bool(fill)))


LETTERS = [(.86, [[(.06, 0), (.43, .5)], [(.8, 0), (.43, .5)], [(.43, .44), (.43, 1)]]), (.86, [[(.43, .1), (.78, .3), (.78, .7), (.43, .9), (.08, .7), (.08, .3), None]]), (.84, [[(.8, .31), (.43, .1), (.08, .3), (.78, .7), (.43, .9), (.05, .69)]]), (.72, [[(.7, .09), (.1, .09), (.1, .91), (.7, .91)], [(.1, .5), (.58, .5)]]), (.86, [[(.8, .31), (.43, .1), (.08, .3), (.08, .7), (.43, .9), (.78, .7), (.78, .52), (.44, .52)]]), (.2, [[(.1, 0), (.1, 1)]])]


def wordmark(c, x, y, h, colour):
    c.saveState(); c.setStrokeColor(colour); c.setLineWidth(.19 * h); c.setLineJoin(0); c.setMiterLimit(8); at = x
    for w, lines in LETTERS:
        for l in lines:
            k = c.beginPath(); k.moveTo(at + l[0][0] * h, y + h - l[0][1] * h)
            for p in l[1:]: k.close() if p is None else k.lineTo(at + p[0] * h, y + h - p[1] * h)
            c.drawPath(k, stroke=1, fill=0)
        at += (w + .16) * h
    c.restoreState(); return at - .16 * h - x


def lid(c, x0, y0, w, h, scale=1.0, dim=.12):
    """The lid of a puzzle box: bands of inlay at a slant."""
    c.saveState(); c.clipPath(poly(c, [(x0, y0), (x0 + w, y0), (x0 + w, y0 + h), (x0, y0 + h)]), stroke=0, fill=0); c.setFillColor(HexColor('#0d0806')); c.rect(x0, y0, w, h, stroke=0, fill=1); tilt = 53.1; reach = w + h; c.translate(x0 + w / 2, y0 + h / 2); c.rotate(tilt)
    def lay(x, y, ww, hh, wood, size, angle=0, joint=4):
        j = joint / 2; r = [(x + j, y + j), (x + ww - j, y + j), (x + ww - j, y + hh - j), (x + j, y + hh - j)]; t = math.radians(tilt)
        q = [(a * math.cos(t) - b * math.sin(t), a * math.sin(t) + b * math.cos(t)) for a, b in r]
        if max(a for a, _ in q) < -w / 2 or min(a for a, _ in q) > w / 2 or max(b for _, b in q) < -h / 2 or min(b for _, b in q) > h / 2: return
        # Only the part that can be seen is laid.
        far = math.hypot(w, h) / 2 + 4; r = [(max(-far, min(far, a)), max(-far, min(far, b))) for a, b in r]; inlay(c, r, wood, size * scale, dim, angle)
    s = scale; lay(-reach, -26 * s, reach * 2, 104 * s, 7, 52); lay(-reach, -72 * s, reach * 2, 46 * s, 1, 23); lay(-reach, -84 * s, reach * 2, 12 * s, 6, 12, 0, 3)
    for side, order in ((0, [3, 6, 5, 0, 4, 2, 1]), (1, [2, 4, 0, 1, 3, 5, 6])):
        widths = [168, 92, 210, 64, 150, 120, 188]; x, n = -reach * .9, 0
        while x < reach:
            k = n % 7; ww = widths[(k + side * 3) % 7] * s; lay(x, -84 * s - reach if side else 78 * s, ww, reach, order[k], 44 if k % 3 == 0 else 34, 0 if side else 90); x += ww; n += 1
    c.restoreState()


# ---------- blocks: each knows its height, draws itself, and may be cut in two ----------
class Block:
    before, keep, floats = 8, False, False
    def cut(self, w, h): return None
    def least(self, w): return self.h(w)


class Text(Block):
    def __init__(self, t, st=BODY, before=7, raw=False): self.t, self.st, self.before, self.raw, self.p = t, st, before, raw, None
    def para(self):
        if self.p is None: self.p = Paragraph(self.t if self.raw else rich(self.t), self.st)
        return self.p
    def h(self, w): return self.para().wrap(w, 9999)[1]
    def draw(self, c, x, y, w): p = self.para(); h = p.wrap(w, 9999)[1]; p.drawOn(c, x, y - h)
    def least(self, w): return min(self.h(w), self.st.leading * 2)
    def cut(self, w, h):
        lines = int(h / self.st.leading); total = round(self.h(w) / self.st.leading)
        lines = min(lines, total - 2)
        if lines < 2: return None
        parts = self.para().split(w, lines * self.st.leading + .1)
        if len(parts) != 2: return None
        a, b = Text('', self.st, self.before), Text('', self.st, 0); a.p, b.p = parts; return a, b


class Marked(Block):
    """A paragraph with a number or a piece of wood before it."""
    before = 5
    def __init__(self, t, number=None): self.text, self.number, self.pad = Text(t, STEP), number, 23 if number else 14
    def h(self, w): return max(self.text.h(w - self.pad), 16 if self.number else 0)
    def draw(self, c, x, y, w):
        if self.number: shape(c, hexagon(x + 8, y - 7.6, 8.4), C['brass']); c.setFillColor(C['ink']); c.setFont('PlexS', 9.2); c.drawCentredString(x + 8, y - 10.8, str(self.number))
        else: shape(c, hexagon(x + 5, y - 7.6, 2.6), C['brass'])
        self.text.draw(c, x + self.pad, y, w - self.pad)


class Head(Block):
    keep = True
    def __init__(self, t, level, anchor=None, terms=()): self.t, self.level, self.anchor, self.terms, self.before = t, level, anchor, terms, {2: 17, 3: 12}[level]; self.p = Paragraph(rich(t), style(15.5, 19, 'skin', 'PlexS') if level == 2 else style(11.6, 15, 'brass', 'PlexS'))
    def h(self, w): return self.p.wrap(w - (17 if self.level == 2 else 0), 999)[1] + (6 if self.level == 2 else 0)
    def draw(self, c, x, y, w):
        if self.anchor: c.bookmarkHorizontal(self.anchor, 0, y + 14)
        if self.level == 2: h = self.p.wrap(w - 17, 999)[1]; shape(c, hexagon(x + 5.5, y - 10.6, 5.5), C['brass']); self.p.drawOn(c, x + 17, y - h); c.setStrokeColor(C['line']); c.setLineWidth(.8); c.line(x, y - h - 4.5, x + w, y - h - 4.5)
        else: h = self.p.wrap(w, 999)[1]; self.p.drawOn(c, x, y - h)


class Note(Block):
    before = 10
    kinds = {'tip': ('Tip', 'green', 4), 'care': ('Careful', 'red', 7), 'know': ('Good to know', 'brass', 1), 'try': ('Try it', 'blue', 0)}
    def __init__(self, kind, t):
        name, self.colour, self.wood = self.kinds[kind]; head, _, body = t.partition(': '); self.text = Text(f'<font name="PlexS" color="{C[self.colour].hexval().replace("0x", "#")}">{name}: {rich(head)}.</font> ' + rich(body), NOTE, raw=True)
    def h(self, w): return self.text.h(w - 34) + 16
    def draw(self, c, x, y, w):
        h = self.h(w); shape(c, mitre(x, y - h, w, h, 7), C['raised']); inlay(c, [(x + 5, y), (x + 17, y), (x + 13, y - h), (x, y - h), (x, y - 7)], self.wood, 9); self.text.draw(c, x + 25, y - 7, w - 34)


class Table(Block):
    before = 9
    def __init__(self, rows, widths=None, head=True, small=False): self.rows, self.ws, self.head = [[Paragraph(rich(t), HEAD if head and i == 0 else CELLB if j == 0 else CELL) for j, t in enumerate(r)] for i, r in enumerate(rows)], widths or [1] * len(rows[0]), head
    def col(self, w): s = sum(self.ws); return [w * k / s for k in self.ws]
    def row(self, r, w): return max(p.wrap(k - 11, 999)[1] for p, k in zip(r, self.col(w))) + 6.6
    def h(self, w): return sum(self.row(r, w) for r in self.rows)
    def least(self, w): return sum(self.row(r, w) for r in self.rows[:3])
    def draw(self, c, x, y, w):
        for i, r in enumerate(self.rows):
            h = self.row(r, w); c.setFillColor(C['raised'] if self.head and i == 0 else C['well'] if i % 2 else C['base'])
            c.rect(x, y - h, w, h, stroke=0, fill=1); at = x
            for p, k in zip(r, self.col(w)): q = p.wrap(k - 11, 999)[1]; p.drawOn(c, at + 6, y - 2.6 - q); at += k
            y -= h
        c.setStrokeColor(C['line']); c.setLineWidth(.8); c.line(x, y, x + w, y)
    def cut(self, w, h):
        used, n = 0, 0
        for r in self.rows:
            k = self.row(r, w)
            if used + k > h: break
            used += k; n += 1
        first = 1 if self.head else 0
        n = min(n, len(self.rows) - 2)
        if n < first + 2: return None
        a, b = Table.__new__(Table), Table.__new__(Table); a.__dict__.update(self.__dict__); b.__dict__.update(self.__dict__); a.rows, b.rows = self.rows[:n], self.rows[:first] + self.rows[n:]; b.before = 0; return a, b


def picture(name):
    for e in ('.png', '.jpg'):
        if (PICS / (name + e)).exists(): return PICS / (name + e)
    sys.exit('No picture ' + name)


class Fig(Block):
    before, floats = 10, True
    def __init__(self, names, share, cap):
        self.names, self.share, self.sizes = names, share, [Image.open(picture(n)).size for n in names]; self.cap = Text(cap, CAP) if cap else None
    def pics(self, w):
        w = w * self.share / 100; gap = 12 * (len(self.names) - 1); h = (w - gap) / sum(a / b for a, b in self.sizes); return h, [h * a / b for a, b in self.sizes], w
    def h(self, w): return self.pics(w)[0] + (self.cap.h(w) + 5 if self.cap else 0)
    def draw(self, c, x, y, w):
        h, ws, full = self.pics(w); at = x + (w - full) / 2
        for n, k in zip(self.names, ws): c.drawImage(IMAGES.setdefault(n, ImageReader(str(picture(n)))), at, y - h, k, h, mask='auto'); c.setStrokeColor(C['frame']); c.setLineWidth(.7); c.rect(at, y - h, k, h, stroke=1, fill=0); at += k + 12
        if self.cap: self.cap.draw(c, x + (w - full) / 2, y - h - 5, w)


IMAGES = {}


class Callouts(Fig):
    """The whole window with a number on each part."""
    floats = False
    spots = [(738, 30), (150, 250), (520, 345), (1130, 350), (1130, 409), (1130, 560), (1640, 380), (500, 760), (930, 900), (1390, 1000), (1700, 850), (930, 1060)]
    def draw(self, c, x, y, w):
        super().draw(c, x, y, w); h, ws, full = self.pics(w); k = ws[0] / self.sizes[0][0]; at = x + (w - full) / 2
        for i, (a, b) in enumerate(self.spots): shape(c, hexagon(at + a * k, y - b * k, 9), C['brass'], C['edge'], 1.4); c.setFillColor(C['ink']); c.setFont('PlexS', 9.6); c.drawCentredString(at + a * k, y - b * k - 3.3, str(i + 1))


class Side(Block):
    """A tall picture with text beside it."""
    before = 10
    def __init__(self, name, share, cap, blocks): self.fig, self.share, self.blocks = Fig([name], 100, cap), share, blocks
    def split(self, w): a = w * self.share / 100; return a, w - a - 16
    def inner(self, w): return sum(b.h(w) + (b.before if i else 0) for i, b in enumerate(self.blocks))
    def h(self, w): a, b = self.split(w); return max(self.fig.h(a), self.inner(b))
    def least(self, w): return Group(self.blocks[:2]).h(w)
    def cut(self, w, h):
        # What fits comes first, over the whole width. The picture goes along with the rest, of which there has to be enough to stand beside it.
        a, b = self.split(w); best = None
        for k in range(1, len(self.blocks)):
            rest = Side.__new__(Side); rest.__dict__.update(self.__dict__); rest.blocks = self.blocks[k:]
            if Group(self.blocks[:k]).h(w) <= h and rest.inner(b) > self.fig.h(a) * .55: best = Group(self.blocks[:k]), rest
        return best
    def draw(self, c, x, y, w):
        a, b = self.split(w); self.fig.draw(c, x + b + 16, y, a); extra = (self.h(w) - self.inner(b)) / max(1, len(self.blocks) - 1); extra = min(extra, 7)
        for i, k in enumerate(self.blocks): y -= k.before + extra if i else 0; k.draw(c, x, y, b); y -= k.h(b)


class Group(Block):
    """Blocks that stay together."""
    before = 10
    def __init__(self, blocks): self.blocks = blocks
    def h(self, w): return sum(b.h(w) + (b.before if i else 0) for i, b in enumerate(self.blocks))
    def draw(self, c, x, y, w):
        for i, b in enumerate(self.blocks): y -= b.before if i else 0; b.draw(c, x, y, w); y -= b.h(w)


class Columns(Block):
    """Small print in columns, which are filled one after the other and end at the same height."""
    before = 9
    def __init__(self, blocks, n=2): self.blocks, self.n = blocks, n
    def fill(self, w, h):
        k = (w - 16 * (self.n - 1)) / self.n; cols = [[]]; used = 0
        for i, b in enumerate(self.blocks):
            s = b.before if cols[-1] else 0; need = b.h(k)
            if b.keep and i + 1 < len(self.blocks): need += self.blocks[i + 1].before + self.blocks[i + 1].h(k)
            if used + s + need > h and cols[-1]:
                if len(cols) == self.n: return cols, i
                cols.append([]); used = s = 0
            cols[-1].append(b); used += s + b.h(k)
        return cols, len(self.blocks)
    def h(self, w):
        k = (w - 16 * (self.n - 1)) / self.n; total = sum(b.h(k) + b.before for b in self.blocks); lo, hi = total / self.n * .8, total + 1
        if hasattr(self, 'known') and self.known[0] == w: return self.known[1]
        while hi - lo > 1: m = (lo + hi) / 2; lo, hi = (lo, m) if self.fill(w, m)[1] == len(self.blocks) else (m, hi)
        self.known = (w, hi); return hi
    def least(self, w): return 70
    def cut(self, w, h):
        if h < 60: return None
        _, n = self.fill(w, h)
        if n < 2 or n >= len(self.blocks): return None
        if self.blocks[n - 1].keep: n -= 1
        a, b = Columns(self.blocks[:n], self.n), Columns(self.blocks[n:], self.n); b.before = 0; a.known = (w, h); return a, b
    def draw(self, c, x, y, w):
        k = (w - 16 * (self.n - 1)) / self.n; cols, _ = self.fill(w, self.h(w) + .5)
        for i, col in enumerate(cols):
            at, room = y, self.h(w) - sum(b.h(k) + (b.before if j else 0) for j, b in enumerate(col)); more = min(3, room / max(1, len(col) - 1)) if i + 1 < len(cols) or room < 60 else 0
            for j, b in enumerate(col): at -= b.before + more if j else 0; b.draw(c, x + i * (k + 16), at, k); at -= b.h(k)
            if i: c.setStrokeColor(C['line']); c.setLineWidth(.6); c.line(x + i * (k + 16) - 8, y, x + i * (k + 16) - 8, y - self.h(w))


class Line(Block):
    """A line of the contents: a name, dots and a page."""
    def __init__(self, t, anchor, level): self.t, self.anchor, self.level, self.before, self.keep = t, anchor, level, 10 if level == 0 else 2.2, level == 0
    def h(self, w): return 15 if self.level == 0 else 11.4
    def draw(self, c, x, y, w):
        page = str(PLACES.get(self.anchor, (0,))[0]); font, size = ('PlexS', 11.2) if self.level == 0 else ('Plex', 9); base = y - (11 if self.level == 0 else 8.6); pad = 0 if self.level == 0 else 14; t = self.t
        c.setFont(font, size); c.setFillColor(C['skin' if self.level == 0 else 'text']); end = x + w - pdfmetrics.stringWidth(page, font, size)
        while pdfmetrics.stringWidth(t, font, size) > end - x - pad - 12: t = t[:-2].rstrip() + '…'
        c.drawString(x + pad, base, t); c.setFillColor(C['brass']); c.drawString(end, base, page); a = x + pad + pdfmetrics.stringWidth(t, font, size) + 4; c.setStrokeColor(C['faint']); c.setLineWidth(.5); c.setDash(.6, 2.6)
        if end - 4 > a: c.line(a, base + 1.6, end - 4, base + 1.6)
        c.setDash(); c.linkRect('', self.anchor, (x, y - self.h(w), x + w, y), relative=0, thickness=0)


class Chapter(Block):
    keep, before = True, 26
    def __init__(self, n, t, wood, intro, anchor): self.n, self.t, self.wood, self.anchor, self.intro = n, t, wood, anchor, Text(intro, INTRO)
    def h(self, w): return 66 + 11 + self.intro.h(w)
    def draw(self, c, x, y, w):
        c.bookmarkHorizontal(self.anchor, 0, y + 14); inlay(c, [(x - 6, y), (W, y), (W, y - 66), (x - 6, y - 66)], self.wood, 25, .1); size = 24; font = 'PlexS'
        while pdfmetrics.stringWidth(self.t, font, size) > w - 130: size -= .5
        tw = pdfmetrics.stringWidth(self.t, font, size); wide = tw + (78 if self.n else 40); shape(c, mitre(x + 8, y - 54, wide, 42, 11), C['edge']); shape(c, mitre(x + 11, y - 51, wide - 6, 36, 9), None, C['frame'], .7); at = x + 28
        if self.n: shape(c, hexagon(x + 32, y - 33, 13), HexColor('#' + WOODS[self.wood])); c.setFillColor(C['ink']); c.setFont(font, 14); c.drawCentredString(x + 32, y - 37.8, str(self.n)); at = x + 56
        c.setFillColor(C['skin']); c.setFont(font, size); c.drawString(at, y - 33 - size * .34, self.t); self.intro.draw(c, x, y - 77, w)


# ---------- what comes from the source ----------
FAMILY = {**dict.fromkeys(('eq', 'bass', 'clarity', 'saturation', 'amp'), 1), **dict.fromkeys(('compressor', 'multiband', 'limiter', 'gate', 'deesser', 'transient'), 5), **dict.fromkeys(('reverb', 'room', 'delay', 'chorus', 'width'), 0), **dict.fromkeys(('hum', 'denoise', 'declick', 'declip', 'pitch', 'gain'), 4), 'synth': 2, 'sampler': 2}
def num(v): return f'{v:,.0f}' if v == int(v) else f'{v:g}'


class EffectHead(Head):
    def __init__(self, kind): s = SPECS[kind]; super().__init__(s[2], 3, 'fx-' + kind, (s[2],)); self.wood, self.before = FAMILY[kind], 15; self.p = Paragraph(s[2], style(12.4, 16, 'skin', 'PlexS')); self.short = s[3]
    def h(self, w): return 22
    def draw(self, c, x, y, w): c.bookmarkHorizontal(self.anchor, 0, y + 14); shape(c, mitre(x, y - 22, w, 22, 6), C['raised']); inlay(c, [(x + 5, y), (x + 24, y), (x + 16, y - 22), (x, y - 22), (x, y - 6)], self.wood, 13); shape(c, hexagon(x + 34, y - 11, 5), HexColor('#' + WOODS[self.wood])); self.p.wrap(w, 99); self.p.drawOn(c, x + 46, y - 19); c.setFont('Plex', 8.8); c.setFillColor(C['dim']); c.drawRightString(x + w - 9, y - 14.4, self.short)


def effect(kind):
    s = SPECS[kind]; what, words = ABOUT[kind]; rows = [['Setting', 'Range', 'Starts at', 'What it does']]
    for p in s[4]:
        key, label, lo, hi, start = p[:5]; unit = p[5]; opts = NOTES if p[-1] == 'noteNames' or (isinstance(p[-1], list) and p[-1][:1] == ['noteNames']) else ['Off', 'On'] if p[-1] == 'onOff' else p[-1] if isinstance(p[-1], list) and p[-1] else None; u = '' if unit == ':1' else ' ' + unit if unit else ''
        ran = ', '.join(opts) if opts else f'{num(lo)} to {num(hi)}{u}' if unit != ':1' else f'{num(lo)}:1 to {num(hi)}:1'
        rows.append([label, ran, opts[int(start)] if opts else num(start) + (unit if unit == ':1' else u), words.get(key, '')])
    return [EffectHead(kind), Text(what, BODY, 6)] + ([Table(rows, [17, 24, 13, 58])] if s[4] else [])


def generated(what):
    if what == 'effects': return None
    if what.startswith('fx:'): return [b for k in what[3:].split(',') for b in effect(k)]
    if what == 'chains':
        out, group = [], None
        for name, g, fx in CHAINS:
            if g != group: out.append([]); group = g
            out[-1].append([name, g, ', '.join(SPECS[f[1].split('::')[1]][2] for f in fx)])
        return [Table([['Chain', 'For', 'What is in it, in this order']] + [r for g in out for r in g], [30, 20, 70])]
    if what in ('keys', 'mouse'): return [Columns([Pair(k, v) for k, v in (KEYS if what == 'keys' else MOUSE)])]
    if what == 'commands': return [Columns([b for g, rows in commands() for b in [Small(g[0].upper() + g[1:])] + [Text(f'<font name="PlexS" color="#fbeccb">{rich(", ".join(ks))}</font>  {rich(v)}', SMALL, 4.4, raw=True) for ks, v in rows]])]
    if what == 'models': return [Table([['Model', 'Stems', 'Download', 'On the card', 'Strokes of a tabla go into', 'On a processor']] + [[m[1], ', '.join(m[3]).capitalize(), f'{round(sum(f[1] for f in m[4]) / 1e6)} MB', f'{m[5] / 1000:g} GB', m[9], f'{num(m[10])} times the song'] for m in MODELS], [26, 36, 15, 15, 22, 22])]
    sys.exit('Nothing is known about ' + what)


class Small(Block):
    keep, before = True, 11
    def __init__(self, t): self.t = t
    def h(self, w): return 16
    def draw(self, c, x, y, w): c.setFillColor(C['brass']); c.setFont('PlexS', 11); c.drawString(x, y - 11, self.t); c.setStrokeColor(C['line']); c.setLineWidth(.6); c.line(x, y - 15, x + w, y - 15)


class Pair(Block):
    """A key and what it does."""
    before = .7
    def __init__(self, k, v): self.k, self.v = Paragraph(rich('`' + k + '`') if len(k) < 24 else rich(k), style(8.8, 12, 'skin', 'PlexM')), Text(v, style(9, 12))
    def h(self, w): return max(self.k.wrap(w * .5 - 6, 99)[1], self.v.h(w * .5)) + 2.7
    def draw(self, c, x, y, w): h = self.h(w); q = self.k.wrap(w * .5 - 6, 99)[1]; self.k.drawOn(c, x, y - q - 1); self.v.draw(c, x + w * .5, y - 1, w * .5); c.setStrokeColor(C['raised']); c.setLineWidth(.6); c.line(x, y - h, x + w, y - h)


# ---------- the text ----------
def parse():
    """guide.txt as chapters: (head, blocks, tips for the end of a page)."""
    chapters, lines, i = [], (SRC / 'guide.txt').read_text(encoding='utf-8').split('\n'), 0; number = 0; anchors = set()
    lines = lines[next(k for k, l in enumerate(lines) if l.startswith('=== -')):]
    def block(l, out):
        nonlocal i, number
        if not l.strip(): number = 0 if i + 1 < len(lines) and not re.match(r'\d+\. ', lines[i + 1]) else number; return
        if m := re.match(r'(\d+)\. (.*)', l): out.append(Marked(m[2], int(m[1]))); out[-1].before = 9 if int(m[1]) == 1 else 5
        elif l.startswith('- '): out.append(Marked(l[2:]))
        elif l.startswith('!'): k, _, t = l[1:].partition(' '); out.append(Note(k, t))
        elif l.startswith('|'):
            rows, widths = [], None
            while i < len(lines) and lines[i].startswith('|'):
                if lines[i].startswith('|w '): widths = [float(x) for x in lines[i][3:].split()]
                else: rows.append([x.strip() for x in lines[i].strip().strip('|').split('|')])
                i += 1
            i -= 1; bad = [r for r in rows if len(r) != len(rows[0])]
            if bad: sys.exit(f'A row has another number of cells: {bad[0]}')
            out.append(Table(rows, widths))
        elif l.startswith('@fig '): _, names, share, cap = l.split(' ', 3); out.append(Fig(names.split('+'), float(share), cap))
        elif l.startswith('@window '): out.append(Callouts(['window'], 100, l[8:]))
        elif l.startswith('@side '):
            _, name, share, cap = l.split(' ', 3); inner = []; i += 1
            while lines[i] != '@end': block(lines[i], inner); i += 1
            out.append(Side(name, float(share), cap, inner))
        elif l.startswith('@gen '): out.extend(generated(l[5:].strip()))
        elif l.startswith('--- '): out.append(Head(l[4:], 3))
        elif l.startswith('@'): sys.exit('Unknown: ' + l)
        else: out.append(Text(l))
    while i < len(lines):
        l = lines[i]
        if l.startswith('=== '): n, t, wood, a, intro = [x.strip() for x in l[4:].split('|')]; chapters.append((Chapter(n if n != '-' else '', t, int(wood), intro, a), [], [])); assert a not in anchors, a; anchors.add(a)
        elif l.startswith('== '):
            t, _, more = l[3:].partition(' ;'); a, _, terms = more.strip().partition(' '); assert a and a not in anchors, l; anchors.add(a); chapters[-1][1].append(Head(t.strip(), 2, a, [x.strip() for x in terms.split(';') if x.strip()]))
        elif l.startswith('@room '): k, _, t = l[6:].partition(' '); chapters[-1][2].append(Note(k, t))
        elif l.strip() == '@contents': chapters[-1][1].append('contents')
        elif l.strip() == '@index': chapters[-1][1].append('index')
        else: block(l, chapters[-1][1])
        i += 1
    return chapters


# ---------- pages ----------
class Page:
    def __init__(self, chapter): self.items, self.used, self.chapter, self.left, self.starts = [], 0, chapter, 0, []


def paginate(chapters, first):
    pages, tips = [Page(None)], []; waiting = []
    def close(end=False):
        p = pages[-1]; p.left = HEIGHT - p.used
        while tips and end:  # at the end of a chapter there is room for a tip or two
            fit = [t for t in tips if t.h(WIDTH) + 12 <= p.left]
            if not fit: break
            t = max(fit, key=lambda t: t.h(WIDTH)); tips.remove(t); t.before = 12; p.items.append(t); p.used += t.h(WIDTH) + 12; p.left = HEIGHT - p.used
        # Pictures grow a little when there is room.
        for b in [b for b in p.items if type(b) is Fig and b.share < 100]:
            if p.left < 24: break
            was, own = b.h(WIDTH), b.share
            for k in range(int(min(100, own * 1.4)), int(own), -1):
                b.share = k
                if b.h(WIDTH) - was <= p.left - 6: break
            else: b.share = own
            p.used += b.h(WIDTH) - was; p.left = HEIGHT - p.used
    def fresh(ch):
        pages.append(Page(ch))
        while waiting and pages[-1].used + waiting[0].h(WIDTH) + 10 <= HEIGHT: put(waiting.pop(0), ch)
    def put(b, ch):
        p = pages[-1]; p.used += b.h(WIDTH) + (b.before if p.items else 0); p.items.append(b)
        if p.chapter is None: p.chapter = ch
    def need(q, k):
        b = q[k]; n = b.h(WIDTH) if b.keep or b.cut(WIDTH, 300) is None and b.cut(WIDTH, 130) is None else max(b.least(WIDTH), 60)
        return n + (q[k + 1].before + need(q, k + 1) if b.keep and k + 1 < len(q) else 0)
    for head, blocks, room in chapters:
        q = [head] + blocks; k = 0; coming = list(room)
        while k < len(q):
            b = q[k]; p = pages[-1]; gap = b.before if p.items else 0; space = HEIGHT - p.used - gap
            if isinstance(b, Chapter) and waiting: close(); fresh(p.chapter); continue
            if b.h(WIDTH) <= space and (not b.keep or need(q, k) <= space): put(b, head); k += 1
            elif (parts := None if b.keep else b.cut(WIDTH, space)): put(parts[0], head); q[k] = parts[1]; close(); fresh(head)
            elif b.floats and p.items and space > b.h(WIDTH) * .74 and b.share > 50: b.share *= (space - (b.cap.h(WIDTH) + 5 if b.cap else 0)) / (b.h(WIDTH) - (b.cap.h(WIDTH) + 5 if b.cap else 0)) * .995; put(b, head); k += 1
            elif b.floats and p.items and k + 1 < len(q): waiting.append(b); k += 1
            else:
                if not p.items: sys.exit(f'Too tall for a page: {type(b).__name__} {getattr(b, "t", "")}')
                close(isinstance(b, Head) and b.level == 2 or isinstance(b, Chapter)); p.why = f'{type(b).__name__} {getattr(b, "t", "")}'; fresh(head)
            if k == 1: tips = coming  # those of the chapter before are for the page before
        if waiting: close(); fresh(head)
    close(True); return pages


def furniture(c, page, n):
    wood = page.chapter.wood if page.chapter else 1; c.setFillColor(C['base']); c.rect(-3, -3, W + 6, H + 6, stroke=0, fill=1); inlay(c, [(0, 0), (STRIP, 0), (STRIP, H), (0, H)], wood, 13, .15); c.setFont('Plex', 8.4); c.setFillColor(C['faint']); c.drawString(LEFT, H - 34, 'Yosegi User Guide')
    if page.chapter: c.setFillColor(C['dim']); c.drawRightString(W - RIGHT, H - 34, (f'{page.chapter.n}  ' if page.chapter.n else '') + page.chapter.t)
    c.setStrokeColor(C['line']); c.setLineWidth(.6); c.line(LEFT, H - 40, W - RIGHT, H - 40); shape(c, hexagon(W - RIGHT - 10, 27, 12.5), C['raised'], C['frame'], .7); c.setFillColor(C['skin']); c.setFont('PlexM', 9.4); c.drawCentredString(W - RIGHT - 10, 23.8, str(n)); c.setFont('Plex', 8.2); c.setFillColor(C['faint']); c.drawString(LEFT, 24, f'Version {VERSION}'); c.drawCentredString((LEFT + W - RIGHT) / 2, 24, 'github.com/MadhurSikarwar/yosegi')


def cover(c):
    lid(c, 0, 0, W, H, 1.15); shape(c, mitre(76, 262, W - 152, 330, 34), Color(0, 0, 0, .45)); shape(c, mitre(84, 270, W - 168, 314, 32), C['well']); shape(c, mitre(91, 277, W - 182, 300, 29), None, C['frame'], 1); c.drawImage(ImageReader(str(ROOT / 'assets/icon.png')), W / 2 - 27, 508, 54, 54, mask='auto'); c.saveState(); c.translate(0, 0); hidden = 62 * (sum(w for w, _ in LETTERS) + .16 * 5); wordmark(c, (W - hidden) / 2, 422, 62, C['skin']); c.restoreState()
    c.setFillColor(C['brass']); c.setFont('PlexS', 27); c.drawCentredString(W / 2, 372, 'User Guide'); c.setFillColor(C['text']); c.setFont('Plex', 12.6)
    for k, t in enumerate(('Record, edit, separate, mix and master.', 'Everything on your own computer.')): c.drawCentredString(W / 2, 344 - k * 17, t)
    c.setFillColor(C['dim']); c.setFont('Plex', 10.2); c.drawCentredString(W / 2, 298, f'Version {VERSION} for Windows and Linux')


def back(c):
    lid(c, 0, 0, W, H, 1.15, .3); shape(c, mitre(84, 286, W - 168, 270, 32), C['well']); shape(c, mitre(91, 293, W - 182, 256, 29), None, C['frame'], 1); wide = 34 * (sum(w for w, _ in LETTERS) + .16 * 5); wordmark(c, (W - wide) / 2, 490, 34, C['skin']); st = style(9.6, 13.6, 'text', alignment=1); y = 474
    for t in (f'Yosegi {VERSION}. Copyright (C) 2026 Madhur Sikarwar. Free software under the GNU Affero General Public License, version 3 only. It comes without any warranty, as far as the law allows.', 'The newest version, this guide and a place to report a fault:<br/><a href="https://github.com/MadhurSikarwar/yosegi" color="#ecae2e">github.com/MadhurSikarwar/yosegi</a>', 'VST is a registered trademark of Steinberg Media Technologies GmbH. ASIO is a registered trademark of Steinberg Media Technologies GmbH. Other names belong to their owners. Set in IBM Plex Sans Condensed.'):
        p = Paragraph(t, st); h = p.wrap(W - 232, 999)[1]; p.drawOn(c, 116, y - h); y -= h + 12


def index(pages, first):
    """Every heading, effect and term with the pages where it begins."""
    where = {}
    for n, p in enumerate(pages, first):
        for b in p.items:
            for t in getattr(b, 'terms', ()): where.setdefault(t, {})[n] = getattr(b, 'anchor', None)
    out, letter = [], ''
    for t in sorted(where, key=lambda t: (t.lower().lstrip('"'), t)):
        k = t[0].upper() if t[0].isalpha() else '0-9'
        if k != letter: letter = k; out.append(Small(k))
        out.append(Text(f'{rich(t)}  ' + ', '.join(f'<a href="#{a}" color="#ecae2e">{n}</a>' for n, a in sorted(where[t].items())), style(8.8, 11.2), 2.2, raw=True))
    return out


def build(out):
    first, found = 2, [Text('?', SMALL)]
    for turn in range(6):
        chapters = parse(); IMAGES.clear(); lines = []
        for head, blocks, _ in chapters: lines.append(Line((head.n + '  ' if head.n else '') + head.t, head.anchor, 0)); lines += [Line(b.t, b.anchor, 1) for b in blocks if isinstance(b, Head) and b.level == 2]
        for _, blocks, _ in chapters:
            for k, b in enumerate(blocks):
                if b == 'contents': blocks[k] = Columns(lines, 2)
                elif b == 'index': blocks[k] = Columns(found, 3)
        pages = paginate(chapters, first); now = {}
        for n, p in enumerate(pages, first):
            for b in p.items:
                if getattr(b, 'anchor', None): now[b.anchor] = (n, b.t)
        found = index(pages, first); same = now == PLACES; PLACES.clear(); PLACES.update(now)
        if same: break
    else: sys.exit('The pages do not settle')
    if MISSING: sys.exit(f'These places do not exist: {sorted(MISSING)}')
    c = canvas.Canvas(str(out), pagesize=(W, H), pageCompression=1, invariant=1, lang='en-GB'); c.setTitle('Yosegi User Guide'); c.setAuthor('Madhur Sikarwar'); c.setSubject(f'All features of Yosegi {VERSION}, step by step'); c.setKeywords(['Yosegi', 'user guide', 'manual', 'audio editor', 'mixing', 'mastering', 'stem separation', 'recording', 'effects', 'tabla']); c.setCreator('scripts/guide.py'); c.showOutline(); cover(c); c.bookmarkPage('cover'); c.addOutlineEntry('Cover', 'cover', 0, 1); c.showPage(); thin = []
    for n, p in enumerate(pages, first):
        furniture(c, p, n); gaps = sum(1 for b in p.items[1:]); left = HEIGHT - p.used; weight = [2.2 if isinstance(b, (Head, Chapter)) else 1.4 if isinstance(b, (Fig, Note, Table, Side)) else 1 for b in p.items]; share = min(left / max(1, sum(weight[1:])), 8.5); y = H - TOP
        for k, b in enumerate(p.items):
            y -= b.before + share * weight[k] if k else 0
            if isinstance(b, Chapter): c.addOutlineEntry((b.n + '  ' if b.n else '') + b.t, b.anchor, 0, 1)
            elif isinstance(b, EffectHead): c.addOutlineEntry(b.t, b.anchor, 2, 1)
            elif isinstance(b, Head) and b.anchor: c.addOutlineEntry(b.t, b.anchor, 1, 1)
            b.draw(c, LEFT, y, WIDTH); y -= b.h(WIDTH)
        empty = y - BOTTOM
        if empty > 30: thin.append((n, round(empty), getattr(p, 'why', 'end')))
        c.showPage()
    back(c); c.showPage(); c.save(); print(f'{out}: {len(pages) + 2} pages, {Path(out).stat().st_size / 1e6:.1f} MB'); print('pages with room at the end (points):', thin or 'none')


if __name__ == '__main__': build(sys.argv[1] if len(sys.argv) > 1 else ROOT / 'docs/Yosegi-User-Guide.pdf')
