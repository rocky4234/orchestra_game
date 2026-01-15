import struct
from pathlib import Path

PPQN = 480
TEMPO_US = 500_000  # 120 BPM


def vlq(n: int) -> bytes:
    out = []
    out.append(n & 0x7F)
    n >>= 7
    while n:
        out.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(out))


def meta(delta, meta_type, data: bytes) -> bytes:
    return vlq(delta) + bytes([0xFF, meta_type]) + vlq(len(data)) + data


def track_end(delta=0) -> bytes:
    return vlq(delta) + b"\xFF\x2F\x00"


def program_change(delta, channel, program) -> bytes:
    return vlq(delta) + bytes([0xC0 | channel, program & 0x7F])


def note_on(delta, channel, note, vel) -> bytes:
    return vlq(delta) + bytes([0x90 | channel, note & 0x7F, vel & 0x7F])


def note_off(delta, channel, note, vel) -> bytes:
    return vlq(delta) + bytes([0x80 | channel, note & 0x7F, vel & 0x7F])


def make_track(events: bytes) -> bytes:
    return b"MTrk" + struct.pack(">I", len(events)) + events


def build_demo_midi(path: Path):
    tracks = []

    # Track 0: tempo + time signature
    t0 = b""
    t0 += meta(0, 0x58, bytes([4, 2, 24, 8]))  # 4/4
    t0 += meta(0, 0x51, struct.pack(">I", TEMPO_US)[1:])  # tempo
    t0 += track_end(0)
    tracks.append(make_track(t0))

    # Vivaldi "Spring" (Opening) — simplified 4 bars
    # 120 BPM, 4/4, quarter-note grid
    instruments = [
        ("Violin1", 0, 40),  # Violin
        ("Violin2", 1, 40),  # Violin
        ("Viola", 2, 41),    # Viola
        ("Cello", 3, 42),    # Cello
    ]

    violin1_notes = [
        78, 81, 81, 81, 79, 78, 76, 76,
        74, 81, 81, 81, 79, 78, 76, 76,
    ]
    violin2_notes = [
        74, 78, 78, 78, 76, 74, 73, 73,
        69, 78, 78, 78, 76, 74, 73, 73,
    ]
    viola_notes = [
        62, 69, 62, 69, 62, 69, 62, 69,
        62, 69, 62, 69, 62, 69, 62, 69,
    ]
    cello_notes = [
        50, 50, 50, 50, 45, 45, 45, 45,
        50, 50, 50, 50, 45, 45, 45, 45,
    ]

    patterns = [violin1_notes, violin2_notes, viola_notes, cello_notes]

    for (name, ch, program), notes in zip(instruments, patterns):
        ev = b""
        ev += meta(0, 0x03, name.encode("ascii"))
        ev += meta(0, 0x04, name.encode("ascii"))
        ev += program_change(0, ch, program)
        for note in notes:
            ev += note_on(0, ch, note, 96)
            ev += note_off(PPQN, ch, note, 64)
        ev += track_end(0)
        tracks.append(make_track(ev))

    header = b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks), PPQN)
    data = header + b"".join(tracks)
    path.write_bytes(data)


if __name__ == "__main__":
    out = Path(__file__).resolve().parents[1] / "assets" / "demo.mid"
    out.parent.mkdir(parents=True, exist_ok=True)
    build_demo_midi(out)
