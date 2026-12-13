"""Build the 4 Bridges terrain and its matching Lua room and cache layout."""
from pathlib import Path
import struct

LAST = 104
MID = LAST // 2
N, S, W, E = 1, 2, 3, 4
OPPOSITE = {N: S, S: N, W: E, E: W}
walls, trees, gates = set(), set(), set()
rooms = []
# One of each pair. The Lua script mirrors the block and its secret.
caches = [(2, 2), (18, 2), (2, 18), (47, 6), (34, 20),
          (6, 47), (20, 34), (73, 23), (87, 4), (40, 40)]


def mirror(x, y):
    return LAST - x, LAST - y


def land(x, y):
    # Base islands, two fortified junctions, centre and four bridge forts.
    for a, b, r, cut in [(12, 12, 10, 0), (87, 17, 15, 3), (MID, MID, 15, 3),
                         (42, 15, 11, 2), (15, 42, 11, 2)]:
        for cx, cy in [(a, b), mirror(a, b)]:
            dx, dy = abs(x - cx), abs(y - cy)
            if max(dx, dy) <= r and dx + dy <= 2*r - cut:
                return True
    return False


def bridge(x, y):
    # Offset the two spans so that the fort interrupts long sightlines.
    for a, b in [(x, y), mirror(x, y)]:
        for u, v in [(a, b), (b, a)]:
            for start, end, axis in [(12, 42, 12), (42, 87, 18)]:
                if start < u < end and abs(v - axis) <= 2:
                    return abs(v - axis) == 2
    if 17 < x < 87 and abs(x + y - LAST) <= 4:
        return abs(x + y - LAST) == 4
    return None


def room(x, y, radius, sides, reward=None, material="wall_brick"):
    # The same sides cut the static concrete and place the breakable doors.
    for i in range(-radius, radius+1):
        for j in range(-radius, radius+1):
            if max(abs(i), abs(j)) != radius:
                continue
            side = (N if j < 0 else S) if abs(j) == radius else (W if i < 0 else E)
            if side in sides and min(abs(i), abs(j)) <= 1:
                if reward:
                    gates.add((x+i, y+j))
            else:
                walls.add((x+i, y+j))
    if reward:
        rooms.append((x, y, radius, sides, material, reward))


def pair(x, y, radius, sides, reward=None, material="wall_brick"):
    room(x, y, radius, sides, reward, material)
    room(*mirror(x, y), radius, [OPPOSITE[s] for s in sides], reward, material)


pair(12, 12, 6, [S, E])
pair(39, 7, 3, [S], "eastA")
pair(45, 22, 3, [N], "eastB", "crate")
pair(7, 39, 3, [E], "southA", "crate")
pair(22, 45, 3, [W], "southB")
pair(78, 8, 3, [S], "gun3")
pair(96, 26, 3, [W], "gun4", "crate")
pair(86, 18, 4, [W, S], "pu_booster")
pair(96, 8, 3, [W, S], "pu_health", "crate")
pair(41, 52, 2, [N], "pu_health")
pair(52, 41, 2, [W], "pu_booster", "crate")
room(MID, MID, 5, [N, S, W, E], "weap_gauss")

for x, y, dx, dy, length in [
    (19, 8, 1, 0, 2), (8, 19, 0, 1, 2), (44, 11, 0, 1, 3), (11, 44, 1, 0, 3),
    (50, 22, 1, 0, 3), (22, 50, 0, 1, 3), (75, 14, 1, 0, 3), (90, 28, 0, 1, 3),
    (80, 21, 0, 1, 3), (93, 16, 1, 0, 4), (85, 10, 1, 0, 3),
    (45, 45, 1, 0, 3), (45, 46, 0, 1, 2), (39, 57, 1, 0, 3), (57, 39, 0, 1, 3)
]:
    for k in range(length):
        p = x+k*dx, y+k*dy
        walls.update([p, mirror(*p)])

for p in [(4, 9), (3, 10), (9, 4), (10, 3), (20, 19), (20, 20), (19, 20),
          (33, 7), (34, 8), (39, 24), (40, 24), (51, 12), (50, 13),
          (7, 33), (8, 34), (24, 39), (24, 40), (12, 51), (13, 50),
          (73, 12), (74, 13), (78, 27), (79, 28), (81, 29), (91, 13),
          (98, 20), (99, 19), (100, 19), (82, 5), (83, 6),
          (41, 46), (42, 46), (46, 40), (46, 41), (55, 62), (56, 63)]:
    trees.update([p, mirror(*p)])

occupied = walls | trees | gates
assert len(occupied) == len(walls)+len(trees)+len(gates)
for x, y in caches:
    for i in range(4):
        for j in range(4):
            for p in [(x+i, y+j), mirror(x+i, y+j)]:
                assert p not in occupied, p
                occupied.add(p)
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
    water, deck, spawns = [], [], []
    for y in range(LAST+1):
        for x in range(LAST+1):
            if land(x, y):
                continue
            edge = bridge(x, y)
            if edge is None:
                water.append(pos(x, y))
            else:
                deck.append((*pos(x, y), "concrete_wall3" if edge else "concrete_wall1", 1))
    for x, y, d in [(12, 10, 0), (12, 14, 0), (10, 12, 1.5708), (14, 12, 1.5708)]:
        spawns.append((*pos(x, y), 1, d, "four_bridges" if not spawns else ""))
        spawns.append((*pos(*mirror(x, y)), 2, d+3.141593, ""))

    init = f'require("four_bridges")((...),{LAST},{lua(rooms)},{lua(caches)})'
    data = bytearray(chunk("hdr{"))
    header = dict(width=LAST+1, height=LAST+1, type="deathmatch", desc="4 x 4 | 05:00 | 10", on_init=init)
    for key, v in header.items():
        typ = 1 if isinstance(v, int) else 3
        data += chunk("attr", integer(typ)+string(key)+(integer(v) if typ == 1 else string(v)), -4)
    data += chunk("}hdr")
    groups = [
        ("respawn_point", [("team", 1), ("dir", 2), ("name", 3)], spawns),
        ("water", [], water),
        ("user_sprite", [("texture", 3), ("layer", 1)], deck),
        ("wall_concrete", [], [pos(*p) for p in sorted(walls)]),
        ("wood", [], [pos(*p) for p in sorted(trees)])
    ]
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
