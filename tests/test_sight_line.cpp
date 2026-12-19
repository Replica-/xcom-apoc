// Checks walkSightLine against TACP.EXE's sight line (0x73780): tools/re/sightline_golden.py runs the
// original routine in an emulator over a made-up world and writes sightline_golden.inc, and this
// runs the same lines over the same world and expects the same outcome and cost.
#include "framework/logger.h"
#include "game/state/tilemap/sightline.h"
#include <cstdint>
#include <cstdio>

using namespace OpenApoc;

namespace
{
const int NX = 5, NY = 4, NZ = 3;

uint32_t H(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
	uint32_t h = (a * 73856093u) ^ (b * 19349663u) ^ (c * 83492791u) ^ (d * 2654435761u) ^
	             (e * 97531u);
	h ^= h >> 15;
	h *= 0x2c1b3c6du;
	h ^= h >> 12;
	h *= 0x297a2d39u;
	h ^= h >> 15;
	return h;
}

int slotId(int tx, int ty, int tz, int layer, int slot)
{
	uint32_t v = H(tx, ty, tz, layer, slot) % 1000;
	if (v < 992)
	{
		return 0;
	}
	return 1 + (v * 7919 + slot) % 255;
}

bool bitOf(int k, int vx, int vy) { return H(k, vx, vy, 7, 7) % 100 < 80; }

int hazardCost(int tx, int ty, int tz)
{
	uint32_t v = H(tx, ty, tz, 99, 99) % 100;
	if (v >= 30)
	{
		return SIGHT_NO_HAZARD;
	}
	int kind = v % 4;
	int density = H(tx, ty, tz, 98, 98) % 20 + 1;
	switch (kind)
	{
		case 0:
			return density * 8;
		case 1:
		case 3:
			return density * 4;
		default:
			return SIGHT_FIRE;
	}
}

bool isSet(Vec3<int> p)
{
	int tx = p.x / 24, ty = p.y / 24, tz = p.z / 40;
	int layer = (p.z % 40) / 2;
	for (int slot = 0; slot < 4; slot++)
	{
		int id = slotId(tx, ty, tz, layer, slot);
		if (id != 0 && bitOf(id, p.x % 24, p.y % 24))
		{
			return true;
		}
	}
	return false;
}

struct Golden
{
	int x0, y0, z0, x1, y1, z1, cloaked, psimorph, reached, cost, tx, ty, tz;
};

const Golden golden[] = {
#include "sightline_golden.inc"
};
} // namespace

int main(int, char **)
{
	int failures = 0, reached = 0, blocked = 0, ran = 0;
	for (auto &g : golden)
	{
		auto r = walkSightLine(
		    {g.x0, g.y0, g.z0}, {g.x1, g.y1, g.z1}, {NX, NY, NZ}, g.cloaked ? 600 : 0,
		    g.psimorph ? 1800 : 1200, isSet,
		    [](Vec3<int> t) { return hazardCost(t.x, t.y, t.z); }, true);
		ran++;
		reached += r.reached ? 1 : 0;
		blocked += r.blocked ? 1 : 0;
		bool same = (r.reached ? 1 : 0) == g.reached;
		// Where the original stops it keeps the cost; a line that ended at once has none
		bool sameplace = true;
		if (!(g.x0 == g.x1 && g.y0 == g.y1 && g.z0 == g.z1))
		{
			same = same && r.cost == g.cost;
			if (r.blocked && !r.reached)
			{
				sameplace = r.hitTile == Vec3<int>{g.tx, g.ty, g.tz};
			}
		}
		if (!same || !sameplace)
		{
			failures++;
			if (failures <= 10)
			{
				LogError("Line {0},{1},{2} to {3},{4},{5} (cloaked {6}, psimorph {7}): expected "
				         "reached {8}, cost {9}, tile {10},{11},{12}; got reached {13}, cost {14}, "
				         "blocked {15}, tile {16},{17},{18}",
				         g.x0, g.y0, g.z0, g.x1, g.y1, g.z1, g.cloaked, g.psimorph, g.reached,
				         g.cost, g.tx, g.ty, g.tz, (int)r.reached, r.cost, (int)r.blocked,
				         r.hitTile.x, r.hitTile.y, r.hitTile.z);
				for (auto &t : r.tiles)
				{
					LogError("  tile {0},{1},{2} cost {3}", t.x, t.y, t.z, hazardCost(t.x, t.y, t.z));
				}
			}
		}
	}
	LogInfo("{0} lines, {1} reached, {2} blocked, {3} differ", ran, reached, blocked, failures);
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
