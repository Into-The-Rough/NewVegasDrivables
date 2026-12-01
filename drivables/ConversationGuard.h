#pragma once

class Actor;

namespace Drivables {
	//another actor's dialogue package is aimed at this one, deleting it would leave that package a dangling partner
	bool InConversationWith(Actor* doomed);
}
