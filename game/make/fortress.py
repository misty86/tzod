"""Build the Fortress Defense map."""
from pathlib import Path

from four_bridges import lua, pack_map, pos


WIDTH, HEIGHT = 156, 110
CORE = (17, 55)
BRIDGE_ROWS = (27, 55, 83)
CHANNELS = ((42, 53), (102, 113))
ROOMS = [
    (65, 17, "weap_rockets"), (89, 17, "pu_shield"),
    (65, 40, "pu_health"), (89, 40, "weap_cannon"),
    (65, 69, "pu_booster"), (89, 69, "weap_plazma"),
    (65, 94, "weap_gauss"), (89, 94, "pu_health"),
]


def island(x, y, left, right, top, bottom):
    dx, dy = min(x - left, right - x), min(y - top, bottom - y)
    return dx >= 0 and dy >= 0 and dx + dy >= 5


def land(x, y):
    return (island(x, y, 4, 41, 7, 102) or
            island(x, y, 54, 101, 4, 105) or
            island(x, y, 114, 151, 7, 102))


def bridge(x, y):
    return any(left <= x <= right for left, right in CHANNELS) and any(
        abs(y - row) <= 4 for row in BRIDGE_ROWS)


def build():
    water, deck, starts = [], [], []
    concrete, doors = set(), set()

    for x in range(9, 38):
        concrete.update(((x, 16), (x, 95)))
    for y in range(17, 95):
        concrete.add((9, y))
        if all(abs(y - row) > 3 for row in BRIDGE_ROWS):
            concrete.add((37, y))

    for x, y, _ in ROOMS:
        for dx in range(-4, 5):
            for dy in range(-4, 5):
                if max(abs(dx), abs(dy)) != 4:
                    continue
                position = (x + dx, y + dy)
                if abs(dx) == 4 and abs(dy) <= 1:
                    doors.add(position)
                else:
                    concrete.add(position)

    # Three crossings over each channel. Only the shoreline is collidable.
    for y in range(HEIGHT):
        for x in range(WIDTH):
            if land(x, y):
                continue
            if bridge(x, y):
                edge = any(abs(y - row) == 4 for row in BRIDGE_ROWS)
                deck.append((*pos(x, y), "concrete_wall3" if edge else "concrete_wall1", 1))
            elif any(land(x + dx, y + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
                concrete.add((x, y))
            else:
                water.append(pos(x, y))

    for x in (26, 32):
        for y in (24, 43, 68, 87):
            starts.append((*pos(x, y), 1, 0, "fortress_spawn" if not starts else ""))
    for x in (133, 141):
        for y in (24, 43, 68, 87):
            starts.append((*pos(x, y), 2, 3.141593, ""))

    header = dict(width=WIDTH, height=HEIGHT, type="deathmatch", theme="bridges",
                  desc="8 x 8 | 05:00",
                  on_init=f'require("fortress")({lua(CORE)},{lua(ROOMS)},{lua(sorted(doors))})')
    return pack_map(header, [
        ("respawn_point", [("team", 1), ("dir", 2), ("name", 3)], starts),
        ("water", [], water),
        ("user_sprite", [("texture", 3), ("layer", 1)], deck),
        ("wall_concrete", [], [pos(*p) for p in sorted(concrete)]),
    ])


if __name__ == "__main__":
    path = Path(__file__).resolve().parents[1] / "data/maps/Защита крепости.map"
    path.write_bytes(build())
