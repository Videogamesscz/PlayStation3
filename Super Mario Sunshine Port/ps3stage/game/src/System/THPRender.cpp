#include <System/THPRender.hpp>

#ifdef TARGET_PC
// sms_gx: with widescreen, stretch 2D across the whole frame. MovieDirector
// sizes the movie for it, so it fills the wide frame in its own shape.
extern "C" void GXPC_SetStretch2D(int on);
#endif

TTHPRender::TTHPRender(const char* name)
    : JDrama::TViewObj(name)
{
	mPos.x      = 0;
	mPos.y      = 0;
	frameNumber = -1;
}

void TTHPRender::perform(u32 cue, JDrama::TGraphics* graphics)
{
	if ((cue & CUE_DRAW)) {

		SMS_DrawInit();
		GXLoadPosMtxImm(graphics->mViewMtx, GX_PNMTX0);
		GXSetCurrentMtx(GX_PNMTX0);
#ifdef TARGET_PC
		GXPC_SetStretch2D(1);
#endif
		frameNumber = THPPlayerDrawCurrentFrame(0, mPos.x, mPos.y, mSize.x,
		                                        mSize.y);
#ifdef TARGET_PC
		GXPC_SetStretch2D(0);
#endif
	}
}
