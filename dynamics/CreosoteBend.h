#pragma once

#include <cmath>

namespace CreosoteBend
{
	struct Vector { float x=0, y=0, z=0; };
	struct Sample { Vector position; float lateral=1, dx=0, dy=0, dz=1; };
	inline float Clamp(float v, float low, float high) { return v<low ? low : v>high ? high : v; }
	inline float Dot(Vector a, Vector b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
	inline Vector Cross(Vector a, Vector b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
	inline Vector Normalize(Vector v) {
		float length=std::sqrt(Dot(v,v));
		return length>1e-6f ? Vector{v.x/length,v.y/length,v.z/length} : Vector{};
	}
	inline Sample Evaluate(Vector p, float amount, Vector direction)
	{
		Sample out; out.position=p;
		if (p.z<=0 || amount<=0) return out;
		float h=p.z, denominator=1+.08f*amount*h;
		float z=h/denominator, derivative=1/(denominator*denominator);
		float flare=.2f*amount*h/(h+24), flareDerivative=.2f*amount*24/((h+24)*(h+24));
		float bend=.7f*(h-z), bendDerivative=.7f*(1-derivative);
		out.lateral=1+flare;
		out.position={p.x*out.lateral+direction.x*bend,p.y*out.lateral+direction.y*bend,z};
		out.dx=p.x*flareDerivative+direction.x*bendDerivative;
		out.dy=p.y*flareDerivative+direction.y*bendDerivative;
		out.dz=derivative;
		return out;
	}
	inline Vector Normal(const Sample& s, Vector n)
	{
		float x=n.x/s.lateral, y=n.y/s.lateral;
		return Normalize({x,y,(n.z-s.dx*x-s.dy*y)/s.dz});
	}
	inline Vector Tangent(const Sample& s, Vector t)
	{
		return Normalize({s.lateral*t.x+s.dx*t.z,s.lateral*t.y+s.dy*t.z,s.dz*t.z});
	}
	inline float Approach(float value, float target, float dt)
	{
		float rate=target>value ? 18.0f : .55f;
		return target+(value-target)*std::exp(-rate*dt);
	}
}
