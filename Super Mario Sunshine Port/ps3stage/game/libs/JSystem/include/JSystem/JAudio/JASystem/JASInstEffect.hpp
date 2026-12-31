#ifndef JASINSTEFFECT_HPP
#define JASINSTEFFECT_HPP

#include <dolphin/types.h>

namespace JASystem {

class TInstEffect {
public:
	TInstEffect()
	    : mTarget(0)
	{
	}

	virtual f32 getY(int, int) const = 0;

	void setTarget(int);
	u8 getTarget() const { return mTarget; }

public:
	/* 0x4 */ u8 mTarget;
#if defined(TARGET_PC) && __SIZEOF_POINTER__ == 4
	// Port: the GameCube compiler never places a derived class's members in
	// this class's tail padding; g++ would (Itanium ABI), so it is filled.
	u8 _pcTailPad[3];
#endif
};

} // namespace JASystem

#endif // JASINSTEFFECT_HPP
