#pragma once

class NiNode;

namespace Drivables::BalloonCanvas {
	struct Inputs {
		float heat = 0, floatHeat = 0, maxHeat = 0; //degrees over ambient
		float burner = 0, vent = 0; //0..1
		float breathe = 0; //share the envelope swells from float to full heat
		float airX = 0, airY = 0, airZ = 0; //m/s, the air the basket meets, world frame
		float windX = 0, windY = 0; //m/s, the weather wind at the envelope's height
		float anchored = 1; //0 hanging free to 1 with the basket held by the ground
		float swingX = 0, swingY = 0; //rad, the basket's swing out under the envelope, world frame
		float spin = 0; //rad/s, how fast a free envelope turns
	};

	//one balloon's fabric: its breath, the envelope's lean and turn, the streamer's aim
	struct State {
		float swell = 0, swellRate = 0, clock = 0, flutter = 0;
		float tiltX = 0, tiltY = 0, tiltRateX = 0, tiltRateY = 0, gustX = 0, gustY = 0;
		float thump = 0, thumpRate = 0, lastBurner = 0, shakeX = 0, shakeY = 0;
		float spin = 0, spinRate = 0, spinDrive = 0;
		float aimX = 0, aimY = 0, aimZ = -1, widthX = 1, widthY = 0, widthZ = 0;
		bool aimed = false;
		unsigned noise = 0x9E3779B9u;
	};

	//the envelope breathes with its heat, thumps and shudders under the burner, leans in the wind off a held basket,
	//stays steadier than a swinging basket aloft and turns slowly in the moving air. the streamer flies in the basket's own air
	void Update(State& state, NiNode* root, const Inputs& in, float dt);
	//back to the authored envelope and a streamer hanging limp
	void Release(State& state, NiNode* root);
}
