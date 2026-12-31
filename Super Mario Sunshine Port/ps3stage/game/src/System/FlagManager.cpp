#include <System/FlagManager.hpp>
#include <System/StageUtil.hpp>
#include <dolphin/os.h>
#include <string.h>
#ifdef TARGET_PC
#include <sms_modhook.h>
#include <sms_modhook.h>
#include "port_ext.h"
#endif

#ifdef TARGET_PC
// Memory-card data keeps retail's big-endian layout.
static void port_write_be(JSUMemoryOutputStream& out, const void* p, int size, int width)
{
	if (PORT_HOST_BE) {
		out.write(p, size);
		return;
	}
	for (int o = 0; o < size; o += width) {
		u8 tmp[8];
		for (int i = 0; i < width; i++)
			tmp[i] = ((const u8*)p)[o + width - 1 - i];
		out.write(tmp, width);
	}
}
static void port_swap_in_place(void* p, int size, int width)
{
	if (PORT_HOST_BE)
		return;
	u8* b = (u8*)p;
	for (int o = 0; o < size; o += width)
		for (int i = 0; i < width / 2; i++) {
			u8 t                 = b[o + i];
			b[o + i]             = b[o + width - 1 - i];
			b[o + width - 1 - i] = t;
		}
}
#define PORT_WRITE_BE(out, p, size, width) port_write_be(out, p, size, width)
#endif

TFlagManager* TFlagManager::smInstance = 0;

TFlagManager* TFlagManager::start(JKRHeap* heap)
{
#ifdef TARGET_PC
	// Eclipse (SME_extendedCorrectFlags, retail 0x802954F4): retail inlines
	// the constructor (and firstStart, saveSuccess) here, and the mod takes
	// that inlined correctFlag call; the rest is built as the constructor
	// does. The expanded copy also keeps the call apart from firstStart's own
	// correctFlag call (0x80293DE4), which a mod patches separately.
	if (smInstance == nullptr) {
		void* sms_mod_t_ = SMS_MOD_SITE(0x802954F4);
		if (sms_mod_t_ || sms_mod_target(0x80293DE4)) {
			TFlagManager* mgr = (TFlagManager*)operator new(sizeof(TFlagManager), heap, 0);
			if (mgr) {
				mgr->resetCard();
				mgr->saveSuccess();
				if (sms_mod_t_)
					((void (*)(TFlagManager*))sms_mod_t_)(mgr);
				else
					mgr->correctFlag();
				mgr->resetOpt();
				mgr->correctOptFlag();
			}
			smInstance = mgr;
			return smInstance;
		}
	}
#endif
	if (smInstance == nullptr)
		smInstance = new (heap, 0) TFlagManager;

	return smInstance;
}

void TFlagManager::end() { }

TFlagManager::TFlagManager()
{
	firstStart();
	resetOpt();
	correctOptFlag();
}

void TFlagManager::resetCard()
{
	for (int i = 0; i < 119; ++i) {
		mCardBools[i] = 0;
	}

	for (int i = 0; i < 21; ++i) {
		mCardInts[i] = 0;
	}

	mLastSaveTime       = 0;
	mLastSaveTimeBackup = 0;

#ifdef TARGET_PC
	// BetterSunshineEngine (extendResetCard, retail 0x80295470): retail
	// inlines resetGame here and the mod takes its resetStage call. The
	// expanded copy also stays itself where a mod replaces resetGame
	// (0x802950A0).
	void* sms_mod_t_ = SMS_MOD_SITE(0x80295470);
	if (sms_mod_t_ || sms_mod_target(0x802950A0)) {
		for (int i = 0; i < 4; ++i)
			mGameBools[i] = 0;
		for (int i = 0; i < 5; ++i)
			mGameInts[i] = 0;
		if (sms_mod_t_)
			((void (*)(TFlagManager*))sms_mod_t_)(this);
		else
			resetStage();
		return;
	}
#endif
	resetGame();
}

void TFlagManager::resetGame()
{
#ifdef TARGET_PC
	{ // replaced by a code mod (retail 0x802950A0)
		void* sms_mod_t_ = SMS_MOD_SITE(0x802950A0);
		if (sms_mod_t_)
			{ ((void (*)(TFlagManager*))sms_mod_t_)(this); return; }
	}
#endif

	for (int i = 0; i < 4; ++i) {
		mGameBools[i] = 0;
	}

	for (int i = 0; i < 5; ++i) {
		mGameInts[i] = 0;
	}

	resetStage();
}

void TFlagManager::resetStage()
{
#ifdef TARGET_PC
	{ // replaced by a code mod (retail 0x80294EF4)
		void* sms_mod_t_ = SMS_MOD_SITE(0x80294EF4);
		if (sms_mod_t_)
			{ ((void (*)(TFlagManager*))sms_mod_t_)(this); return; }
	}
#endif

	for (int i = 0; i < 13; ++i) {
		mStageBools[i] = 0;
	}

	for (int i = 0; i < 100; ++i) {
		mStageInts[i] = 0;
	}
}

s32 TFlagManager::getFlag(u32 flag) const
{
#ifdef TARGET_PC
	// Code mods replace entries of getFlag's switch table (retail 0x803DEE64,
	// one per flag type): Eclipse's handler for type 2 (entry at 0x803DEE6C)
	// and BetterSunshineEngine's for type 6 (entry at 0x803DEE7C). The switch
	// jumps to them with this and the flag as it got them.
	{
		unsigned int sms_mod_w_;
		u32 sms_mod_type_ = flag >> 16;
		if ((sms_mod_type_ == 2 && sms_mod_word(0x803DEE6C, &sms_mod_w_))
		    || (sms_mod_type_ == 6 && sms_mod_word(0x803DEE7C, &sms_mod_w_)))
			return ((s32(*)(const TFlagManager*, u32))(uintptr_t)sms_mod_w_)(this, flag);
	}
#endif
	u32 low = flag & 0xFFFF;
	switch (flag >> 16) {
	case 1:
		if (flag < 0x103B4) {
			return mCardBools[low >> 3] >> (low & 7) & 1;
		}
		break;
	case 2:
		if (flag < 0x20015) {
			return mCardInts[low];
		}
		break;
	case 3:
		if (flag < 0x3001D) {
			return mGameBools[low >> 3] >> (low & 7) & 1;
		}
		break;
	case 4:
		if (flag < 0x40005) {
			return mGameInts[low];
		}
		break;
	case 5:
		if (flag < 0x50064) {
			return mStageBools[low >> 3] >> (low & 7) & 1;
		}
		break;
	case 6:
		if (flag < 0x60064) {
			return mStageInts[low];
		}
		break;
	case 7:
		if (flag < FLAG_SAVED_OPTION_BOOL_END) {
			return mSavedOptionBools[low >> 3] >> (low & 7) & 1;
		}
		break;
	case 8:
		if (flag < 0x80001) {
			return mSavedOptionInts[low];
		}
		break;
	case 9:
		if (flag < FLAG_OPTION_BOOL_END) {
			return mOptionBools[low >> 3] >> (low & 7) & 1;
		}
		break;
	case 10:
		if (flag < 0xA0002) {
			return mOptionInts[low];
		}
		break;
	}
	return 0;
}

void TFlagManager::setFlag(u32 flag, s32 value)
{
#ifdef TARGET_PC
	// extensions may change or refuse the new value (port_ext.h)
	{
		const s32 sms_ext_old = getFlag(flag);
		if (value != sms_ext_old && port_ext_flag_change(flag, sms_ext_old, (int*)&value))
			return;
	}
	// As in getFlag, for setFlag's switch table (retail 0x803DEE38): Eclipse's
	// type-2 handler (entry at 0x803DEE40), BetterSunshineEngine's type-6 one
	// (entry at 0x803DEE50).
	{
		unsigned int sms_mod_w_;
		u32 sms_mod_type_ = flag >> 16;
		if ((sms_mod_type_ == 2 && sms_mod_word(0x803DEE40, &sms_mod_w_))
		    || (sms_mod_type_ == 6 && sms_mod_word(0x803DEE50, &sms_mod_w_))) {
			((void (*)(TFlagManager*, u32, s32))(uintptr_t)sms_mod_w_)(this, flag, value);
			return;
		}
	}
#endif
	u32 low = flag & 0xFFFF;
	switch (flag >> 16) {
	case 1:
		if (flag < 0x103B4) {
			mCardBools[low >> 3] &= ~(1 << (low & 7));
			mCardBools[low >> 3] |= (value & 1) << (low & 7);
		}
		break;
	case 2:
		if (flag < 0x20015) {
			mCardInts[low] = value;
		}
		break;
	case 3:
		if (flag < 0x3001D) {
			mGameBools[low >> 3] &= ~(1 << (low & 7));
			mGameBools[low >> 3] |= (value & 1) << (low & 7);
		}
		break;
	case 4:
		if (flag < 0x40005) {
			mGameInts[low] = value;
		}
		break;
	case 5:
		if (flag < 0x50064) {
			mStageBools[low >> 3] &= ~(1 << (low & 7));
			mStageBools[low >> 3] |= (value & 1) << (low & 7);
		}
		break;
	case 6:
		if (flag < 0x60064) {
			mStageInts[low] = value;
		}
		break;
	case 7:
		if (flag < FLAG_SAVED_OPTION_BOOL_END) {
			mSavedOptionBools[low >> 3] &= ~(1 << (low & 7));
			mSavedOptionBools[low >> 3] |= (value & 1) << (low & 7);
		}
		break;
	case 8:
		if (flag < 0x80001) {
			mSavedOptionInts[low] = value;
		}
		break;
	case 9:
		if (flag < FLAG_OPTION_BOOL_END) {
			mOptionBools[low >> 3] &= ~(1 << (low & 7));
			mOptionBools[low >> 3] |= (value & 1) << (low & 7);
		}
		break;
	case 10:
		if (flag < 0xA0002) {
			mOptionInts[low] = value;
		}
		break;
	}
}

bool TFlagManager::getBool(u32 flag) const
{
	switch (flag >> 16) {
	case 1:
		if (flag < 0x103B4) {
			return getFlag(flag) != 0;
		}
		break;
	case 3:
		if (flag < 0x3001D) {
			return getFlag(flag) != 0;
		}
		break;
	case 5:
		if (flag < 0x50064) {
			return getFlag(flag) != 0;
		}
		break;
	case 7:
		if (flag < FLAG_SAVED_OPTION_BOOL_END) {
			return getFlag(flag) != 0;
		}
		break;
	case 9:
		if (flag < FLAG_OPTION_BOOL_END) {
			return getFlag(flag) != 0;
		}
		break;
	}
	return false;
}

void TFlagManager::setBool(bool value, u32 flag)
{
	switch (flag >> 16) {
	case 1:
		if (flag < 0x103B4) {
			setFlag(flag, value ? 1 : 0);
		}
		break;
	case 2:
		break;
	case 3:
		if (flag < 0x3001D) {
			setFlag(flag, value ? 1 : 0);
		}
		break;
	case 4:
		break;
	case 5:
		if (flag < 0x50064) {
			setFlag(flag, value ? 1 : 0);
		}
		break;
	case 6:
		break;
	case 7:
		if (flag < FLAG_SAVED_OPTION_BOOL_END) {
			setFlag(flag, value ? 1 : 0);
		}
		break;
	case 8:
		break;
	case 9:
		if (flag < FLAG_OPTION_BOOL_END) {
			setFlag(flag, value ? 1 : 0);
		}
		break;
	case 10:
		break;
	}
}

#ifdef TARGET_PC
extern "C" int port_cheat_coin_multiplier;
#endif

void TFlagManager::incFlag(u32 flag, s32 amount)
{
#ifdef TARGET_PC
	// the coin counter is only written by coin pickups
	if (flag == 0x40002)
		amount *= port_cheat_coin_multiplier;
	// extensions may change or refuse the new value (port_ext.h)
	if (amount != 0) {
		const s32 sms_ext_old = getFlag(flag);
		s32 sms_ext_new       = sms_ext_old + amount;
		if (port_ext_flag_change(flag, sms_ext_old, (int*)&sms_ext_new))
			return;
		amount = sms_ext_new - sms_ext_old;
	}
#endif
	u32 low = flag & 0xFFFF;
	switch (flag >> 16) {
	case 2:
		if (flag < 0x20015) {
			mCardInts[low] += amount;
		}
		break;
	case 4:
		if (flag < 0x40005) {
			mGameInts[low] += amount;
		}
		break;
	case 6:
		if (flag < 0x60064) {
			mStageInts[low] += amount;
		}
		break;
	case 8:
		if (flag < 0x80001) {
			mSavedOptionInts[low] += amount;
		}
		break;
	case 10:
		if (flag < 0xA0002) {
			mOptionInts[low] += amount;
		}
		break;
	}
}

void TFlagManager::decFlag(u32 flag, s32 amount) { incFlag(flag, -amount); }

void TFlagManager::incMario(s32 amount)
{
	incFlag(0x20001, amount);
	if (99 < getFlag(0x20001)) {
		setFlag(0x20001, 99);
	}
}

bool TFlagManager::getShineFlag(u8 shine) const
{
#ifdef TARGET_PC
	// BetterSunshineEngine (words at retail 0x80294730, 0x80294734,
	// 0x80294744): the clamp tests the low 16 bits against another limit and
	// the u8 mask before the flag add is a nop; the port's shine is a u8, so
	// only the limit (the cmplwi immediate) changes anything here.
	unsigned int sms_mod_w_;
	u32 sms_mod_limit_ = 120;
	if (sms_mod_word(0x80294734, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x2800)
		sms_mod_limit_ = sms_mod_w_ & 0xFFFF;
	if (shine >= sms_mod_limit_) {
		shine = 0;
	}
#else
	if (shine >= 120) {
		shine = 0;
	}
#endif
	return ({ typedef __typeof__(getFlag(shine + 0x10000)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8029474C); sms_mod_t_ ? ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TFlagManager::*)(u32) const>(&TFlagManager::getFlag))))sms_mod_t_)(this, shine + 0x10000) : getFlag(shine + 0x10000); }) != 0;
}

void TFlagManager::setShineFlag(u8 shine)
{
#ifdef TARGET_PC
	// BetterSunshineEngine (words at retail 0x802946B4, 0x802946B8): the
	// clamp tests the low 16 bits against another limit (the cmplwi
	// immediate; the port's shine is a u8, so the wider mask changes nothing).
	unsigned int sms_mod_w_;
	u32 sms_mod_limit_ = 120;
	if (sms_mod_word(0x802946B8, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x2800)
		sms_mod_limit_ = sms_mod_w_ & 0xFFFF;
	if (shine >= sms_mod_limit_) {
		shine = 0;
	}
	// shineSetClamper (retail 0x802946D4) replaces the u8 mask and gets
	// (this, shine); the word at 0x802946D8 turns `addis r31, r3, 1` into
	// `addi r31, r3, 0`, so its result is the flag itself.
	u32 flag;
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x802946D4)) {
		flag = ((u32(*)(TFlagManager*, u32))sms_mod_t_)(this, shine);
		if (!sms_mod_word(0x802946D8, &sms_mod_w_))
			flag += 0x10000;
		else if ((sms_mod_w_ >> 16) == 0x3BE3)
			flag += (s16)sms_mod_w_;
	} else {
		flag = 0x10000 + shine;
	}
#else
	if (shine >= 120) {
		shine = 0;
	}
	u32 flag = 0x10000 + shine;
#endif
	if (getFlag(flag) == 0) {
		incFlag(0x40000, 1);
		setFlag(flag, 1);
#ifdef TARGET_PC
		// extensions hear of each new Shine (port_ext.h)
		port_ext_shine_collected((int)(flag - 0x10000), getFlag(0x40000));
#endif
	}
}

void TFlagManager::incGoldCoinFlag(u8 area, s32 amount)
{
	incFlag(0x40002, amount);
	if (({ typedef __typeof__(getFlag(0x40002)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80294664); sms_mod_t_ ? ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TFlagManager::*)(u32) const>(&TFlagManager::getFlag))))sms_mod_t_)(this, 0x40002) : getFlag(0x40002); }) > getFlag(0x20005 + area)) {
		setFlag(0x20005 + area, getFlag(0x40002));
	}
}

bool TFlagManager::getBlueCoinFlag(u8 area, u8 blueCoin) const
{
#ifdef TARGET_PC
	{ // replaced by a code mod (retail 0x80294580)
		void* sms_mod_t_ = SMS_MOD_SITE(0x80294580);
		if (sms_mod_t_)
			return ((bool (*)(const TFlagManager*, unsigned char, unsigned char))sms_mod_t_)(this, area, blueCoin);
	}
#endif

	u8 stage = SMS_getShineStage(area);
	if (stage == 0 || stage >= 10) {
		stage = 1;
	}
	if (blueCoin >= 50) {
		blueCoin = 0;
	}
	u32 flag = 0x10078 + (stage - 1) * 50 + blueCoin;
	return getFlag(flag) != 0;
}

void TFlagManager::setBlueCoinFlag(u8 area, u8 blueCoin)
{
#ifdef TARGET_PC
	{ // replaced by a code mod (retail 0x802944CC)
		void* sms_mod_t_ = SMS_MOD_SITE(0x802944CC);
		if (sms_mod_t_)
			{ ((void (*)(TFlagManager*, unsigned char, unsigned char))sms_mod_t_)(this, area, blueCoin); return; }
	}
#endif

	u8 unused[8];
	u8 stage = SMS_getShineStage(area);
	if (stage == 0 || stage >= 10) {
		stage = 1;
	}
	if (blueCoin >= 50) {
		blueCoin = 0;
	}
	u32 flag = 0x10078 + (stage - 1) * 50 + blueCoin;
	if (getFlag(flag) == 0) {
		incFlag(0x40001, 1);
		setFlag(flag, 1);
	}
}

bool TFlagManager::getNozzleRight(u8 area, u8 nozzle) const
{
	u8 stage = SMS_getShineStage(area);
	if (stage == 0 || stage >= 10) {
		stage = 1;
	}
	if (nozzle >= 2) {
		nozzle = 0;
	}
	u32 flag = 0x10366 + (stage - 1) * 2 + nozzle;
	return getFlag(flag) != 0;
}

void TFlagManager::setNozzleRight(u8 area, u8 nozzle)
{
	char unused[8];
	unsigned char stage = SMS_getShineStage(area);
	if (stage == 0 || stage >= 10) {
		stage = 1;
	}
	if (nozzle >= 2) {
		nozzle = 0;
	}
	u32 flag = 0x10366 + (stage - 1) * 2 + nozzle;
	if (getFlag(flag) == 0) {
		setFlag(flag, 1);
	}
}

void TFlagManager::load(JSUMemoryInputStream& in)
{
	resetCard();

	u32 magic;
	in.read(&magic, sizeof(magic));
#ifdef TARGET_PC
	port_swap_in_place(&magic, 4, 4);
#endif

	if (magic == 4) {
		in.read(&mLastSaveTime, sizeof(mLastSaveTime));
#ifdef TARGET_PC
		port_swap_in_place(&mLastSaveTime, 8, 8);
#endif

		u64 padding1 = 0;
		in.read(&padding1, sizeof(padding1));

		u32 padding2;
		in.read(&padding2, sizeof(padding2));

		u16 padding3;
		in.read(&padding3, sizeof(padding3));

		u16 padding4;
		in.read(&padding4, sizeof(padding4));

		u32 padding5;
		for (int i = 0; i < 16; ++i) {
			in.read(&padding5, sizeof(padding5));
		}

		in.read(&mCardBools, sizeof(mCardBools));
		in.skip(0x200 - sizeof(mCardBools));
		in.read(&mCardInts, sizeof(mCardInts));
#ifdef TARGET_PC
		port_swap_in_place(mCardInts, sizeof(mCardInts), 4);
#endif
#ifdef TARGET_PC
		// BetterSunshineEngine (extendFlagManagerLoad, retail 0x80294334;
		// the word at 0x80294338 branches over the skip call): the mod gets
		// the stream (r3) and reads its own data from the padding.
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x80294334))
			((void (*)(JSUMemoryInputStream*))sms_mod_t_)(&in);
		else
#endif
		in.skip(0x200 - sizeof(mCardInts));
	}

	memcpy(mSavedCardBools, mCardBools, sizeof(mCardBools));
	memcpy(mSavedCardInts, mCardInts, sizeof(mCardInts));
	mSavedLastSaveTime = mLastSaveTime;
	({ typedef __typeof__(correctFlag()) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8029437C); if (sms_mod_t_) ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TFlagManager::*)()>(&TFlagManager::correctFlag))))sms_mod_t_)(this); else correctFlag(); });
}

void TFlagManager::restore()
{
	resetCard();
	mLastSaveTime = mSavedLastSaveTime;
	memcpy(mCardBools, mSavedCardBools, sizeof(mCardBools));
	memcpy(mCardInts, mSavedCardInts, sizeof(mCardInts));
#ifdef TARGET_PC
	// Eclipse (SME_extendedCorrectFlags, retail 0x80294038). Eclipse also
	// registers it at 0x802944F4, a branch in setBlueCoinFlag, which it
	// replaces whole (0x802944CC): never reached.
	SMS_MOD_CALLM(0x80294038, TFlagManager, correctFlag, correctFlag(), this);
#else
	correctFlag();
#endif
}

void TFlagManager::firstStart()
{
	resetCard();
	saveSuccess();
	({ typedef __typeof__(correctFlag()) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80293DE4); if (sms_mod_t_) ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TFlagManager::*)()>(&TFlagManager::correctFlag))))sms_mod_t_)(this); else correctFlag(); });
}

void TFlagManager::correctFlag()
{
	if (getFlag(0x20001) < 3)
		setFlag(0x20001, 3);

	if (getFlag(0x20002) == 0)
		setFlag(0x20002, 3500);

	if (getFlag(0x20003) == 0)
		setFlag(0x20003, 3000);

	if (getFlag(0x20014) == 0)
		setFlag(0x20014, 4000);

	if (getFlag(0x20004) == 0)
		setFlag(0x20004, 3000);

	setBool(true, 0x1039A);
	setBool(true, 0x1039D);

	int shines = 0;
#ifdef TARGET_PC
	// BetterSunshineEngine (word at retail 0x80293AF8): `addi r31, r31,
	// 0x77` sets another last shine flag for the count.
	unsigned int sms_mod_w_;
	u32 sms_mod_last_ = 0x10077;
	if (sms_mod_word(0x80293AF8, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x3BFF)
		sms_mod_last_ = 0x10000 + (s16)sms_mod_w_;
	for (u32 flag = 0x10000; flag <= sms_mod_last_; ++flag) {
#else
	for (u32 flag = 0x10000; flag <= 0x10077; ++flag) {
#endif
#ifdef TARGET_PC
		// BetterSunshineEngine (extendShineCounterIDLogic, retail 0x80293B10):
		// the count reads its extended shine ids.
		bool sms_mod_has_;
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x80293B10))
			sms_mod_has_ = ((bool (*)(TFlagManager*, u32))sms_mod_t_)(this, flag);
		else
			sms_mod_has_ = getFlag(flag) != 0;
		if (sms_mod_has_) {
#else
		if (getFlag(flag) != 0) {
#endif
			++shines;
		}
	}
	setFlag(0x40000, shines);

	int blues = 0;
	for (u32 flag = 0x10078; flag <= 0x10365; ++flag) {
		if (getFlag(flag) != 0) {
			++blues;
		}
	}
	setFlag(0x40001, blues);
}

void TFlagManager::save(JSUMemoryOutputStream& out)
{
	// Reserves the 8-byte slot retail's frame shows above every other local of
	// this function and that its body never references: an OSTime the original
	// declared ahead of the save header and then left unused.
	OSTime unusedTime;

	mLastSaveTimeBackup = mLastSaveTime;
	mLastSaveTime       = OSGetTime();

	incFlag(0x20000, 1);

	u32 magic = 4;
#ifdef TARGET_PC
	PORT_WRITE_BE(out, &magic, 4, 4);
#else
	out.write(&magic, sizeof(magic));
#endif

	s64 time = mLastSaveTime;
#ifdef TARGET_PC
	PORT_WRITE_BE(out, &time, 8, 8);
#else
	out.write(&time, sizeof(time));
#endif

	u64 padding = 0;
	out.write(&padding, sizeof(padding));

	s32 saveCount = getFlag(0x20000);
#ifdef TARGET_PC
	PORT_WRITE_BE(out, &saveCount, 4, 4);
#else
	out.write(&saveCount, sizeof(saveCount));
#endif

	u16 shineCount = getFlag(0x40000);
#ifdef TARGET_PC
	PORT_WRITE_BE(out, &shineCount, 2, 2);
#else
	out.write(&shineCount, sizeof(shineCount));
#endif

	u16 padding2 = 0;
	out.write(&padding2, sizeof(padding2));

	for (s32 i = 0; i < 16; ++i) {
		u32 padding3 = 0;
		out.write(&padding3, sizeof(padding3));
	}

	out.write(mCardBools, sizeof(mCardBools));
	out.skip(0x200 - sizeof(mCardBools), 0);
#ifdef TARGET_PC
	PORT_WRITE_BE(out, mCardInts, sizeof(mCardInts), 4);
#else
	out.write(mCardInts, sizeof(mCardInts));
#endif
#ifdef TARGET_PC
	// BetterSunshineEngine (extendFlagManagerSave, retail 0x802939B8; the
	// word at 0x802939BC branches over the skip call): the mod gets the
	// stream (r3) and writes its own data in place of the padding.
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x802939B8))
		((void (*)(JSUMemoryOutputStream*))sms_mod_t_)(&out);
	else
#endif
	out.skip(0x200 - sizeof(mCardInts), 0);
}

void TFlagManager::saveSuccess()
{
	memcpy(mSavedCardBools, mCardBools, sizeof(mCardBools));
	memcpy(mSavedCardInts, mCardInts, sizeof(mCardInts));
	mSavedLastSaveTime = mLastSaveTime;
}

void TFlagManager::saveFail()
{
	mLastSaveTime = mLastSaveTimeBackup;
	incFlag(0x20000, -1);
}

void TFlagManager::resetOpt()
{
	for (int i = 0; i < 1; ++i)
		mSavedOptionBools[i] = 0;
	for (int i = 0; i < 1; ++i)
		mSavedOptionInts[i] = 0;
}

// The option flags live twice: 0x7xxxx/0x8xxxx are the memory-card copy and
// 0x9xxxx/0xAxxxx the live copy, so this and saveOption() are exact mirrors of
// each other -- 0x70000<->0x90000, 0x80000<->0xA0001, 0x70002<->0x90001.
void TFlagManager::correctOptFlag()
{
	setBool(!getBool(0x70000), 0x90000);

	if (OSGetSoundMode() == 0) {
		setFlag(0xA0000, 0);
	} else {
		setFlag(0xA0000, getBool(0x70001) ? 2 : 1);
	}

	setFlag(0xA0001, getFlag(0x80000));
	setBool(getBool(0x70002), 0x90001);
}

void TFlagManager::loadOption(JSUMemoryInputStream& in)
{
	resetOpt();

	u32 magic;
	in.read(&magic, sizeof(magic));
#ifdef TARGET_PC
	port_swap_in_place(&magic, 4, 4);
#endif
	if (magic == 2) {
		in.read(mSavedOptionBools, sizeof(mSavedOptionBools));
		in.read(mSavedOptionInts, sizeof(mSavedOptionInts));
#ifdef TARGET_PC
		port_swap_in_place(mSavedOptionInts, sizeof(mSavedOptionInts), 4);
#endif
	}

	correctOptFlag();
}

void TFlagManager::saveOption(JSUMemoryOutputStream& out)
{
	u32 magic = 2;
#ifdef TARGET_PC
	PORT_WRITE_BE(out, &magic, 4, 4);
#else
	out.write(&magic, sizeof(magic));
#endif
	setBool(!getBool(0x90000), 0x70000);
	switch (getFlag(0xA0000)) {
	case 0:
		OSSetSoundMode(0);
		setBool(false, 0x70001);
		break;
	case 1:
		OSSetSoundMode(1);
		setBool(false, 0x70001);
		break;
	case 2:
		OSSetSoundMode(1);
		setBool(true, 0x70001);
	}
	setFlag(0x80000, getFlag(0xA0001));
	setBool(getBool(0x90001), 0x70002);
	out.write(mSavedOptionBools, sizeof(mSavedOptionBools));
#ifdef TARGET_PC
	PORT_WRITE_BE(out, mSavedOptionInts, sizeof(mSavedOptionInts), 4);
#else
	out.write(mSavedOptionInts, sizeof(mSavedOptionInts));
#endif
}
