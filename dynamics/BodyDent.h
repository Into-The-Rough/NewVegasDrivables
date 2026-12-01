#pragma once
#include <cmath>
#include "PlaneDamage.h"

namespace BodyDent
{
	struct Vector { float x, y, z; };
	struct Field { Vector center, radius, direction; float depth; };
	struct Sample { Vector position, gradient; float determinant; Vector direction; };

	inline float Dot(Vector a, Vector b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
	inline Vector Add(Vector a, Vector b, float scale) {
		return {a.x + b.x*scale, a.y + b.y*scale, a.z + b.z*scale};
	}
	inline Vector Cross(Vector a, Vector b) {
		return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
	}
	inline bool Finite(Vector v) {
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}
	inline bool Normalize(Vector& v) {
		float length = Dot(v,v);
		if (!Finite(v) || !std::isfinite(length) || length < 1e-12f) return false;
		v = Add({},v,1.0f/std::sqrt(length));
		return true;
	}

	inline constexpr Vector kCenter = {158, 66, 71};
	inline constexpr Vector kRadius = {62, 52, 36};
	inline constexpr Vector kDirection = {-.8f, -.6f, 0};
	inline constexpr float kDepth = 22;
	inline constexpr float kMaxDisplacement = 24;
	inline constexpr float kCrashThreshold = 5;
	inline constexpr float kCrushPerSpeed = 3;
	inline constexpr float kMeleeThreshold = 10;
	inline constexpr float kMeleeDepth = 12;
	inline constexpr float kMeleeRadius = 42;
	inline constexpr float kShotDepth = 6;
	inline constexpr float kShotRadius = 32;
	inline constexpr unsigned kPatrolProfile = 0x000B10;
	inline constexpr Vector kLamps[] = {{166.652f,54,72},{171.247f,-56,72}};
	inline Field Trial(float amount) { return {kCenter,kRadius,kDirection,kDepth*amount}; }

	inline Sample Evaluate(Vector p, const Field& field)
	{
		Vector q = {(p.x-field.center.x)/field.radius.x, (p.y-field.center.y)/field.radius.y,
			(p.z-field.center.z)/field.radius.z};
		float r2 = Dot(q,q);
		if (r2 >= 1 || field.depth == 0) return {p, {}, 1, field.direction};
		float w = 1-r2, depth = field.depth;
		Vector gradient = {q.x/field.radius.x, q.y/field.radius.y, q.z/field.radius.z};
		gradient = Add({},gradient,-6*depth*w*w);
		return {Add(p,field.direction,depth*w*w*w), gradient, 1+Dot(field.direction,gradient), field.direction};
	}
	inline Sample Evaluate(Vector p, float amount) { return Evaluate(p,Trial(amount)); }

	inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
	inline float CrashDepth(float speed) {
		return std::isfinite(speed) ? Clamp((speed-kCrashThreshold)*kCrushPerSpeed,0,kDepth) : 0;
	}
	inline float MeleeDepth(float damage) {
		return std::isfinite(damage) && damage >= kMeleeThreshold
			? Clamp(3+(damage-kMeleeThreshold)*.35f,0,kMeleeDepth) : 0;
	}
	inline float ShotDepth(float damage) {
		return std::isfinite(damage) && damage > 0 ? Clamp(1+damage*.08f,0,kShotDepth) : 0;
	}

	inline bool Impact(Vector point, Vector outward, float depth, unsigned seed, Field& field)
	{
		if (!Finite(point) || !Finite(outward) || !std::isfinite(depth) || depth <= 0
			|| point.x < -215 || point.x > 215 || std::fabs(point.y) > 120
			|| point.z < 15 || point.z > 145 || std::fabs(outward.z) > .65f
			|| !Normalize(outward)) return false;
		//the convex hull's upper nose sits above the grille; keep the crush volume in the body skin
		float end=Clamp((std::fabs(point.x)-120)/40,0,1);
		field.center = {Clamp(point.x,-158,158),Clamp(point.y,-75,75),Clamp(point.z,62+4*end,90-14*end)};
		field.direction = {-outward.x,-outward.y,0};
		//corner crush also folds sideways into the shell instead of sliding entirely under the bonnet
		field.direction.y -= .65f*end*std::fabs(outward.x)*field.center.y/75;
		if (!Normalize(field.direction)) return false;
		if (field.center.x*field.direction.x + field.center.y*field.direction.y >= -10) return false;
		seed = seed*1664525u + 1013904223u;
		float variation = .92f + ((seed >> 8) & 255)*(.16f/255);
		field.radius = {68*variation,62*variation,42};
		field.depth = Clamp(depth*variation,0,kDepth);
		return true;
	}

	inline unsigned LampMask(const Field& field)
	{
		unsigned mask=0;
		for (unsigned i=0;i<2;++i) {
			auto delta=Add(Evaluate(kLamps[i],field).position,kLamps[i],-1);
			if (Dot(delta,delta) >= 1) mask |= 1u << i;
		}
		return mask;
	}

	inline bool Frame(const Sample& sample, Vector& normal, Vector& binormal, Vector& tangent)
	{
		if (!std::isfinite(sample.determinant) || sample.determinant < .25f) return false;
		float volume=Dot(Cross(binormal,tangent),normal);
		float n2=Dot(normal,normal), b2=Dot(binormal,binormal), t2=Dot(tangent,tangent);
		float scale=n2*b2*t2, nb=Dot(normal,binormal), nt=Dot(normal,tangent);
		bool singular=std::isfinite(scale) && (volume*volume <= 1e-8f*scale
			|| nb*nb > 1e-6f*n2*b2 || nt*nt > 1e-6f*n2*t2);
		//transport the authored frame through the dent jacobian; no UV division or seam welding
		normal = Add(normal,sample.gradient,-Dot(sample.direction,normal)/sample.determinant);
		binormal = Add(binormal,sample.direction,Dot(sample.gradient,binormal));
		tangent = Add(tangent,sample.direction,Dot(sample.gradient,tangent));
		if (!Normalize(normal)) return false;
		//degenerate UV frames can contain missing, parallel or out-of-plane vectors; preserve their authored directions
		if (singular) {
			if (!Finite(binormal) || !Finite(tangent)) return false;
			return (Dot(binormal,binormal) < 1e-12f || Normalize(binormal))
				&& (Dot(tangent,tangent) < 1e-12f || Normalize(tangent));
		}
		binormal = Add(binormal,normal,-Dot(binormal,normal));
		if (!Normalize(binormal)) return false;
		tangent = Add(tangent,normal,-Dot(tangent,normal));
		tangent = Add(tangent,binormal,-Dot(tangent,binormal));
		return Normalize(tangent);
	}

	inline bool PreservesFace(Vector a, Vector b, Vector c, Vector x, Vector y, Vector z)
	{
		Vector before = Cross(Add(b,a,-1),Add(c,a,-1));
		Vector after = Cross(Add(y,x,-1),Add(z,x,-1));
		return Finite(after) && Dot(before,after) > 0 && Dot(after,after) >= .01f*Dot(before,before);
	}

	inline constexpr unsigned kMaxParts = 8;
	struct Part { const char* name; unsigned vertices, triangles; };
	struct Profile {
		unsigned id;
		const char* name;
		Vector offset, scale, lamps[2];
		unsigned lampMask, count;
		Part parts[kMaxParts];
	};
	inline Vector Scale(Vector a, Vector b) { return {a.x*b.x,a.y*b.y,a.z*b.z}; }
	inline void Fit(Field& field, const Profile& profile) {
		field.center=Add(profile.offset,Scale(field.center,profile.scale),1);
		field.radius=Scale(field.radius,profile.scale);
		field.direction=Scale(field.direction,profile.scale);
		Normalize(field.direction);
	}
	inline bool Impact(const Profile& profile, Vector point, Vector outward, float depth, unsigned seed, Field& field) {
		if (const auto* plane=PlaneSpec::Find(profile.id)) {
			float radius=plane->dentRadius;
			if (!Finite(point) || !Normalize(outward) || !std::isfinite(depth) || depth<=0) return false;
			if (!PlaneSpec::Inside(plane->dents,point.x,point.y,point.z)) return false;
			//a sphere keeps the dent continuous across differently oriented control-surface nodes
			field={point,{radius,radius,radius},Add({},outward,-1),Clamp(depth,0,PlaneDamagePolicy::kDentDepth)};
			return true;
		}
		point=Add(point,profile.offset,-1);
		point={point.x/profile.scale.x,point.y/profile.scale.y,point.z/profile.scale.z};
		outward=Scale(outward,profile.scale);
		if (!Normalize(outward) || !Impact(point,outward,depth,seed,field)) return false;
		Fit(field,profile); return true;
	}
	inline unsigned LampMask(const Profile& profile, const Field& field) {
		unsigned mask=0;
		for (unsigned i=0;i<2;++i) {
			if (!(profile.lampMask & (1u<<i))) continue;
			auto delta=Add(Evaluate(profile.lamps[i],field).position,profile.lamps[i],-1);
			if (Dot(delta,delta)>=1) mask |= 1u<<i;
		}
		return mask;
	}
}

#include "GeneratedBodyDentProfiles.h"
#include "GeneratedPlaneDentProfile.h"
#include "GeneratedB29DentProfile.h"

namespace BodyDent
{
	inline const Profile* GetProfile(unsigned id) {
		if ((id&0xFFFFFF)==kPlaneProfile.id) return &kPlaneProfile;
		if ((id&0xFFFFFF)==kB29Profile.id) return &kB29Profile;
		for (const auto& profile : kProfiles) if (profile.id == (id & 0xFFFFFF)) return &profile;
		return nullptr;
	}
}
