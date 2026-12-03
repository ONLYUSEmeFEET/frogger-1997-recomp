"""Authoritative retail PS1 Frogger (1997) map catalog verified against src/game/LIBRARY.H and SELECT.C."""

from dataclasses import dataclass
from typing import List


@dataclass(frozen=True)
class MapEntry:
    map_id: int
    code: str
    zone: str
    is_mp: bool = False
    is_dark: bool = False  # Dark cave levels naturally have lower average luma


RETAIL_SP_MAPS: List[MapEntry] = [
    # Original / Retro (5)
    MapEntry(24, "ORG1", "Original"),
    MapEntry(25, "ORG2", "Original"),
    MapEntry(26, "ORG3", "Original"),
    MapEntry(27, "ORG4", "Original"),
    MapEntry(28, "ORG5", "Original"),
    # Suburbia (5)
    MapEntry(48, "SUB1", "Suburbia"),
    MapEntry(49, "SUB2", "Suburbia"),
    MapEntry(50, "SUB3", "Suburbia"),
    MapEntry(51, "SUB4", "Suburbia"),
    MapEntry(52, "SUB5", "Suburbia"),
    # Forest (2)
    MapEntry(12, "FOR1", "Forest"),
    MapEntry(13, "FOR2", "Forest"),
    # Volcano / Industrial (3)
    MapEntry(54, "VOL1", "Volcano"),
    MapEntry(56, "VOL3", "Volcano"),
    MapEntry(55, "VOL2", "Volcano"),
    # Caves (3) - CAV3/CAV4 have cave darkness lighting
    MapEntry(0, "CAV1", "Caves", is_dark=True),
    MapEntry(2, "CAV3", "Caves", is_dark=True),
    MapEntry(3, "CAV4", "Caves", is_dark=True),
    # Sky (4)
    MapEntry(42, "SKY1", "Sky"),
    MapEntry(43, "SKY2", "Sky"),
    MapEntry(44, "SKY3", "Sky"),
    MapEntry(45, "SKY4", "Sky"),
    # Swamp / Sewer (5)
    MapEntry(36, "SWP1", "Swamp"),
    MapEntry(37, "SWP2", "Swamp"),
    MapEntry(38, "SWP3", "Swamp"),
    MapEntry(39, "SWP4", "Swamp"),
    MapEntry(40, "SWP5", "Swamp"),
    # Desert (5)
    MapEntry(6, "DES1", "Desert"),
    MapEntry(7, "DES2", "Desert"),
    MapEntry(8, "DES3", "Desert"),
    MapEntry(9, "DES4", "Desert"),
    MapEntry(10, "DES5", "Desert"),
    # Jungle (1)
    MapEntry(18, "JUN1", "Jungle"),
]

RETAIL_MP_MAPS: List[MapEntry] = [
    MapEntry(29, "ORGM", "Original", is_mp=True),
    MapEntry(53, "SUBM", "Suburbia", is_mp=True),
    MapEntry(17, "FORM", "Forest", is_mp=True),
    MapEntry(59, "VOLM", "Volcano", is_mp=True),
    MapEntry(23, "JUNM", "Jungle", is_mp=True),
]

ALL_RETAIL_MAPS: List[MapEntry] = RETAIL_SP_MAPS + RETAIL_MP_MAPS

# Restored Mode additional playable levels (10th World + 4 Cut MP maps from SELECT.C)
RESTORED_EXTRA_MAPS: List[MapEntry] = [
    MapEntry(30, "ARN1", "Restored"),
    MapEntry(60, "ISL", "Restored"),
    MapEntry(61, "QB", "Restored"),
    MapEntry(5, "CAVM", "Caves", is_mp=True, is_dark=True),
    MapEntry(11, "DESM", "Desert", is_mp=True),
    MapEntry(41, "SWPM", "Swamp", is_mp=True),
    MapEntry(47, "SKYM", "Sky", is_mp=True),
]

ALL_RESTORED_MAPS: List[MapEntry] = ALL_RETAIL_MAPS + RESTORED_EXTRA_MAPS

QUICK_MAP_CODES = {"ORG1", "SUB1", "FOR1", "VOL3", "CAV1", "CAV3", "SKY1", "SWP1", "DES1", "JUN1", "ORGM"}
QUICK_RETAIL_MAPS: List[MapEntry] = [m for m in ALL_RETAIL_MAPS if m.code in QUICK_MAP_CODES]
QUICK_RESTORED_CODES = {"CAV3", "ARN1", "ISL", "QB", "CAVM"}
QUICK_RESTORED_MAPS: List[MapEntry] = [m for m in ALL_RESTORED_MAPS if m.code in QUICK_RESTORED_CODES]
