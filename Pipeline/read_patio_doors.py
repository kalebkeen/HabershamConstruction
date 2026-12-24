"""Which leaf of each patio door works, read from the floor plans (A1.1 to A1.3 of every building).

py -3.14 read_patio_doors.py <plans.pdf> [out.csv]     (pypdfium2; writes Pipeline/patio_doors.csv)
The door schedule (A5.5: d2, d6, d10) calls them "French style, w/ one side inoperable". The plans draw the working leaf open
at 45 degrees, outside the wall; the fixed one lies in the opening. The hinge is the leaf's end at the wall, and the leaf leans
from it toward the fixed leaf. "right" means the working leaf is the right one seen from outside.
"""
import csv, ctypes, math, os, re, sys
from concurrent.futures import ProcessPoolExecutor

PT = 18.0      # points to a foot at 1/4" = 1'-0"
BLDGS = ['7', '8', '9', '10', '11', '12', '13', '14', '15']


def read(job):
    import pypdfium2 as pdfium, pypdfium2.raw as c
    path, page_no, b, lv = job
    page = pdfium.PdfDocument(path)[page_no]; tp = page.get_textpage(); text = tp.get_text_range(); units = {}
    if f'A1.{lv}' not in text or not re.search(rf'Building {b}\b', text): return b, lv, None, ['not the expected sheet']
    for m in re.finditer(r'UNIT\s+(\d{3,4})', text):
        s = tp.search(m.group(0)); i = s.get_next()
        if i: x = tp.get_charbox(i[0]); units[m.group(1)] = (x[0], x[1])
    segs = []
    for o in page.get_objects(filter=[c.FPDF_PAGEOBJ_PATH], max_depth=6):
        M = o.get_matrix(); last = None
        for k in range(c.FPDFPath_CountSegments(o.raw)):
            s = c.FPDFPath_GetPathSegment(o.raw, k); x, y = ctypes.c_float(), ctypes.c_float(); c.FPDFPathSegment_GetPoint(s, x, y)
            p = M.on_point(x.value, y.value)
            if c.FPDFPathSegment_GetType(s) == c.FPDF_SEGMENT_LINETO and last: segs.append((last, p))
            last = p
    # a leaf's two long sides: 45 degrees, close to 3 ft
    L = [(p, q) for p, q in segs if 2.6 * PT < math.dist(p, q) < 3.2 * PT and abs(abs(p[0] - q[0]) - abs(p[1] - q[1])) < .1 * PT]
    # the long outside walls: the units' labels lie between them; a patio leaf is on the far side of the wall from them
    walls = [(p, q) for p, q in segs if abs(p[1] - q[1]) < .05 * PT and 2 * PT < abs(p[0] - q[0])]
    out, notes = {}, []
    for u, at in units.items():
        up = at[1] > sum(v[1] for v in units.values()) / len(units); sg = 1 if up else -1
        near = [w for w in L if abs((w[0][0] + w[1][0]) / 2 - at[0]) < 14 * PT and 7 * PT < sg * ((w[0][1] + w[1][1]) / 2 - at[1]) < 16 * PT]
        found = set()
        for p, q in near:
            h, t = sorted((p, q), key=lambda v: sg * v[1])      # the hinge is at the wall, the tip farther out
            # the wall's outside face runs up to the hinge
            if not any(abs(w[0][1] - h[1]) < .75 * PT and min(abs(w[0][0] - h[0]), abs(w[1][0] - h[0])) < .75 * PT for w in walls): continue
            found.add('right' if (t[0] > h[0]) == up else 'left')      # seen from outside: facing down the sheet at the top wall
        if len(found) == 1: out[u] = found.pop()
        else: notes.append(f'{u}: {len(near)} lines, {sorted(found)}')
    return b, lv, out, notes


if __name__ == '__main__':
    pdf = sys.argv[1]; dst = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'patio_doors.csv')
    jobs = [(pdf, 9 * lv + i, b, lv) for lv in (1, 2, 3) for i, b in enumerate(BLDGS)]
    with ProcessPoolExecutor(6) as ex: R = list(ex.map(read, jobs))
    rows = []
    for b, lv, got, notes in R:
        print(b, lv, got, notes or '')
        rows += [(u, f'A1.{lv}', side) for u, side in sorted((got or {}).items())]
    with open(dst, 'w', newline='') as f: w = csv.writer(f, lineterminator='\n'); w.writerow(('unit', 'sheet', 'working_leaf')); w.writerows(rows)
    print(len(rows), 'patio doors read')
