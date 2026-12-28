"""A small folder of awkward tiles (missing, one colour, drawn, noise) and its .pmap, for pack_test.cpp."""
import pathlib
import random
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools" / "maps"))
import pack

random.seed(3)
root = pathlib.Path(sys.argv[1])
for z, x0, y0, w, h in ((13, 4000, 2700, 2, 2), (14, 8000, 5400, 4, 3), (15, 16000, 10800, 7, 5)):
    for x in range(x0, x0 + w):
        for y in range(y0, y0 + h):
            k = random.random()
            if k < .15:
                continue
            tile = (bytes([random.choice((0, 17, 34))]) if k < .4 else bytes(random.choice((0, 17, 16, 1, 0x55)) for _ in range(32768)) if k < .7
                    else random.randbytes(32768) if k < .8 else bytes(4096 * 3) + random.randbytes(4096) + bytes([0x66]) * 4096 * 4)
            (root / str(z) / str(x)).mkdir(parents=True, exist_ok=True)
            (root / str(z) / str(x) / f"{y}.t4").write_bytes(tile)
(root / "info.txt").write_text("name=Test\nwest=-1.5\nsouth=50\neast=1\nnorth=51\nmade=2026-12-28\n")
pack.pack(*pack.folder(root), sys.argv[2])
