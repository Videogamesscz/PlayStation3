#include <Player/Mario.hpp>
#include <M3DUtil/M3UModelMario.hpp>

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>

#ifdef TARGET_PC
#include <sms_modhook.h>
#include <sms_modhook.h>
#endif

BOOL TMario::taking()
{
	if ((mInput & 4) != 0) {
		return changePlayerDropping(MARIO_STATUS_LANDING, 0);
	}

	setAnimation(ANIM_RAISE, 1.0f);
	if (unk384 != nullptr && mModel->getFrameCtrl(0).checkPass(
#ifdef TARGET_PC
	        // BetterSunshineMoveset (chooseGrabDistancing, retail 0x8023F964):
	        // the call replaces the load of the frame (11.0f) and returns it in
	        // f1 (it reads this from r31 and gives mModel back in r3).
	        ({
		        f32 sms_frame_ = 11.0f;
		        if (void* sms_mod_t_ = SMS_MOD_SITE(0x8023F964)) {
			        SMS_MOD_GPR(31, this);
			        sms_frame_ = ((f32 (*)(M3UModelMario*))sms_mod_t_)(mModel);
		        }
		        sms_frame_;
	        })
#else
	        11.0f
#endif
	            )) {
		if (unk384->receiveMessage(this, HIT_MESSAGE_TAKE) == true) {
			startVoice(MSD_SE_MV15_EXERT_INST_01);
			mHeldObject = (TTakeActor*)unk384;
		} else {
			return changePlayerStatus(MARIO_STATUS_WAIT, 0, false);
		}
		unk384 = nullptr;
	}
	if (({ typedef __typeof__(isLast1AnimeFrame()) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8023F9DC); sms_mod_t_ ? ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TMario::*)()>(&TMario::isLast1AnimeFrame))))sms_mod_t_)(this) : isLast1AnimeFrame(); })) {
		mUpperState   = UPPER_STATE_HOLDING_OBJECT;
		mPumpCooldown = 0;
		return changePlayerStatus(MARIO_STATUS_WAIT, 0, false);
	} else {
		waitProcess();
		return FALSE;
	}
}

BOOL TMario::takePose()
{
	if ((mInput & 4) != 0)
		return changePlayerDropping(MARIO_STATUS_LANDING, 0);

	if (isLast1AnimeFrame()) {
		setAnimation(ANIM_WAIT, 1.0f);
		return changePlayerStatus(MARIO_STATUS_WAIT, 0, false);
	}

	stopCommon(ANIM_GET_FAIL, MARIO_STATUS_WAIT);
	return FALSE;
}

BOOL TMario::catchLost()
{
	if ((mInput & 2) != 0) {
		if (considerRotateJumpStart())
			return TRUE;

		return changePlayerJumping(MARIO_STATUS_JUMP, false);
	}

	if ((mInput & 4) != 0)
		return changePlayerStatus(MARIO_STATUS_LANDING, 0, false);

	if ((mInput & 8) != 0)
		return changePlayerStatus(MARIO_STATUS_SLIP, 0, false);

	stopCommon(ANIM_LOST, MARIO_STATUS_WAIT);
	return FALSE;
}

BOOL TMario::putting()
{
	if ((mInput & 4) != 0)
		return changePlayerDropping(MARIO_STATUS_LANDING, 0);

	stopCommon(ANIM_PUT, MARIO_STATUS_WAIT);
	if (mHeldObject != nullptr && mModel->getFrameCtrl(0).checkPass(20.0f)) {
		mHeldObject->receiveMessage(this, HIT_MESSAGE_PUT);
		mHeldObject = nullptr;
	}

	return FALSE;
}

BOOL TMario::pitching()
{
	if ((mInput & 4) != 0)
		return changePlayerDropping(MARIO_STATUS_LANDING, 0);

	stopCommon(ANIM_THROW, MARIO_STATUS_WAIT);
	checkThrowObject();
	return FALSE;
}

BOOL TMario::actnMain()
{
	u32 status = mStatus;

	BOOL result = FALSE;

	switch (status) {
	case MARIO_STATUS_TAKE:
		result = taking();
		break;

	case MARIO_STATUS_TAKE_POSE:
		result = takePose();
		break;

	case MARIO_STATUS_CATCH_LOST:
		result = catchLost();
		break;

	case MARIO_STATUS_PUTTING:
		result = putting();
		break;

	case MARIO_STATUS_PITCHING:
		result = pitching();
		break;
	}
	return result;
}
