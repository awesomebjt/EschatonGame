"""
cylinder.py  --  which cylinder is being generated, and its settings.

A cylinder is a file, cylinders/<name>.toml. Everything it leaves out is as in the code, which is the first
cylinder's; so its file says only what sets it apart. A module takes a setting where it defines the constant:

    HEIGHT = cylinder.setting("hills.height", 20.0, 0.0, 45.0)

The name comes from --cylinder NAME on any tool's command line, or from ESCHATON_CYLINDER (which is how worker
processes get it), or from the manifest of the world the tool is pointed at (--world, --out), which says which
cylinder it is. A tool can't be run on one cylinder's world with another's settings: it stops.

What can't be set is what the models are built to: the stations, bridges, hubs, streets' widths, the three strips
and where they stand, the end mountains, and the whole of the cooling.
"""

import json
import os
import re
import sys
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
DIR = os.path.join(HERE, "cylinders")
FIRST = "first"
ENV = "ESCHATON_CYLINDER"
_asked = {}         # setting -> value taken


def _option(flag, remove=False):
    for k, a in enumerate(sys.argv):
        if a == flag and k + 1 < len(sys.argv):
            v = sys.argv[k + 1]
            if remove:
                del sys.argv[k:k + 2]
            return v
        if a.startswith(flag + "="):
            if remove:
                del sys.argv[k]
            return a.split("=", 1)[1]
    return None


def of_world(world):
    """The cylinder an exported world says it is, or None. Only the manifest's head is read: it is megabytes."""
    try:
        with open(os.path.join(world, "manifest.json")) as f:
            m = re.search(r'"cylinder":\s*\{\s*"name":\s*"([^"]+)"', f.read(4096))
        return m.group(1) if m else FIRST
    except OSError:
        return None


def _which():
    asked = _option("--cylinder", remove=True) or os.environ.get(ENV)
    world = _option("--world") or _option("--out")
    there = of_world(world) if world else None
    if asked and there and asked != there:
        sys.exit(f"{world} is the cylinder `{there}`, not `{asked}`")
    return asked or there or FIRST


NAME = _which()
os.environ[ENV] = NAME          # for the workers
PATH = os.path.join(DIR, NAME + ".toml")
if not os.path.exists(PATH):
    sys.exit(f"no cylinder `{NAME}`: there is no {PATH}. There are: "
             + ", ".join(sorted(f[:-5] for f in os.listdir(DIR) if f.endswith(".toml"))))
with open(PATH, "rb") as _f:
    TABLE = tomllib.load(_f)


def setting(key, default, lo=None, hi=None):
    """The cylinder's value of "section.name", or `default`. It must be of the default's kind, and numbers (a
    list's too) within lo .. hi."""
    section, name = key.split(".")
    v = TABLE.get(section, {}).get(name, default)
    if isinstance(default, float) and isinstance(v, int) and not isinstance(v, bool):
        v = float(v)
    if v is not default:
        if default is not None and type(v) is not type(default):
            sys.exit(f"{PATH}: {key} is {v!r}, not like {default!r}")
        for q in v if isinstance(v, list) else [v]:
            if isinstance(q, (int, float)) and not isinstance(q, bool) and (
                    (lo is not None and q < lo) or (hi is not None and q > hi)):
                sys.exit(f"{PATH}: {key} = {q} is outside {lo} .. {hi}")
    _asked[key] = v
    return v


TITLE = setting("cylinder.title", "First Cylinder")
TWIN = setting("cylinder.twin", "")         # the cylinder beside it, that its ferry goes to; none for one by itself


def check():
    """Stops at any setting in the file that nothing has taken. For generate.py, once every module is loaded."""
    wrong = [f"{s}.{k}" for s, t in TABLE.items() for k in t if f"{s}.{k}" not in _asked]
    if wrong:
        sys.exit(f"{PATH}: there is no setting {', '.join(wrong)}. There are:\n  " + "\n  ".join(
            f"{k} = {json.dumps(v)}" for k, v in sorted(_asked.items())))


def settings():
    return dict(sorted(_asked.items()))


def world_dir(name=NAME):
    """Where its world goes: world/ for the first, worlds/<name>/ for the others."""
    top = os.path.dirname(HERE)
    return os.path.join(top, "world") if name == FIRST else os.path.join(top, "worlds", name)


# Which way it turns: 1 with its floor moving toward map +x, as the first does, -1 toward -x. The two of a pair turn
# against each other. The plan of the city doesn't care; the falls out of the hub, the wind and all that is thrown do.
WAY = setting("cylinder.spin", 1, -1, 1) or 1


def _twin():
    if not TWIN:
        return {}
    with open(os.path.join(DIR, TWIN + ".toml"), "rb") as f:
        t = tomllib.load(f).get("cylinder", {})
    return dict(twin=dict(name=TWIN, title=t.get("title", TITLE), seed=t["seed"]))


def block():
    """The manifest's record of what made it. First in the file: of_world reads only its head."""
    return dict(name=NAME, title=TITLE, **_twin(), settings={
        f"{s}.{k}": v for s, t in TABLE.items() for k, v in t.items()})
