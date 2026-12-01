#pragma once

class Actor;
class NiAVObject;
class NiNode;

//a mounted rider's holstered long gun rides at the saddle's right and goes back to the rider to be drawn
namespace HorseSaddleGun
{
	//the frame's time for a rider's gun, whatever else the frame does
	void Tick(unsigned slot, float dt);
	//once the rider is placed for the frame. stowed is a rider sat in the saddle with no draw, climb or step off under way
	void Apply(unsigned slot, NiAVObject* saddle, Actor* rider, NiNode* riderRoot, bool stowed);
	//the ride is over: a gun still held at the saddle goes back where the rider's own pose had it
	void Clear(unsigned slot);
}
