"""Surface textures for the simulator: Textures_v2/T_<name>.png, 1024 px, RGB = color (sRGB), A = height.
py -3.12 -I make_textures.py <folder with the Poly Haven downloads>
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

def granite():    # Triton Colonial White: cream white with grey clouds, dark and burgundy specks. Tile = 48 in
    a, b = noise([(7, 1), (15, .9), (31, .6)], 11), noise([(60, 1), (120, .8)], 12); s, q, w = noise([(150, 1), (90, .7)], 13), noise([(70, 1), (130, .6)], 14), noise([(220, 1), (330, 1)], 15)
    c = np.array((.86, .84, .79)) + .035 * b[..., None] + .02 * w[..., None]; m = lambda x, t, k: np.clip((x - t) * k, 0, 1)[..., None]
    c = c * (1 - .42 * m(a, .5, 1.1)) + np.array((.52, .51, .50)) * .42 * m(a, .5, 1.1); c = c * (1 - .75 * m(s + .5 * a, 1.65, 3)) + np.array((.16, .15, .15)) * .75 * m(s + .5 * a, 1.65, 3); c = c * (1 - .7 * m(q, 2.2, 3)) + np.array((.36, .13, .13)) * .7 * m(q, 2.2, 3)
    save('granite', c, np.ones((N, N)) + 1e-3 * w)

def tile():       # matte grey 4 x 12 wall tile, straight laid. Tile of the picture = 12 x 12 in, 3 courses
    g = 8; y, x = np.mgrid[:N, :N]; ch = N / 3; dy = np.minimum(y % ch, ch - y % ch); dx = np.minimum(x, N - x); d = np.minimum(dx, dy); m = np.clip((d - g) / 4, 0, 1); f = np.clip((d - g) / 14, 0, 1)
    c = np.array((.60, .61, .62)) * (1 + .02 * noise([(3, 1), (8, 1)], 21))[..., None]; c = c * m[..., None] + np.array((.80, .80, .79)) * (1 - m[..., None]); save('tile', c, f + .01 * noise([(40, 1)], 22))

def carpet():     # Mohawk Artist's Slate, Stonewood: short loop pile, warm grey. Tile = 16 in
    y, x = np.mgrid[:N, :N]; k = 64; off = np.repeat(np.arange(k) % 2, N // k)[:, None] * (N / k / 2); lx = ((x + off) % (N / k)) / (N / k) - .5; ly = (y % (N / k)) / (N / k) - .5; h = np.clip(1 - 3.4 * (lx ** 2 + ly ** 2), 0, 1)
    t = np.random.default_rng(5).random((k, k + 1)); v = t[(y * k // N), ((x + off).astype(int) * k // N) % k]; c = np.array((.50, .46, .42)) * (.72 + .5 * v)[..., None] * (.5 + .5 * h)[..., None] * (1 + .10 * noise([(180, 1), (300, 1)], 6))[..., None]; save('carpet', c, h * (.8 + .2 * v))

def orange_peel(): g = noise([(38, 1), (70, .8)], 31); save('drywall', np.ones((N, N, 3)) * .9 * (1 + .006 * g)[..., None], np.clip(g, -1.5, 1.5))
def lumber():     # SPF framing lumber, grain along x. Tile = 24 in
    g = noise([(60, .7), (130, 1), (260, .8)], 41, (26, 1)); k = noise([(5, 1)], 42, (8, 1)); save('lumber', np.array((.80, .64, .44)) * (1 + .045 * g + .035 * k)[..., None] * np.array((1, 1, 1)), g)
def metal():      g = noise([(150, 1), (300, 1)], 51, (30, 1)); save('brushed', np.ones((N, N, 3)) * .8 * (1 + .03 * g)[..., None], g)

if __name__ == '__main__':
    for n, s, k in (('stucco', 'white_stucco', 1), ('concrete', 'concrete_floor_02', .5), ('broom', 'brushed_concrete', .4), ('asphalt', 'clean_asphalt', .6), ('asphalt_old', 'asphalt_02', .6), ('gravel', 'gravel_floor_02', 1), ('plank', 'laminate_floor_02', .8), ('osb', 'oriented_strand_board', 1), ('dirt', 'forrest_ground_03', 1)): photo(n, s, k)
    shingles(); granite(); tile(); carpet(); orange_peel(); lumber(); metal()
    strokes('grass', 42000, 40, 2.2, [(.30, .44, .16), (.36, .50, .20), (.25, .38, .13), (.44, .52, .25), (.52, .50, .28)], (.10, .12, .05), curl=.5)            # Empire zoysia, 24 in tile
    strokes('pinestraw', 15000, 190, 2.6, [(.55, .33, .18), (.47, .27, .14), (.63, .42, .25), (.38, .21, .11), (.68, .50, .32)], (.12, .07, .04), curl=.12)     # 30 in tile
