"""Turns the plan set PDF into pictures the simulator shows on the clipboard (Tab).

    py -3.14 Pipeline/make_plan_sheets.py [plan set.pdf] [--dpi 150] [--jobs 8] [--index-only]

Needs pypdfium2 and Pillow. Writes PlanSheets/<sheet>_<set>.png (16 colors) and PlanSheets/index.json, which holds
every sheet and the rules of Pipeline/plan_rules.csv (element category -> sheets). PlanSheets/ is in .gitignore:
the drawings are not ours to republish.

The PDF has no bookmarks and the structural sheets have no text, so PAGES below lists the pages. It was read from
the title blocks of the "Final for Construction" set of 10.23.2026 (584 pages). For another set the check in
check_pages() fails: correct PAGES, then run again.
"""
import argparse, csv, json, os, re, sys
from concurrent.futures import ProcessPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PDF = os.path.join(os.path.dirname(ROOT), "Current Plans", "Final for Construction Full Set - Habersham Row Phase 2.pdf")
OUT = os.path.join(ROOT, "PlanSheets")
B9 = "7 8 9 10 11 12 13 14 15"
ANC = "ANC " + B9

# sheet, first page, the buildings of the pages that follow (ANC = the small structures, SITE = civil and landscape)
PAGES = [
    ("A1.0", 1, B9), ("A1.1", 10, B9), ("A1.2", 19, B9), ("A1.3", 28, B9), ("A1.4", 37, B9),
    ("A2.0", 46, ANC), ("A2.1", 56, ANC), ("A2.2", 66, ANC), ("A2.3", 76, "7 8"),
    ("A3.0", 78, ANC), ("A3.1", 88, B9), ("A3.2", 97, "7 8 9 10 11 12 13 15"), ("A3.2", 112, "14"),
    ("A3.3", 105, "7 8 9 10 11 12 13"), ("A3.3", 113, "14 15"),
    ("A4.0", 115, B9), ("A4.1", 124, B9), ("A4.2", 133, B9),
    ("A5.0", 142, B9), ("A5.1", 151, B9), ("A5.2", 160, B9), ("A5.3", 169, B9), ("A5.3A", 178, "12 13 14 15"),
    ("A5.4", 182, B9), ("A5.5", 191, B9), ("A5.6", 200, B9), ("A5.7", 209, B9), ("A5.8", 218, B9), ("A5.9", 227, B9),
    ("A6.0", 236, "8 7"), ("A6.1", 238, B9), ("A6.2", 247, B9),
] + [(s, 256 + i, "SITE") for i, s in enumerate(
    "C000 C001 C1.0 C1.1 C002 C100 C101 C110 C200 C201 C210 C211 C300 C301 C310 C400 C410 C411 C420 C500 C510 C511 "
    "C820 C830 C840 C841 C850".split())] + [
    ("E1.1", 283, ANC), ("E2.1", 293, B9), ("E2.2", 302, "7 8 9 10 11 13 14 15"), ("E2.2", 320, "12"),
    ("E2.3", 310, B9), ("E2.20", 319, "ANC"), ("E3.1", 321, ANC), ("E4.1", 331, ANC), ("E5.1", 341, ANC), ("E6.1", 351, ANC),
    ("ES1.0", 361, ANC), ("ES1.1", 371, ANC), ("ES1.2", 381, ANC), ("G1.0", 391, ANC), ("G1.1", 401, ANC),
    ("L100", 411, "SITE"), ("L101", 412, "SITE"), ("L200", 413, "SITE"),
    ("M1.1", 414, B9), ("M2.1", 423, "7 8 9 10 11 12 13 14"), ("M2.1", 440, "15"),
    ("M2.2", 431, "7 8 9 10 11 12 13 14 15"), ("M2.9", 441, "8 9 10 11"), ("MP1.1", 445, B9), ("MP1.2", 454, B9),
    ("P1.1", 463, B9), ("P2.1", 472, B9), ("P2.2", 481, "9 7 8 10 11 12 13 14 15"), ("P3.1", 490, B9), ("P3.2", 499, B9),
    ("P4.1", 508, B9), ("P4.2", 517, B9),
    ("S1.1", 526, ANC), ("S1.2", 536, ANC), ("S1.3", 546, ANC), ("S1.4", 556, "12 13"),
    ("S2.1", 558, B9), ("S2.2", 567, B9), ("S2.3", 576, B9),
]
# Pages with the wrong number in their title block, filed above where they belong: page -> number printed on it
PRINTED = {112: "A3.3", 319: "E2.4", 320: "E2.12", 440: "M2.8"}
NO_TEXT = {319, *range(526, 585)}   # structural and ANC E2.20: the title block is a picture

TITLES = {
    "G1.0": "Cover Sheet and General Information", "G1.1": "General Notes and Finish Schedules",
    "A1.0": "Wall Types and Assemblies", "A1.1": "1st Floor Plan", "A1.2": "2nd Floor Plan", "A1.3": "3rd Floor Plan", "A1.4": "Roof Plan",
    "A2.0": "Unit Plans, 1st Floor", "A2.1": "Unit Plans, 2nd and 3rd Floor", "A2.2": "Unit Plans, Accessible Units", "A2.3": "Accessibility Diagrams",
    "A3.0": "Elevations", "A3.1": "Elevations", "A3.2": "Elevations", "A3.3": "Elevations",
    "A4.0": "Building Sections", "A4.1": "Building Sections", "A4.2": "Truss Profiles",
    "A5.0": "Wall Sections", "A5.1": "Wall Sections", "A5.2": "Wall Sections", "A5.3": "Wall Sections", "A5.3A": "Wall Sections, Attached Structures",
    "A5.4": "Window Schedule and Details", "A5.5": "Door Schedule and Details", "A5.6": "Flashing Details", "A5.7": "Stair Details",
    "A5.8": "Roof Flashing Details", "A5.9": "Penetration Details",
    "A6.0": "Interior Elevations, Accessible Units", "A6.1": "Interior Elevations, 1st Floor", "A6.2": "Interior Elevations, 2nd and 3rd Floor",
    "S1.1": "Structural General Notes", "S1.2": "Slab and Foundation Plans", "S1.3": "Foundation Details", "S1.4": "Attached Structure Details",
    "S2.1": "Floor Framing, Shearwalls and Stair", "S2.2": "Roof Framing and Details", "S2.3": "Connection Details",
    "M1.1": "HVAC Notes, Legend, Details and Schedules", "M2.1": "Overall HVAC Plan", "M2.2": "Unit HVAC Plans", "M2.9": "Condenser Layout",
    "MP1.1": "Mechanical Specifications", "MP1.2": "Plumbing Specifications",
    "ES1.0": "Overall Electrical Site Plan", "ES1.1": "Electrical Site Plan, West", "ES1.2": "Electrical Site Plan, East",
    "E1.1": "Electrical Legend, Notes and Details", "E2.1": "Overall Power Plans", "E2.2": "Unit Power Plans, 1st Floor", "E2.3": "Unit Power Plans, 2nd and 3rd Floor",
    "E2.20": "Ancillary Buildings Power Plans", "E3.1": "Electrical Details", "E4.1": "Low Voltage Specifications", "E5.1": "Electrical Schedules", "E6.1": "Electrical Specifications",
    "P1.1": "Plumbing Notes, Legend and Schedule", "P2.1": "Overall Plumbing Plan", "P2.2": "Unit Plumbing Plans and Keyed Notes",
    "P3.1": "Plumbing Details", "P3.2": "Plumbing Details", "P4.1": "Plumbing Riser", "P4.2": "Plumbing Riser",
    "C000": "Civil Cover", "C001": "Civil General Notes", "C1.0": "Index of the Full Set", "C1.1": "Index of the Full Set", "C002": "Index Plan",
    "C100": "Existing Conditions and Demolition, West", "C101": "Existing Conditions and Demolition, East", "C110": "Tree Removal Plan",
    "C200": "Site Plan, West", "C201": "Site Plan, East", "C210": "E911 Addressing, West", "C211": "E911 Addressing, East",
    "C300": "Grading and Drainage Plan, West", "C301": "Grading and Drainage Plan, East", "C310": "Drainage Profiles",
    "C400": "Utility Plan, Overall", "C410": "Water and Sewer Plan, West", "C411": "Water and Sewer Plan, East", "C420": "Water and Sewer Profiles",
    "C500": "SWPPP Notes", "C510": "SWPPP Plan, West", "C511": "SWPPP Plan, East", "C820": "Site Details", "C830": "Grading and Drainage Details",
    "C840": "BJWSA General Details", "C841": "BJWSA Water and Sanitary Sewer Details", "C850": "SWPPP Details",
    "L100": "Planting Plan", "L101": "Tree Mitigation and Replacement Plan", "L200": "Planting Details and Notes",
}
ANC_TITLES = {
    "A2.0": "Structures A and B", "A2.1": "Structure C", "A2.2": "Structure D", "A3.0": "Structure Details",
    "S1.1": "Structure A", "S1.2": "Structures B and C", "S1.3": "Structure D", "G1.1": "General Notes and Materials",
}


def pages():
    out = []
    for sheet, first, sets in PAGES:
        for k, s in enumerate(sets.split()):
            page = first + k
            anc = s == "ANC"
            out.append(dict(sheet=sheet, set=s, page=page, printed=PRINTED.get(page, ""),
                            title=ANC_TITLES.get(sheet, TITLES[sheet]) if anc else TITLES[sheet],
                            file=f"{sheet}_{s}.png"))
    out.sort(key=lambda r: r["page"])
    return out


def missing_number(job):
    """The pages of a chunk whose text lacks the sheet number PAGES gives them."""
    import pypdfium2 as pdfium
    pdf_path, rows = job
    pdf = pdfium.PdfDocument(pdf_path)
    bad = []
    for r in rows:
        text = re.sub(r"\s*-\s*", "-", pdf[r["page"] - 1].get_textpage().get_text_range())
        want = r["printed"] or r["sheet"]
        if not re.search(r"(?<![\w.])" + re.escape(want) + r"(?!\w)", text):
            bad.append(f"page {r['page']}: no '{want}' on it")
    return bad


def check_pages(pdf_path, rows, jobs):
    import pypdfium2 as pdfium
    count = len(pdfium.PdfDocument(pdf_path))
    nums = [r["page"] for r in rows]
    if nums != list(range(1, count + 1)):
        sys.exit(f"PAGES covers {len(set(nums))} pages, the PDF has {count}: this is another plan set. Correct PAGES first.")
    if len({r["file"] for r in rows}) != len(rows):
        sys.exit("PAGES names a sheet twice for one building.")
    todo = [r for r in rows if r["page"] not in NO_TEXT]
    with ProcessPoolExecutor(jobs) as ex:
        bad = [b for part in ex.map(missing_number, [(pdf_path, todo[k:k + 24]) for k in range(0, len(todo), 24)]) for b in part]
    if bad:
        print("\n".join(bad))
        sys.exit(f"{len(bad)} pages do not carry the number PAGES gives them.")


def render(job):
    import pypdfium2 as pdfium
    from PIL import Image
    pdf_path, dpi, rows = job
    pdf = pdfium.PdfDocument(pdf_path)
    size = []
    for r in rows:
        img = pdf[r["page"] - 1].render(scale=dpi / 72.0).to_pil().convert("RGB")
        out = os.path.join(OUT, r["file"])
        img.quantize(16, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE).save(out + ".tmp", "PNG", bits=4, optimize=False, compress_level=9)
        os.replace(out + ".tmp", out)
        size.append((r["page"], img.size, os.path.getsize(out)))
    return size


def rules():
    out = {}
    with open(os.path.join(ROOT, "Pipeline", "plan_rules.csv"), encoding="utf-8", newline="") as f:
        for row in csv.DictReader(f):
            for tok in re.split(r"[ |]", re.sub(r"\{\w+\}|typeA:|ANC/", "", row["sheets"])):
                if tok and tok not in TITLES:
                    sys.exit(f"plan_rules.csv, {row['category']}: there is no sheet {tok}")
            out[row["category"]] = dict(sheets=row["sheets"].split(), note=row["note"] or "")
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pdf", nargs="?", default=PDF)
    ap.add_argument("--dpi", type=int, default=150)
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--index-only", action="store_true", help="rules or titles changed: keep the pictures")
    ap.add_argument("--only", help="page numbers, for a try")
    a = ap.parse_args()
    rows = pages()
    check_pages(a.pdf, rows, a.jobs)
    rule = rules()
    with open(os.path.join(ROOT, "JobData", "data", "elements.json"), encoding="utf-8") as f:
        cats = {e["category"] for e in json.load(f)["elements"]}
    missing = sorted(cats - set(rule))
    if missing:
        sys.exit("plan_rules.csv has no row for: " + ", ".join(missing))
    os.makedirs(OUT, exist_ok=True)
    if not a.index_only:
        todo = [r for r in rows if not a.only or str(r["page"]) in a.only.split(",")]
        chunks = [(a.pdf, a.dpi, todo[k:k + 6]) for k in range(0, len(todo), 6)]
        total = 0
        with ProcessPoolExecutor(a.jobs) as ex:
            for k, res in enumerate(ex.map(render, chunks)):
                total += sum(s[2] for s in res)
                if k % 10 == 0:
                    print(f"{min((k + 1) * 6, len(todo))} of {len(todo)} sheets, {total / 1e6:.0f} MB", flush=True)
    with open(os.path.join(OUT, "index.json"), "w", encoding="utf-8") as f:
        json.dump(dict(source=os.path.basename(a.pdf), issued="10.23.2026", sheets=rows, rules=rule), f, indent=1)
    print(f"{len(rows)} sheets and {len(rule)} rules in {OUT}")


if __name__ == "__main__":
    main()
