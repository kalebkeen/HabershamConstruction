"""The sounds of zombie mode's weapons and of its rounds, made from scratch (no recordings). Scripts\\make_weapon_sounds.bat runs this twice:
1. plain Python: writes the .wav files to Saved/WeaponSounds.
2. inside Unreal: imports them into /Game/Habersham4D/Sounds.
"""
import glob
import os
import wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP, DEST, RATE = os.path.join(ROOT, "Saved", "WeaponSounds"), "/Game/Habersham4D/Sounds", 44100


def make():
    import numpy as np
    rng = np.random.default_rng(7)

    def t(sec):
        return np.arange(int(sec * RATE)) / RATE

    def band(x, lo, hi):
        """Keeps lo to hi Hz, with soft edges."""
        f = np.fft.rfftfreq(len(x), 1 / RATE)
        g = 1 / (1 + (f / hi) ** 4) * (1 - 1 / (1 + (f / max(lo, 1)) ** 4))
        return np.fft.irfft(np.fft.rfft(x) * g, len(x))

    def noise(sec, lo, hi, fall, rise=0.0005):
        k = t(sec)
        x = band(rng.standard_normal(len(k)), lo, hi)
        x /= np.abs(x).max()
        return x * np.exp(-k / fall) * np.minimum(1, k / rise)

    def sweep(sec, f0, f1, fall, drop=0.05):
        k = t(sec)
        f = f1 + (f0 - f1) * np.exp(-k / drop)
        return np.sin(2 * np.pi * np.cumsum(f) / RATE) * np.exp(-k / fall)

    def mix(sec, *parts):
        out = np.zeros(int(sec * RATE))
        for at, gain, x in parts:
            i = int(at * RATE)
            n = min(len(x), len(out) - i)
            out[i:i + n] += gain * x[:n]
        return out

    def echoes(x, sec, *at):
        """The shot again off the buildings: later, softer and duller each time."""
        out = np.zeros(int(sec * RATE))
        for when, gain, hi in at:
            y = band(np.concatenate([x, np.zeros(RATE // 4)]), 60, hi)
            i = int(when * RATE)
            n = min(len(y), len(out) - i)
            out[i:i + n] += gain * y[:n]
        return out

    def loud(x, drive):
        x = x / np.abs(x).max()
        return np.tanh(drive * x) / np.tanh(drive)

    def click(f, fall=0.006, gain=1.0):
        """Metal on metal: a few high rings that do not fit together."""
        k = t(0.12)
        x = sum(np.sin(2 * np.pi * f * r * k + p) * np.exp(-k / (fall / (0.6 + 0.4 * r))) for r, p in ((1, 0), (1.53, 1), (2.31, 2), (3.17, 0.5)))
        return gain * (x / 4 + 0.8 * noise(0.12, 1500, 9000, fall * 0.6))

    thud = mix(0.3, (0, 1.0, sweep(0.3, 170, 62, 0.05, 0.02)), (0, 0.5, noise(0.2, 100, 900, 0.03)))
    k = t(0.34)
    whoosh = band(rng.standard_normal(len(k)), 300, 1900)
    whoosh = whoosh / np.abs(whoosh).max() * np.sin(np.pi * np.minimum(1, k / 0.34)) ** 3

    # Four guns that must not be mistaken for each other. The revolver barks in the middle, with a ring and one hard slap back.
    # The shotgun is a dull, wide boom with hardly any crack. The rifle is thin, dry and over at once, as it fires nine a second,
    # with its bolt rattling behind. The sniper rifle is a whip crack first, the boom after it, then rolls away over the site.
    bark = loud(mix(0.5, (0, 1.0, noise(0.1, 900, 7000, 0.010)), (0, 1.3, noise(0.4, 350, 1700, 0.045)), (0, 1.0, sweep(0.4, 520, 150, 0.05, 0.02)),
                    (0.002, 0.22, np.sin(2 * np.pi * 1730 * t(0.4)) * np.exp(-t(0.4) / 0.07))), 2.2)
    revolver = mix(1.3, (0, 1, bark), (0, 1, echoes(bark, 1.3, (0.085, 0.30, 2200), (0.19, 0.13, 1300), (0.34, 0.06, 900))))
    boom = loud(mix(1.0, (0, 1.3, noise(0.1, 700, 5500, 0.016)), (0, 2.0, noise(0.9, 150, 900, 0.13, 0.002)), (0, 0.9, sweep(0.9, 135, 36, 0.20, 0.05))), 3.0)
    shotgun = mix(2.0, (0, 1, boom), (0.03, 0.30, noise(1.9, 50, 420, 0.42, 0.05)), (0, 1, echoes(boom, 2.0, (0.16, 0.22, 500), (0.37, 0.12, 350))))
    snap = loud(mix(0.2, (0, 1.4, noise(0.06, 2600, 13000, 0.005)), (0, 1.5, noise(0.15, 700, 4200, 0.024)), (0, 0.35, sweep(0.15, 230, 110, 0.022, 0.015))), 2.4)
    rifle = mix(0.45, (0, 1, snap), (0.034, 0.16, click(2600, 0.007)), (0.062, 0.12, click(3300, 0.006)), (0.01, 0.10, noise(0.4, 600, 3200, 0.07, 0.01)))
    whip = loud(mix(0.12, (0, 1, noise(0.05, 3500, 15000, 0.004, 0.0002)), (0.004, 0.7, noise(0.08, 1800, 9000, 0.010))), 3.0)
    heavy = loud(mix(1.2, (0, 1.6, noise(1.0, 120, 1300, 0.11, 0.004)), (0, 0.9, sweep(1.0, 110, 40, 0.24, 0.06))), 2.4)
    roll = noise(3.2, 60, 700, 0.75, 0.12) * (0.75 + 0.25 * np.sin(2 * np.pi * 2.3 * t(3.2)))
    sniper = mix(3.4, (0, 1, whip), (0.045, 0.85, heavy), (0.1, 0.22, roll), (0, 1, echoes(whip, 3.4, (0.31, 0.30, 5000), (0.66, 0.16, 3000), (1.15, 0.08, 1800))),
                 (0, 1, echoes(heavy, 3.4, (0.36, 0.26, 600), (0.72, 0.15, 400), (1.25, 0.08, 300))))
    sounds = {
        "Revolver": (0.9, revolver),
        "Shotgun": (1.0, shotgun),
        "Rifle": (0.75, rifle),
        "Sniper": (1.0, sniper),
        "Dry": (0.5, mix(0.15, (0, 1, click(2100)))),
        "ReloadOut": (0.5, mix(0.6, (0, 1, click(1500)), (0.07, 0.35, noise(0.15, 700, 4000, 0.05, 0.03)), (0.3, 0.5, click(900, 0.01)))),
        "ReloadIn": (0.6, mix(0.6, (0, 0.8, click(1000, 0.012)), (0.02, 0.5, thud * 0.6), (0.3, 1, click(1700)), (0.4, 0.9, click(1350, 0.009)))),
        "Pump": (0.6, mix(0.55, (0, 0.9, click(1100, 0.012)), (0.02, 0.4, noise(0.14, 600, 3500, 0.06, 0.03)), (0.2, 1, click(1450, 0.011)), (0.2, 0.4, thud * 0.5))),
        "Swing": (0.5, whoosh),
        "HitBody": (0.8, mix(0.35, (0, 1, thud), (0.0, 0.45, noise(0.2, 250, 1500, 0.045, 0.004)), (0.03, 0.25, noise(0.2, 900, 3500, 0.03, 0.01)))),
        "HitHard": (0.7, mix(0.3, (0, 0.8, thud), (0, 1, noise(0.15, 500, 3200, 0.02)), (0, 0.4, click(620, 0.02)))),
        "Take": (0.45, mix(0.4, (0, 0.6, noise(0.25, 500, 3000, 0.07, 0.03)), (0.12, 0.8, click(1250, 0.008)))),
        "Fall": (0.7, mix(0.9, (0, 0.8, thud), (0.16, 1, thud), (0.0, 0.4, noise(0.5, 120, 900, 0.12, 0.05)), (0.42, 0.35, thud))),
    }

    # The rounds. A horn far off for a new one, a long breath when it is over, a fall into the deep at the end, a heart, and the night.
    def horn(sec, tones, rise, fall, vibrato=0.0):
        k = t(sec)
        x = sum(np.sin(2 * np.pi * f * n * k + vibrato * np.sin(2 * np.pi * 4.3 * k) + n * f) / n ** 1.3 for f in tones for n in range(1, 9))
        return x / np.abs(x).max() * np.minimum(1, k / rise) ** 1.5 * np.minimum(1, (sec - k) / fall) ** 1.5

    def sliding(sec, f0, f1):
        k = t(sec)
        f = f0 * (f1 / f0) ** (k / sec)
        p = 2 * np.pi * np.cumsum(f) / RATE
        return sum(np.sin(p * m) / m for m in (1, 2.01, 2.99, 4.02)) / 2

    sounds["Round"] = (0.85, mix(3.6, (0, 1, horn(3.4, (55.0, 58.3, 82.4), 0.5, 1.6, 0.25)), (0, 0.9, noise(3.4, 40, 260, 1.2, 0.6)), (0.0, 0.9, sweep(1.2, 90, 34, 0.5, 0.08))))
    sounds["Break"] = (0.55, mix(2.6, (0, 1, horn(2.5, (110.0, 164.8), 0.35, 1.9)), (0.1, 0.35, noise(2.2, 300, 1600, 0.8, 0.5))))
    k = t(4.5)
    sounds["GameOver"] = (0.95, mix(4.6, (0, 1.2, sweep(1.6, 120, 30, 0.7, 0.05)), (0, 0.9, sliding(4.5, 98, 41) * np.exp(-k / 1.9)), (0, 0.7, noise(4.4, 60, 700, 1.1, 0.02))))
    beat = sweep(0.25, 95, 44, 0.055, 0.03)
    sounds["Heart"] = (0.8, mix(0.55, (0, 1, beat), (0.19, 0.7, beat)))
    # 24 seconds that join end to end: everything in it turns a whole number of times.
    sec = 24
    k = t(sec)
    turn = 2 * np.pi * k / sec
    gust = 0.55 + 0.25 * np.sin(2 * turn + 1) + 0.2 * np.sin(5 * turn)
    wind = band(rng.standard_normal(len(k)), 90, 420)
    howl = band(rng.standard_normal(len(k)), 480, 560)
    drone = np.sin(41 * sec * turn) + 0.6 * np.sin((41 * sec + 7) * turn) + 0.25 * np.sin(82 * sec * turn + np.sin(3 * turn))
    sounds["Night"] = (0.5, wind / wind.std() * gust + 0.55 * howl / howl.std() * np.maximum(0, np.sin(3 * turn + 2)) ** 3 * gust + 0.5 * drone * (0.7 + 0.3 * np.sin(turn)))
    os.makedirs(TMP, exist_ok=True)
    for name, (peak, x) in sounds.items():
        n = int(0.01 * RATE)
        if name != "Night":
            x[-n:] *= np.linspace(1, 0, n)
        x = x / np.abs(x).max() * peak
        with wave.open(os.path.join(TMP, f"SW_{name}.wav"), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(RATE)
            w.writeframes((x * 32767).astype("<i2").tobytes())
        q = np.abs(np.fft.rfft(x[:RATE // 5])) ** 2
        hz = np.fft.rfftfreq(len(x[:RATE // 5]), 1 / RATE)
        e = np.cumsum(x ** 2) / (x ** 2).sum()
        share = [q[(hz >= lo) & (hz < hi)].sum() / q.sum() for lo, hi in ((0, 200), (200, 1500), (1500, 20000))]
        print(f"SW_{name}: {len(x) / RATE:.2f} s, loudness {np.sqrt((x[:RATE // 4] ** 2).mean()):.2f}, 95 % over after {np.searchsorted(e, 0.95) / RATE:.2f} s, low/middle/high {share[0]:.2f} {share[1]:.2f} {share[2]:.2f}")


def bring_in():
    import unreal
    eal = unreal.EditorAssetLibrary
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.Enable 0")      # Interchange needs the editor window
    files = sorted(glob.glob(os.path.join(TMP, "SW_*.wav")))
    tasks = []
    for f in files:
        k = unreal.AssetImportTask()
        for a, v in dict(filename=f, destination_path=DEST, automated=True, replace_existing=True, save=False).items():
            k.set_editor_property(a, v)
        k.set_editor_property("factory", unreal.SoundFactory())
        tasks.append(k)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for f in files:
        n = os.path.basename(f)[:-4]
        if not eal.load_asset(f"{DEST}/{n}"):
            unreal.log_error(f"[sounds] {n} was not imported")
            continue
        eal.save_asset(f"{DEST}/{n}", only_if_is_dirty=False)
        unreal.log_warning(f"[sounds] {n}")


try:
    import unreal  # noqa: F401
    inside = True
except ImportError:
    inside = False
bring_in() if inside else make()
