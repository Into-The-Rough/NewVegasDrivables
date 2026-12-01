#pragma once

#include <cmath>

namespace Drivables::SeatedBodyPolicy {
	//rotate[row][col] acts on column vectors, the layout of NiMatrix33::cr
	struct Transform {
		float rotate[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
		float translate[3] = {0, 0, 0};
		float scale = 1;
	};

	inline Transform Compose(const Transform& parent, const Transform& local)
	{
		Transform out;
		for (int row = 0; row < 3; row++) {
			float moved = 0;
			for (int col = 0; col < 3; col++) {
				float sum = 0;
				for (int k = 0; k < 3; k++) sum += parent.rotate[row][k] * local.rotate[k][col];
				out.rotate[row][col] = sum;
				moved += parent.rotate[row][col] * local.translate[col];
			}
			out.translate[row] = parent.translate[row] + parent.scale * moved;
		}
		out.scale = parent.scale * local.scale;
		return out;
	}

	//the seat node a passenger clone hangs from RotControl, in the world
	inline Transform SeatTarget(const Transform& frame, const float seatLocal[3], const float seatYaw[3][3])
	{
		Transform seat;
		for (int row = 0; row < 3; row++) {
			seat.translate[row] = seatLocal[row];
			for (int col = 0; col < 3; col++) seat.rotate[row][col] = seatYaw[row][col];
		}
		return Compose(frame, seat);
	}

	//the pivot's local transform that lands it on the target under its parent, scale left to the body
	inline Transform PivotLocal(const Transform& parent, const Transform& target)
	{
		float scale = std::fabs(parent.scale) < 0.001f ? 1.0f : parent.scale;
		Transform local;
		for (int row = 0; row < 3; row++) {
			float delta = 0;
			for (int col = 0; col < 3; col++) {
				float sum = 0;
				for (int k = 0; k < 3; k++) sum += parent.rotate[k][row] * target.rotate[k][col];
				local.rotate[row][col] = sum;
				delta += parent.rotate[col][row] * (target.translate[col] - parent.translate[col]);
			}
			local.translate[row] = delta / scale;
		}
		return local;
	}

	enum class Root : unsigned char {
		Wait,
		Hold,
		Refuse
	};
	//seconds the seat clip may play without owning the root before the seat is refused
	constexpr float kRootHoldSeconds = 3.0f;

	//nonAccumPriority is the seat clip's Bip01 NonAccum block priority, -1 when it has none
	inline Root RootDecision(bool clipPlaying, int nonAccumPriority, bool ownsRoot, float playingSeconds)
	{
		if (!clipPlaying) return Root::Wait;
		if (nonAccumPriority <= 0) return Root::Refuse;
		if (ownsRoot) return Root::Hold;
		return playingSeconds >= kRootHoldSeconds ? Root::Refuse : Root::Wait;
	}

	//the ai driver's ghost rule, a body is ghosted only where no occupant shows
	inline bool Ghosted(bool exposedOccupants, bool enclosedCabin) { return !exposedOccupants || enclosedCabin; }

	//the engine's move fades an actor in and resets its animation, a body in its ride's space is carried by its teleport
	//alone and the engine keeps its cell, only one with no cell or in another space is moved to its ride
	inline bool Stranded(bool hasCell, bool sameCell, bool eitherInterior, bool sameWorld)
	{
		return !sameCell && (!hasCell || eitherInterior || !sameWorld);
	}

	//a real body seats in an open or a closed cab, a closed one hides and seals it like its driver, never on an exposed
	//rider's pairing or in an enclosed aircraft cabin
	inline bool Seats(bool exposedRider, bool enclosedCabin) { return !exposedRider && !enclosedCabin; }

	//the player's capsule rides in the vehicle's pairing beside its rider's, so it seats behind an exposed rider on a
	//machine too, a living mount carries its one rider. a door seat is outside its craft's enclosed cabin
	inline bool SeatsPlayer(bool livingMount, bool enclosedCabin) { return !livingMount && !enclosedCabin; }

	//why an occupant shows as a copy instead of its own body, None when the body sits
	enum class Copy : unsigned char {
		None,
		ExposedRider,
		EnclosedCabin,
		EnclosedSeat,
		CreatureSeat,
		NotCharacter,
		Floating,
		NoKnockRefusal,
		IdleRefused,
		FireOff
	};

	struct Occupant {
		bool exposedRider = false, enclosedCabin = false, enclosedSeat = false, creatureSeat = false;
		bool character = true, floating = false, knockRefusal = true;
		//a companion's body sits to fire from its seat, with seat fire off it rides as the copy
		bool seatFire = true;
	};

	inline Copy CopyReason(const Occupant& o)
	{
		if (o.exposedRider) return Copy::ExposedRider;
		if (o.enclosedCabin) return Copy::EnclosedCabin;
		if (o.enclosedSeat) return Copy::EnclosedSeat;
		if (o.creatureSeat) return Copy::CreatureSeat;
		if (!o.character) return Copy::NotCharacter;
		if (o.floating) return Copy::Floating;
		if (!o.seatFire) return Copy::FireOff;
		return o.knockRefusal ? Copy::None : Copy::NoKnockRefusal;
	}

	inline const char* Name(Copy copy)
	{
		switch (copy) {
			case Copy::ExposedRider: return "the ride pairs an exposed rider";
			case Copy::EnclosedCabin: return "the ride has an enclosed cabin";
			case Copy::EnclosedSeat: return "the seat is enclosed";
			case Copy::CreatureSeat: return "the seat is authored for a creature skeleton";
			case Copy::NotCharacter: return "it is not a humanoid character";
			case Copy::Floating: return "it floats on its own idle";
			case Copy::NoKnockRefusal: return "the knockdown refusal hooks are not installed";
			case Copy::IdleRefused: return "its seat idle does not hold Bip01 NonAccum";
			case Copy::FireOff: return "seat fire is switched off";
			default: return "its own body sits";
		}
	}
}
