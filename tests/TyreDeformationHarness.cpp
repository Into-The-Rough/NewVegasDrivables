#include "../dynamics/TyreDeformation.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

static int failures = 0;
static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) failures++;
}

int main(int argc, char** argv)
{
	using namespace TyreDeformation;
	if (argc == 6) {
		float radius = std::strtof(argv[1], nullptr), bead = std::strtof(argv[2], nullptr);
		float angle = std::strtof(argv[3], nullptr), contact = std::strtof(argv[4], nullptr);
		float flat = std::strtof(argv[5], nullptr);
		if (!Valid(radius, bead)) return 2;
		std::fprintf(stderr, "drop=%.9g\n", Drop(radius, bead, flat));
		for (int i = 0; i < kSegments; i++) {
			auto pose = Segment(i, radius, bead, flat, contact, -std::sin(angle), std::cos(angle));
			std::printf("%.9g,%.9g,%.9g\n", pose.x, pose.z, pose.scale);
		}
		return 0;
	}
	constexpr float radius = 46.1624f, bead = 24.3643f;
	bool rest = true, repair = true, bounded = true, contact = true, airborne = true;
	for (int i = 0; i < kSegments; i++) {
		auto original = Segment(i, radius, bead, 0, 1, 0, 1);
		rest &= original.x == radius * kDirections[i][0]
			&& original.z == radius * kDirections[i][1] && original.scale == 1;
		for (int degree = 0; degree < 360; degree++) {
			float angle = degree * 0.0174532925199433f;
			float upX = -std::sin(angle), upZ = std::cos(angle);
			auto flat = Segment(i, radius, bead, 1, 1, upX, upZ);
			float worldZ = flat.x * upX + flat.z * upZ;
			contact &= worldZ >= -(radius - Drop(radius, bead, 1)) - 0.001f;
			bounded &= std::isfinite(flat.x) && std::isfinite(flat.z)
				&& flat.scale >= 1 && flat.scale <= 1 + 0.04f + shape.bulge + shape.pinch + 0.001f;
			auto air = Segment(i, radius, bead, 1, 0, upX, upZ);
			airborne &= std::fabs(std::hypot(air.x, air.z)
				- (radius - (radius - bead) * shape.sag)) < 0.001f;
			auto healed = Segment(i, radius, bead, 0, 1, upX, upZ);
			repair &= healed.x == original.x && healed.z == original.z && healed.scale == 1;
		}
	}
	Check(rest, "inflated rig is the authored bind pose");
	bool envelope = true;
	for (int orientation=0;orientation<360;orientation+=3)
		for (int slope=-60;slope<=60;slope+=5)
			for (int blend=0;blend<=4;blend++) {
		float a=orientation*.01745329252f, tilt=slope*.01745329252f, blendWeight=blend*.25f;
		float ux=std::sin(a+tilt),uz=std::cos(a+tilt),tx=std::sin(a),tz=std::cos(a);
		float support=RadialSupport(radius,bead,1,blendWeight,ux,uz,tx,tz);
		for (int bone=0;bone<kSegments;bone++) {
			auto p=Segment(bone,radius,bead,1,blendWeight,ux,uz);
			envelope &= support >= -p.x*tx-p.z*tz-.001f;
		}
	}
	Check(envelope,"render support bounds the deformed ring through wheel rotation, slope and contact blending");
	Check(contact, "contact remains below the axle through a complete wheel rotation");
	Check(bounded, "all rotating poses remain finite with bounded sidewall bulge");
	Check(airborne, "airborne rubber relaxes without a rotating ground dent");
	Shape loose = shape;
	loose.droop = 2;
	bool hangs = true, clamped = true;
	for (int i = 0; i < kSegments; i++) {
		auto air = Segment(i, radius, bead, 1, 0, 0, 1, loose);
		auto stock = Segment(i, radius, bead, 1, 0, 0, 1);
		float outward = std::hypot(air.x, air.z) - std::hypot(stock.x, stock.z);
		hangs &= kDirections[i][1] < -0.5f ? outward > (radius - bead) : kDirections[i][1] > 0.5f ? std::fabs(outward) < 0.001f : outward >= -0.001f;
		auto down = Segment(i, radius, bead, 1, 1, 0, 1, loose);
		clamped &= down.z >= -(radius - Drop(radius, bead, 1)) - 0.001f;
	}
	Check(hangs, "a drooping ring hangs off the rim below the axle and stays tight above it");
	Check(clamped, "a drooping ring still flattens on the ground plane");
	Check(repair, "repair restores every bone exactly, regardless of wheel rotation");
	Check(std::fabs(Drop(radius, bead, 1) - (radius - bead) * shape.collapse) < 0.001f
		&& Drop(radius, bead, 1) < radius - bead, "collapsed support remains outside the metal rim");
	Check(Drop(radius, bead, 0) == 0 && Drop(radius, bead, -1) == 0
		&& Drop(radius, bead, 2) == Drop(radius, bead, 1), "deflation amount is bounded");
	float nan = std::numeric_limits<float>::quiet_NaN();
	Check(Drop(nan, bead, 1) == 0 && Drop(radius, nan, 1) == 0
		&& Drop(radius, radius, 1) == 0, "invalid authored dimensions fail closed");
	bool invalidNormal = true;
	for (int i = 0; i < kSegments; i++) {
		auto pose = Segment(i, radius, bead, 1, 1, nan, nan);
		invalidNormal &= std::isfinite(pose.x) && std::isfinite(pose.z) && std::isfinite(pose.scale);
	}
	Check(invalidNormal, "invalid ground normals cannot poison scene transforms");
	bool smooth = true;
	for (int i = 0; i < kSegments; i++) {
		auto previous = Segment(i, radius, bead, 0, 1, 0, 1);
		for (int frame = 1; frame <= 24; frame++) {
			auto current = Segment(i, radius, bead, frame / 24.0f, 1, 0, 1);
			//the per frame step grows with the rim drop, the old 0.45 collapse settled 0.7 a frame
			smooth &= std::hypot(current.x - previous.x, current.z - previous.z) < 0.7f * (shape.collapse / 0.45f);
			previous = current;
		}
	}
	Check(smooth && kDeflateRate == 2.5f, "puncture settles progressively over 0.4 seconds");
	float loaded = radius - Drop(radius, bead, 1);
	float relaxed = radius - (radius - bead) * shape.sag;
	Check(std::fabs(SupportRadius(radius,bead,1,0)-relaxed)<.001f
		&& std::fabs(SupportRadius(radius,bead,1,1)-loaded)<.001f
		&& std::fabs(SupportRadius(radius,bead,1,.5f)-(loaded+relaxed)*.5f)<.001f,
		"clearance support follows the complete contact blend");
	Check(std::fabs(Contact(radius, bead, 1, loaded) - 1) < 0.001f
		&& Contact(radius, bead, 1, relaxed) == 0 && Contact(radius, bead, 1, radius + 10) == 0,
		"contact depends on the rubber reaching the floor, not just a ray hit");
	Check(std::fabs(Contact(radius, bead, 1, (loaded + relaxed) * 0.5f) - 0.5f) < 0.001f,
		"partial clearance gives proportional flattening");
	Check(Contact(radius, bead, 1, nan) == 0 && Contact(radius, bead, 0, 0) == 0,
		"invalid support and healthy tyres do not request a contact dent");
	float thirty = 0, sixty = 0;
	for (int i = 0; i < 6; i++) thirty = BlendContact(thirty, 1, 1.0f/30);
	for (int i = 0; i < 12; i++) sixty = BlendContact(sixty, 1, 1.0f/60);
	Check(std::fabs(thirty - sixty) < 0.0001f && thirty > 0.9f && thirty < 1,
		"contact easing is time based rather than frame based");
	Check(BlendContact(0.5f, 1, 0) == 0.5f && BlendContact(0.5f, 1, nan) == 0.5f
		&& BlendContact(1, 0, 30) > 0, "pause, invalid dt and hitches cannot snap the contact state");
	return failures ? 1 : 0;
}
