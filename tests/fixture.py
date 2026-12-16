"""Deterministic, reorderable /proc samples shared by both benchmarks."""
import sys
from pathlib import Path


def sample(i, tick):
    src = f"192.168.1.{i % 200 + 1}"
    dst = f"203.0.113.{i % 240 + 1}"
    sport = 10000 + i
    up = 100000 + i + tick * (i % 17) * 120
    down = 500000 + i + tick * (i % 31) * 1024
    tcp = i % 3 != 0
    proto = "tcp      6 43200 ESTABLISHED" if tcp else "udp      17 29"
    port = 443 if tcp else 53
    return (f"ipv4     2 {proto} src={src} dst={dst} sport={sport} dport={port} "
            f"packets=100 bytes={up} src={dst} dst=198.51.100.2 sport={port} "
            f"dport={sport} packets=200 bytes={down} [ASSURED] mark=0 use=2\n")


def generate(folder, size):
    folder.mkdir(parents=True, exist_ok=True)
    for tick in (0, 1):
        order = range(size) if not tick else reversed(range(size))
        (folder / f"flows{tick}").write_text(
            "".join(sample(i, tick) for i in order), encoding="ascii", newline="\n")
    (folder / "leases").write_text("".join(
        f"0 00:11:22:33:44:{i:02x} 192.168.1.{i} client-{i} *\n"
        for i in range(1, 201)), encoding="ascii", newline="\n")


if __name__ == "__main__":
    generate(Path(sys.argv[1]), int(sys.argv[2]))
