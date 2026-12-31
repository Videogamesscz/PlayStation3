
#include <Map/MapEvent.hpp>
#include <Map/MapModel.hpp>
#include <Map/Map.hpp>

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>
#ifdef TARGET_PC
#include "port_ext.h"
#endif

bool TMapEvent::isFinishedAll() const { return stateIs(0) ? true : false; }

void TMapEvent::finishControl()
{
	if (isFinishedAll())
		unk18 = 0;
	else
		unk18 = 1;
}

void TMapEvent::controlMapEvent() { }

void TMapEvent::watchMapEvent() { }

void TMapEvent::perform(u32 cue, JDrama::TGraphics* graphics)
{
	if (!stateIs(0) && (cue & CUE_MOVE)) {
		if (stateIs(1) && watch()) {
#ifdef TARGET_PC
			// extensions hear of it (port_ext.h)
			port_ext_map_event((JDrama::TNameRef*)this);
#endif
			startControl();
		}

		if (stateIs(2) && control())
			finishControl();
	}
}

void TMapEvent::load(JSUMemoryInputStream& stream)
{
	TEventWatcher::load(stream);
	unk1C = gpMap->getModelManager()->getJointModel(0);
}

TMapEvent::TMapEvent(const char* name)
    : TEventWatcher(name)
    , unk18(1)
    , unk1C(nullptr)
{
}
