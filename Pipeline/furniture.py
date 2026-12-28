"""Where the furniture of zombie mode stands (Game/GameModeFurniture.cpp): JobData/data/furniture.json.

The construction set shows no furniture. This lays out a bed, two nightstands and a dresser in each bedroom, and a sofa, a coffee
table and an armchair in each living room, by rule: backs to a wall, clear of doors, of the leaves as they stand open, of the
patio door and of the spot a walk starts at, and with a way left between all the doors of the room. The normal simulator does
not read the file.
    py -3.12 Pipeline/furniture.py [--plot <folder>]      after build_model.py, link_elements.py and finishout.py
"""
import json, math, os, sys
from collections import defaultdict
import numpy as np
from scipy import ndimage

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "..", "JobData", "data")
SIZES = {   # width, height, depth in meters; weight in kg (typical)
    "sofa": (2.15, 0.86, 0.92, 48), "coffee_table": (1.15, 0.45, 0.62, 18), "armchair": (0.86, 0.86, 0.86, 28),
    "queen_bed": (1.62, 1.10, 2.15, 75), "nightstand": (0.50, 1.05, 0.42, 16), "dresser": (1.40, 0.82, 0.50, 60)}
CELL = 0.05
GAP = 0.04          # off the wall: the baseboard
BODY = 0.27         # half as wide as the way that has to stay open


def frame(rot):
    r = math.radians(rot)
    return np.array([math.cos(r), -math.sin(r)]), np.array([math.sin(r), math.cos(r)])


class Room:
    def __init__(self, floor):
        self.c = np.array([floor["center"][0], floor["center"][2]])
        self.rot = floor["rot_y"]
        self.U, self.V = frame(self.rot)
        self.hu, self.hv = floor["size"][0] / 2, floor["size"][2] / 2
        self.taken = []       # (u, v, half u, half v, why)
        self.doors = []
        self.windows = []

    def local(self, center):
        d = np.array([center[0], center[2]]) - self.c
        return float(d @ self.U), float(d @ self.V)

    def halves(self, e):
        """Half sizes of a record along the room's sides."""
        a = math.radians(e["rot_y"] - self.rot)
        w, d = e["size"][0] / 2, e["size"][2] / 2
        return abs(w * math.cos(a)) + abs(d * math.sin(a)), abs(w * math.sin(a)) + abs(d * math.cos(a))

    def near(self, e, by):
        u, v = self.local(e["center"])
        a, b = self.halves(e)
        return abs(u) < self.hu + a + by and abs(v) < self.hv + b + by

    def hits(self, u, v, a, b, but=()):
        return any(abs(u - o[0]) < a + o[2] - 1e-6 and abs(v - o[1]) < b + o[3] - 1e-6 and o[4] not in but for o in self.taken)

    def open_ways(self):
        """All the doors can still be reached from each other."""
        n, m = int(2 * self.hu / CELL) + 1, int(2 * self.hv / CELL) + 1
        U, V = np.meshgrid(np.linspace(-self.hu, self.hu, n), np.linspace(-self.hv, self.hv, m), indexing="ij")
        free = np.ones((n, m), bool)
        for u, v, a, b, why in self.taken:
            if why in ("door", "start"): continue
            free &= ~((abs(U - u) < a + BODY) & (abs(V - v) < b + BODY))
        lab, _ = ndimage.label(free)
        seen = set()
        for u, v in self.doors:
            # straight in front of the opening, on the inside
            iu = np.clip(u, -self.hu + 0.35, self.hu - 0.35)
            iv = np.clip(v, -self.hv + 0.35, self.hv - 0.35)
            here = lab[(abs(U - iu) < 0.12) & (abs(V - iv) < 0.12)]
            here = set(here[here > 0].tolist())
            if not here: return False
            seen = here if not seen else seen & here
            if not seen: return False
        return True

    def against_walls(self, kind):
        """Every place along the four walls: u, v, half u, half v, turn (the front looks into the room), wall."""
        w, _, d, _ = SIZES[kind]
        for wall, turn in ((0, 0), (1, 180), (2, 90), (3, -90)):
            long, across = (self.hu, self.hv) if wall < 2 else (self.hv, self.hu)
            for s in np.arange(-long + w / 2 + GAP, long - w / 2 - GAP + 1e-6, 0.05):
                o = (across - d / 2 - GAP) * (-1 if wall in (0, 2) else 1)
                yield (s, o, w / 2, d / 2, turn, wall) if wall < 2 else (o, s, d / 2, w / 2, turn, wall)

    def glass(self, u, v, a, b, wall):
        """How much of a piece stands before windows."""
        out = 0.0
        for wu, wv, wa, wb in self.windows:
            if wall < 2 and abs(wv - v) < b + wb + 0.4: out += max(0.0, min(u + a, wu + wa) - max(u - a, wu - wa))
            if wall >= 2 and abs(wu - u) < a + wa + 0.4: out += max(0.0, min(v + b, wv + wb) - max(v - b, wv - wb))
        return out

    def put(self, kind, u, v, a, b, turn, out):
        self.taken.append((u, v, a, b, kind))
        p = self.c + self.U * u + self.V * v
        out.append({"model": kind, "at": [round(float(p[0]), 4), round(float(p[1]), 4)], "rot": round(self.rot + turn, 3)})


def bedroom(r, out):
    best, had = None, len(r.taken)
    for u, v, a, b, turn, wall in r.against_walls("queen_bed"):
        if r.hits(u, v, a, b): continue
        middle = abs(u) if wall < 2 else abs(v)
        rank = -1.2 * r.glass(u, v, a, b, wall) - 0.5 * middle
        sides = []
        for s in (-1, 1):
            w, _, d, _ = SIZES["nightstand"]
            off = (a if wall < 2 else b) + 0.04 + w / 2
            if wall < 2: n = (u + s * off, (r.hv - d / 2 - GAP) * (-1 if wall == 0 else 1), w / 2, d / 2)
            else: n = ((r.hu - d / 2 - GAP) * (-1 if wall == 2 else 1), v + s * off, d / 2, w / 2)
            if not r.hits(*n) and abs(n[0]) + n[2] < r.hu and abs(n[1]) + n[3] < r.hv: sides.append(n)
        rank += 1.0 * len(sides)
        if best is not None and rank <= best[0]: continue
        r.taken += [(u, v, a, b, "queen_bed")] + [n + ("nightstand",) for n in sides]
        ok = r.open_ways()
        del r.taken[had:]
        if ok: best = (rank, (u, v, a, b, turn), sides)
    if not best: return
    r.put("queen_bed", *best[1], out)
    for n in best[2]: r.put("nightstand", *n, best[1][4], out)
    alone(r, "dresser", out, 0.65)


def alone(r, kind, out, before):
    """Against a wall with room in front of it."""
    best = None
    for u, v, a, b, turn, wall in r.against_walls(kind):
        if r.hits(u, v, a, b): continue
        s = -1 if wall in (1, 3) else 1
        fu, fv = (u, v + s * (b + before / 2)) if wall < 2 else (u + s * (a + before / 2), v)
        fa, fb = (a * 0.8, before / 2) if wall < 2 else (before / 2, b * 0.8)
        if r.hits(fu, fv, fa, fb, ("door", "start")): continue
        rank = -1.0 * r.glass(u, v, a, b, wall) - 0.1 * (abs(u) if wall < 2 else abs(v))
        if best is not None and rank <= best[0]: continue
        r.taken.append((u, v, a, b, kind))
        if r.open_ways(): best = (rank, (u, v, a, b, turn))
        r.taken.pop()
    if best: r.put(kind, *best[1], out)
    return best


def living(r, out):
    best, had = None, len(r.taken)
    w, _, d, _ = SIZES["coffee_table"]
    for u, v, a, b, turn, wall in r.against_walls("sofa"):
        if r.hits(u, v, a, b): continue
        s = -1 if wall in (1, 3) else 1
        t = (u, v + s * (b + 0.40 + d / 2), w / 2, d / 2) if wall < 2 else (u + s * (a + 0.40 + d / 2), v, d / 2, w / 2)
        table = not r.hits(*t) and abs(t[0]) + t[2] < r.hu - 0.5 and abs(t[1]) + t[3] < r.hv - 0.5
        rank = (2.0 if table else 0.0) - 0.8 * r.glass(u, v, a, b, wall) - 0.1 * (abs(u) if wall < 2 else abs(v))
        if best is not None and rank <= best[0]: continue
        r.taken.append((u, v, a, b, "sofa"))
        if table: r.taken.append(t + ("coffee_table",))
        ok = r.open_ways()
        del r.taken[had:]
        if ok: best = (rank, (u, v, a, b, turn), t if table else None)
    if best:
        r.put("sofa", *best[1], out)
        if best[2]: r.put("coffee_table", *best[2], best[1][4], out)
    alone(r, "armchair", out, 0.5)


def main():
    with open(os.path.join(DATA, "elements.json"), encoding="utf-8") as f: data = json.load(f)
    units = defaultdict(lambda: defaultdict(list))
    for e in data["elements"]:
        if e.get("unit"): units[(e["building"], e["unit"])][e["category"]].append(e)
    rooms, pieces = [], []
    for a in data["meta"]["apartments"]:
        E = units[(a["building"], a["unit"])]
        area = lambda e: e["size"][0] * e["size"][2]
        plan = [(Room(c), "bedroom") for c in E["carpet"] if area(c) > 8 and min(c["size"][0], c["size"][2]) > 2.6]
        plan.append((Room(max(E["floor_finish"], key=area)), "living"))
        for r, what in plan:
            for d in E["door_frames"]:
                u, v = r.local(d["center"])
                # In one of its walls, not round the corner from it.
                if not (abs(u) < r.hu and abs(abs(v) - r.hv) < 0.3) and not (abs(v) < r.hv and abs(abs(u) - r.hu) < 0.3): continue
                r.doors.append((u, v))
                r.taken.append((u, v, 0.75, 0.75, "door"))
            for c in ("interior_doors", "ext_unit_doors", "cabinets", "appliances", "countertops", "hvac_equipment", "tubs_showers"):
                for e in E[c]:
                    if e["center"][1] - e["size"][1] / 2 < a["floor_m"] + 1.3 and r.near(e, 0.0): r.taken.append((*r.local(e["center"]), *r.halves(e), "fixed"))
            for e in E["patio_doors"]:
                if r.near(e, 0.35):
                    u, v = r.local(e["center"])
                    A, B = r.halves(e)
                    r.taken.append((u, v, A + 0.05, B + 0.75, "door") if A > B else (u, v, A + 0.75, B + 0.05, "door"))
                    r.doors.append((u, v))
            r.windows = [(*r.local(e["center"]), *r.halves(e)) for e in E["windows"] if r.near(e, 0.35)]
            u, v = r.local(a["spawn_m"])
            r.taken.append((u, v, 0.45, 0.45, "start"))
            out = []
            (bedroom if what == "bedroom" else living)(r, out)
            for p in out: p.update(unit=a["unit"], building=a["building"], floor=a["floor_m"])
            pieces += out
            rooms.append((a, r, what, len(out)))
    text = {"note": "Made by Pipeline/furniture.py. Zombie mode only; not from the drawings.",
            "models": {k: {"size": list(s[:3]), "kg": s[3]} for k, s in SIZES.items()}, "pieces": pieces}
    with open(os.path.join(DATA, "furniture.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps(text, separators=(",", ":")).replace('{"model"', '\n{"model"') + "\n")
    n = defaultdict(int)
    for p in pieces: n[p["model"]] += 1
    print(len(pieces), "pieces in", len(rooms), "rooms", dict(n))
    print("rooms with none:", [(a["unit"], what) for a, r, what, k in rooms if k == 0], " no ways open to begin with:", sum(not r.doors for _, r, _, _ in rooms))
    print("bedrooms by number of pieces:", {k: sum(1 for x in rooms if x[2] == "bedroom" and x[3] == k) for k in range(6)}, "living:", {k: sum(1 for x in rooms if x[2] == "living" and x[3] == k) for k in range(5)})
    if "--plot" in sys.argv:
        from PIL import Image, ImageDraw
        folder = sys.argv[sys.argv.index("--plot") + 1]
        S, seen, tiles = 70, {}, []
        for a, r, what, k in rooms:
            key = (what, round(r.hu, 1), round(r.hv, 1), tuple(sorted((round(x, 1), round(y, 1)) for x, y in r.doors)))
            if key in seen: continue
            seen[key] = 1
            im = Image.new("RGB", (480, 340), "white")
            g = ImageDraw.Draw(im)
            at = lambda u, v: (240 + u * S, 175 + v * S)
            box = lambda u, v, x, y, **q: g.rectangle((*at(u - x, v - y), *at(u + x, v + y)), **q)
            box(0, 0, r.hu, r.hv, outline="black", width=2)
            for w in r.windows: box(*w, outline="deepskyblue", width=3)
            for o in r.taken:
                col = {"door": "#ffd9d9", "start": "#d9ffd9", "fixed": "#999999"}.get(o[4])
                if col: box(*o[:4], fill=col)
            for o in r.taken:
                if o[4] in SIZES: box(*o[:4], fill="#d2a86e", outline="black"); g.text(at(o[0] - o[2] + .03, o[1] - .08), o[4][:9], fill="black")
            g.text((6, 4), f"{a['building']}/{a['unit']} {what} {2*r.hu:.1f}x{2*r.hv:.1f}", fill="black")
            tiles.append(im)
        for p in range(0, len(tiles), 12):
            sheet = Image.new("RGB", (1440, 1360), "white")
            for i, im in enumerate(tiles[p:p + 12]): sheet.paste(im, (480 * (i % 3), 340 * (i // 3)))
            sheet.save(os.path.join(folder, f"furniture_{p // 12}.png"))
        print(len(tiles), "different rooms drawn")


if __name__ == "__main__": main()
