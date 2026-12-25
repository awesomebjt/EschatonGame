"""The detail textures of the ground and the walls: fetches their sources and builds assets/textures/ground and
assets/textures/walls from them.

    python3 surface_textures.py           # sources cached in ~/.cache/eschaton-textures
    python3 surface_textures.py --out DIR --sources DIR --texturec PATH

Every source is a CC0 photograph from Poly Haven, pinned by its SHA-256. What comes out isn't its colour but
how much each spot differs from the average: a surface keeps the world's own colour (COL_ROAD, COL_GROUND in
paris_city.py) and the texture multiplies it, times two, so 0.5 changes nothing. Each averages 0.5, and
the shader lets it go before its smallest mips, which BC1 puts up to 1.6% off; so roads don't change colour
with distance. shaders/paving.sh lays them; which surface takes which is in src/world/world_loader.cpp, and
their sizes in src/render/world_renderer.cpp (k_paving).

The walls' are one array, walls.dds, a layer to a finish (WALLS), so that fs_building reads whichever a wall wants
through one sampler; shaders/walls.sh lays them. The light on a wall always comes down from the column, so each
one's relief is shaded into it here, from its normal map.

Needs ffmpeg on the PATH, numpy, and bimg's texturec, which the game's own build makes."""
import argparse
import glob
import hashlib
import os
import struct
import subprocess
import tempfile
import urllib.request
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SITE = "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/"
SIZE = 1024

# name: (source, metres across it, how much of its slow variation to flatten (a stain that repeats every
#        two metres gives the repeat away), how much of its hue to keep, contrast, how dark its joints)
TEXTURES = {
    "asphalt":  ("asphalt_04", 4.0, 0.35, 0.3, 1.0, 0.5),
    "hexagons": ("hexagonal_concrete_paving", 1.6, 0.7, 0.4, 1.0, 1.0),
    "slabs":    ("concrete_pavement", 1.8, 0.8, 0.4, 1.0, 1.0),
}
# The same for the walls, and how strongly the light from above picks out its relief. The order is the array's, and the
# metres are in k_wall_tiles (walls.sh) too: layers 0 to 3 are world::FacadeFinish's, 4 is sheet metal.
WALLS = {
    "stone":    ("sandstone_blocks_08", 3.0, 0.7, 0.5, 1.0, 1.0, 1.0),
    "plaster":  ("painted_plaster_wall", 2.0, 0.6, 0.3, 1.0, 0.7, 0.5),
    "concrete": ("concrete_wall_006", 2.0, 0.85, 0.15, 0.8, 0.6, 0.5),
    "brick":    ("brick_wall_006", 3.0, 0.6, 0.8, 0.9, 0.7, 0.5),
    "metal":    ("blue_metal_plate", 2.5, 0.9, 0.0, 0.8, 0.5, 0.5),
}
SHA256 = {
    "blue_metal_plate_ao_1k.jpg":
        "453e4eb26a20b185ada77b9719037fd6e5f3fc81766cf439c785e6a17f594d7b",
    "blue_metal_plate_diff_1k.jpg":
        "a0162bffce47d4a35613a12af22571b28c18412dc5805cbb69eac343554ef750",
    "blue_metal_plate_nor_gl_1k.jpg":
        "970f0273c9e2e3b4fc8338bfd58a28c413b70ac4d1734d9dc8a136724bde56e6",
    "brick_wall_006_ao_1k.jpg":
        "3dbf091dd098cd296651ef2a27c70c5e934e7d7fdc216f8e3646cb867d1ee5b8",
    "brick_wall_006_diff_1k.jpg":
        "4af90c68ddaee080daaa41f3c3d974d47d7549fdf33014d756dd0d6d75622819",
    "brick_wall_006_nor_gl_1k.jpg":
        "de73dbb74d1f686ea79f0d6d150af2aa73b95937cc019b9f37a2db60c4b8e074",
    "concrete_wall_006_ao_1k.jpg":
        "269844153ed757236f03629c9568f5ab816c7d6c502bcb7ccf8fe610d1a70e9e",
    "concrete_wall_006_diff_1k.jpg":
        "fea247dd085cd05d8deb335234c834764d622029da351f8bcc8913935316bacd",
    "concrete_wall_006_nor_gl_1k.jpg":
        "4ff16bb96fc2df3ef71d22007151aff1d8bf7cb10a493d3f8e973213a99dd428",
    "painted_plaster_wall_ao_1k.jpg":
        "4f2080ec7cf0f30b3947c54e707507802acb1b4247afc8cdd35f60d34b54e4a0",
    "painted_plaster_wall_diff_1k.jpg":
        "440310f05af089f2c93353167573403cbc3f805948203237b5d26431eeb9e19c",
    "painted_plaster_wall_nor_gl_1k.jpg":
        "8eb01647d126eb5341e2c325821ad48c8ca11349dbef53447c95422c5d91cc9d",
    "sandstone_blocks_08_ao_1k.jpg":
        "7d6ab7fd45598cca3742687c7acf886f3e496794d9eb53b6a46660ccaefed6d0",
    "sandstone_blocks_08_diff_1k.jpg":
        "0cac65461ba33003b8a27b03c2b87f3393a824a9a98036c4c8de6182a1449369",
    "sandstone_blocks_08_nor_gl_1k.jpg":
        "1203d5300dfc717db67220531fcdad75214d48b98d21114a155b3f01d54ab012",
    "asphalt_04_ao_1k.jpg":
        "ee3c100ee9f8eb60c9e9a48ca6be9c828662978e733ece01a7cb87d53f2fba42",
    "asphalt_04_diff_1k.jpg":
        "837a78bb1e94864c221f847c85480484e953a9ee958772481dd2c501e18def2e",
    "concrete_pavement_ao_1k.jpg":
        "e8f529efda5559c428984880e265ec7e7711aa6de89f27a6b1d5ea2d44e446b8",
    "concrete_pavement_diff_1k.jpg":
        "70d3ff969a7421c7ae057b5d16386d11f5e59c6740db643352e1039413f419c4",
    "hexagonal_concrete_paving_ao_1k.jpg":
        "46fc71ce5fd4591fc8fd2e495f4d6064282951f9cbb7a9564cc63c75f52b393b",
    "hexagonal_concrete_paving_diff_1k.jpg":
        "1d89b35e8effa4485158984a3981d4e7d8997ff06539dee48aa43f00974c247a",
}


def fetch(source, kind, cache):
    name = f"{source}_{kind}_1k.jpg"
    path = os.path.join(cache, name)
    if not os.path.exists(path):
        os.makedirs(cache, exist_ok=True)
        request = urllib.request.Request(SITE + source + "/" + name, headers={"User-Agent": "texture-fetch/1.0"})
        with urllib.request.urlopen(request, timeout=60) as r:
            data = r.read()
        with open(path, "wb") as f:
            f.write(data)
    with open(path, "rb") as f:
        digest = hashlib.sha256(f.read()).hexdigest()
    if digest != SHA256.get(name):
        raise SystemExit(f"{path}: SHA-256 is {digest}, not the one pinned for it")
    return path


def read(path):
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", "rgb24", "-"],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, np.uint8).reshape(SIZE, SIZE, 3).astype(np.float64) / 255


def blurred(a, sigma):
    """A Gaussian blur that wraps, as the texture does."""
    f = np.fft.fftfreq(SIZE)
    g = np.exp(-2 * (np.pi * sigma) ** 2 * (f[:, None] ** 2 + f[None, :] ** 2))
    return np.stack([np.fft.ifft2(np.fft.fft2(a[..., c]) * g).real for c in range(a.shape[2])], -1)


def detail(colour, ao, metres, flatten, hue, contrast, joints, relief=0.0, normal=None):
    a = colour / colour.mean((0, 1))
    a /= blurred(a, 0.30 / metres * SIZE) ** flatten
    grey = a @ np.array([0.2126, 0.7152, 0.0722])
    a = grey[..., None] + hue * (a - grey[..., None])
    a = 1 + contrast * (a - 1)
    a *= (ao[..., :1] / ao[..., :1].mean()) ** joints
    if relief:
        up = 2 * normal[..., 1:2] - 1      # how far each spot faces up the wall, toward the light
        a *= np.clip(1 + relief * (up - up.mean()), 0.2, 2.0)
    # Centre it on 0.5; what clips at the ends is a few bright chips, so a few rounds settle it.
    a = 0.5 * a
    for _ in range(8):
        a = np.clip(a * (0.5 / a.mean((0, 1))), 0, 1)
    return a


def write_png(path, a):
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{SIZE}x{SIZE}", "-i", "-",
                    path], input=np.round(a * 255).astype(np.uint8).tobytes(), check=True)


def bc1(texturec, a, out):
    with tempfile.TemporaryDirectory() as tmp:
        write_png(os.path.join(tmp, "in.png"), a)
        # BC1: half BC7's memory, and texturec takes minutes over that.
        subprocess.run([texturec, "-f", os.path.join(tmp, "in.png"), "-o", out, "-t", "BC1", "-m", "--linear"],
                       check=True, stdout=subprocess.DEVNULL)


def join_array(layers, out):
    """One DDS texture array of several BC1 DDS files of a size."""
    files = [open(f, "rb").read() for f in layers]
    # texturec writes the longer (DX10) header, 148 bytes, whose last number but one is how many layers there are.
    assert files[0][84:88] == b"DX10" and len({len(f) for f in files}) == 1 and len({f[:148] for f in files}) == 1
    header = bytearray(files[0][:148])
    struct.pack_into("<I", header, 140, len(files))
    with open(out, "wb") as f:
        f.write(bytes(header) + b"".join(d[148:] for d in files))


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--out", default=os.path.join(HERE, "../assets/textures"))
    p.add_argument("--sources", default=os.path.expanduser("~/.cache/eschaton-textures"))
    p.add_argument("--texturec", default=None)
    p.add_argument("--only", choices=("ground", "walls"), default=None)
    args = p.parse_args()
    # A Release build's if there is one: a Debug texturec takes minutes to a texture.
    found = [args.texturec] if args.texturec else sorted(
        glob.glob(os.path.join(HERE, "../build*/_deps/bgfx_cmake-build/cmake/bimg/texturec")), key=lambda f: "release" not in f)
    if not found:
        raise SystemExit("no texturec: build the game first, or give --texturec")

    def build(name, table, folder):
        source, *shape = table[name]
        normal = read(fetch(source, "nor_gl", args.sources)) if table is WALLS else None
        a = detail(read(fetch(source, "diff", args.sources)), read(fetch(source, "ao", args.sources)), *shape, normal=normal)
        out = os.path.join(folder, name + ".dds")
        bc1(found[0], a, out)
        return (f"{name:9} mean {a.mean((0, 1)).round(4)}  spread {a.std((0, 1)).round(3)}  {os.path.getsize(out) / 1e6:.2f} MB")

    with ThreadPoolExecutor(4) as pool, tempfile.TemporaryDirectory() as tmp:
        jobs = []
        if args.only != "walls":
            ground = os.path.join(args.out, "ground")
            os.makedirs(ground, exist_ok=True)
            jobs += [pool.submit(build, name, TEXTURES, ground) for name in TEXTURES]
        if args.only != "ground":
            jobs += [pool.submit(build, name, WALLS, tmp) for name in WALLS]
        for job in jobs:
            print(job.result())
        if args.only != "ground":
            os.makedirs(os.path.join(args.out, "walls"), exist_ok=True)
            join_array([os.path.join(tmp, name + ".dds") for name in WALLS], os.path.join(args.out, "walls", "walls.dds"))


if __name__ == "__main__":
    main()
