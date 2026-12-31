#include <JSystem/JDrama/JDRViewObj.hpp>
#include "port_ext.h"

void JDrama::TViewObj::testPerform(u32 cue, JDrama::TGraphics* graphics)
{
	if (((cue & CUE_MOVEMENT_GATE_A) != 0) && unkC.check(CUE_MOVEMENT_GATE_A)) {
		cue = cue & ~CUE_MOVE;
	}
	if (((cue & CUE_MOVEMENT_GATE_B) != 0) && unkC.check(CUE_MOVEMENT_GATE_B)) {
		cue = cue & ~CUE_MOVE;
	}
	cue &= ~unkC.get();
	if (cue) {
		// port: extensions hear of each object's move, before and after
		// (ext/multiplayer: the player nearest it is "Mario" while it moves)
		if (cue & CUE_MOVE)
			port_ext_object_move(this, 0);
		perform(cue, graphics);
		if (cue & CUE_MOVE)
			port_ext_object_move(this, 1);
	}
}
