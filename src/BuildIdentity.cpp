#include "BuildIdentity.h"
#include <cstdio>

#define DRIVABLES_STRINGIFY_INNER(value) #value
#define DRIVABLES_STRINGIFY(value) DRIVABLES_STRINGIFY_INNER(value)

namespace Drivables::BuildIdentity {
	void Write()
	{
#ifdef DRIVABLES_COPY_ID
		FILE* file = fopen("new_vegas_drivables_build.log", "w");
		if (!file) return;
		fprintf(file, "New Vegas Drivables build %s\n", DRIVABLES_STRINGIFY(DRIVABLES_COPY_ID));
		fclose(file);
#endif
	}
}
