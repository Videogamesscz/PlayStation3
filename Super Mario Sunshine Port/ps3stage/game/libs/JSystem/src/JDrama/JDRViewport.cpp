#include <JSystem/JDrama/JDRViewport.hpp>
#include <dolphin/gx/GXCull.h>

using namespace JDrama;

TViewport::TViewport(const TRect& param_1, const char* name)
    : TViewObj(name)
    , unk10(param_1)
    , unk20(0)
{
}

void TViewport::perform(u32 cue, TGraphics* graphics)
{
	if (!(cue & (CUE_DRAW | CUE_DRAW_INIT)))
		return;

	graphics->setViewport(unk10, 0.0f, 1.0f);

	if (unk20 & 1)
		return;

	TRect rect(graphics->getDisplayRect());
	rect.intersect(unk10);
	graphics->setScissor(rect);
}

void TViewport::load(JSUMemoryInputStream& stream)
{
	TNameRef::load(stream);
#ifdef TARGET_PC
	stream.readBE(&unk10.x1, sizeof(int));
#else
	stream.read(&unk10.x1, sizeof(int));
#endif
#ifdef TARGET_PC
	stream.readBE(&unk10.y1, sizeof(int));
#else
	stream.read(&unk10.y1, sizeof(int));
#endif
#ifdef TARGET_PC
	stream.readBE(&unk10.x2, sizeof(int));
#else
	stream.read(&unk10.x2, sizeof(int));
#endif
#ifdef TARGET_PC
	stream.readBE(&unk10.y2, sizeof(int));
#else
	stream.read(&unk10.y2, sizeof(int));
#endif
}
