#include <cassert>
#include <cmath>
#include <initializer_list>

struct Transform {
	float scale = 1;
};

struct NiNode {
	NiNode* m_parent = nullptr;
	Transform m_transformLocal, m_transformWorld;
	unsigned refs = 1;
};

static void NiReplaceObject(NiNode** slot, NiNode* node)
{
	assert(!*slot);
	++node->refs;
	*slot = node;
}

static void NiReleaseObject(NiNode* node)
{
	assert(node->refs == 2);
	--node->refs;
}

#include "../drivables/DriverSeatScale.h"

int main()
{
	Drivables::DriverSeatScale fit;
	NiNode body;
	NiNode seat, replacement;
	seat.m_parent = &body;
	replacement.m_parent = &body;
	body.m_transformWorld.scale = .8f;
	fit.Apply(&seat, false);
	assert(seat.m_transformLocal.scale == 1 && seat.refs == 1);
	for (unsigned i = 0; i < 3; ++i) {
		fit.Apply(&seat, true);
		assert(seat.m_transformLocal.scale == 1.25f && seat.refs == 2);
		assert(body.m_transformWorld.scale == .8f);
	}
	fit.Apply(&replacement, true);
	assert(seat.m_transformLocal.scale == 1 && seat.refs == 1);
	body.m_transformWorld.scale = .5f;
	fit.Apply(&replacement, true);
	assert(replacement.m_transformLocal.scale == 2 && replacement.refs == 2);
	fit.Apply(&replacement, false);
	assert(replacement.m_transformLocal.scale == 1 && replacement.refs == 1);
	body.m_transformWorld.scale = .8f;
	seat.m_transformLocal.scale = .75f;
	fit.Apply(&seat, true);
	fit.Release();
	assert(seat.m_transformLocal.scale == .75f && seat.refs == 1);
	fit.Apply(&seat, true);
	seat.m_transformLocal.scale = .9f;
	fit.Release();
	assert(seat.m_transformLocal.scale == .9f && seat.refs == 1);
	seat.m_transformLocal.scale = 1;
	for (float scale : {1.f, 1.2f, 0.f, -1.f, INFINITY, NAN}) {
		body.m_transformWorld.scale = scale;
		fit.Apply(&seat, true);
		assert(seat.m_transformLocal.scale == 1 && seat.refs == 1);
	}
	assert(Drivables::FitShortWorldScale(.8f, false) == .8f);
	assert(Drivables::FitShortWorldScale(.8f, true) == 1.f);
	assert(Drivables::FitShortWorldScale(1.3f, true) == 1.3f);
	assert(Drivables::FitShortWorldScale(0.f, true) == 0.f);
}
