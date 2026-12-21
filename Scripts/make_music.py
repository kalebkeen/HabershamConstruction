"""Songs for the workers' radios. Scripts\\make_music.bat runs this twice:
1. plain Python: Music_src/*.wav (16-bit) to one-channel, equally loud files in Saved/Music. One channel, because a
   radio is one spot in a room.
2. inside Unreal: imports those into /Game/WorkerRadio, and removes songs whose .wav is gone.
"""
import glob
import os
import re
import struct
import unicodedata
import wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC, TMP, DEST = os.path.join(ROOT, "Music_src"), os.path.join(ROOT, "Saved", "Music"), "/Game/WorkerRadio"
LOUDNESS, PEAK = 0.16, 0.97      # RMS of the loud parts, and the highest peak, of full scale


def asset_name(path):
    s = unicodedata.normalize("NFKD", os.path.splitext(os.path.basename(path))[0]).encode("ascii", "ignore").decode()
    return "Song_" + re.sub(r"[^A-Za-z0-9]+", "_", s).strip("_")


def read(path):
    """Samples and rate. Takes files whose header has no length (made by a streaming converter)."""
    import numpy as np
    d = open(path, "rb").read()
    if d[:4] != b"RIFF" or d[8:12] != b"WAVE":
        raise ValueError("not a .wav file")
    i, fmt = 12, None
    while i + 8 <= len(d):
        kind, n = d[i:i + 4], struct.unpack("<I", d[i + 4:i + 8])[0]
        if kind == b"fmt ":
            fmt = struct.unpack("<HHIIHH", d[i + 8:i + 24])
        if kind == b"data":
            if fmt is None or fmt[5] != 16 or fmt[0] not in (1, 0xFFFE):
                raise ValueError("only 16-bit PCM .wav files work")
            raw = d[i + 8:i + 8 + n]
            raw = raw[:len(raw) // (2 * fmt[1]) * (2 * fmt[1])]
            return np.frombuffer(raw, "<i2").reshape(-1, fmt[1]).astype("f4") / 32768.0, fmt[2]
        i += 8 + n + (n & 1)
    raise ValueError("no sound in it")


def prepare():
    import numpy as np
    os.makedirs(TMP, exist_ok=True)
    for f in glob.glob(os.path.join(TMP, "Song_*.wav")):
        os.remove(f)
    songs = sorted(glob.glob(os.path.join(SRC, "*.wav")))
    if not songs:
        raise SystemExit("No .wav files in " + SRC)
    for f in songs:
        x, rate = read(f)
        x = x.mean(axis=1)
        on = np.flatnonzero(np.abs(x) > 0.003)            # cut the silence at both ends
        x = x[on[0]:on[-1] + 1]
        blocks = x[:len(x) // rate * rate].reshape(-1, rate)
        rms = np.sqrt((blocks ** 2).mean(axis=1))
        loud = np.sqrt((rms[rms >= np.median(rms)] ** 2).mean())
        x = x * min(LOUDNESS / loud, PEAK / np.abs(x).max())
        out = os.path.join(TMP, asset_name(f) + ".wav")
        with wave.open(out, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes((x * 32767.0).astype("<i2").tobytes())
        print(f"{asset_name(f)}: {len(x) / rate:.0f} s at {rate} Hz")


def bring_in():
    import unreal
    eal = unreal.EditorAssetLibrary
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.Enable 0")      # Interchange needs the editor window
    files = sorted(glob.glob(os.path.join(TMP, "Song_*.wav")))
    tasks = []
    for f in files:
        t = unreal.AssetImportTask()
        for k, v in dict(filename=f, destination_path=DEST, automated=True, replace_existing=True, save=False).items():
            t.set_editor_property(k, v)
        t.set_editor_property("factory", unreal.SoundFactory())
        tasks.append(t)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    names = [os.path.basename(f)[:-4] for f in files]
    for n in names:
        a = eal.load_asset(f"{DEST}/{n}")
        if not a:
            unreal.log_error(f"[music] {n} was not imported")
            continue
        a.set_editor_property("sound_asset_compression_type", unreal.SoundAssetCompressionType.BINK_AUDIO)   # can start in the middle of a song
        eal.save_asset(f"{DEST}/{n}", only_if_is_dirty=False)
        unreal.log(f"[music] {n}: {a.get_editor_property('duration'):.0f} s")
    for p in eal.list_assets(DEST, recursive=False):
        n = p.split(".")[-1]
        if n.startswith("Song_") and n not in names:
            eal.delete_asset(p)
            unreal.log(f"[music] removed {n}")


try:
    import unreal  # noqa: F401
    inside = True
except ImportError:
    inside = False
bring_in() if inside else prepare()
