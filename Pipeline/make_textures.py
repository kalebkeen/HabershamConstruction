"""Surface textures for the simulator: Textures_v2/T_<name>.png, 1024 px, RGB = color (sRGB), A = height.
py -3.12 -I make_textures.py <folder with the Poly Haven downloads> [plank carpet granite ...]
The floor, carpet and countertop follow the finish schedule (G1.1): Shaw Downtown 766 Music Row, Mohawk Aladdin Artist's Slate
937 Stonewood, Triton Colonial White granite. Put a straight-on photo of a real sample in Textures_src (music_row.jpg,
stonewood.jpg, colonial_white.jpg) and it is used in place of the drawn look.
Photo textures are CC0 from polyhaven.com (see ASSET_SOURCES.md); the others are drawn here to match the specified products.
"""
import os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Textures_v2'); os.makedirs(OUT, exist_ok=True)
N = 1024; rng = np.random.default_rng(7)

def save(name, rgb, h):
    h = h - h.min(); h = h / max(h.max(), 1e-6); a = np.dstack([np.clip(rgb, 0, 1), np.clip(h, .004, 1)])
    Image.fromarray((a * 255 + .5).astype('u1'), 'RGBA').save(os.path.join(OUT, f'T_{name}.png')); print(name, np.round(rgb.reshape(-1, 3).mean(0), 3).tolist())

def noise(freqs, seed=0, stretch=(1, 1)):
    """Tiling noise: filtered white noise with a band per (cycles per tile, weight)."""
    r = np.random.default_rng(seed); f = np.fft.fft2(r.standard_normal((N, N))); k = np.fft.fftfreq(N) * N; R = np.hypot(k[:, None] * stretch[1], k[None] * stretch[0]); o = np.zeros((N, N))
    for c, w in freqs:
        x = np.real(np.fft.ifft2(f * np.exp(-((R - c) / (c * .35 + .5)) ** 2))); o += w * x / x.std()
    return o / np.sqrt(sum(w * w for _, w in freqs))

def photo(name, src, sat=1.0):
    d = Image.open(os.path.join(sys.argv[1], src + '_diff.jpg')).convert('RGB').resize((N, N), Image.LANCZOS); h = Image.open(os.path.join(sys.argv[1], src + '_disp.jpg')).convert('L').resize((N, N), Image.LANCZOS)
    c = np.asarray(d, float) / 255; g = c.mean(2, keepdims=True); save(name, g + (c - g) * sat, np.asarray(h, float) / 255)

def strokes(name, n, length, width, colors, bg, spread=np.pi, curl=.15):
    """Blades or needles drawn from the bottom up, wrapped at the edges."""
    S = 2; im = Image.new('RGB', (N * S, N * S), tuple(int(c * 255) for c in bg)); hi = Image.new('L', (N * S, N * S), 0); d, e = ImageDraw.Draw(im), ImageDraw.Draw(hi)
    for k in range(n):
        x, y = rng.random(2) * N * S; a = rng.random() * 2 * np.pi if spread >= np.pi else rng.normal(0, spread); L = length * S * rng.uniform(.6, 1.3); t = k / n; c = np.array(colors[rng.integers(len(colors))]) * (.45 + .55 * t) * rng.uniform(.85, 1.12)
        b = a + rng.normal(0, curl); p = [(x, y), (x + L * .5 * np.cos(a), y + L * .5 * np.sin(a)), (x + L * .5 * np.cos(a) + L * .5 * np.cos(b), y + L * .5 * np.sin(a) + L * .5 * np.sin(b))]
        col = tuple(int(np.clip(q, 0, 1) * 255) for q in c); w = max(1, int(width * S * rng.uniform(.7, 1.3)))
        for ox in (-N * S, 0, N * S):
            for oy in (-N * S, 0, N * S):
                q = [(u + ox, v + oy) for u, v in p]
                if max(u for u, _ in q) < 0 or min(u for u, _ in q) > N * S or max(v for _, v in q) < 0 or min(v for _, v in q) > N * S: continue
                d.line(q, fill=col, width=w, joint='curve'); e.line(q, fill=int(60 + 195 * t), width=w)
    save(name, np.asarray(im.resize((N, N), Image.LANCZOS), float) / 255, np.asarray(hi.resize((N, N), Image.LANCZOS), float) / 255)

def shingles():   # CertainTeed Landmark, Colonial Slate: 5-5/8 in exposure, laminated tabs. Tile = 45 in square, 8 courses
    c = np.zeros((N, N, 3)); h = np.zeros((N, N)); pal = np.array([(.36, .37, .39), (.30, .31, .33), (.42, .42, .43), (.33, .33, .34), (.39, .37, .36)]); ch = N // 8; y = np.arange(N)
    for r in range(8):
        rows = slice(r * ch, (r + 1) * ch); x = int(rng.integers(N)); end = x + N
        while x < end:
            w = int(min(rng.uniform(90, 230), end - x)); w = end - x if end - x - w < 60 else w; ix = np.arange(x, x + w) % N; thick = rng.random() < .55
            c[rows][:, ix] = pal[rng.integers(5)] * (1.04 if thick else .86); h[rows][:, ix] = 1.0 if thick else .72; x += w
        t = np.linspace(0, 1, ch)[:, None]; h[rows] += .35 * (1 - t); c[rows] *= (1 - .55 * np.exp(-((1 - t) / .05) ** 2))[..., None]
    g = noise([(260, 1), (420, 1)], 3); c = c * (1 + .13 * g[..., None]) + noise([(300, 1)], 4)[..., None] * .012; save('shingles', c, h + .06 * g)

def tile():       # matte grey 4 x 12 wall tile, straight laid. Tile of the picture = 12 x 12 in, 3 courses
    g = 8; y, x = np.mgrid[:N, :N]; ch = N / 3; dy = np.minimum(y % ch, ch - y % ch); dx = np.minimum(x, N - x); d = np.minimum(dx, dy); m = np.clip((d - g) / 4, 0, 1); f = np.clip((d - g) / 14, 0, 1)
    c = np.array((.60, .61, .62)) * (1 + .02 * noise([(3, 1), (8, 1)], 21))[..., None]; c = c * m[..., None] + np.array((.80, .80, .79)) * (1 - m[..., None]); save('tile', c, f + .01 * noise([(40, 1)], 22))


def wrapdist(seeds, pts_shape):
    """Nearest seed and the gap to the second nearest, on a tiling square (Voronoi grains)."""
    from scipy.spatial import cKDTree
    off = [(dx, dy) for dx in (-N, 0, N) for dy in (-N, 0, N)]
    S = np.vstack([seeds + o for o in off]); idx = np.tile(np.arange(len(seeds)), 9)
    y, x = np.mgrid[:N, :N]; d, i = cKDTree(S).query(np.c_[x.ravel(), y.ravel()], k=2)
    return idx[i[:, 0]].reshape(N, N), (d[:, 1] - d[:, 0]).reshape(N, N)


def granite():    # Triton Stoneworks Colonial White: cream feldspar and pale grey quartz, black biotite flecks in clusters, a few garnets. Tile = 48 in
    r = np.random.default_rng(11)
    big = r.random((5000, 2)) * N; cell, edge = wrapdist(big, (N, N)); k = len(big)
    quartz = r.random(k) < .3; col = np.where(quartz[:, None], np.array((.74, .73, .72)), np.array((.91, .88, .82))) * r.uniform(.95, 1.04, (k, 1))
    c = col[cell] * (1 + .025 * noise([(200, 1), (380, 1)], 13))[..., None]
    c = np.where((edge < 1.0)[..., None], c * .95, c)
    small = r.random((60000, 2)) * N; fc, fe = wrapdist(small, (N, N)); m = len(small)
    sx, sy = small[:, 0].astype(int) % N, small[:, 1].astype(int) % N; cl = noise([(5, 1), (11, .8), (23, .5)], 12)[sy, sx]
    u = r.random(m); black = u < np.clip(.02 + .09 * cl, 0, .3); garnet = (~black) & (u > .996)
    c = np.where(black[fc][..., None], np.array((.09, .09, .09)) * r.uniform(.8, 1.3), c)
    c = np.where(garnet[fc][..., None], np.array((.40, .15, .14)), c)
    save('granite', c, np.ones((N, N)) + 1e-3 * noise([(300, 1)], 14))


def carpet():     # Mohawk Aladdin Artist's Slate, 937 Stonewood: cut pile in two-tone heathered yarn, warm grey taupe. Tile = 16 in
    r = np.random.default_rng(5); tufts = 90000; seeds = r.random((tufts, 2)) * N
    cell, edge = wrapdist(seeds, (N, N)); tone = np.where(r.random(tufts) < .38, .78, 1.0) * r.uniform(.9, 1.08, tufts)
    tip = np.clip(edge / 2.5, 0, 1)
    c = np.array((.53, .49, .45)) * (tone[cell] * (.78 + .22 * tip))[..., None] * (1 + .06 * noise([(30, 1), (70, .7)], 6))[..., None]
    save('carpet', c, tip * .8 + .2 * tone[cell])


def plank():      # Shaw Resilient Downtown 8 mil, 766 Music Row: 6 x 48 in wood-look planks, random joints. Tile = 48 in, 8 rows
    r = np.random.default_rng(23); c = np.zeros((N, N, 3)); h = np.ones((N, N)); rows = 8; rh = N // rows
    g = noise([(18, .5), (60, .9), (140, 1), (300, .6)], 24, (30, 1)); knots = noise([(9, 1)], 25, (4, 1))
    for row in range(rows):
        ys = slice(row * rh, (row + 1) * rh); j = int(r.integers(N)); tones = r.uniform(.84, 1.12, 2); warm = r.uniform(-.03, .03, 2)
        x = np.arange(N); split = N // 2 + int(r.integers(-120, 120)); first = ((x - j) % N) < split
        for k, m in enumerate((first, ~first)):
            base = np.array((.58 + warm[k], .50, .41 - warm[k])) * tones[k]
            c[ys][:, m] = base * (1 + .10 * g[ys][:, m][..., None] + .05 * knots[ys][:, m][..., None])
        h[ys][:2] = .2; h[ys][-1:] = .2; c[ys][:2] *= .72; c[ys][-1:] *= .78
        for xe in (j % N, (j + split) % N):
            for dx in (-1, 0, 1): c[ys][:, (xe + dx) % N] *= .8; h[ys][:, (xe + dx) % N] = .3
    save('plank', c, h + .05 * g)


def from_photo(name, src):
    """A photo of the real sample (Textures_src/<src>.jpg) made to tile; used in place of the drawn one when it is there."""
    im = Image.open(src).convert('RGB'); s = min(im.size); im = im.crop(((im.width - s) // 2, (im.height - s) // 2, (im.width + s) // 2, (im.height + s) // 2)).resize((N, N), Image.LANCZOS)
    a = np.asarray(im, float) / 255; b = np.roll(a, (N // 2, N // 2), (0, 1)); t = np.abs(np.linspace(-1, 1, N)); w = np.clip(np.maximum(t[:, None], t[None]) * 1.6 - .6, 0, 1)[..., None]
    c = a * (1 - w) + b * w; save(name, c, c.mean(2))


def orange_peel(): g = noise([(38, 1), (70, .8)], 31); save('drywall', np.ones((N, N, 3)) * .9 * (1 + .006 * g)[..., None], np.clip(g, -1.5, 1.5))
def lumber():     # SPF framing lumber, grain along x. Tile = 24 in
    g = noise([(60, .7), (130, 1), (260, .8)], 41, (26, 1)); k = noise([(5, 1)], 42, (8, 1)); save('lumber', np.array((.80, .64, .44)) * (1 + .045 * g + .035 * k)[..., None] * np.array((1, 1, 1)), g)
def metal():      g = noise([(150, 1), (300, 1)], 51, (30, 1)); save('brushed', np.ones((N, N, 3)) * .8 * (1 + .03 * g)[..., None], g)

if __name__ == '__main__':
    only = sys.argv[2:]      # names to redo (e.g. plank carpet granite); none: all
    if not only:
        for n, s, k in (('stucco', 'white_stucco', 1), ('concrete', 'concrete_floor_02', .5), ('broom', 'brushed_concrete', .4), ('asphalt', 'clean_asphalt', .6), ('asphalt_old', 'asphalt_02', .6), ('gravel', 'gravel_floor_02', 1), ('osb', 'oriented_strand_board', 1), ('dirt', 'forrest_ground_03', 1)): photo(n, s, k)
        shingles(); tile(); orange_peel(); lumber(); metal()
    # the specified finishes: a photo of the real sample in Textures_src wins over the drawn look
    SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Textures_src')
    for n, f, photo_name in (('plank', plank, 'music_row'), ('carpet', carpet, 'stonewood'), ('granite', granite, 'colonial_white')):
        if only and n not in only: continue
        p = os.path.join(SRC, photo_name + '.jpg')
        from_photo(n, p) if os.path.exists(p) else f()
    if only: sys.exit()
    strokes('grass', 42000, 40, 2.2, [(.30, .44, .16), (.36, .50, .20), (.25, .38, .13), (.44, .52, .25), (.52, .50, .28)], (.10, .12, .05), curl=.5)            # Empire zoysia, 24 in tile
    strokes('pinestraw', 15000, 190, 2.6, [(.55, .33, .18), (.47, .27, .14), (.63, .42, .25), (.38, .21, .11), (.68, .50, .32)], (.12, .07, .04), curl=.12)     # 30 in tile
