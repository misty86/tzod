"""Build the Four Bridges map and its matching Lua round layout."""
from pathlib import Path
import struct

LAST = 169
MID = LAST / 2
N, S, W, E = 1, 2, 3, 4
OPPOSITE = {N: S, S: N, W: E, E: W}
walls, doors, trees = set(), set(), set()
rooms = []
lanes = [12, 16, 20, 24]
spawns = [(27, y, 0) for y in lanes] + [(x, 27, 1.5708) for x in lanes]


def mirror(x, y):
    return LAST - x, LAST - y


def land(x, y):
    # Along the NW-SE axis, the two bases have broad fronts facing the centre.
    along = min(x+y, 2*LAST-x-y)
    across = abs(x-y)
    if 20 <= along <= 101 and across <= 64:
        return min(x, y, LAST-x, LAST-y) >= 4
    distance = abs(x+y-LAST)
    return distance <= 38 and across <= 34 and distance + across <= 60


def bridge(x, y):
    # Two long flanks and two shorter spans to the central island.
    along, across = x+y, abs(x-y)
    if 101 < along < 2*LAST-101:
        if abs(across-52) <= 9:
            return abs(across-52) == 9
        if across <= 11 and abs(along-LAST) > 38:
            return across == 11
    return None


def shore_wall(x, y):
    # Only the islands have parapets. The water between decks is open to fire.
    return any(land(x+dx, y+dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1))


def room(x, y, radius, sides, reward):
    rooms.append((x, y, reward))
    for px in range(int(x-radius), int(x+radius)+1):
        for py in range(int(y-radius), int(y+radius)+1):
            i, j = px-x, py-y
            if max(abs(i), abs(j)) != radius:
                continue
            side = (N if j < 0 else S) if abs(j) == radius else (W if i < 0 else E)
            if side in sides and min(abs(i), abs(j)) <= 2:
                doors.add((px, py))
            else:
                walls.add((px, py))


def pair(x, y, radius, sides, reward):
    room(x, y, radius, sides, reward)
    room(*mirror(x, y), radius, [OPPOSITE[s] for s in sides], reward)


# Five rooms per base, four around the central vault.
pair(46, 14, 5, [W, S], "gun1")
pair(14, 46, 5, [N, E], "pu_booster")
pair(62, 24, 5, [W, E], "pu_shield")
pair(24, 62, 5, [N, S], "pu_shock")
pair(38, 38, 5, [N, W], "pu_health")
pair(84, 62, 4, [W, S], "gun2")
pair(62, 84, 4, [N, E], "pu_booster")
room(MID, MID, 7.5, [N, S, W, E], "weap_gauss")

for p in [(4, 10), (5, 10), (4, 11), (10, 4), (10, 5), (11, 4),
          (17, 7), (7, 17), (25, 13), (13, 25), (30, 17), (17, 30),
          (38, 33), (33, 38), (47, 36), (36, 47)]:
    x, y = p
    for dx in range(2):
        for dy in range(2):
            tile = 2*x+dx, 2*y+dy
            trees.update([tile, mirror(*tile)])

# Each coordinate is the upper left corner of a two-by-two brick cache.
caches = [(12, 12), (52, 32), (32, 52), (70, 70), (96, 70)]
caches += [(LAST-1-x, LAST-1-y) for x, y in caches]

occupied = walls | trees | doors
assert len(occupied) == len(walls)+len(trees)+len(doors)
for x, y in caches:
    for i in range(2):
        for j in range(2):
            assert (x+i, y+j) not in occupied
            occupied.add((x+i, y+j))
for x, y, _ in rooms + spawns:
    assert (x, y) not in occupied
for p in occupied:
    assert land(*p), p


def lua(v):
    if isinstance(v, (list, tuple)):
        return "{" + ",".join(map(lua, v)) + "}"
    return repr(v)


def integer(n):
    return struct.pack("<i", n)


def string(t):
    b = t.encode("cp1251")
    return struct.pack("<H", len(b)) + b


def chunk(tag, data=b"", delta=0):
    return tag.encode() + integer(len(data)+delta) + data


def pos(x, y):
    return x*32+16, y*32+16


def build():
    water, deck, starts = [], [], []
    concrete = set(walls)
    for y in range(LAST+1):
        for x in range(LAST+1):
            if land(x, y):
                continue
            edge = bridge(x, y)
            if edge is None and shore_wall(x, y):
                concrete.add((x, y))
            elif edge is None:
                water.append(pos(x, y))
            else:
                deck.append((*pos(x, y), "concrete_wall3" if edge else "concrete_wall1", 1))
    for x, y, d in spawns:
        starts.append((*pos(x, y), 1, d, "four_bridges" if not starts else ""))
        starts.append((*pos(*mirror(x, y)), 2, d+3.141593, ""))

    init = f'require("four_bridges")((...),{LAST},{lua(lanes)},{lua(rooms)},{lua(sorted(doors))},{lua(caches)})'
    header = dict(width=LAST+1, height=LAST+1, type="deathmatch", theme="bridges",
                  desc="8 x 8 | 05:00 | 10", on_init=init)
    groups = [
        ("respawn_point", [("team", 1), ("dir", 2), ("name", 3)], starts),
        ("water", [], water),
        ("user_sprite", [("texture", 3), ("layer", 1)], deck),
        ("wall_concrete", [], [pos(*p) for p in sorted(concrete)]),
        ("wood", [], [pos(*p) for p in sorted(trees)])
    ]
    return pack_map(header, groups)


def pack_map(header, groups):
    data = bytearray(chunk("hdr{"))
    for key, v in header.items():
        typ = 1 if isinstance(v, int) else 3
        data += chunk("attr", integer(typ)+string(key)+(integer(v) if typ == 1 else string(v)), -4)
    data += chunk("}hdr")
    for idx, (kind, extra, rows) in enumerate(groups):
        fields = [("x", 2), ("y", 2)] + extra
        schema = b"".join(integer(t)+string(n) for n, t in fields)
        data += chunk("dfn:", string(kind)+integer(len(fields))+schema)
        for row in rows:
            values = [integer(v) if t == 1 else struct.pack("<f", v) if t == 2 else string(v)
                      for (_, t), v in zip(fields, row)]
            data += chunk("obj:", integer(idx)+b"".join(values))
    return data


if __name__ == "__main__":
    path = Path(__file__).resolve().parents[1] / "data/maps/4 моста.map"
    path.write_bytes(build())
