"""The C++ converter (Source/Core/WavToMci) against the Python reference (tools/mci/wav2mci.py).

Both convert the same input; the results must have identical metadata, heads and
compressed audio. Only the zlib stream holding the metadata may differ (and so the MD5),
should JUCE's bundled zlib ever compress differently from Python's.

Needs eMIMICmkr_mci_tests (cmake --build build --target eMIMICmkr_mci_tests); set
EMIMICMKR_MCI_TESTS to its path when the build folder is not ./build. The stand-in kit test
also needs eMIMICmkr_tests (EMIMICMKR_TESTS). The real SDSE zips are slow in Python: they
run with MCI_REAL=1, read from MCI_SAMPLES (default /mnt/project-files).
"""
import glob
import math
import os
import random
import struct
import subprocess
import sys
import wave
import zipfile
import zlib
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "mci"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import mci  # noqa: E402
import wav2mci  # noqa: E402
from test_wav2mci import HAT_FOLDERS, render  # noqa: E402


def _find(env, target):
    return os.environ.get(env) or next(iter(glob.glob(
        str(ROOT / "build" / f"{target}_artefacts" / "*" / f"{target}*"))), "")


EXE = _find("EMIMICMKR_MCI_TESTS", "eMIMICmkr_mci_tests")
KIT_EXE = _find("EMIMICMKR_TESTS", "eMIMICmkr_tests")
pytestmark = pytest.mark.skipif(not os.path.isfile(EXE), reason="eMIMICmkr_mci_tests is not built")

REAL_DIR = Path(os.environ.get("MCI_SAMPLES") or "/mnt/project-files")
REAL_ZIPS = sorted(REAL_DIR.glob("*.zip")) if os.environ.get("MCI_REAL") else []


# ---------------------------------------------------------------------------
# Running both converters and comparing

def sources(src):
    """One input or a list of them, as command-line arguments."""
    return [str(s) for s in src] if isinstance(src, (list, tuple)) else [str(src)]


def run_cpp(src, out, *flags):
    run = subprocess.run([EXE, "--convert", *sources(src), "--out", str(out), *flags],
                         capture_output=True, text=True)
    return run.returncode, run.stdout + run.stderr


def zlib_end(raw: bytes) -> int:
    z = zlib.decompressobj()
    z.decompress(raw[22:-23])
    return len(raw) - 23 - len(z.unused_data)


def compare_files(py_path, cpp_path):
    """Asserts the two files hold the same instrument; returns True when they are byte-identical."""
    a, b = mci.read_mci(str(py_path)), mci.read_mci(str(cpp_path))
    assert sorted(a.meta) == sorted(b.meta), f"{cpp_path.name}: different keys"
    for k in a.meta:
        assert a.meta[k] == b.meta[k], f"{cpp_path.name}: {k} differs"
    assert a.image == b.image
    assert a.heads == b.heads, f"{cpp_path.name}: RAM heads differ"
    if a.data != b.data:
        for i in range(a.get("INST0pool0psz")):
            assert mci.sample(a, i) == mci.sample(b, i), f"{cpp_path.name}: sample {i} differs"
        pytest.fail(f"{cpp_path.name}: same audio, different block layout")

    ra, rb = py_path.read_bytes(), cpp_path.read_bytes()
    assert ra[:22] == rb[:22], "header differs"
    assert ra[zlib_end(ra):-23] == rb[zlib_end(rb):-23]
    return ra == rb


def convert_both(tmp_path, src, *flags, expect=None):
    py_out, cpp_out = tmp_path / "py", tmp_path / "cpp"
    assert wav2mci.main([*sources(src), "--out", str(py_out), *flags]) == 0
    code, log = run_cpp(src, cpp_out, *flags)
    assert code == 0, log
    py_files = sorted(p.name for p in py_out.glob("*.mci"))
    assert py_files == sorted(p.name for p in cpp_out.glob("*.mci")), log
    assert py_files, "nothing converted"
    if expect is not None:
        assert py_files == sorted(expect)
    identical = [compare_files(py_out / n, cpp_out / n) for n in py_files]
    # JUCE bundles zlib 1.3.1; so far it compresses byte for byte like Python's zlib.
    assert all(identical), "metadata matches but the zlib stream differs"
    return py_out, cpp_out, log


# ---------------------------------------------------------------------------
# Synthetic inputs

def write_wav(path, frames, width=3, channels=1, rate=44100):
    """frames: a list of per-channel tuples (or ints for mono), already on the target scale."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(width)
        w.setframerate(rate)
        data = bytearray()
        for f in frames:
            for v in (f if channels > 1 else (f,)):
                data += int(v).to_bytes(width, "little", signed=True)
        w.writeframes(bytes(data))


def noisy_hit(velocity, n, width, channels, seed):
    """A decaying noise burst, louder with velocity, different on each channel."""
    rnd = random.Random(seed)
    top = 2 ** (8 * width - 1) - 1
    amp = velocity / 127 * 0.9
    out = []
    for i in range(n):
        env = amp * math.exp(-i / (n / 5))
        vals = [max(-top - 1, min(top, round(top * env * (rnd.random() * 2 - 1)))) for _ in range(channels)]
        out.append(tuple(vals) if channels > 1 else vals[0])
    return out


def mixed_kit(root):
    """Kick, snare, tom and a crash with a recorded choke, in several WAV formats, with
    repeated velocities (round robins), long hits, and files the scan must skip."""
    kit = root / "Mixed Kit"
    zones = [  # (piece, zone label, velocities, width, channels, length)
        ("22 Kick_K1", "KICK1", [127, 127, 100, 100, 64, 30, 30, 5], 2, 1, 3000),
        ("14 Snare_S1", "SNARE1 CENTER", [127, 110, 90, 90, 90, 60, 20], 3, 2, 50000),
        ("14 Snare_S1", "SNARE1 RIMSHOT", [127, 64, 1], 4, 1, 2000),
        ("14 Snare_S1", "SNARE1 XSTICK", [100, 50], 3, 1, 1500),
        ("12 Tom_T1", "TOM1 CENTER", [127, 64], 4, 2, 70000),
        ("12 Tom_T1", "TOM1 RIM", [120], 3, 1, 1200),
        ("12 Tom_T1", "TOM1 SIDESTICK", [90], 3, 1, 1200),       # toms have no sidestick
        ("16 Crash_C1", "CRASH1 EDGE", list(range(127, 0, -9)), 3, 2, 60000),
        ("16 Crash_C1", "CRASH1 CHOKE", [80, 127, 127], 2, 1, 9000),
    ]
    seed = 0
    for piece, label, vels, width, ch, n in zones:
        for i, v in enumerate(vels, 1):
            seed += 1
            write_wav(kit / f"{piece} - {label}" / f"{piece} - {label} - {i:03d}v{v}.wav",
                      noisy_hit(v, n, width, ch, seed), width, ch)
    (kit / "notes.txt").write_text("not audio")
    write_wav(kit / "loose" / "untitled.wav", [0, 1, 2])
    write_wav(kit / "loose" / "Thing - GONG1 - 001v127.wav", [0, 1, 2])
    return kit


def hat_folders(root, folders, velocities, piece="14 Test Hat_HH1"):
    for i, folder in enumerate(folders):
        d = root / "Hat" / f"{piece} - HATS {folder}"
        for k, v in enumerate(velocities, 1):
            write_wav(d / f"{piece} - HATS {folder} - {k:03d}v{v}.wav",
                      noisy_hit(v, 3000 + 100 * i, 3, 1, 1000 * i + k))
    return root / "Hat"


# ---------------------------------------------------------------------------
# Tests

def test_cpp_self_checks():
    run = subprocess.run([EXE], capture_output=True, text=True)
    assert run.returncode == 0 and run.stdout.strip().endswith("OK"), run.stdout


def test_two_zone_crash_with_made_choke(tmp_path):
    render(tmp_path / "in", ["BOW", "EDGE"], range(127, 0, -3))
    convert_both(tmp_path, tmp_path / "in" / "14 Test Crash", expect=["14 Test Crash.mci"])


@pytest.mark.parametrize("flags", [[], ["--no-choke"]])
def test_three_zone_ride(tmp_path, flags):
    render(tmp_path / "in", ["BOW", "EDGE", "BELL"], [20, 60, 100, 127, 127])
    convert_both(tmp_path, tmp_path / "in" / "14 Test Crash", *flags)


def write_float_wav(path, samples, extensible=False, channels=1):
    """32-bit float, as the recorder writes it (values may pass full scale); samples interleaved."""
    path.parent.mkdir(parents=True, exist_ok=True)
    data = struct.pack(f"<{len(samples)}f", *samples)
    c = channels
    if extensible:
        guid = struct.pack("<H", 3) + bytes([0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71])
        fmt = struct.pack("<HHIIHHHHI", 0xFFFE, c, 44100, 44100 * 4 * c, 4 * c, 32, 22, 32, 4) + guid
    else:
        fmt = struct.pack("<HHIIHH", 3, c, 44100, 44100 * 4 * c, 4 * c, 32)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", len(data)) + data
    path.write_bytes(b"RIFF" + struct.pack("<I", len(body)) + body)


def test_float_recordings_past_full_scale(tmp_path):
    rnd = random.Random(7)
    piece = tmp_path / "in" / "Hot Kit" / "16 Hot Crash_C1"
    for z, zone in enumerate(["CRASH1 EDGE", "CRASH1 BOW"]):
        for i, v in enumerate([127, 90, 40], 1):
            hit = [v / 127 * 1.6 * math.exp(-k / 3000) * (rnd.random() * 2 - 1) for k in range(12000)]
            write_float_wav(piece.parent / f"16 Hot Crash_C1 - {zone}" / f"16 Hot Crash_C1 - {zone} - {i:03d}v{v}.wav",
                            hit, extensible=bool(z))
    py_out, _, _ = convert_both(tmp_path, piece.parent)
    f = mci.read_mci(str(py_out / "16 Hot Crash.mci"))
    loudest = max(abs(v) for i in range(f.get("INST0pool0psz")) for v in mci.sample(f, i))
    assert loudest == mci.TARGET_PEAK       # turned down to -1 dBFS, not clipped
    assert f.get("INST0pool0nchn")[0] == 2


def test_cell_limits_thin_out_big_zones(tmp_path):
    render(tmp_path / "in", ["BOW", "EDGE"], list(range(127, 0, -1)) + list(range(127, 50, -1)))
    py_out, _, _ = convert_both(tmp_path / "editor", tmp_path / "in" / "14 Test Crash")
    f = mci.read_mci(str(py_out / "14 Test Crash.mci"))
    assert f.get("INST0pool0psz") == 200     # the most the Instrument Editor allows
    py_out, _, _ = convert_both(tmp_path / "stock", tmp_path / "in" / "14 Test Crash", "--stock-limits")
    f = mci.read_mci(str(py_out / "14 Test Crash.mci"))
    assert f.get("INST0pool0psz") == 64      # as many as Pearl's crashes


def test_mixed_formats_kit_folder(tmp_path):
    kit = mixed_kit(tmp_path / "in")
    _, _, log = convert_both(tmp_path, kit, expect=["22 Kick.mci", "14 Snare.mci", "12 Tom.mci", "16 Crash.mci"])
    assert "untitled.wav" in log and "GONG1" in log     # reported as skipped


def test_mixed_formats_kit_zip_with_name(tmp_path):
    kit = mixed_kit(tmp_path / "in")
    z = tmp_path / "Mixed Kit.zip"
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED) as zf:
        for p in sorted(kit.rglob("*")):
            zf.write(p, str(p.relative_to(kit.parent)))
    convert_both(tmp_path, z)
    # one piece in a zip: its top folder names the instrument, or --name does
    single = tmp_path / "Crash Only.zip"
    with zipfile.ZipFile(single, "w") as zf:
        for p in sorted((kit / "16 Crash_C1 - CRASH1 EDGE").iterdir()):
            zf.write(p, f"16 Crash Only/{p.name}")
    convert_both(tmp_path / "a", single, expect=["16 Crash Only.mci"])
    convert_both(tmp_path / "b", single, "--name", "My Crash", expect=["My Crash.mci"])


@pytest.mark.parametrize("flags", [[], ["--hat-as-ride"], ["--cells-percent", "50"], ["--stock-limits"]])
def test_hi_hat_folders(tmp_path, flags):
    folders = (["BOW CLOSED", "BOW OPEN1", "BOW OPEN2", "BOW OPEN3", "BOW OPEN4"]
               + ["EDGE CLOSED", "EDGE OPEN1", "EDGE OPEN2", "EDGE OPEN3", "EDGE OPEN4"]
               + ["PEDAL CLOSED"])
    src = hat_folders(tmp_path / "in", folders, list(range(127, 0, -3)))   # 43 hits: more than 32
    expect = ["14 Test Hat.mci"] + (["14 Test Hat 3-zone.mci"] if "--hat-as-ride" in flags else [])
    py_out, _, _ = convert_both(tmp_path, src, *flags, expect=expect)
    f = mci.read_mci(str(py_out / "14 Test Hat.mci"))
    assert f.get("INST0instyp") == "Hat" and f.get("INST0numart") == 17


@pytest.mark.parametrize("flags", [[], ["--hat-as-ride"]])
def test_sdse_hi_hat_with_bell_tight_and_foot_splash(tmp_path, flags):
    render(tmp_path / "in", HAT_FOLDERS, [30, 90, 127], piece="14 Z K Cust Session_XY1", family="HATS")
    convert_both(tmp_path, tmp_path / "in" / "14 Test Crash", *flags)


def ride_folders(root, velocities=range(127, 0, -2)):
    """A ride laid out as BatchRecorder writes it: one plain folder per zone."""
    ride = root / "My Kit Ride"
    for z, zone in enumerate(["BOW", "BELL", "EDGE"]):
        for i, v in enumerate(velocities, 1):
            write_wav(ride / zone / f"My Kit Ride - RIDE1 {zone} - {i:03d}v{v}.wav",
                      noisy_hit(v, 2000 + 50 * z, 3, 1, 100 * z + i))
    return ride


def test_several_zone_folders_convert_like_their_parent(tmp_path):
    ride = ride_folders(tmp_path / "in")
    whole, _, _ = convert_both(tmp_path / "whole", ride, expect=["My Kit Ride.mci"])
    zones = [ride / "EDGE", ride / "BOW", ride / "BELL"]
    picked, _, log = convert_both(tmp_path / "picked", zones, expect=["My Kit Ride.mci"])
    assert (whole / "My Kit Ride.mci").read_bytes() == (picked / "My Kit Ride.mci").read_bytes()
    f = mci.read_mci(str(picked / "My Kit Ride.mci"))
    assert f.get("INST0instyp") == "Ride" and f.get("INST0artic0numlay") == 16   # all 64 bow hits fit the Editor limit

    # a folder given inside another one adds nothing; a zip among several inputs is skipped
    z = tmp_path / "bell.zip"
    with zipfile.ZipFile(z, "w") as zf:
        for p in sorted((ride / "BELL").iterdir()):
            zf.write(p, p.name)
    again, _, log = convert_both(tmp_path / "again", [ride, ride / "BELL", z], expect=["My Kit Ride.mci"])
    assert (again / "My Kit Ride.mci").read_bytes() == (whole / "My Kit Ride.mci").read_bytes()
    assert "bell.zip: a .zip is converted on its own" in log


def test_several_inputs_default_to_the_folder_holding_them(tmp_path):
    ride = ride_folders(tmp_path / "in", [127, 64, 1])
    zones = [ride / "BOW", ride / "EDGE"]
    assert wav2mci.main([str(z) for z in zones]) == 0
    assert (ride / "My Kit Ride.mci").is_file()
    (ride / "My Kit Ride.mci").unlink()
    run = subprocess.run([EXE, "--convert", *map(str, zones)], capture_output=True, text=True)
    assert run.returncode == 0 and (ride / "My Kit Ride.mci").is_file(), run.stdout


def test_a_zone_folder_converts_on_its_own(tmp_path):
    ride = ride_folders(tmp_path / "in", [127, 90, 64, 30, 1])
    _, cpp_out, _ = convert_both(tmp_path, ride / "BELL", expect=["My Kit Ride.mci"])
    f = mci.read_mci(str(cpp_out / "My Kit Ride.mci"))
    assert f.get("INST0instyp") == "Cymbal"     # a bell alone: no edge or bow to make a ride of


def test_kit_pieces_selected_together(tmp_path):
    kit = mixed_kit(tmp_path / "in")
    pieces = [kit / "22 Kick_K1 - KICK1", kit / "14 Snare_S1 - SNARE1 CENTER", kit / "14 Snare_S1 - SNARE1 RIMSHOT"]
    convert_both(tmp_path, pieces, expect=["22 Kick.mci", "14 Snare.mci"])


def test_rejects_other_sample_rates(tmp_path):
    d = tmp_path / "in" / "K" / "22 Kick_K1 - KICK1"
    write_wav(d / "22 Kick_K1 - KICK1 - 001v127.wav", [0, 1000, -1000] * 100, rate=48000)
    code, log = run_cpp(tmp_path / "in" / "K", tmp_path / "out")
    assert code != 0 and "48000 Hz" in log
    assert not list((tmp_path / "out").glob("*.mci"))


@pytest.mark.skipif(not os.path.isfile(KIT_EXE), reason="eMIMICmkr_tests is not built")
def test_recorded_stand_in_kit(tmp_path):
    run = subprocess.run([KIT_EXE, str(tmp_path / "rec")], capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    # The recorder's mimic.txt names the pieces for the app; the Python reference doesn't read it.
    for info in (tmp_path / "rec" / "Test Kit").rglob("mimic.*"):
        info.unlink()
    _, cpp_out, _ = convert_both(tmp_path, tmp_path / "rec" / "Test Kit")
    assert len(list(cpp_out.glob("*.mci"))) == 10


@pytest.mark.skipif(not REAL_ZIPS, reason="set MCI_REAL=1 (and MCI_SAMPLES) to convert the real SDSE zips")
@pytest.mark.parametrize("path", REAL_ZIPS, ids=lambda p: p.name)
def test_real_sdse_zip(tmp_path, path):
    convert_both(tmp_path, path)


SAMPLE_MCI = sorted(Path(os.environ["MCI_SAMPLES"]).glob("*.mci")) if os.environ.get("MCI_SAMPLES") else []


@pytest.mark.skipif(not SAMPLE_MCI, reason="set MCI_SAMPLES to a folder of .mci files")
@pytest.mark.parametrize("path", SAMPLE_MCI, ids=lambda p: p.name)
def test_cpp_reader_and_writer_round_trip_editor_files(tmp_path, path):
    out = tmp_path / "again.mci"
    run = subprocess.run([EXE, "--rewrite", str(path), str(out)], capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
    assert out.read_bytes() == path.read_bytes()


@pytest.mark.parametrize("flags", [[], ["--full-length"]])
def test_long_tails_are_cut_to_suit_the_piece(tmp_path, flags):
    for i, v in enumerate([40, 90, 127], 1):    # 3 s kick hits: past the kick's 2.5 s
        write_wav(tmp_path / "in" / "Long Kick" / f"Long Kick - KICK - {i:03d}v{v}.wav",
                  noisy_hit(v, 132300, 3, 1, i))
    py_out, _, _ = convert_both(tmp_path, tmp_path / "in" / "Long Kick", *flags, expect=["Long Kick.mci"])
    f = mci.read_mci(str(py_out / "Long Kick.mci"))
    frames = [mci.sample(f, i) for i in range(f.get("INST0pool0psz"))]
    assert {len(x) for x in frames} == ({132300} if flags else {110250})
    if not flags:
        assert all(x[-1] == 0 for x in frames)


def test_long_cymbal_tails_fade_over_their_second_half(tmp_path):
    for i, v in enumerate([40, 90, 127], 1):    # 18 s crash hits: past the cymbal's 16 s
        write_wav(tmp_path / "in" / "Long Crash" / "EDGE" / f"Long Crash - CRASH1 EDGE - {i:03d}v{v}.wav",
                  noisy_hit(v, 793800, 3, 1, i))
    py_out, _, _ = convert_both(tmp_path, tmp_path / "in" / "Long Crash", expect=["Long Crash.mci"])
    f = mci.read_mci(str(py_out / "Long Crash.mci"))
    x = mci.channels(f, 0)[0]
    assert len(x) == 705600 and x[-1] == 0
    level = lambda part: sum(abs(v) for v in part) / len(part)
    natural = lambda part, at: level(part) / math.exp(-at / (793800 / 5))   # the hit's own decay taken out
    before = natural(x[308700:352800], 330750)     # the second before the fade, which starts at 8 s
    assert 0.8 * before < natural(x[352800:396900], 374850) < before   # the fade starts gently
    assert natural(x[-44100:], 683550) < 0.02 * before                # and ends near silence


def test_stock_limits_and_cells_percent_use_fewer_cells(tmp_path):
    ride = ride_folders(tmp_path / "in", velocities=range(127, 0, -1))   # 127 hits per zone
    full, _, _ = convert_both(tmp_path / "full", ride)
    half, _, _ = convert_both(tmp_path / "half", ride, "--cells-percent", "50")
    stock, _, _ = convert_both(tmp_path / "stock", ride, "--stock-limits")
    cells = lambda out: mci.read_mci(str(out / "My Kit Ride.mci")).get("INST0pool0psz")
    assert (cells(full), cells(half), cells(stock)) == (300, 150, 112)


def test_snare_edge_and_off_center(tmp_path):
    for zone, seed in [("CENTER", 1), ("OFF CENTER", 2), ("EDGE", 3), ("RIMSHOT", 4)]:
        for i, v in enumerate([127, 64, 20], 1):
            write_wav(tmp_path / "in" / "14 Snare" / zone / f"14 Snare - SNARE1 {zone} - {i:03d}v{v}.wav",
                      noisy_hit(v, 4000, 3, 1, seed * 10 + i))
    py_out, _, log = convert_both(tmp_path, tmp_path / "in" / "14 Snare", expect=["14 Snare.mci"])
    f = mci.read_mci(str(py_out / "14 Snare.mci"))
    assert [f.get(f"INST0zoneType{z}") for z in range(f.get("INST0zonecnt"))][:2] == [1, 6]
    assert "offcenter recordings have no snare zone on the Mimic, left out" in log


def test_open_hi_hats_ring_longer_than_closed_ones(tmp_path):
    for folder in ["BOW CLOSED", "BOW OPEN4", "PEDAL CLOSED"]:   # 10 s hits
        d = tmp_path / "in" / "Hat" / f"14 Hat - HATS {folder}"
        for k, v in enumerate([127, 60], 1):
            write_wav(d / f"14 Hat - HATS {folder} - {k:03d}v{v}.wav", noisy_hit(v, 441000, 3, 1, k))
    py_out, _, _ = convert_both(tmp_path, tmp_path / "in" / "Hat", expect=["14 Hat.mci"])
    f = mci.read_mci(str(py_out / "14 Hat.mci"))
    lengths = {f.get(f"INST0artic{a}artn"): f.get("INST0pool0fcnt")[f.get(f"INST0artic{a}veloLay0smpidx")[0]]
               for a in range(f.get("INST0numart")) if f.get(f"INST0artic{a}numlay")}
    assert lengths["Hi-Hat Tip Open"] == 352800 and lengths["Hi-Hat Tip Closed"] == 132300
    assert lengths["Hi-Hat Pedal"] == 132300


def test_tamtams_ring_like_cymbals_and_timp_toms_like_toms(tmp_path):
    # Percussion is cut at 3 s, but a tam-tam rings 20-30 s and SD3 files its timp-tom
    # ("LeftFloor") under percussion (Area 33 Origin, 2026-10-16).
    for piece in ["Kit Tamtam", "Kit LeftFloor", "Kit Cowbell"]:
        code = piece.split()[1].upper()
        d = tmp_path / "in" / piece / f"PERC {code} MAIN"
        for k, v in enumerate([127, 60], 1):
            write_wav(d / f"{piece} - PERC {code} MAIN - {k:03d}v{v}.wav", noisy_hit(v, 20 * 44100, 3, 1, k))
    lengths = {}
    for piece in ["Kit Tamtam", "Kit LeftFloor", "Kit Cowbell"]:
        out = tmp_path / "out" / piece
        code, log = run_cpp(tmp_path / "in" / piece, out)
        assert code == 0, log
        f = mci.read_mci(str(out / f"{piece}.mci"))
        lengths[piece] = max(f.get("INST0pool0fcnt"))
    assert lengths == {"Kit Tamtam": 16 * 44100, "Kit LeftFloor": 5 * 44100, "Kit Cowbell": 3 * 44100}


def mic_kit(root, length=4000, gains=(1.4, 0.6, 0.5, 0.3, 0.35)):
    """A kit recorded with separate mics: five-channel float WAVs (close, OH L/R, room L/R)."""
    kit = root / "Mic Kit"
    zones = [  # (piece, zone label, velocities)
        ("22 Kick_K1", "KICK1", [127, 90, 40]),
        ("14 Snare_S1", "SNARE1 CENTER", [127, 100, 60, 20]),
        ("14 Snare_S1", "SNARE1 RIMSHOT", [127, 50]),
        ("12 Tom_T1", "TOM1 CENTER", [127, 64]),
        ("16 Crash_C1", "CRASH1 EDGE", [127, 96, 64, 32]),
        ("16 Crash_C1", "CRASH1 BOW", [120, 60]),
        ("20 Ride_R1", "RIDE1 BOW", [127, 80, 30]),
        ("20 Ride_R1", "RIDE1 BELL", [127, 70]),
        ("20 Ride_R1", "RIDE1 EDGE", [127, 60]),
    ]
    seed = 0
    for piece, label, vels in zones:
        for i, v in enumerate(vels, 1):
            seed += 1
            rnd = random.Random(seed)
            frames = []
            for k in range(length):
                env = v / 127 * math.exp(-k / (length / 4))
                # past full scale on the loudest hits, as float recordings can be
                frames.extend(env * g * (rnd.random() * 2 - 1) for g in gains)
            write_float_wav(kit / f"{piece} - {label}" / f"{piece} - {label} - {i:03d}v{v}.wav", frames, channels=5)
    return kit


def test_separate_mics_kit(tmp_path):
    kit = mic_kit(tmp_path)
    py_out, _, log = convert_both(tmp_path, kit)
    assert "separate mics" in log
    layouts = {"22 Kick": ("Kick", [("Kick", 2, 0, 0), ("Room", 6, 1, 1)]),
               "14 Snare": ("Snare", [("Snare", 0, 0, 0), ("Room", 6, 1, 1)]),
               "12 Tom": ("Tom", [("Tom", 0, 0, 0), ("Room", 6, 1, 1)]),
               "16 Crash": ("Cymbal", [("OH", 5, 1, 1), ("Room", 6, 1, 1)]),
               "20 Ride": ("Ride", [("Ride", 0, 0, 0), ("OH", 5, 1, 1), ("Room", 6, 1, 1)])}
    for name, (kind, mics) in layouts.items():
        f = mci.read_mci(str(py_out / f"{name}.mci"))
        assert f.get("INST0instyp") == kind
        assert f.get("INST0micnt") == len(mics)
        got = [(f.get(f"INST0micinf{i}micn"), f.get(f"INST0micinf{i}micpos"), f.get(f"INST0micinf{i}mict"),
                f.get(f"INST0micinf{i}isst")) for i in range(len(mics))]
        assert got == mics, name
        nchn = sum(2 if m[3] else 1 for m in mics)
        assert set(f.get("INST0pool0nchn")) == {nchn}
        assert all(n % nchn == 0 for n in f.get("INST0pool0fcnt"))
        peak = max(abs(v) for i in range(f.get("INST0pool0psz")) for v in mci.sample(f, i))
        assert peak <= mci.FULL_SCALE
    # The crash's choke ring was made from all five channels and stored as OH + room.
    crash = mci.read_mci(str(py_out / "16 Crash.mci"))
    assert crash.get("INST0artic2numlay") == 1


def test_separate_mics_mixed(tmp_path):
    kit = mic_kit(tmp_path, length=2000)
    py_out, _, log = convert_both(tmp_path, kit, "--mix-mics")
    assert "separate mics" not in log
    f = mci.read_mci(str(py_out / "14 Snare.mci"))
    assert f.get("INST0micnt") == 1 and set(f.get("INST0pool0nchn")) == {1}


def test_separate_mics_with_silent_overheads_and_room(tmp_path):
    """The plugin sent nothing to the outputs picked for the overheads and room (its whole mix
    came through the close mics' output): built as one mix, not as a lone close channel that
    the Mimic plays on one side."""
    kit = mic_kit(tmp_path, length=2000, gains=(1.0, 0, 0, 0, 0))
    py_out, _, log = convert_both(tmp_path, kit)
    assert "separate mics" not in log
    assert "the overheads and room recorded nothing, built as one mix" in log
    for name in ["22 Kick", "14 Snare", "16 Crash", "20 Ride"]:
        f = mci.read_mci(str(py_out / f"{name}.mci"))
        assert f.get("INST0micnt") == 1, name
        assert set(f.get("INST0pool0nchn")) == ({2} if name in ("16 Crash", "20 Ride") else {1}), name
        assert max(abs(v) for v in mci.sample(f, 0)) > 0, name


def test_separate_mics_with_room_only(tmp_path):
    """Overheads silent but the room recorded: still separate mics."""
    kit = mic_kit(tmp_path, length=1000, gains=(1.0, 0, 0, 0.3, 0.35))
    _, _, log = convert_both(tmp_path, kit)
    assert "separate mics" in log
    assert "recorded nothing" not in log


def test_separate_mics_must_not_mix_with_plain_hits(tmp_path):
    kit = mic_kit(tmp_path, length=1000)
    d = kit / "22 Kick_K1 - KICK1"
    write_wav(d / "22 Kick_K1 - KICK1 - 004v20.wav", noisy_hit(20, 1000, 3, 1, 9))
    with pytest.raises(ValueError, match="recorder's 5 mics"):
        wav2mci.main([str(kit / "22 Kick_K1 - KICK1"), "--out", str(tmp_path / "py")])
    code, log = run_cpp(kit, tmp_path / "cpp")
    assert not (tmp_path / "cpp" / "22 Kick.mci").exists(), log
    assert (tmp_path / "cpp" / "14 Snare.mci").exists(), log      # the other pieces still convert
    assert "recorder's 5 mics" in log


def test_bell_tip_and_shank_make_one_bell(tmp_path):
    """A ride's BELL TIP (soft) and BELL (shank, hard) hits become one bell: tip below velocity 65."""
    rnd = random.Random(11)
    piece = tmp_path / "in" / "Bell Kit"
    zones = [("RIDE1 BOW", [127, 64, 20], 0.8), ("RIDE1 BELL TIP", [127, 96, 64, 32, 1], 0.3),
             ("RIDE1 BELL", [127, 96, 64, 32, 1], 0.9)]
    for zone, vels, gain in zones:
        for i, v in enumerate(vels, 1):
            hit = [gain * v / 127 * math.exp(-k / 2500) * (rnd.random() * 2 - 1) for k in range(8000)]
            write_float_wav(piece / f"20 Ride_R1 - {zone}" / f"20 Ride_R1 - {zone} - {i:03d}v{v}.wav", hit)
    py_out, _, _ = convert_both(tmp_path, piece)
    f = mci.read_mci(str(py_out / "20 Ride.mci"))
    arts = {f.get(f"INST0artic{a}artn"): a for a in range(f.get("INST0numart"))}
    bell = next(a for name, a in arts.items() if "Bell" in name)
    P = f"INST0artic{bell}"
    minvel = [f.get(f"{P}veloLay{l}minvel") for l in range(f.get(f"{P}numlay"))]
    assert minvel[0] == 0 and 65 in minvel          # the shank takes over at 65
    assert all(a < b for a, b in zip(minvel, minvel[1:]))
    # Every one of the 10 bell hits is in the bell; none went to the bow.
    total = sum(f.get(f"{P}veloLay{l}nums") for l in range(f.get(f"{P}numlay")))
    assert total == 10
