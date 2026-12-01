#include "../dynamics/SupportFrameCore.h"

#include <cstdio>
#include <cstdlib>

//reads a capacity, a count and that many x y z hull vertices in game units, prints the
//underside corners the support frame chooses from them, one per line
int main()
{
	int capacity = 0, count = 0;
	if (std::scanf("%d %d", &capacity, &count) != 2 || capacity <= 0 || count < 0 || count > 256) return 1;
	static float points[256][3];
	for (int i = 0; i < count; i++)
		if (std::scanf("%f %f %f", &points[i][0], &points[i][1], &points[i][2]) != 3) return 1;
	static float out[256][3];
	int chosen = SupportFrameCore::BottomPoints(points, count, out, capacity > 256 ? 256 : capacity);
	for (int i = 0; i < chosen; i++) std::printf("%.4f %.4f %.4f\n", out[i][0], out[i][1], out[i][2]);
	return 0;
}
