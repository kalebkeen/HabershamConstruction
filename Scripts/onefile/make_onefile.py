"""make_onefile.py <habershamExe folder> <output.exe>: one .exe that carries the whole packaged simulator."""
import os, struct, subprocess, sys, tempfile, time, zipfile
src, out = map(os.path.abspath, sys.argv[1:3]); here = os.path.dirname(os.path.abspath(__file__))
assert os.path.isfile(os.path.join(src, r"Habersham4D\Binaries\Win64\Habersham4D.exe")), "run package.bat first"
tmp = tempfile.mkdtemp(); stub = os.path.join(tmp, "stub.exe"); z = os.path.join(tmp, "p.zip")
subprocess.check_call([r"C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe", "/nologo", "/target:winexe", "/platform:x64", "/out:" + stub,
    "/r:System.IO.Compression.dll", "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll", os.path.join(here, "OneFile.cs")])
with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as a:
    a.writestr("unpacked.txt", time.strftime("%Y-%m-%d %H:%M:%S"))
    for d, subs, files in os.walk(src):
        subs[:] = [s for s in subs if s not in ("Saved", "bug_reports", "PlanSheets")]   # PlanSheets: the drawings, never in the public exe
        for f in files:
            if not f.startswith("Manifest_") and f != "user_colors.json": p = os.path.join(d, f); a.write(p, os.path.relpath(p, src))
with open(out, "wb") as o:
    for p in (stub, z):
        with open(p, "rb") as i:
            while (b := i.read(1 << 24)): o.write(b)
    o.write(struct.pack("<q", os.path.getsize(z)) + b"HABSIM01")
os.remove(stub); os.remove(z); os.rmdir(tmp); print(out, round(os.path.getsize(out) / 1e6), "MB")
