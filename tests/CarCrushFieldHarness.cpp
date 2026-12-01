#include "../dynamics/CarCrushField.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace CarCrushField;
using namespace CarCrushMesh;
static void Check(bool ok,const char* reason)
{
	if (!ok) { std::fprintf(stderr,"FAIL: %s\n",reason); std::exit(1); }
}
static Grid Car()
{
	Grid grid;
	grid.minimum={-100,-60,0}; grid.maximum={100,60,80};
	const Coverage coverage(grid);
	Cover(grid, coverage, {-100, -60, 80}, {100, -60, 80}, {100, 60, 80});
	Cover(grid, coverage, {-100, -60, 80}, {100, 60, 80}, {-100, 60, 80});
	for (unsigned i=0;i<kCells;++i) Check(grid.covered[i] && std::fabs(grid.top[i]-80)<.001f,"roof footprint rasterised");
	return grid;
}
static bool Step(Grid& grid,const Belt& belt,float rate=60)
{
	float weights[kCells]{};
	for (unsigned i=0;i<kCells;++i) if (grid.covered[i]) weights[i]=Weight(belt,Point(grid,i),grid.minimum.z,2);
	return Press(grid,weights,belt.load,belt.dt,rate);
}
int main()
{
	Belt belt;
	belt.front={-50,100,80}; belt.rear={-50,-100,80};
	belt.halfWidth=25; belt.load=210000; belt.dt=1.f/60;
	auto field=Car();
	auto untouched=field;
	auto invalid=belt; invalid.load=0;
	Check(!Step(field,invalid) && std::memcmp(field.amount,untouched.amount,sizeof(field.amount))==0,"no load leaves pristine geometry");
	invalid=belt; invalid.front.z=invalid.rear.z=100;
	Check(!Step(field,invalid),"airborne belt does not crush");
	invalid=belt; invalid.front.x=invalid.rear.x=200;
	Check(!Step(field,invalid),"outside belt does not crush");
	invalid=belt; invalid.front.z=invalid.rear.z=-20;
	Check(!Step(field,invalid),"belt underneath the car does not crush");
	for (unsigned frame=0;frame<600;++frame) {
		auto previous=field;
		Step(field,belt);
		for (unsigned i=0;i<kCells;++i) Check(field.amount[i]>=previous.amount[i] && field.amount[i]<=.75f,"progressive and bounded compression");
	}
	Check(At(field,{-50,0,80}).scale<.5f,"loaded side visibly compresses");
	Check(At(field,{50,0,80}).scale==1,"untouched side retains its height");
	Check(At(field,{0,0,80}).scale==1,"ridge between passes remains untouched");
	auto hullField=field;
	Belt hull;
	hull.rear={0,-1,60}; hull.front={0,1,60}; hull.halfWidth=80; hull.endFalloff=30;
	hull.load=42000*9.81f/3; hull.dt=1.f/60;
	for (unsigned frame=0;frame<180;++frame) Step(hullField,hull,120);
	Check(At(hullField,{0,0,80}).scale<.5f,"belly contact crushes the central ridge left by narrow tracks");
	Check(At(hullField,{0,45,80}).scale==1,"wide belly patch cannot reach beyond its longitudinal contact");
	Check(At(hullField,{90,0,80}).scale==1,"belly pressure remains within the track spacing");
	auto firstPass=field;
	belt.front={85,100,80}; belt.rear={15,-100,80};
	for (unsigned frame=0;frame<600;++frame) Step(field,belt);
	Check(At(field,{50,0,80}).scale<.6f,"second angled pass compresses other side");
	Check(At(field,{-50,0,80}).scale==At(firstPass,{-50,0,80}).scale,"later pass does not redirect the first trough");
	for (float x=-99;x<100;x+=2.73f) for (float y=-59;y<60;y+=3.23f) {
		float previous=-1;
		for (float z=0;z<=80;z+=2) {
			auto result=Deform(field,{x,y,z});
			Check(result.x==x && result.y==y && result.z<=z+.00001f && result.z>=0,"vertical deformation stays within the column");
			Check(result.z>previous,"distinct surface heights remain distinct"); previous=result.z;
		}
	}
	Vector point{-43.1f,11.7f,63},direction{.3f,.5f,.8f};
	auto sample=At(field,point);
	Vector gradient{point.z*sample.dx,point.z*sample.dy,sample.scale-1};
	auto analytic=Add(direction,{0,0,1},Dot(gradient,direction));
	constexpr float epsilon=.01f;
	auto numerical=Add({},Add(Deform(field,Add(point,direction,epsilon)),Deform(field,Add(point,direction,-epsilon)),-1),.5f/epsilon);
	Check(Dot(Add(analytic,numerical,-1),Add(analytic,numerical,-1))<.00001f,"shading jacobian matches finite differences");
	Vector n{},b{0,1,0},t{1,0,0};
	Check(FrameGradient(n,b,t,{0,0,1},{0,0,1},gradient,sample.scale),"missing native normal falls back through inverse transpose");
	Check(std::fabs(Dot(n,b))<.00001f && std::fabs(Dot(n,t))<.00001f && std::fabs(Dot(b,t))<.00001f,"sloped shading frame remains orthogonal");
	Check(Dot(Cross(n,t),b)>.99f,"sloped shading preserves handedness");
	auto coarse=Car(),fine=Car();
	belt.front={-50,100,80}; belt.rear={-50,-100,80};
	belt.dt=1.f/30; for (unsigned i=0;i<30;++i) Step(coarse,belt);
	belt.dt=1.f/120; for (unsigned i=0;i<120;++i) Step(fine,belt);
	for (unsigned i=0;i<kCells;++i) Check(std::fabs(coarse.amount[i]-fine.amount[i])<.00001f,"compression independent of frame rate");
	auto empty=Car();
	for (auto& covered:empty.covered) covered=false;
	Check(!Step(empty,belt),"holes in the footprint cannot receive load");
	std::puts("PASS: contact gates, footprint, localisation, two angled passes, thickness, monotonicity, frame rate and shading jacobian");
}
