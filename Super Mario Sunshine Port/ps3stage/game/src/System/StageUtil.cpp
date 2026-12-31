#include <System/MarDirector.hpp>
#include <System/Application.hpp>
#ifdef TARGET_PC
#include <sms_modhook.h>
#include <sms_modhook.h>
#endif

// clang-format off

static u8 shineStageTable[] = {
	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x06,
	0x07, 0x08, 0x09, 0x01, 0x01, 0x05, 0x06, 0x01,
	0x08, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
	0x01, 0x01, 0x01, 0x01, 0x02, 0x01, 0x03, 0x08,
	0x04, 0x04, 0x05, 0x05, 0x05, 0x05, 0x05, 0x05,
	0x06, 0x05, 0x07, 0x07, 0x08, 0x08, 0x02, 0x02,
	0x03, 0x03, 0x05, 0x06, 0x09, 0x01, 0x01, 0x02,
	0x06, 0x08, 0x05, 0x03, 0x09,
};

static u8 exShineTable[] = {
	0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
	0xFF, 0xFF, 0x37, 0x14, 0xFF, 0xFF, 0xFF, 0xFF,
	0xFF, 0xFF, 0xFF, 0x2B, 0x23, 0x40, 0xFF, 0xFF,
	0xFF, 0x05, 0x02, 0x0D, 0xFF, 0x1F, 0x29, 0xFF
};

// clang-format on

#ifdef TARGET_PC
// Code mods read these by their retail addresses
// (platform/mods/eclipse/rawdata.cpp).
extern "C" const u8* const sms_port_shineStageTable = shineStageTable;
extern "C" const u32 sms_port_shineStageTableSize = sizeof(shineStageTable);
extern "C" const u8* const sms_port_exShineTable    = exShineTable;
#endif

// UNUSED
bool SMS_isExMap(u8 stage) { return stage > 0x14 && stage < 0x35; }

bool SMS_isExMap()
{
#ifdef TARGET_PC
	// BetterSunshineEngine (isExMap, retail 0x802A8B58): the function's first
	// instruction branches to the mod's replacement.
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x802A8B58))
		return ((bool (*)())sms_mod_t_)();
#endif
	return (SMSGetApplication()->mCurrArea.getStage() > 0x14
	        && SMSGetApplication()->mCurrArea.getStage() < 0x35);
}

bool SMS_isMultiPlayerMap()
{
#ifdef TARGET_PC
	{ // replaced by a code mod (retail 0x802A8B30)
		void* sms_mod_t_ = SMS_MOD_SITE(0x802A8B30);
		if (sms_mod_t_)
			return ((bool (*)())sms_mod_t_)();
	}
#endif

	return (gpMarDirector->mMap == 12 && gpMarDirector->unk7D == 0);
}

bool SMS_isDivingMap()
{
#ifdef TARGET_PC
	{ // replaced by a code mod (retail 0x802A8AFC)
		void* sms_mod_t_ = SMS_MOD_SITE(0x802A8AFC);
		if (sms_mod_t_)
			return ((bool (*)())sms_mod_t_)();
	}
#endif

	bool ret = false;

	if (gpMarDirector->mMap == 0x39) {
		ret = true;
	}
	if (gpMarDirector->mMap == 0x2C) {
		ret = true;
	}
	if (gpMarDirector->mMap == 0x10) {
		ret = true;
	}

	return ret;
}

bool SMS_isOptionMap()
{
#ifdef TARGET_PC
	{ // replaced by a code mod (retail 0x802A8AE0)
		void* sms_mod_t_ = SMS_MOD_SITE(0x802A8AE0);
		if (sms_mod_t_)
			return ((bool (*)())sms_mod_t_)();
	}
#endif

	bool ret = false;

	if (gpMarDirector->mMap == 15) {
		ret = true;
	}
	return ret;
}

u8 SMS_getShineStage(u8 r3) {
#ifdef TARGET_PC
	{ // replaced by a code mod (retail 0x802A8AC8)
		void* sms_mod_t_ = SMS_MOD_SITE(0x802A8AC8);
		if (sms_mod_t_)
			return ((u8 (*)(unsigned char))sms_mod_t_)(r3);
	}
#endif
 return shineStageTable[r3]; }

u8 SMS_getShineIDofExStage(u8 r3)
{
#ifdef TARGET_PC
	{ // replaced by a code mod (retail 0x802A8A98)
		void* sms_mod_t_ = SMS_MOD_SITE(0x802A8A98);
		if (sms_mod_t_)
			return ((u8 (*)(unsigned char))sms_mod_t_)(r3);
	}
#endif

	if (r3 <= 0x14 || r3 >= 0x35) {
		return 0xFF;
	} else {
		return exShineTable[r3 - 0x15];
	}
}
