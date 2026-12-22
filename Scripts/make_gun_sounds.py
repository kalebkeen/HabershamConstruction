"""The shots of zombie mode's four guns, cut from real recordings: the Free Firearm Sound Library by Ben Jaszczak, Brian Nelson,
Kevin Heras and Matthew Nanney (CC0), https://opengameart.org/content/the-free-firearm-sound-library
Scripts\\make_gun_sounds.bat <folder with the unpacked library> runs this twice:
1. plain Python: cuts the shots into Saved/GunSounds. 2. inside Unreal: imports them into /Game/Habersham4D/Sounds.
"""
import glob
import os
import struct
import sys
import wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP, DEST, RATE = os.path.join(ROOT, "Saved", "GunSounds"), "/Game/Habersham4D/Sounds", 48000
# Gun: recording, how long it rings (s), how loud (peak), low end and top end (dB), how much the loud start is held back (0 to 1), loudness,
# and the shot once more under itself, slower and so deeper, for weight: how slow, how loud
GUNS = {
    "Revolver": ("Smith & Wesson 642/V_27P.wav", 1.9, 0.92, 7.0, 9.0, 0.6, 0.29, (0.75, 0.35)),      # .38 Special revolver
    "Shotgun": ("Mossberg/N_30P.wav", 2.4, 1.0, 9.0, 4.0, 0.6, 0.40, (0.55, 0.8)),                  # 12 gauge pump
    "Rifle": ("AK-47/C_28P.wav", 1.4, 0.85, 4.0, 6.0, 0.55, 0.28, (0.8, 0.25)),                      # 7.62x39
    "Sniper": ("Mosin Nagant/M_21P.wav", 3.6, 1.0, 8.0, 8.0, 0.6, 0.38, (0.65, 0.6)),               # 7.62x54R bolt action
}
SHOTS = 2       # of each gun, played in turn by chance


def read(path):
    import numpy as np
    b, i, fmt, data = open(path, "rb").read(), 12, None, b""
    while i < len(b) - 8:
        kind, n = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        if kind == b"fmt ":
            fmt = struct.unpack("<HHIIHH", b[i + 8:i + 24])
        elif kind == b"data":
            data = b[i + 8:i + 8 + n]
            break
        i += 8 + n + (n & 1)
    if fmt[5] != 24:
        raise SystemExit(f"{path}: 24 bit expected")
    a = np.frombuffer(data[:len(data) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32)
    x = ((a[:, 0] << 8 | a[:, 1] << 16 | a[:, 2] << 24) >> 8) / 8388608
    return x[:len(x) // fmt[1] * fmt[1]].reshape(-1, fmt[1]), fmt[2]


def cut(lib):
    import numpy as np
    os.makedirs(TMP, exist_ok=True)
    for name, (path, sec, peak, low, top, hold, loud, (slow, under)) in GUNS.items():
        x, sr = read(os.path.join(lib, path))
        w = sr // 100
        e = np.sqrt(np.add.reduceat((x ** 2).mean(1), np.arange(0, len(x) - w, w)) / w)
        starts, last = [], -99
        for i, v in enumerate(e):
            if v > e.max() * 0.35:
                if i - last > 100:
                    starts.append(i * w)
                last = i
        for k, s in enumerate(starts[:SHOTS]):
            # The very first jump of the pressure, two milliseconds before it.
            near = np.abs(x[max(0, s - 5 * w):s + 3 * w]).max(1)
            s = max(0, s - 5 * w) + int(np.argmax(near > near.max() * 0.12)) - sr // 500
            end = min(s + int(sec * sr), starts[k + 1] - sr // 4 if k + 1 < len(starts) else len(x))
            y = x[s:end]
            f = np.fft.rfft(y, axis=0)
            hz = np.fft.rfftfreq(len(y), 1 / sr)
            gain = 10 ** ((low / (1 + (hz / 160) ** 2) + top * (1 - 1 / (1 + (hz / 3000) ** 2))) / 20) * (1 - 1 / (1 + (hz / 32) ** 4))
            n = int(len(y) * RATE / sr)
            y = np.fft.irfft((f * gain[:, None])[:n // 2 + 1], n, axis=0)
            k_ = np.arange(n) / RATE
            y = y + under * np.stack([np.interp(np.arange(n) * slow, np.arange(n), y[:, c]) for c in range(y.shape[1])], 1)
            y *= (np.minimum(1, (n - np.arange(n)) / (0.6 * n)) ** 2)[:, None] * np.minimum(1, k_ / 0.0008)[:, None]
            y /= np.abs(y).max()
            # A shot is one very short spike and a long ring far below it: played as it is, it sounds small. The spike is held back
            # so the blast behind it comes up, as a camera's microphone (and every film) has it.
            level = np.abs(y).max(1)
            env = np.zeros(n)
            fall, now = np.exp(-1 / (0.012 * RATE)), 0.0
            for j in range(n):
                now = max(level[j], now * fall)
                env[j] = now
            y *= (np.maximum(env, 0.004) ** -hold)[:, None]
            y /= np.sqrt((y[:RATE // 5] ** 2).mean())
            y = np.tanh(loud * y)
            y *= peak / np.abs(y).max()
            out = f"SW_{name}" + ("" if k == 0 else str(k + 1))
            with wave.open(os.path.join(TMP, out + ".wav"), "wb") as o:
                o.setnchannels(y.shape[1])
                o.setsampwidth(2)
                o.setframerate(RATE)
                o.writeframes((y * 32767).astype("<i2").tobytes())
            m = y.mean(1)[:RATE // 5]
            q, hz = np.abs(np.fft.rfft(m)) ** 2, np.fft.rfftfreq(len(m), 1 / RATE)
            print(f"{out}: {n / RATE:.2f} s, loudness {np.sqrt((m ** 2).mean()):.2f}, low/middle/high " + " ".join(f"{q[(hz >= a) & (hz < b)].sum() / q.sum():.2f}" for a, b in ((0, 200), (200, 1500), (1500, 24000))) + f", centre {(q * hz).sum() / q.sum():.0f} Hz")


def bring_in():
    import unreal
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.Enable 0")      # Interchange needs the editor window
    for f in sorted(glob.glob(os.path.join(TMP, "SW_*.wav"))):
        n = os.path.basename(f)[:-4]
        k = unreal.AssetImportTask()
        for a, v in dict(filename=f, destination_path=DEST, automated=True, replace_existing=True, save=False, factory=unreal.SoundFactory()).items():
            k.set_editor_property(a, v)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([k])
        s = unreal.EditorAssetLibrary.load_asset(f"{DEST}/{n}")
        if not s:
            unreal.log_error(f"[sounds] {n} was not imported")
            continue
        try:
            s.set_editor_property("compression_quality", 90)       # the usual 40 dulls a shot's crack
        except Exception as e:
            unreal.log_warning(f"[sounds] quality left as it is: {e}")
        unreal.EditorAssetLibrary.save_asset(f"{DEST}/{n}", only_if_is_dirty=False)
        unreal.log_warning(f"[sounds] {n}: {s.get_editor_property('duration'):.2f} s")


try:
    import unreal  # noqa: F401
    inside = True
except ImportError:
    inside = False
bring_in() if inside else cut(sys.argv[1])
