"""The ground's detail textures: fetches their sources and builds assets/textures/ground from them.

    python3 surface_textures.py           # sources cached in ~/.cache/eschaton-textures
    python3 surface_textures.py --out DIR --sources DIR --texturec PATH

Every source is a CC0 photograph from Poly Haven, pinned by its SHA-256. What comes out isn't its colour but
how much each spot differs from the average: a surface keeps the world's own colour (COL_ROAD, COL_GROUND in
paris_city.py) and the texture multiplies it, times two, so 0.5 changes nothing. Each averages 0.5, and
the shader lets it go before its smallest mips, which BC1 puts up to 1.6% off; so roads don't change colour
with distance. shaders/paving.sh lays them; which surface takes which is in src/world/world_loader.cpp, and
their sizes in src/render/world_renderer.cpp (k_paving).

Needs ffmpeg on the PATH, numpy, and bimg's texturec, which the game's own build makes."""
import argparse
import glob
import hashlib
import os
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
SHA256 = {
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


def detail(colour, ao, metres, flatten, hue, contrast, joints):
    a = colour / colour.mean((0, 1))
    a /= blurred(a, 0.30 / metres * SIZE) ** flatten
    grey = a @ np.array([0.2126, 0.7152, 0.0722])
    a = grey[..., None] + hue * (a - grey[..., None])
    a = 1 + contrast * (a - 1)
    a *= (ao[..., :1] / ao[..., :1].mean()) ** joints
    # Centre it on 0.5; what clips at the ends is a few bright chips, so a few rounds settle it.
    a = 0.5 * a
    for _ in range(8):
        a = np.clip(a * (0.5 / a.mean((0, 1))), 0, 1)
    return a


def write_png(path, a):
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{SIZE}x{SIZE}", "-i", "-",
                    path], input=np.round(a * 255).astype(np.uint8).tobytes(), check=True)


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--out", default=os.path.join(HERE, "../assets/textures/ground"))
    p.add_argument("--sources", default=os.path.expanduser("~/.cache/eschaton-textures"))
    p.add_argument("--texturec", default=None)
    args = p.parse_args()
    # A Release build's if there is one: a Debug texturec takes minutes to a texture.
    found = [args.texturec] if args.texturec else sorted(
        glob.glob(os.path.join(HERE, "../build*/_deps/bgfx_cmake-build/cmake/bimg/texturec")), key=lambda f: "release" not in f)
    if not found:
        raise SystemExit("no texturec: build the game first, or give --texturec")
    os.makedirs(args.out, exist_ok=True)

    def build(name):
        source, *shape = TEXTURES[name]
        a = detail(read(fetch(source, "diff", args.sources)), read(fetch(source, "ao", args.sources)), *shape)
        out = os.path.join(args.out, name + ".dds")
        with tempfile.TemporaryDirectory() as tmp:
            write_png(os.path.join(tmp, "in.png"), a)
            # BC1: half BC7's memory, and texturec takes minutes over that.
            subprocess.run([found[0], "-f", os.path.join(tmp, "in.png"), "-o", out, "-t", "BC1", "-m", "--linear"],
                           check=True, stdout=subprocess.DEVNULL)
        return (f"{name:9} mean {a.mean((0, 1)).round(4)}  spread {a.std((0, 1)).round(3)}  {os.path.getsize(out) / 1e6:.2f} MB")

    with ThreadPoolExecutor(len(TEXTURES)) as pool:
        for line in pool.map(build, TEXTURES):
            print(line)


if __name__ == "__main__":
    main()
