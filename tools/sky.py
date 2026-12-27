"""What is outside the Heat Works' window (docs/decisions/0034-the-window.md): the Moon, dead ahead, the Milky Way
behind it and the stars, into assets/textures/sky/.

    python3 sky.py           # sources cached in ~/.cache/eschaton-sky
    python3 sky.py --out DIR --sources DIR --texturec PATH

The station keeps to the Earth-Moon L1 point with its axis along the line between them, so its south end faces the
Moon's near side for ever. Which stars are behind the Moon changes as it goes round; here it stands still
at a moment when it is before the middle of the Milky Way, in Sagittarius, gibbous.

Everything is baked in the window's own axes: `out` along the axis to the Moon, `north` toward the ecliptic's north pole
and `east`. render::SkyWindow turns them, since the window turns with the habitat.

  moon.dds      the Moon's disc as seen from there, lit, relief and shadows included; its rim at 1 / MOON_MARGIN
  milkyway.dds  half the sky, equal-area about `out`, square roots of the light (BC1 has few dark steps)
  stars.bin     "ESKY", u32 version, u32 count, f32 sine of the Moon's angular radius; then the stars by their angle
                from `out`: i16 east, i16 north (of 32767), i16 magnitude and i16 B-V (thousandths)

Sources, pinned by SHA-256: NASA's CGI Moon Kit (LRO's camera and altimeter) and Deep Star Maps 2020, both Scientific
Visualization Studio, public domain; the Hipparcos catalogue, ESA 1997, from ESA's Gaia archive.
Needs ffmpeg on the PATH, numpy, and bimg's texturec, which the game's own build makes."""
import argparse
import glob
import hashlib
import os
import struct
import subprocess
import tempfile
import urllib.parse
import urllib.request

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))

L1_KM = 58000.0             # from the Moon's centre
MOON_KM = 1737.4
EARTH_KM = 6371.0
MOON_AWAY_KM = 384400.0
MOON_AT = (268.0, -4.5)     # its ecliptic longitude and latitude: 5 degrees from the galaxy's centre
ELONGATION = 120.0          # how far the Moon is east of the Sun: waxing gibbous
MOON_MARGIN = 1.02          # the texture's half side, in the disc's radii (k_moon_margin in fs_sky.sc)
MOON_SIZE = 1024
SKY_SIZE = 2048
FAINTEST = 8.8              # magnitudes: two more than eyes can see, or the window holds a dozen stars

NASA = "https://assets.science.nasa.gov/content/dam/science/cds/svs/a000000/a004700/a004720/"
SOURCES = {
    "lroc_color_poles_4k.tif": (NASA + "lroc_color_poles_4k.tif", "918649a7f8ed2f1329b2cd95bb0d25483befdcb60ae1a66db681a637cc21344f"),
    "ldem_16_uint.tif": (NASA + "ldem_16_uint.tif", "45a2b32d56e81ed30db07fead8abc842b249b6511219d9ca2c53f81bc2dc5d62"),
    "milkyway_2020_4k.exr": ("https://svs.gsfc.nasa.gov/vis/a000000/a004800/a004851/milkyway_2020_4k.exr", "2eb802d6e68d170b410f766c7fec07f7518619f6b6708fdc81e9302d93e74fdb"),
}
# The catalogue in three parts, by its numbers, which go round the sky: the archive stops at ARCHIVE_ROWS without a word.
ARCHIVE_ROWS = 50000
for k, digest in enumerate(("15573e67bfc93621de5f4a37e60d6d9662255499a78797cf75eaa3312022f369", "d771f4181bdabeb98636429a9f5b1ed83c89ddd5b6dc1b15184ab55764a2b0b3", "d7b5bb13b856551fa036f566bdd14285c2379bc6f772a984a8cdbf555acf8f5c")):
    SOURCES[f"hipparcos_{k}.csv"] = ("https://gea.esac.esa.int/tap-server/tap/sync?" + urllib.parse.urlencode({
        "REQUEST": "doQuery", "LANG": "ADQL", "FORMAT": "csv",
        "QUERY": f"SELECT hip, ra, de, vmag, b_v FROM public.hipparcos WHERE vmag < 9 AND hip >= {k * 42000} "
                 f"AND hip < {(k + 1) * 42000} ORDER BY hip"}), digest)


def fetch(name, cache):
    url, pinned = SOURCES[name]
    path = os.path.join(cache, name)
    if not os.path.exists(path):
        os.makedirs(cache, exist_ok=True)
        request = urllib.request.Request(url, headers={"User-Agent": "sky-fetch/1.0"})
        with urllib.request.urlopen(request, timeout=120) as r:
            data = r.read()
        with open(path, "wb") as f:
            f.write(data)
    with open(path, "rb") as f:
        digest = hashlib.sha256(f.read()).hexdigest()
    if digest != pinned:
        raise SystemExit(f"{path}: SHA-256 is {digest}, not the one pinned for it")
    return path


def read(path, w, h, pix, dtype, channels):
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", pix, "-"],
                         check=True, capture_output=True).stdout
    a = np.frombuffer(raw, dtype)
    return a.reshape(channels, h, w) if pix.startswith("gbrp") else a.reshape(h, w, channels)


def sample(a, u, v):
    """Bilinear, u wrapping and v clamped, both in pixels from the first one's middle. a: rows, columns, channels."""
    h, w = a.shape[:2]
    u0, v0 = np.floor(u), np.floor(v)
    fu, fv = (u - u0)[..., None], (v - v0)[..., None]
    x0, x1 = u0.astype(int) % w, (u0.astype(int) + 1) % w
    y0, y1 = np.clip(v0.astype(int), 0, h - 1), np.clip(v0.astype(int) + 1, 0, h - 1)
    return ((a[y0, x0] * (1 - fu) + a[y0, x1] * fu) * (1 - fv) + (a[y1, x0] * (1 - fu) + a[y1, x1] * fu) * fv)


def unit(v):
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def ecliptic(lon, lat):
    """A direction in J2000 equatorial axes."""
    lon, lat, tilt = np.radians(lon), np.radians(lat), np.radians(23.4393)
    x, y, z = np.cos(lat) * np.cos(lon), np.cos(lat) * np.sin(lon), np.sin(lat)
    return np.array([x, y * np.cos(tilt) - z * np.sin(tilt), y * np.sin(tilt) + z * np.cos(tilt)])


def window_axes():
    """East, north and out, as rows."""
    out = ecliptic(*MOON_AT)
    pole = ecliptic(0.0, 90.0)
    north = unit(pole - out * (pole @ out))
    return np.stack([np.cross(north, out), north, out])


def moon(colour, height, axes):
    d = L1_KM / MOON_KM
    rim = 1.0 / d
    # The view: right is west, as from the ground with north up.
    s = (np.arange(MOON_SIZE) + 0.5) / MOON_SIZE * 2 - 1
    west, north = np.meshgrid(s * MOON_MARGIN * rim, -s * MOON_MARGIN * rim)
    r2 = west ** 2 + north ** 2
    # Just past the rim the picture goes on as the rim, so that the filter has nothing dark to mix in there.
    k = np.minimum(1.0, 0.9995 * rim / np.sqrt(r2))
    e, n = -west * k, north * k
    o = np.sqrt(1 - e ** 2 - n ** 2)
    t = d * o - np.sqrt(np.maximum(1 - d ** 2 * (1 - o ** 2), 0))
    p = unit(np.stack([e * t, n * t, o * t - d], -1))        # the place on the Moon; toward us is -out
    view = -np.stack([e, n, o], -1)

    # The Moon's own east is the sky's west. The seas' face is turned to us: longitude 0 in the middle.
    def lonlat(q):
        return np.arctan2(-q[..., 0], -q[..., 2]), np.arcsin(np.clip(q[..., 1], -1, 1))

    def at(a, lon, lat):
        h, w = a.shape[:2]
        return sample(a, (lon / (2 * np.pi) + 0.5) * w - 0.5, (0.5 - lat / np.pi) * h - 0.5)

    lon, lat = lonlat(p)
    metres = MOON_KM * 1000
    albedo = (at(colour, lon, lat) / 255.0) ** 2.2
    h0 = at(height, lon, lat)[..., 0]
    step = np.radians(1 / 16)
    de = (at(height, lon + step, lat) - at(height, lon - step, lat))[..., 0] / (2 * step * metres * np.maximum(np.cos(lat), 0.05))
    dn = (at(height, lon, lat + step) - at(height, lon, lat - step))[..., 0] / (2 * step * metres)
    east = unit(np.cross(p, np.array([0.0, 1.0, 0.0])))      # the Moon's, in these left-handed axes
    normal = unit(p - de[..., None] * east - dn[..., None] * np.cross(east, p))

    sun = axes @ ecliptic(MOON_AT[0] - ELONGATION, 0.0)
    high = p @ sun                                           # sine of the Sun's height over level ground
    # What stands in the Sun's way, out to 200 km: the ground falls away as the Moon curves.
    along = unit(sun - high[..., None] * p)
    shade = np.ones(high.shape)
    near = np.abs(high) < 0.2
    for m in np.geomspace(3e3, 2e5, 40):
        a = m / metres
        q = p[near] * np.cos(a) + along[near] * np.sin(a)
        rise = (at(height, *lonlat(q))[..., 0] - h0[near] - m * a / 2) / m
        shade[near] = np.minimum(shade[near], np.clip((high[near] - rise) / 0.02 + 0.5, 0, 1))
    mu0 = np.maximum((normal * sun).sum(-1), 0) * shade
    mu = np.maximum((normal * view).sum(-1), 0.02)
    # Dust scatters straight back: the Moon has no dark rim (Lommel-Seeliger), with a little of Lambert's.
    lit = albedo * (0.75 * 2 * mu0 / (mu0 + mu) + 0.25 * mu0)[..., None]
    lit = lit * (0.75 / np.percentile(lit[r2 < rim ** 2 * 0.9], 98)) + albedo * 0.004      # and the earthshine
    return np.clip(lit, 0, 1) ** (1 / 2.2)


def milky_way(planes, axes, level=None):
    """The half about `axes`' third, and the level it is shown at: give it to the other half, or the two don't meet."""
    a = np.stack([planes[2], planes[0], planes[1]], -1).astype(np.float32)       # ffmpeg has them g, b, r
    s = (np.arange(SKY_SIZE) + 0.5) / SKY_SIZE * 2 - 1
    west, north = np.meshgrid(s, -s)
    r2 = np.minimum(west ** 2 + north ** 2, 1.4)
    o = 1 - r2                                               # equal-area: |(e, n)| = sqrt(1 - o)
    k = np.sqrt(np.maximum(1 + o, 0))
    d = np.stack([-west * k, north * k, o], -1) @ axes
    d = unit(d)
    ra, dec = np.arctan2(d[..., 1], d[..., 0]), np.arcsin(np.clip(d[..., 2], -1, 1))
    h, w = a.shape[:2]
    # The map has right ascension 0 in the middle, growing to the left.
    c = sample(a, (0.5 - ra / (2 * np.pi)) * w - 0.5, (0.5 - dec / np.pi) * h - 0.5)
    # The clouds round the galaxy's middle are many times the rest: a soft shoulder keeps their shapes.
    typical = level[0] if level else np.percentile(c, 98.0)
    c = c / typical
    c = c / (1 + 0.5 * c.max(-1, keepdims=True))
    grey = c @ np.array([0.2126, 0.7152, 0.0722])
    c = grey[..., None] + 0.45 * (c - grey[..., None])       # eyes hardly see its colour, and the screen exaggerates it
    most = level[1] if level else c.max()
    return np.sqrt(np.clip(c / most, 0, 1)), (typical, most)


def stars(paths, axes, hidden, least):
    """Those on the side of `axes`' third, but for what a disc in its middle hides, `hidden` the sine of its radius."""
    parts = [np.genfromtxt(p, delimiter=",", skip_header=1, usecols=(1, 2, 3, 4), filling_values=np.nan) for p in paths]
    if any(len(r) >= ARCHIVE_ROWS for r in parts):
        raise SystemExit("a part of the catalogue is cut short: ask for it in more parts")
    rows = np.concatenate(parts)
    ra, dec, mag, bv = rows.T
    keep = np.isfinite(ra) & np.isfinite(dec) & (mag < FAINTEST)
    ra, dec, mag, bv = np.radians(ra[keep]), np.radians(dec[keep]), mag[keep], np.nan_to_num(bv[keep], nan=0.6)
    d = np.stack([np.cos(dec) * np.cos(ra), np.cos(dec) * np.sin(ra), np.sin(dec)], -1) @ axes.T
    sine = np.hypot(d[:, 0], d[:, 1])
    keep = (d[:, 2] > least) & (sine > hidden)
    order = np.argsort(sine[keep])
    d, mag, bv = d[keep][order], mag[keep][order], bv[keep][order]
    table = np.column_stack([np.round(d[:, 0] * 32767), np.round(d[:, 1] * 32767), np.round(mag * 1000),
                             np.round(np.clip(bv, -0.4, 3) * 1000)]).astype("<i2")
    return struct.pack("<4sIIf", b"ESKY", 1, len(table), hidden) + table.tobytes(), len(table)


def dds(texturec, a, out, kind):
    size = a.shape[0]
    with tempfile.TemporaryDirectory() as tmp:
        png = os.path.join(tmp, "in.png")
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{size}x{size}",
                        "-i", "-", png], input=np.round(a * 255).astype(np.uint8).tobytes(), check=True)
        subprocess.run([texturec, "-f", png, "-o", out, "-t", kind, "-m", "--linear"], check=True, stdout=subprocess.DEVNULL)
    print(f"{os.path.basename(out):14} {size} x {size} {kind}, {os.path.getsize(out) / 1e6:.2f} MB")


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--out", default=os.path.join(HERE, "../assets/textures/sky"))
    p.add_argument("--sources", default=os.path.expanduser("~/.cache/eschaton-sky"))
    p.add_argument("--texturec", default=None)
    args = p.parse_args()
    found = [args.texturec] if args.texturec else sorted(
        glob.glob(os.path.join(HERE, "../build*/_deps/bgfx_cmake-build/cmake/bimg/texturec")), key=lambda f: "release" not in f)
    if not found:
        raise SystemExit("no texturec: build the game first, or give --texturec")
    os.makedirs(args.out, exist_ok=True)
    axes = window_axes()
    path = {name: fetch(name, args.sources) for name in SOURCES}
    colour = read(path["lroc_color_poles_4k.tif"], 4096, 2048, "rgb24", np.uint8, 3).astype(np.float32)
    height = read(path["ldem_16_uint.tif"], 5760, 2880, "gray16le", "<u2", 1).astype(np.float32) * 0.5     # half metres
    dds(found[0], moon(colour, height, axes), os.path.join(args.out, "moon.dds"), "BC1")
    planes = read(path["milkyway_2020_4k.exr"], 4096, 2048, "gbrpf32le", "<f4", 3)
    front, level = milky_way(planes, axes)
    dds(found[0], front, os.path.join(args.out, "milkyway.dds"), "BC1")
    # The other half of the sky, that only a ferry's windows show (render::Outside), about the Earth: the same, turned over.
    back = axes * np.array([[1.0], [1.0], [-1.0]])
    dds(found[0], milky_way(planes, back, level)[0], os.path.join(args.out, "milkyway_back.dds"), "BC1")
    catalogue = [path[f"hipparcos_{k}.csv"] for k in range(3)]
    for name, about, hidden, least in (("stars.bin", axes, MOON_KM / L1_KM, 0.02), ("stars_back.bin", back, EARTH_KM / (MOON_AWAY_KM - L1_KM), 0.0)):
        data, count = stars(catalogue, about, hidden, least)
        with open(os.path.join(args.out, name), "wb") as f:
            f.write(data)
        print(f"{name:14} {count} stars, {len(data) / 1e6:.2f} MB")


if __name__ == "__main__":
    main()
