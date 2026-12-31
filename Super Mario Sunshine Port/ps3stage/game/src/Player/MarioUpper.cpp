#include <Player/MarioAnimeData.hpp>
#include <Player/Mario.hpp>
#include <M3DUtil/M3UModelMario.hpp>

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>

#ifdef TARGET_PC
#include <sms_modhook.h>

// BetterSunshineEngine's extended animation table (bse/src/player.cpp);
// weak, as it exists only with the mod linked in.
extern TMarioAnimeData sPlayerAnimeDatas[] SMS_MOD_WEAK_IMPORT;

// gMarioAnimeData, or BetterSunshineEngine's table when its patch at
// retail 0x802624E8 (isPumpOkCallingExt, an assembly routine that loads
// r0 = sPlayerAnimeDatas in place of the addi of gMarioAnimeData's low
// half; an empty stub on the port) is registered and the table linked in.
static inline TMarioAnimeData* MarioUpperAnimeDatas()
{
	const void* ext = sPlayerAnimeDatas;
	return SMS_MOD_SITE(0x802624E8) && ext != nullptr ? sPlayerAnimeDatas
	                                                  : gMarioAnimeData;
}
#endif

void TMario::checkPumping()
{
	if (unk108->mAnalogR > 0.0f && mUpperState != UPPER_STATE_PUMPING) {
		mUpperState   = UPPER_STATE_PUMPING;
		mPumpCooldown = 0;
		return;
	}

	if ((gpMarioOriginal == this) && gpCamera->isLButtonCamera() != false
	    && checkPumpEnable()) {
		mUpperState   = UPPER_STATE_HOLDING_PUMP;
		mPumpCooldown = 0;
		return;
	}

	if (mStatus == MARIO_STATUS_TOROCCO) {
		mUpperState   = UPPER_STATE_HOLDING_PUMP;
		mPumpCooldown = 0;
		return;
	}

	if (mStatus == MARIO_STATUS_SQUAT && mUpperState == UPPER_STATE_IDLE) {
		mUpperState   = UPPER_STATE_HOLDING_PUMP;
		mPumpCooldown = 0;
		return;
	}

	if (checkFlag(MARIO_FLAG_FLUDD_EMITTING)) {
		mUpperState   = UPPER_STATE_PUMPING;
		mPumpCooldown = 0;
		return;
	}
}

BOOL TMario::checkPumpEnable()
{
	if ((getFludd() != nullptr) && checkFlag(MARIO_FLAG_HAS_FLUDD)
#ifdef TARGET_PC
	    && MarioUpperAnimeDatas()[mAnimationId].isPumpOK() && !onYoshi()
#else
	    && gMarioAnimeData[mAnimationId].isPumpOK() && !onYoshi()
#endif
	    && (!isSinking()
	        || !((mSinkTimer / (float)mGraffitoParams.mSinkTime.get()
	              > mGraffitoParams.mSinkPumpLimit.get())))
	    && mUpperState != UPPER_STATE_FIXED_ANIMATION
	    && mUpperState != UPPER_STATE_UNK3
	    && mUpperState != UPPER_STATE_HOLDING_OBJECT
#ifdef TARGET_PC
	    // BetterSunshineEngine (checkAirNozzle, retail 0x80262580, with the
	    // word at 0x80262584: cmpwi r3, 0): its result (it reads this from
	    // r31) replaces the status test.
	    && ((SMS_MOD_SITE(0x80262580)
	             ? (SMS_MOD_GPR(31, this),
	                ((bool (*)())SMS_MOD_SITE(0x80262580))())
	             : mStatus != MARIO_STATUS_ROCKET_LANDING)
#else
	    && (mStatus != MARIO_STATUS_ROCKET_LANDING
#endif
	        || !getFludd()->checkCurrentNozzleRocketType(
	            TWaterGun::Rocket))
	    && (!getFludd()->checkCurrentNozzleKind(TWaterGun::Rocket)
	        || !getFludd()->checkCurrentNozzleTriggerSprayState(
	            TNozzleTrigger::DEAD))
	    && !mWaterGun->isSwitchingToSprayNozzle()
	    && !mWaterGun->isSwitchingToSecondaryNozzle()
	    && !checkStatusType(MARIO_STATUS_FLAG_UNK1000)) {
		return TRUE;
	}

	mUpperState   = UPPER_STATE_IDLE;
	mPumpCooldown = 0;
	return FALSE;
}

void TMario::stateMachineUpper()
{
	switch (mUpperState) {
	case UPPER_STATE_PUMPING:
		if (!checkPumpEnable()) {
			mModel->getFrameCtrl(1).setFrame(0.0f);
			mUpperState = UPPER_STATE_IDLE;
		}
		if ((
#ifdef TARGET_PC
		        // BetterSunshineMoveset (getMarioControllerWorkForKeepHover,
		        // retail 0x8026231C): the call replaces the load of the
		        // controller work and returns it (it reads this from r31).
		        SMS_MOD_SITE(0x8026231C)
		            ? (SMS_MOD_GPR(31, this),
		               ((TMarioControllerWork* (*)())SMS_MOD_SITE(0x8026231C))())
		            :
#endif
		            unk108)
		        ->mAnalogR
		    == 0.0f) {
			mUpperState   = UPPER_STATE_HOLDING_PUMP;
			mPumpCooldown = mUpperBodyParams.mPumpWaitTime.get();
		}
		if (!checkFlag(MARIO_FLAG_IN_ANY_WATER) && mWaterGun != nullptr
		    && mWaterGun->isEmitting()) {
			emitSweatSometimes();
		}
		break;

	case UPPER_STATE_HOLDING_PUMP:
		if (!checkPumpEnable()) {
			mModel->getFrameCtrl(1).setFrame(0.0f);
			mUpperState = UPPER_STATE_IDLE;
		}
		if (mPumpCooldown != 0) {
			mPumpCooldown -= 1;
		} else {
			mModel->getFrameCtrl(1).setFrame(0.0f);
			mUpperState = UPPER_STATE_IDLE;
		}
		checkPumping();
		break;

	case UPPER_STATE_HOLDING_OBJECT:
		if (getStatus() == MARIO_STATUS_PUTTING)
			mUpperState = UPPER_STATE_IDLE;

#ifdef TARGET_PC
		// BetterSunshineEngine (objGrabHandler, retail 0x80262400, with the
		// word at 0x80262404: cmpwi r3, 0): the call runs the grab callback a
		// mod registered for the held object and returns it (it reads this
		// from r31).
		if ((SMS_MOD_SITE(0x80262400)
		         ? (SMS_MOD_GPR(31, this),
		            ((THitActor* (*)())SMS_MOD_SITE(0x80262400))())
		         : (THitActor*)mHeldObject)
		    == nullptr)
#else
		if (mHeldObject == nullptr)
#endif
			mUpperState = UPPER_STATE_IDLE;

		if (getStatus() == MARIO_STATUS_RUN && mForwardVel > 20.0f)
			emitSweatSometimes();
		break;

	case UPPER_STATE_FIXED_ANIMATION:
		if (mModel->someAnimationCompleted())
			mUpperState = UPPER_STATE_IDLE;
		break;

	case UPPER_STATE_UNK3:
	case UPPER_STATE_IDLE:
	default:
		if (checkPumpEnable())
			checkPumping();
		break;
	}
}
