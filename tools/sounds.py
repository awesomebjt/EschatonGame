"""The game's sounds: fetches their sources and builds assets/audio from them.

    python3 sounds.py                     # into ../assets/audio; sources cached in ~/.cache/eschaton-sounds
    python3 sounds.py --out DIR --sources DIR

The music isn't built here: it was supplied by hand, under its own licence, and is left alone.

Needs ffmpeg (with libvorbis) on the PATH, and numpy. Every source is CC0 or public domain, pinned by its
SHA-256, so a rebuild comes out the same; the terminal's bed and chime are laid out from fixed seeds. What
each file is for, and where it came from: assets/audio/README.md.

Everything comes out as Ogg Vorbis at 48 kHz: mono for what the game will place in the world (footsteps,
vehicles, mechanisms, splashes), stereo for ambience. Loops are made seamless (an equal-power crossfade of their
tail into their head); beds and one-shots are levelled by loudness so that they start out balanced against
each other."""
import argparse
import hashlib
import os
import re
import subprocess
import sys
import urllib.parse
import urllib.request

import numpy as np

SR = 48000
LIBRARY = "https://raw.githubusercontent.com/Robj1925/free-sfx-library/main/"   # the Free SFX Library, CC0

# file name -> (URL, SHA-256)
SOURCES = {
    "footstep_concrete_000.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_concrete_000.ogg",
        "d7267e183067757c92c169de2a379abea592cfca6b39bb2e8feea15221ad79fe"),
    "footstep_concrete_001.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_concrete_001.ogg",
        "507a75eb19b897087855a3be3cf11a12d7fa37d143ad535eeebe0b8031c7325d"),
    "footstep_concrete_002.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_concrete_002.ogg",
        "b21fa546d74941196b25da8a20b7010abd8c05c4fcf93545d1f344e66a664e13"),
    "footstep_concrete_003.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_concrete_003.ogg",
        "8b513c2f0316324060b9174b8f28df6c2147418c506e6a53b77f18e149a5547b"),
    "footstep_concrete_004.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_concrete_004.ogg",
        "24dd8db2413e5b81ad181e1205c12a1c7801da5f85715d471b92a4b2f632e45e"),
    "footstep_grass_000.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_grass_000.ogg",
        "9d49497777405d78d7cf7f2888e28277f3a23192300cfd1d79d54876b20f479f"),
    "footstep_grass_001.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_grass_001.ogg",
        "fb28781bd22b2eefdc14077f1adf5c94d7fe9c3a130194633b55f3e0d39d9f04"),
    "footstep_grass_002.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_grass_002.ogg",
        "73a520139f5be716a403bfe9c80e0e94d1e61d8e9de04a354b336392164b53dc"),
    "footstep_grass_003.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_grass_003.ogg",
        "0546e1d8ab2def714425701a18bd34c5ee2794b12e858e5b595aabcf38a34137"),
    "footstep_grass_004.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/kenney_impactsounds/Audio/footstep_grass_004.ogg",
        "086fd4ab3546a507ea5f5c759a9a10e535c95ade13705c238bc0eeffd7d4e8ba"),
    "step-metal-1.ogg": (LIBRARY + "sounds/plinkfx/footstep/step-metal-1.ogg",
        "029fc2f46a51ab12a39726f66172b7f7a2e8834aa33901191870f5b27c675778"),
    "step-metal-2.ogg": (LIBRARY + "sounds/plinkfx/footstep/step-metal-2.ogg",
        "3d254df533ad6196ef5b58f5ff330274a68e256b1ab1a9b5e9ed813f140eaf5b"),
    "step-metal-3.ogg": (LIBRARY + "sounds/plinkfx/footstep/step-metal-3.ogg",
        "cf95126f06bcf2df39958fa561d49eb4da0eb2d25984fa0391e9e49e1122828d"),
    "step-metal-4.ogg": (LIBRARY + "sounds/plinkfx/footstep/step-metal-4.ogg",
        "c1ed4e7c891c80ef4bdaf94993406e482afb5385a8254d07f96f7aae3781abfc"),
    "city_15.ogg": (LIBRARY + "sounds/redeclipse-ambience/city_15.ogg",
        "210f9c6e6a9ff887d454dbf43a7bea05100d3260875a04e4e01e3ba3fc465758"),
    "Small Fan.wav": (LIBRARY + "sounds/lavender-cc0-sounds/bb - Fans and Drones (Jul 2021)/Small Fan.wav",
        "e20bff88c8948ca13784af53e6128af51e906eb06485fce5c8bae22b58fe3cc9"),
    "Large Fan.wav": (LIBRARY + "sounds/lavender-cc0-sounds/bb - Fans and Drones (Jul 2021)/Large Fan.wav",
        "b1554aecf0cd5ac2eb78fb28a989f4b26ed35162cb247e660903797671c8ab32"),
    "Dehumidifier.wav": (LIBRARY + "sounds/lavender-cc0-sounds/bb - Fans and Drones (Jul 2021)/Dehumidifier.wav",
        "4e01a05f5e867e8570c91ea27c66a19a07ddd2d0ed22392a7973bbc30c6de03a"),
    "Air Vent.wav": (LIBRARY + "sounds/lavender-cc0-sounds/bb - Fans and Drones (Jul 2021)/Air Vent.wav",
        "4a0bf4324f9b86d54167c1d2f644f8f1644b89fd5a06b8f4c34320e338fe668d"),
    "door-slide-1.ogg": (LIBRARY + "sounds/plinkfx/scifi/door-slide-1.ogg",
        "8ededb010fbe2c6c3b111ea6eb467ea60041666670de85388e9d2ccc4340e79f"),
    "door-slide-2.ogg": (LIBRARY + "sounds/plinkfx/scifi/door-slide-2.ogg",
        "ddc55fe4cca2e7b5882d7d3c06040e462a013c5b5be4735fc05c450baa544ce6"),
    "door-slide-3.ogg": (LIBRARY + "sounds/plinkfx/scifi/door-slide-3.ogg",
        "2fe260b330ce2b8f60487466e6d5199fe66835cb436d22dd5ef17ac0b8982f42"),
    "door-slide-4.ogg": (LIBRARY + "sounds/plinkfx/scifi/door-slide-4.ogg",
        "352d528bb18a0b96324786d3c6a3c4487fb7634a7a502a4b6221ba2bf7c7aaa0"),
    "Hydraulic2.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/MMRetroArcadeSoundsPack1_0_5/Misc/ogg/Hydraulic2.ogg",
        "266032e7a181ce60c01f7b5e873e9079033f481744d1ae333a8870c65d5d4a4c"),
    "Hydraulic3.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/MMRetroArcadeSoundsPack1_0_5/Misc/ogg/Hydraulic3.ogg",
        "43ef92f16975066a46f4cfdff7da24c13bc48cd1d4474e09c3ea13f5e354ae4a"),
    "Hiss1.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/MMRetroArcadeSoundsPack1_0_5/Misc/ogg/Hiss1.ogg",
        "30ed557c37e4aa9e33acdc0935b4619119bfa48675a3242599ce966ae894700e"),
    "door_start2.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/warfork-cc0/sounds/movers/door_start2.ogg",
        "88639935411f941494843ac55922964bcf2618267572720f11a728a5dd1e3705"),
    "door_stop.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/warfork-cc0/sounds/movers/door_stop.ogg",
        "7a2225cc7fae910af18815f20fdee59e1d577699fb6054a9033733db9ce4c4b8"),
    "pump_01.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/30-cc0-sfx-loops/pump_01.ogg",
        "e2bd71e64889b7471154538b5401692e81dde4df398b72db9ed1dd7496583913"),
    "pain25.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/warfork-cc0/sounds/players/male/pain25.ogg",
        "54f090dde2bdf4416572a8b731cedcf39831f7118ff3fe5e5692ebb7fb371505"),
    "pain50.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/warfork-cc0/sounds/players/male/pain50.ogg",
        "f66624925e8a1281d9430de51bf2c63d1faa30f88c96218325d4e44c66b1de97"),
    "pain100.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/warfork-cc0/sounds/players/male/pain100.ogg",
        "90586403ab54804b8a428141d800e98f758bf547ef188b0d9ea98dbe2e055e72"),
    "death.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/warfork-cc0/sounds/players/male/death.ogg",
        "fa303e6afccfdf682c659eb2702f43f18cc9b22e744e9539341871e020796809"),
    "body-fall-1.ogg": (LIBRARY + "sounds/plinkfx/hit/body-fall-1.ogg",
        "cfbd7f65b10af73c163d90852ef5d5f871aae27516930af03a98c3ad968151b3"),
    "body-fall-4.ogg": (LIBRARY + "sounds/plinkfx/hit/body-fall-4.ogg",
        "58f83dde6070a03eaa7c389530e23e12dbabc2f4e5d032e0cf0fbfde1f1d7535"),
    "hit-heavy-1.ogg": (LIBRARY + "sounds/plinkfx/hit/hit-heavy-1.ogg",
        "f685eb3b59e01926fe7dcfc26baa21ce475cb0a09a230a741b972ff6150e804f"),
    "hit-heavy-2.ogg": (LIBRARY + "sounds/plinkfx/hit/hit-heavy-2.ogg",
        "253acc0ec795817a2ccdde3e8206722354f9e70c4e24f8d0da83dc299e35932b"),
    "hit-heavy-3.ogg": (LIBRARY + "sounds/plinkfx/hit/hit-heavy-3.ogg",
        "1f3a7f9c12306728af850f8a9ec04f2c75a1fee6311bc0f6a3ca430a136478e3"),
    "crate-break-1.ogg": (LIBRARY + "sounds/plinkfx/world/crate-break-1.ogg",
        "459d2dfaedc8fa49a57238db9f413adf8aadfca2910323baa8831a448103d9b5"),
    "wind-loop-1.ogg": (LIBRARY + "sounds/plinkfx/nature/wind-loop-1.ogg",
        "11d01ca779d98606186e9234f63e645db178da68a74bb2671308b90a2eaa66ca"),
    "wind-loop-2.ogg": (LIBRARY + "sounds/plinkfx/nature/wind-loop-2.ogg",
        "043b9b31037419932cd196a9d778fe7239bcbf6fd0a17e5448fe1dc9e6321578"),
    "wind-loop-3.ogg": (LIBRARY + "sounds/plinkfx/nature/wind-loop-3.ogg",
        "636c0be67e6c7351bf825ac19a75b20d6ef8130bf47bac7fd3562a37c5883011"),
    "wind-loop-4.ogg": (LIBRARY + "sounds/plinkfx/nature/wind-loop-4.ogg",
        "134c71c60dfb03a5f7dc4992cdc8ecb5e358ca16bb4fe59eea8f7b107d99604e"),
    "dive-splash-1.ogg": (LIBRARY + "sounds/plinkfx/nature/dive-splash-1.ogg",
        "4eae49f0132b7f72c2092e88827cda7d53f2f586b523275a49d16e538e5661d4"),
    "dive-splash-2.ogg": (LIBRARY + "sounds/plinkfx/nature/dive-splash-2.ogg",
        "e13a9d53d01ee4558da1ff5d767c66c04bb63a062edae9d2a2c9f3c9340d369b"),
    "dive-splash-3.ogg": (LIBRARY + "sounds/plinkfx/nature/dive-splash-3.ogg",
        "e844eb53f472b8a2af4b83844366f0cb54b1423892b45a10b998029c4b9aba0d"),
    "step-water-1.ogg": (LIBRARY + "sounds/plinkfx/footstep/step-water-1.ogg",
        "47bd3bd40bc64d898dc77065c617932a2ca13c216630641ed389289e8e1426dd"),
    "step-water-2.ogg": (LIBRARY + "sounds/plinkfx/footstep/step-water-2.ogg",
        "47d5df7452ac3f724f5cf92e7ec950a48fbb545ee4d1ec31d6773f8aa5de9d73"),
    "step-water-3.ogg": (LIBRARY + "sounds/plinkfx/footstep/step-water-3.ogg",
        "f217114fc255b5a781ff1763ab3372bd066534ba2f81543a268ac3cd677f9780"),
    "step-water-4.ogg": (LIBRARY + "sounds/plinkfx/footstep/step-water-4.ogg",
        "43c5286db94fbb12b4a7317c12bd2be2ce9f0014e12c0d3adbf73f0d2480d716"),
    "splash_01.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_01.ogg",
        "156f4df0fa1a552d1c4e451284a55000417ea871954dc4b5e0d4302a49e228a8"),
    "splash_02.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_02.ogg",
        "eab0bb4bc01386528ba1e6244c6fd8940ee8d3c91ddb9e9cfea186e8560e04de"),
    "splash_03.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_03.ogg",
        "ae2cff9a47934ece590dda45ff18acf89c5c98cb5497ce71c50b3a315b225a94"),
    "splash_05.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_05.ogg",
        "7aeaf4ac236629cf71042f56592ffc50e36f552df12c8442600839ce10156ca3"),
    "splash_07.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_07.ogg",
        "307e6ea8d4ed122d1f54377437194daf4c2d6103d3a04dd9128c3d7a342d46b8"),
    "splash_08.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_08.ogg",
        "fd4c9c8fbfe4ac7348644918a73b1d004b037bac3ef24a1303549b705624828a"),
    "splash_10.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_10.ogg",
        "69ec352dc6c0ea4691435e692063f903c98e5292579ba71297d4fbdb51c33649"),
    "splash_11.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_11.ogg",
        "408bd00463f8aba63b470c424b90672c71e8b8596d2cbc23b0d467752b18199a"),
    "splash_12.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_12.ogg",
        "59d425f60046afd9c4ea15e85037bcc4e4a0172b5d267852ab1b0571d06d5604"),
    "splash_13.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_13.ogg",
        "10bf42f906ea0366c2091405b7d355e74a496b1fe1c4bd40d8965d703c0db2d7"),
    "splash_14.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_14.ogg",
        "018984c8e03488b65d4c2dd6e08a9c2115b395ded80cf7209f893e7e664c5d0e"),
    "splash_15.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/splash_15.ogg",
        "9b0ef483f0d8939199c10ecf26d952fda92637cb7e1f323decb9388a07a79b03"),
    "loop_water_01.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/loop_water_01.ogg",
        "11ebdc63e0178f4de48167570e51a60a9ce968451ce60ff49a3c1faceabf1e0b"),
    "loop_water_02.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/loop_water_02.ogg",
        "2a39d9c6d3069e94f15b092f15bcfac7de54ca1bdc7c0b9a02b151bda6f3a29d"),
    "loop_water_03.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/loop_water_03.ogg",
        "39b165ed0b2eda87e8db6176d8c3f4c7eb791e009d83481a2b4d7483c725d818"),
    "loop_bubbles_02.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/40-cc0-water-splash-slime-sfx/loop_bubbles_02.ogg",
        "e1b572a7a0ed264313b1ed3e66c3ee9839bcc04fd0bea913ff68158208623166"),
    "underwater.ogg": (LIBRARY + "sounds/lavender-cc0-sounds/warfork-cc0/sounds/world/underwater.ogg",
        "3caf8ed7acc1c4202fa6b1954cc93c1c28c92011984318c5f085f3906f208bd4"),
    "Forest_Ambience.mp3": ("https://opengameart.org/sites/default/files/Forest_Ambience.mp3",       # TinyWorlds, CC0
        "9850aa1d0d5d66bd9c5daf8bb77c6d852e01f2f4de22f283bd5621e8bed13b75"),
    "card-flip-1.ogg": (LIBRARY + "sounds/plinkfx/card/card-flip-1.ogg",
        "4136e6f0e53549f95949cf3669121f224e311fc1a0fb954d4207e94a95233efa"),
    "card-flip-2.ogg": (LIBRARY + "sounds/plinkfx/card/card-flip-2.ogg",
        "a82b6ce0c688e5a6b18b2ffebe500e60da9782a98d4b4afbc32aa46eae2a2aae"),
    "card-flip-3.ogg": (LIBRARY + "sounds/plinkfx/card/card-flip-3.ogg",
        "0c1bee3e2ace601fd89944a42b903465909fea4c78ff2dafa5cf9fdfb4f19a86"),
    "card-flip-4.ogg": (LIBRARY + "sounds/plinkfx/card/card-flip-4.ogg",
        "ec55ec3e0a35e5014e8e6bc3d44970cdb57a1e6dca8a3ff8ed6b8b9b749c40a8"),
    # Freesound's full-length previews (the originals need an account); each sound's page gives it as CC0.
    "coffeehouse.mp3": ("https://cdn.freesound.org/previews/46/46310_43834-hq.mp3",         # moxobna, freesound.org/s/46310
        "0d6bf9a77fe0da6bb9622be89a847964ca7765dde7b1d423c4e2415083c212a9"),
    "busy_restaurant.mp3": ("https://cdn.freesound.org/previews/424/424974_8224400-hq.mp3", # dersinnsspace, freesound.org/s/424974
        "6b94f932c2eb29d4c53538d449d49fda746762e0fa4f31375eb6ce4d46df5d7a"),
}


def fetch(name, cache):
    """The source's path in the cache, downloading it if it isn't there; refuses a file whose checksum is off."""
    url, sha = SOURCES[name]
    path = os.path.join(cache, name)
    if os.path.exists(path) and hashlib.sha256(open(path, "rb").read()).hexdigest() == sha:
        return path
    os.makedirs(cache, exist_ok=True)
    req = urllib.request.Request(urllib.parse.quote(url, safe=":/"), headers={"User-Agent": "eschaton-sounds/1.0"})
    data = urllib.request.urlopen(req, timeout=120).read()
    got = hashlib.sha256(data).hexdigest()
    if got != sha:
        sys.exit(f"{name}: checksum {got} is not the pinned {sha}; the source has changed, listen to it before re-pinning")
    with open(path + ".part", "wb") as f:
        f.write(data)
    os.replace(path + ".part", path)
    return path


def decode(path, ch, af=None, ss=None, t=None):
    cmd = ["ffmpeg", "-v", "error"]
    if ss is not None: cmd += ["-ss", str(ss)]
    if t is not None: cmd += ["-t", str(t)]
    cmd += ["-i", path]
    if af: cmd += ["-af", af]
    cmd += ["-ac", str(ch), "-ar", str(SR), "-f", "f32le", "-"]
    raw = subprocess.run(cmd, capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32).reshape(-1, ch).astype(np.float64)


def lufs(x):
    """Integrated loudness (EBU R128) by ffmpeg's meter, fed floats so that peaks over full scale aren't clipped."""
    log = subprocess.run(["ffmpeg", "-hide_banner", "-nostats", "-f", "f32le", "-ar", str(SR), "-ac", str(x.shape[1]),
                          "-i", "-", "-af", "ebur128", "-f", "null", "-"],
                         input=x.astype(np.float32).tobytes(), capture_output=True).stderr.decode()
    return float(re.findall(r"I:\s+(-?[\d.]+) LUFS", log)[-1])


def peak_db(x):
    return 20 * np.log10(np.abs(x).max() + 1e-12)


def fade(x, t_in=0.0, t_out=0.0):
    x = x.copy()
    n_in, n_out = int(t_in * SR), int(t_out * SR)
    if n_in: x[:n_in] *= np.linspace(0, 1, n_in)[:, None]
    if n_out: x[-n_out:] *= np.linspace(1, 0, n_out)[:, None]
    return x


def loop(x, secs):
    """A seamless loop: drop the first `secs` and crossfade the last `secs` into them (equal power), so the
    end runs on into what is now the start."""
    c = int(secs * SR)
    head, body = x[:c], x[c:].copy()
    u = np.linspace(0, 1, c)[:, None]
    body[-c:] = body[-c:] * np.cos(u * np.pi / 2) + head * np.sin(u * np.pi / 2)
    return body


def trim_tail(x, below_db=-60):
    """Cut trailing quiet more than `below_db` under the peak, with a 10 ms fade so the cut can't click."""
    env = np.abs(x).max(axis=1)
    keep = np.nonzero(env > env.max() * 10 ** (below_db / 20))[0]
    end = min(len(x), keep[-1] + int(0.01 * SR)) if len(keep) else len(x)
    return fade(x[:end], t_out=0.01)


def place(dst, src, at, wrap=False):
    """Add `src` into `dst` from `at` seconds; with `wrap`, what runs past the end comes in at the start (for loops)."""
    i = int(at * SR) % len(dst) if wrap else int(at * SR)
    n = min(len(src), len(dst) - i)
    dst[i:i + n] += src[:n]
    if wrap and n < len(src):
        place(dst, src[n:], 0.0, wrap=True)


def hall(seconds=4.0, rt_low=2.6, rt_high=1.2, seed=7):
    """A stereo impulse response for a big hard hall: decorrelated noise, decaying 60 dB in `rt_low` below
    about 2 kHz and `rt_high` above it (air and soft furnishings take the highs first), after a 25 ms gap."""
    rng = np.random.default_rng(seed)
    n = int(seconds * SR)
    t = np.arange(n) / SR
    noise = rng.standard_normal((n, 2))
    spec = np.fft.rfft(noise, axis=0)
    f = np.fft.rfftfreq(n, 1 / SR)[:, None]
    split = 1 / (1 + (f / 2000.0) ** 4)
    low = np.fft.irfft(spec * split, n, axis=0)
    high = np.fft.irfft(spec * (1 - split), n, axis=0)
    ir = low * np.exp(-6.91 * t / rt_low)[:, None] + high * np.exp(-6.91 * t / rt_high)[:, None]
    ir = np.concatenate([np.zeros((int(0.025 * SR), 2)), ir])
    return ir / np.sqrt((ir ** 2).sum(axis=0))


def reverb(x, ir, circular=False):
    """Convolve (mono or stereo `x`) with a stereo IR; `circular` wraps the tail onto the start, so a loop
    stays seamless (the IR must then be shorter than `x`)."""
    if x.shape[1] == 1:
        x = np.repeat(x, 2, axis=1)
    if circular:
        assert len(ir) <= len(x)
        n = N = len(x)
    else:
        n = len(x) + len(ir) - 1
        N = 1 << int(np.ceil(np.log2(n)))
    y = np.fft.irfft(np.fft.rfft(x, N, axis=0) * np.fft.rfft(ir, N, axis=0), N, axis=0)
    return y[:n]


def pan(x, p):
    """A mono signal to stereo, constant power, p from -1 (left) to 1 (right); p may be an array per sample."""
    a = (np.asarray(p) + 1) * np.pi / 4
    return np.stack([x[:, 0] * np.cos(a), x[:, 0] * np.sin(a)], axis=1)


class Builder:
    def __init__(self, out, cache):
        self.out, self.cache = out, cache

    def src(self, name):
        return fetch(name, self.cache)

    def write(self, x, rel, loudness=None, peak=None):
        """Level to an integrated loudness (LUFS; never past -1 dBFS peak) or to a peak (dBFS), and encode."""
        top = np.abs(x).max() + 1e-12
        if loudness is not None:
            g = min(10 ** ((loudness - lufs(x)) / 20), 10 ** (-1 / 20) / top)
        else:
            g = 10 ** (peak / 20) / top
        x = x * g
        path = os.path.join(self.out, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str(SR), "-ac", str(x.shape[1]), "-i", "-",
                        "-c:a", "libvorbis", "-q:a", "5", "-fflags", "+bitexact", "-flags:a", "+bitexact", path],
                       input=x.astype(np.float32).tobytes(), check=True)      # bitexact: no random Ogg serial
        level = f"{lufs(x):6.1f} LUFS" if len(x) > SR // 2 else "     -     "
        print(f"{rel:<36} {len(x) / SR:7.2f} s  {x.shape[1]} ch  {level}  peak {peak_db(x):5.1f} dBFS")


def footsteps(b):
    """One-shots for the engine to pick from at random, one a step, by the surface underfoot."""
    for k in range(5):
        b.write(trim_tail(decode(b.src(f"footstep_concrete_{k:03d}.ogg"), 1)), f"footsteps/concrete_{k + 1}.ogg", peak=-3)
        b.write(trim_tail(decode(b.src(f"footstep_grass_{k:03d}.ogg"), 1)), f"footsteps/grass_{k + 1}.ogg", peak=-3)
    for k in range(4):
        b.write(trim_tail(decode(b.src(f"step-metal-{k + 1}.ogg"), 1)), f"footsteps/metal_{k + 1}.ogg", peak=-3)


def ambience(b):
    b.write(loop(decode(b.src("city_15.ogg"), 2), 3.0), "ambience/city_loop.ogg", loudness=-20)
    # The recording is quiet (about -50 dBFS); levelled up with the rest, its hiss stays well under the birds.
    b.write(loop(decode(b.src("Forest_Ambience.mp3"), 2), 2.0), "ambience/forest_loop.ogg", loudness=-20)
    terminal(b)


def terminal(b):
    """The passenger terminal. The library has no recording of a crowd or a concourse, so this one is built: a
    big building's air handling, and people walking across a hard-floored hall at a distance, heard mostly
    through its reverberation, with a sliding door now and then, and under them a coffeehouse's murmur, through the
    same hall. Laid out on a circle, the reverberation wrapped round, so it loops without a seam."""
    rng = np.random.default_rng(2026)
    bed = loop(decode(b.src("Air Vent.wav"), 2), 3.0)
    L = len(bed)
    ir = hall()
    steps = [trim_tail(decode(b.src(f"footstep_concrete_{k:03d}.ogg"), 1)) for k in range(5)]
    doors = [trim_tail(decode(b.src(f"door-slide-{k + 1}.ogg"), 1)) for k in range(4)]
    dry = np.zeros((L, 2))
    send = np.zeros((L, 1))
    for _ in range(26):                                   # walkers
        d = rng.uniform(6, 45)                            # metres away
        t0 = rng.uniform(0, L / SR)
        dur = rng.uniform(4, 16)
        rate = rng.uniform(1.7, 2.1)                      # steps a second
        p0, p1 = rng.uniform(-1, 1, 2)
        level = rng.uniform(0.6, 1.0)
        for i in range(int(dur * rate)):
            t = t0 + i / rate + rng.normal(0, 0.012)
            g = level * 10 ** (rng.normal(0, 2) / 20) * (0.85 if i % 2 else 1.0)
            s = steps[rng.integers(5)] * g
            place(dry, pan(s, p0 + (p1 - p0) * i / max(1, dur * rate)) * (4 / d), t, wrap=True)
            place(send, s * 0.35, t, wrap=True)           # the hall's field hardly falls off with distance
    for _ in range(3):                                    # distant doors
        place(send, doors[rng.integers(4)] * 0.25, rng.uniform(0, L / SR), wrap=True)
    people = dry + reverb(send, ir, circular=True)
    talk = np.zeros((L, 1))
    for start in (20, 140, 260):
        x = decode(b.src("coffeehouse.mp3"), 1, af="highpass=f=180,lowpass=f=5000,alimiter=limit=0.08:level=0", ss=start, t=L / SR + 2)
        talk += loop(x, 2.0)[:L]
    talk = 0.35 * np.repeat(talk, 2, axis=1) + reverb(talk, ir, circular=True)
    bed = bed / np.sqrt(np.mean(bed ** 2))
    people = people / np.sqrt(np.mean(people ** 2))
    talk = talk / np.sqrt(np.mean(talk ** 2))
    b.write(bed * 0.6 + people * 0.7 + talk * 0.55, "ambience/terminal_loop.ogg", loudness=-22)

    # A three-note chime for the announcements, for the engine to play now and then: vibraphone-like bars
    # (partials at 1, 4 and 10 times the note, the higher dying faster) rising through a major triad, in the hall.
    t = np.arange(int(3.4 * SR)) / SR                    # long enough to die away 35 dB before the fade
    chime = np.zeros((int(4.5 * SR), 1))
    for k, f in enumerate((523.25, 659.26, 783.99)):      # C5, E5, G5
        bar = (np.sin(2 * np.pi * f * t) * np.exp(-t / 0.9) + 0.2 * np.sin(2 * np.pi * 4 * f * t) * np.exp(-t / 0.25)
               + 0.05 * np.sin(2 * np.pi * 10 * f * t) * np.exp(-t / 0.08)) * (1 + 0.15 * np.sin(2 * np.pi * 5.5 * t))
        bar *= np.minimum(1, t / 0.004) * np.minimum(1, (t[-1] - t) / 0.05)
        place(chime, bar[:, None] * 0.6, 0.1 + 0.42 * k)
    wet = reverb(chime, hall(rt_low=2.2, rt_high=1.4, seed=11))[: len(chime)]
    b.write(fade(np.repeat(chime, 2, axis=1) + 0.5 * wet / np.abs(wet).max() * np.abs(chime).max(), 0, 0.3),
            "ambience/terminal_chime.ogg", loudness=-22)


def vehicles(b):
    """Loops for the engine to fade in and pitch up with speed."""
    # The craft's ducted fans: a small fan's blade tones an octave up (242 and 840 Hz become 484 and 1,680),
    # over a large fan's rush a little raised.
    whine = decode(b.src("Small Fan.wav"), 1, af="asetrate=88200,aresample=48000", ss=2, t=44)[: 20 * SR]
    rush = decode(b.src("Large Fan.wav"), 1, af="asetrate=55125,aresample=48000", ss=5, t=30)[: 20 * SR]
    fans = whine / np.abs(whine).max() + 0.45 * rush / np.abs(rush).max()
    b.write(loop(fans, 2.0), "vehicles/craft_fans_loop.ogg", loudness=-20)
    # The train: a dehumidifier's steady 86 Hz hum.
    b.write(loop(decode(b.src("Dehumidifier.wav"), 1, ss=10, t=33), 3.0), "vehicles/train_hum_loop.ogg", loudness=-20)


def mechanisms(b):
    """One-shots, levelled by loudness: the doors at -20 LUFS, the ramp gentler, the trap doors louder."""
    for k in range(4):
        b.write(trim_tail(decode(b.src(f"door-slide-{k + 1}.ogg"), 1)), f"mechanisms/door_slide_{k + 1}.ogg", loudness=-20)
    # The craft's ramp, 3 s each way: a hydraulic hiss and its release, a little lower and stretched to 3 s.
    ramp = decode(b.src("Hydraulic3.ogg"), 1, af="asetrate=39690,aresample=48000,atempo=0.6,atempo=0.6")
    b.write(fade(ramp[: 3 * SR], 0.03, 0.25), "mechanisms/ramp_hydraulic.ogg", loudness=-24)
    # The trap doors, 8 s each way: a heavy mechanism starting, a hydraulic hiss, a pump's whine an octave down
    # while the leaves travel, a release and the stop.
    trap = np.zeros((8 * SR, 1))
    place(trap, decode(b.src("door_start2.ogg"), 1), 0.0)
    place(trap, 0.5 * decode(b.src("Hydraulic2.ogg"), 1), 0.15)
    pump = decode(b.src("pump_01.ogg"), 1, af="asetrate=24000,aresample=48000")       # 3.1 s, now 6.2 s
    pump = 0.7 * pump / np.abs(pump).max() * np.abs(trap).max()
    place(trap, fade(pump[: int(6.1 * SR)], 0.5, 0.5), 0.9)
    place(trap, 0.4 * decode(b.src("Hiss1.ogg"), 1), 6.6)
    place(trap, decode(b.src("door_stop.ogg"), 1), 7.0)
    b.write(fade(trap, 0.0, 0.05), "mechanisms/trapdoor_hydraulic.ogg", loudness=-16)


def cellar(b):
    """The plant room under a skyscraper, and the lift down to it (docs/decisions/0048-cellars-and-the-first-work-order.md)."""
    # Its two pumps a little out of step, over the duct's rush: a dehumidifier's hum a fifth down and a pump's an octave.
    n = 24 * SR
    hum = decode(b.src("Dehumidifier.wav"), 2, af="asetrate=32000,aresample=48000", ss=6, t=36)[:n]
    air = decode(b.src("Air Vent.wav"), 2, af="lowpass=f=900")
    air = np.tile(loop(air, 2.0), (n // max(1, len(air) - 2 * SR) + 2, 1))[:n]
    pump = decode(b.src("pump_01.ogg"), 2, af="asetrate=22050,aresample=48000,lowpass=f=700")
    pump = np.tile(loop(pump, 0.4), (n // max(1, len(pump) - SR // 2) + 2, 1))[:n]
    bed = hum / np.abs(hum).max() + 0.5 * air / np.abs(air).max() + 0.35 * pump / np.abs(pump).max()
    b.write(loop(bed, 2.0), "ambience/cellar_loop.ogg", loudness=-26)
    # The lift: its doors, 1.6 s of travel, its doors. game: update_lift puts one there at 2.4 s.
    ride = np.zeros((int(3.6 * SR), 1))
    shut, door = decode(b.src("door-slide-2.ogg"), 1), decode(b.src("door-slide-3.ogg"), 1)
    place(ride, 0.8 * shut / np.abs(shut).max(), 0.0)
    motor = decode(b.src("pump_01.ogg"), 1, af="asetrate=16000,aresample=48000,lowpass=f=900")[: int(1.9 * SR)]
    place(ride, 0.45 * fade(motor / np.abs(motor).max(), 0.35, 0.45), 0.45)
    stop = decode(b.src("door_stop.ogg"), 1)
    place(ride, 0.5 * stop / np.abs(stop).max(), 2.1)
    place(ride, 0.8 * door / np.abs(door).max(), 2.4)
    b.write(fade(ride, 0.0, 0.1), "mechanisms/lift_ride.ogg", loudness=-20)


def boards(b):
    """The travel boards' works (docs/decisions/0044-tubes-and-flaps.md), at the pace that game::SignSystem turns them: a
    drum of 40 cards to a letter, 24 cards a second, each letter 30 ms after the one before, all running until their own
    letter comes up, so that a line changing starts as a rattle and thins out to its last few cards. And a number wheel
    going to its next figure."""
    rng = np.random.default_rng(44)
    flips = [trim_tail(decode(b.src(f"card-flip-{k + 1}.ogg"), 1, af="asetrate=40800,aresample=48000,highpass=f=250")) for k in range(4)]
    flips = [x / np.abs(x).max() for x in flips]
    for take in range(3):
        out = np.zeros((int(2.3 * SR), 1))
        for letter in range(13):
            far = rng.integers(3, 40)
            tone, level = rng.integers(4), rng.uniform(0.6, 1.0)          # each drum has a voice of its own
            for card in range(far):
                g = level * rng.uniform(0.7, 1.0) * (1.5 if card == far - 1 else 1.0)      # the last falls home
                place(out, flips[tone if rng.random() < 0.7 else rng.integers(4)] * g, 0.03 * letter + card / 24 + rng.normal(0, 0.002) + 0.01)
        b.write(trim_tail(fade(out, 0.0, 0.03)), f"mechanisms/flaps_{take + 1}.ogg", loudness=-22)
    tick = decode(b.src("card-flip-2.ogg"), 1, af="asetrate=30000,aresample=48000,lowpass=f=3500")
    b.write(trim_tail(tick), "mechanisms/wheel_tick.ogg", peak=-6)


def bells(b):
    """A cathedral's bell, struck once: built from its partials, so ours outright. A big bell tuned in the English way
    rings its hum an octave under the prime, a minor third (the tierce) over it, a fifth, the nominal an octave up and a
    row above that, the low ones for longest; each is a pair a fraction of a hertz apart, since no bell is quite round,
    and that is its slow beat. The game plays it at a pitch of its own for each cathedral."""
    rng = np.random.default_rng(128)
    t = np.arange(int(11 * SR)) / SR
    out = np.zeros(len(t))
    #           times the prime, level, s to 1/e, Hz between the pair
    partials = [(0.500, 0.55, 5.0, 0.21), (1.000, 0.80, 3.0, 0.43), (1.183, 0.75, 2.6, 0.61), (1.506, 0.30, 1.6, 0.52),
                (2.000, 1.00, 1.9, 0.77), (2.514, 0.40, 1.0, 1.1), (2.662, 0.35, 0.95, 0.9), (3.011, 0.45, 0.85, 1.3),
                (4.166, 0.35, 0.55, 1.7), (5.433, 0.24, 0.36, 2.1), (6.796, 0.15, 0.24, 2.4), (8.215, 0.09, 0.16, 2.9)]
    for ratio, level, decay, apart in partials:
        f = 196.0 * ratio                                                   # G3: a bell of about two tonnes
        a, c = rng.uniform(0, 2 * np.pi, 2)
        out += level * np.exp(-t / decay) * (np.sin(2 * np.pi * f * t + a) + 0.6 * np.sin(2 * np.pi * (f + apart) * t + c)) / 1.6
    out *= np.minimum(1, t / 0.003)
    clapper = rng.standard_normal(len(t)) * np.exp(-t / 0.012)              # iron on bronze
    spec = np.fft.rfft(clapper)
    f = np.fft.rfftfreq(len(t), 1 / SR)
    clapper = np.fft.irfft(spec * np.exp(-((np.log(np.maximum(f, 1) / 1800) / 0.8) ** 2)), len(t))
    out += 0.5 * clapper / np.abs(clapper).max()
    b.write(fade(out[:, None], 0.0, 1.5), "bells/cathedral_bell.ogg", loudness=-18)


def voices(b):
    """People talking, as beds: a full room, and a pavement with a few about. The recordings are laid over themselves
    from other places in them, so that there is a murmur and nobody's words."""
    def layers(name, starts, seconds, ch, af):
        out = np.zeros((int((seconds + 3) * SR), 2))
        for start, p in starts:
            x = decode(b.src(name), ch, af=af, ss=start, t=seconds + 3)
            x = pan(x, p) if ch == 1 else (x if p >= 0 else x[:, ::-1])
            out[: len(x)] += x[: len(out)]
        return loop(out, 3.0)

    b.write(layers("busy_restaurant.mp3", ((8, 1), (118, -1)), 45, 2, "highpass=f=110,lowpass=f=9000"), "ambience/voices_room_loop.ogg", loudness=-22)
    street = layers("coffeehouse.mp3", ((5, -0.7), (95, 0.7), (190, 0.0), (285, -0.2)), 50, 1, "highpass=f=180,lowpass=f=6500,alimiter=limit=0.08:level=0")
    b.write(street, "ambience/voices_street_loop.ogg", loudness=-24)


def body(b):
    """The player's own body, mono and never placed: what they hear when they hit something too fast, worse
    by level (an impact under a voice, each level louder: the impact a thump, a heavy hit, a heavy hit with a
    crack, everything), and the rush of the air in a wingsuit, a loop the engine raises and pitches with
    speed."""
    def part(name, gain=1.0, af=None):
        x = decode(b.src(name), 1, af=af)
        return gain * x / (np.abs(x).max() + 1e-12)

    def hurt(parts, seconds):
        out = np.zeros((int(seconds * SR), 1))
        for x, at in parts:
            place(out, x, at)
        return trim_tail(fade(out, 0.0, 0.05))

    crack = "asetrate=33600,aresample=48000"      # a wooden crate's break, lower: the crack of a bone
    levels = [
        ("minor", [(part("body-fall-1.ogg", 0.8), 0.0), (part("pain25.ogg", 0.7), 0.06)], -22),
        ("medium", [(part("hit-heavy-1.ogg"), 0.0), (part("body-fall-1.ogg", 0.5), 0.02),
                    (part("pain50.ogg", 0.8), 0.10)], -19),
        ("serious", [(part("hit-heavy-3.ogg"), 0.0), (part("crate-break-1.ogg", 0.45, crack), 0.01),
                     (part("pain100.ogg", 0.9), 0.14)], -16),
        ("fatal", [(part("hit-heavy-2.ogg"), 0.0), (part("body-fall-4.ogg", 0.8), 0.01),
                   (part("crate-break-1.ogg", 0.6, "asetrate=28800,aresample=48000"), 0.02),
                   (part("death.ogg", 0.9), 0.18)], -14),
    ]
    for name, parts, loudness in levels:
        b.write(hurt(parts, 2.0), f"body/hurt_{name}.ogg", loudness=loudness)
    # The glide: four 3 s gusts end to end, then made a seamless 11 s loop.
    wind = np.concatenate([part(f"wind-loop-{k}.ogg") for k in (1, 2, 3, 4)])
    b.write(loop(wind, 1.0), "body/glide_wind_loop.ogg", loudness=-20)


def water(b):
    """The river and the lakes: footfalls in the shallows, a swimmer's strokes, things going in, small and large, the
    water going by at the bank, and what one hears under it. All but the splashes' thump are recordings."""
    def part(name, gain=1.0, af=None, ch=1):
        x = decode(b.src(name), ch, af=af)
        return gain * x / (np.abs(x).max() + 1e-12)

    def mix(parts, seconds):
        out = np.zeros((int(seconds * SR), 1))
        for x, at in parts:
            place(out, x, at)
        return trim_tail(fade(out, 0.002, 0.05), -50)

    soft = "lowpass=f=5200"
    for k, wash in enumerate(("splash_12.ogg", "splash_03.ogg", "splash_14.ogg", "splash_02.ogg")):
        b.write(mix([(part(f"step-water-{k + 1}.ogg", 0.7), 0.0), (part(wash, 0.8, soft), 0.03)], 1.0),
                f"water/step_{k + 1}.ogg", loudness=-22)
    for k, pull in enumerate(("splash_11.ogg", "splash_08.ogg", "splash_13.ogg", "splash_15.ogg")):
        x = part(pull, 1.0, "asetrate=40800,aresample=48000,lowpass=f=3800")       # lower and longer than a hand's slap
        b.write(trim_tail(fade(x, 0.07, 0.15), -50), f"water/stroke_{k + 1}.ogg", loudness=-24)
    for k, wash in enumerate(("splash_07.ogg", "splash_05.ogg", "splash_01.ogg")):
        b.write(mix([(part(f"dive-splash-{k + 1}.ogg"), 0.0), (part(wash, 0.9, "asetrate=36000,aresample=48000,lowpass=f=6500"), 0.02),
                     (part("splash_11.ogg", 0.35, soft), 0.35)], 2.2), f"water/splash_{k + 1}.ogg", loudness=-17)
    for k, (name, rate) in enumerate((("splash_10.ogg", 48000), ("splash_02.ogg", 52000), ("splash_10.ogg", 38000))):
        b.write(mix([(part(name, 1.0, f"asetrate={rate},aresample=48000,lowpass=f=6000"), 0.0)], 1.0), f"water/plop_{k + 1}.ogg", loudness=-20)

    # The bank: three short loops of different lengths laid round a circle, so that they don't come together the same way
    # twice in it.
    n = 32 * SR
    bank = np.zeros((n, 2))
    for name, gain, p in (("loop_water_02.ogg", 0.8, 0.0), ("loop_water_01.ogg", 0.5, -0.6), ("loop_water_03.ogg", 0.55, 0.6)):
        x = loop(part(name, gain, "highpass=f=90,lowpass=f=4200"), 0.4)
        turns = max(1, round(n / len(x)))
        whole = np.tile(x[:, 0], turns)
        whole = np.interp(np.arange(n) * len(whole) / n, np.arange(len(whole)), whole, period=len(whole))     # a whole number of turns
        bank += pan(whole[:, None], p)
    b.write(bank, "water/river_loop.ogg", loudness=-22)

    # Under it: a low murmur, and bubbles far off.
    hum = loop(part("underwater.ogg", 1.0, "lowpass=f=420"), 0.6)
    bubbles = loop(part("loop_bubbles_02.ogg", 0.16, "asetrate=33600,aresample=48000,lowpass=f=700"), 0.5)
    n = 21 * SR
    under = np.zeros((n, 1))
    for x in (hum, bubbles):
        turns = max(1, round(n / len(x)))
        whole = np.tile(x[:, 0], turns)
        under[:, 0] += np.interp(np.arange(n) * len(whole) / n, np.arange(len(whole)), whole, period=len(whole))
    b.write(under, "water/under_loop.ogg", loudness=-22)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", default=os.path.join(here, "..", "assets", "audio"))
    ap.add_argument("--sources", default=os.path.join(os.path.expanduser("~"), ".cache", "eschaton-sounds"))
    ap.add_argument("--only", nargs="+", metavar="PART", help="build only these parts (the functions below: bells, boards, ...)")
    args = ap.parse_args()
    b = Builder(os.path.normpath(args.out), args.sources)
    parts = (footsteps, ambience, vehicles, mechanisms, cellar, boards, bells, voices, body, water)
    if args.only and set(args.only) - {p.__name__ for p in parts}:
        sys.exit("--only: one or more of " + ", ".join(p.__name__ for p in parts))
    for part in parts:
        if not args.only or part.__name__ in args.only:
            part(b)
    # No music: music/beat_one_loop.ogg was supplied by hand (attribution required; assets/audio/README.md).


if __name__ == "__main__":
    main()
