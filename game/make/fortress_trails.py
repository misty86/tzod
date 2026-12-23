"""Generate the second fortress map. Coordinates are tile centres."""
from collections import deque
from pathlib import Path

from four_bridges import lua, pack_map, pos

W, H, MID = 164, 113, 56
CORE = (24, MID)
GATES = (16, 37, MID, 75, 96)
NAME = "Крепость - Тайные тропы"
walls, bricks, water, deck, wood = set(), set(), set(), set(), set()
loot, starts = [], []


def rect(x, y, right, bottom):
    return {(i, j) for i in range(x, right+1) for j in range(y, bottom+1)}


def pair(x, y, right, bottom, target=walls):
    target.update(rect(x, y, right, bottom), rect(x, 2*MID-bottom, right, 2*MID-y))


# Chamfered coastline and a continuous moat. All five decks have solid
# parapets so the side crossings cannot be swept from the central bridge.
for x in range(W):
    for y in range(H):
        d = min(x, W-1-x)
        e = min(y, H-1-y)
        if min(d, e) < 3 or d+e < 14:
            water.add((x, y))
        elif min(d, e) == 3 or d+e == 14:
            walls.add((x, y))
        elif 51 <= x <= 61:
            gap = min(abs(y-g)-(5 if g == MID else 4) for g in GATES)
            if gap < 0:
                deck.add((x, y))
            elif gap == 0 or x in (51, 61):
                walls.add((x, y))
            else:
                water.add((x, y))

# Keep with a straight gate, two side gates, north and south breaches,
# and a narrow rear entrance accessible from either covered outer road.
pair(13, 29, 20, 30)
pair(28, 29, 42, 30)
pair(13, 30, 14, 52)
pair(41, 31, 42, 33)
pair(41, 41, 42, 51)
pair(31, 42, 35, 44)
pair(18, 38, 21, 40)
pair(33, 50, 37, 51)
pair(11, 25, 16, 26)
pair(32, 19, 50, 20)
pair(35, 21, 36, 24)
pair(16, 11, 26, 12)
pair(46, 44, 50, 45)

# Outer roads: alternate the side of each chicane. Leave multiple
# connections to the inner lanes instead of making a series of dead ends.
for block in [
    (62,21,79,22), (78,14,79,21), (67,9,71,10),
    (87,6,88,14), (87,14,97,15), (96,22,115,23),
    (109,12,110,21), (121,8,134,9), (133,10,134,17),
    (124,21,142,22), (143,15,144,16),
    # Broken inner line, with two offset alleys and several firing corners.
    (67,29,70,34), (69,33,76,34), (82,27,83,40),
    (83,39,89,40), (92,30,99,31), (99,31,100,36),
    (110,32,111,44), (104,43,109,44), (119,29,126,30),
    (125,31,126,37), (134,37,142,38), (134,38,135,44),
    # Recesses to duck into along the main road.
    (62,45,73,46), (72,46,73,51), (82,49,94,50),
    (93,44,94,48), (103,51,109,52), (119,45,120,50),
    (120,49,129,50), (141,48,144,50)
]:
    pair(*block)

# Destructible shortcuts in side alleys. fortress.lua restores them,
# the objective casing and all single-use rewards on each new round.
for block in [(73,22,76,22), (83,32,83,35), (110,15,110,18), (125,32,125,35)]:
    cells = rect(*block)
    cells |= {(x, 2*MID-y) for x,y in cells}
    walls -= cells
    bricks |= cells

for block in [(29,8,31,10), (6,34,8,37), (46,7,48,9), (64,25,66,26),
              (89,24,91,26), (104,6,106,8), (117,35,119,37),
              (138,26,140,28), (152,8,154,10), (95,39,96,40)]:
    pair(*block, wood)

loot = [
    (19,45,"pu_health"), (19,67,"pu_health"),
    (37,33,"weap_cannon"), (37,79,"weap_rockets"),
    (25,20,"pu_shield"), (25,92,"pu_booster"),
    (69,18,"pu_health"), (69,94,"pu_health"),
    (76,43,"pu_booster"), (76,69,"pu_booster"),
    (92,10,"weap_plazma"), (92,102,"weap_ripper"),
    (104,38,"weap_rockets"), (104,74,"weap_cannon"),
    (31,35,"pu_shield"), (31,77,"pu_shield"),
    (74,56,"weap_gauss")
]
for x in (27, 38):
    for y in (37, 47, 65, 75):
        starts.append((*pos(x,y), 1, 0, "fortress_spawn" if not starts else ""))
for x,y in [(150,16),(157,16),(151,37),(150,56),(157,56),(151,75),(150,96),(157,96)]:
    starts.append((*pos(x,y), 2, 3.141593, "fortress_trails" if len(starts)==8 else ""))


def validate():
    casing = rect(20,52,28,60)
    occupied = set()
    for group in (walls, water, deck, wood, bricks, casing):
        assert not occupied & group, occupied & group
        occupied |= group
    points = [(x//32,y//32) for x,y,*_ in starts] + [(x,y) for x,y,_ in loot]
    assert len(set(points)) == len(points)
    assert not set(points) & occupied
    # Conservative three-tile-wide clearance, with all shortcuts closed.
    blocked = {(x+dx,y+dy) for x,y in walls|water|bricks|casing
               for dx in (-1,0,1) for dy in (-1,0,1)}
    assert not blocked & rect(30,MID,157,MID)
    for gate in GATES:
        queue = deque([(150, MID)])
        seen = set(queue)
        while queue:
            x,y = queue.popleft()
            for p in ((x+1,y),(x-1,y),(x,y+1),(x,y-1)):
                if p in seen or p in blocked or (p[0] == 56 and abs(p[1]-gate)>3):
                    continue
                seen.add(p)
                queue.append(p)
        assert set(points) <= seen, (gate, set(points)-seen)
        assert {(17,56),(24,49),(24,63),(31,56)} <= seen


def build():
    validate()
    header = dict(width=W, height=H, type="deathmatch", theme="bridges",
                  desc="8 x 8 | 05:00 | 5 routes",
                  on_init=f'require("fortress")({lua(CORE)},{lua(loot)},{lua(sorted(bricks))})')
    return pack_map(header, [
        ("respawn_point", [("team",1),("dir",2),("name",3)], starts),
        ("water", [], [pos(*p) for p in sorted(water)]),
        ("user_sprite", [("texture",3),("layer",1)],
         [(*pos(*p),"concrete_wall1",1) for p in sorted(deck)]),
        ("wall_concrete", [], [pos(*p) for p in sorted(walls)]),
        ("wood", [], [pos(*p) for p in sorted(wood)])
    ])


if __name__ == "__main__":
    (Path(__file__).resolve().parents[1] / "data/maps" / (NAME+".map")).write_bytes(build())
