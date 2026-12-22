// The original's road traffic rules (UFO2P.EXE 0x32000, 0x32190, 0x324b0) against the original's
// own code run in an emulator over 3000 random sets of vehicle records
// (tools/re/roadtraffic_golden.py, tests/roadtraffic_golden.inc).
#include "game/state/city/roadtraffic.h"
#include <algorithm>
#include <cstdio>
#include <vector>

using namespace OpenApoc;

namespace
{
struct Raw
{
	int inuse, onroad, city, cx, cy, cz, nx, ny, nz, route, progress, heading, speed, nextRoute,
	    nextHeading, full, aim, held, slot;
};
struct Result
{
	int ret, aim, held;
};
struct Case
{
	int junction;
	Raw subject;
	std::vector<Raw> others;
	Result res[4];
};

const Case cases[] = {
#include "roadtraffic_golden.inc"
};

RoadTrafficVehicle convert(const Raw &r)
{
	RoadTrafficVehicle v;
	v.slot = r.slot;
	v.active = r.inuse == 0;
	v.onRoad = r.onroad == -1;
	v.city = r.city;
	v.tile = {r.cx, r.cy, r.cz};
	v.nextTile = {r.nx, r.ny, r.nz};
	v.route = r.route;
	v.progress = r.progress;
	v.heading = r.heading;
	v.speed = r.speed;
	v.nextRoute = r.nextRoute;
	v.nextHeading = r.nextHeading;
	v.fullSpeed = r.full;
	v.aimSpeed = r.aim;
	v.held = r.held != 0;
	return v;
}

// The vehicles in the order of the original's records, which is the order its rules look at them
// in; 'subject' is where the one under test is
std::vector<RoadTrafficVehicle> world(const Case &c, size_t &subject)
{
	std::vector<RoadTrafficVehicle> all = {convert(c.subject)};
	for (auto &o : c.others)
	{
		all.push_back(convert(o));
	}
	std::sort(all.begin(), all.end(),
	          [](const RoadTrafficVehicle &a, const RoadTrafficVehicle &b) { return a.slot < b.slot; });
	for (size_t i = 0; i < all.size(); i++)
	{
		if (all[i].slot == c.subject.slot)
		{
			subject = i;
		}
	}
	return all;
}

int failures = 0;
int checked = 0;

void expect(const Case &c, int index, const char *name, const Result &want, bool ret,
            const RoadTrafficVehicle &v)
{
	checked++;
	if ((ret ? 1 : 0) != want.ret || v.aimSpeed != want.aim || (v.held ? 1 : 0) != want.held)
	{
		if (failures++ < 12)
		{
			printf("case %d %s: got return %d, speed %d, held %d; the original %d, %d, %d\n", index,
			       name, ret ? 1 : 0, v.aimSpeed, v.held ? 1 : 0, want.ret, want.aim, want.held);
		}
	}
	(void)c;
}
} // namespace

int main()
{
	int held = 0;
	for (size_t n = 0; n < sizeof(cases) / sizeof(cases[0]); n++)
	{
		auto &c = cases[n];
		auto isJunction = [&](Vec3<int>) { return c.junction != 0; };
		{
			size_t me = 0;
			auto all = world(c, me);
			bool r = RoadTraffic::queue(all, me);
			expect(c, (int)n, "queue (0x32000)", c.res[0], r, all[me]);
		}
		{
			size_t me = 0;
			auto all = world(c, me);
			bool r = RoadTraffic::follow(all, me, c.junction != 0);
			expect(c, (int)n, "follow (0x32190)", c.res[1], r, all[me]);
		}
		{
			size_t me = 0;
			auto all = world(c, me);
			bool r = RoadTraffic::enter(all, me, c.junction != 0);
			expect(c, (int)n, "enter (0x324b0)", c.res[2], r, all[me]);
		}
		{
			size_t me = 0;
			auto all = world(c, me);
			RoadTraffic::update(all, me, isJunction);
			held += all[me].held ? 1 : 0;
			expect(c, (int)n, "all (0x31fd0)", c.res[3], c.res[3].ret != 0, all[me]);
		}
	}
	printf("%d results compared, %d differ (%d cases held a vehicle up)\n", checked, failures,
	       held);
	return failures ? 1 : 0;
}
