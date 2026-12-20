"""
tree_species.py  --  the five park and forest trees, as data.

Shared by forma_trees.py (which models them) and place_trees.py (which plants
them), so a tree's size, trunk and look come from one place. Every dimension is
for scale 1.0 in metres; the placer scales each instance by 0.8-1.2 or so.

Tree-local axes: x, y horizontal, z up, origin where the trunk meets the ground.
"""

from dataclasses import dataclass, field


@dataclass(frozen=True)
class Species:
    name: str                   # file and manifest key
    label: str
    height: float               # top of the crown
    crown_radius: float         # widest horizontal reach of the foliage
    crown_base: float           # lowest foliage, roughly; also where the trunk's clear stem ends
    crown_centre: float         # height of the crown envelope's centre
    crown_half_height: float    # vertical semi-axis of the crown envelope
    shape: str                  # dome | oval | narrow | vase | tiers
    trunk_radius: float         # just above the root flare
    split: float                # height where the trunk divides into limbs; 0 = central leader
    limbs: int                  # limbs from the split, or branches off the leader
    limb_tilt: tuple            # limb angle from vertical, degrees (min, max)
    stems: int = 1              # trunks from the ground (multi-stemmed when > 1)
    clumps: int = 30            # foliage masses
    clump_radius: tuple = (1.6, 2.2)
    clump_squash: float = 1.0   # vertical scale of a foliage mass (< 1 flat, > 1 drooping)
    lumps: int = 4              # small masses on each clump's outer face (LOD0/1 detail)
    bark: tuple = (0.33, 0.29, 0.25)
    leaf: tuple = (0.28, 0.44, 0.14)
    leaf_alt: tuple = None      # second foliage colour, mixed in per clump
    leaf_alt_share: float = 0.0
    shadow: float = 0.85        # fraction of the column's light the crown stops
    seed: int = 1
    # Where the placer may put it. Weights are relative within each setting.
    park_weight: float = 1.0
    forest_weight: float = 1.0
    collision_height: float = field(default=0.0)   # trunk collider; 0 = up to crown_base

    @property
    def collider_height(self):
        return self.collision_height or self.crown_base


SPECIES = [
    # Broad, heavy dome on a short trunk that splits into crooked limbs.
    Species("oak", "English oak", height=17.0, crown_radius=8.0, crown_base=4.0,
            crown_centre=10.6, crown_half_height=6.4, shape="dome",
            trunk_radius=0.62, split=3.0, limbs=5, limb_tilt=(38, 62),
            clumps=36, clump_radius=(1.9, 2.6), lumps=4,
            bark=(0.27, 0.24, 0.21), leaf=(0.20, 0.32, 0.11),
            leaf_alt=(0.27, 0.36, 0.12), leaf_alt_share=0.3,
            shadow=0.88, seed=11, park_weight=1.0, forest_weight=1.6),
    # Dense rounded oval round a leader that runs most of the way up.
    Species("sugar_maple", "Sugar maple", height=18.0, crown_radius=6.2, crown_base=4.2,
            crown_centre=11.2, crown_half_height=7.0, shape="oval",
            trunk_radius=0.40, split=0.0, limbs=9, limb_tilt=(42, 60),
            clumps=34, clump_radius=(1.6, 2.2), lumps=4,
            bark=(0.36, 0.33, 0.29), leaf=(0.27, 0.45, 0.12),
            leaf_alt=(0.36, 0.50, 0.13), leaf_alt_share=0.25,
            shadow=0.9, seed=23, park_weight=1.0, forest_weight=1.4),
    # Japanese maple: small, multi-stemmed, red, in flat layers.
    Species("red_maple", "Japanese maple", height=7.0, crown_radius=4.6, crown_base=1.6,
            crown_centre=4.4, crown_half_height=2.7, shape="tiers",
            trunk_radius=0.16, split=0.0, limbs=6, limb_tilt=(30, 55), stems=3,
            clumps=26, clump_radius=(1.0, 1.5), clump_squash=0.6, lumps=3,
            bark=(0.32, 0.27, 0.25), leaf=(0.56, 0.09, 0.07),
            leaf_alt=(0.40, 0.06, 0.07), leaf_alt_share=0.35,
            shadow=0.8, seed=37, park_weight=0.9, forest_weight=0.15),
    # Silver birch: tall, slender, white, a narrow and open crown of hanging masses.
    Species("birch", "Silver birch", height=17.5, crown_radius=3.6, crown_base=5.0,
            crown_centre=11.4, crown_half_height=6.2, shape="narrow",
            trunk_radius=0.21, split=0.0, limbs=10, limb_tilt=(55, 80),
            clumps=26, clump_radius=(0.9, 1.3), clump_squash=1.45, lumps=3,
            bark=(0.86, 0.85, 0.80), leaf=(0.42, 0.56, 0.18),
            leaf_alt=(0.52, 0.60, 0.20), leaf_alt_share=0.3,
            shadow=0.62, seed=41, park_weight=1.0, forest_weight=1.2),
    # Flowering cherry: low vase of spreading limbs under a wide, flat-topped crown of blossom.
    Species("cherry", "Flowering cherry", height=8.2, crown_radius=5.4, crown_base=2.3,
            crown_centre=5.6, crown_half_height=2.7, shape="vase",
            trunk_radius=0.30, split=1.7, limbs=5, limb_tilt=(35, 55),
            clumps=30, clump_radius=(1.3, 1.8), clump_squash=0.85, lumps=4,
            bark=(0.30, 0.22, 0.20), leaf=(0.96, 0.72, 0.80),
            leaf_alt=(0.99, 0.88, 0.91), leaf_alt_share=0.35,
            shadow=0.75, seed=53, park_weight=1.1, forest_weight=0.15),
]

SPECIES_INDEX = {s.name: i for i, s in enumerate(SPECIES)}
