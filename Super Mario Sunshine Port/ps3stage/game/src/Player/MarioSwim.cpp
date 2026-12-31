#include <Player/Mario.hpp>
#include <MarioUtil/MathUtil.hpp>
#include <System/Particles.hpp>
#include <Map/MapData.hpp>
#include <MSound/MSound.hpp>

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>

#ifdef TARGET_PC
#include <sms_modhook.h>
#include <sms_modhook.h>
#endif

// UNUSED (0x1c in the map): a status predicate. No live caller inlines it
// (MarioSwim is instruction-exact throughout without it), so only the map
// size constrains the body.
bool TMario::isSwimWaiting()
{
	if (getStatus() == MARIO_STATUS_SWIM_WAIT)
		return true;
	return false;
}

#ifdef TARGET_PC
extern "C" int port_cheat_movement_speed;
#endif

static f32 swimMovementScale(TMario* mario)
{
#ifdef TARGET_PC
	if (mario->isMario())
		return (f32)port_cheat_movement_speed;
#endif
	return 1.0f;
}

void TMario::doSwimming()
{
	if (mInput & 0x8000) {
		changePlayerStatus(MARIO_STATUS_SWIM_DIVE, 0, false);
		return;
	}

	if ((
#ifdef TARGET_PC
	        // BetterSunshineEngine (enhanceWaterSurfaceRiding, retail
	        // 0x80272FB0, with the word at 0x80272FB4: lfs f0, 0xf0(r31)): the
	        // call (the end depth in f1, the floor height in f2; it reads this
	        // from r31) returns the height compared with the water surface,
	        // loaded after it.
	        SMS_MOD_SITE(0x80272FB0)
	            ? (SMS_MOD_GPR(31, this),
	               ((f32 (*)(f32, f32))SMS_MOD_SITE(0x80272FB0))(
	                   mSwimParams.mEndDepth.get(), mFloorPosition.y))
	            :
#endif
	            mFloorPosition.y + mSwimParams.mEndDepth.get())
	    > mFloorPosition.z) {
		changePlayerStatus(MARIO_STATUS_WAIT, 0, false);
		return;
	}

	mForwardVel += mIntendedMag * mSwimParams.mMoveSp.get() * 0.03125f * swimMovementScale(this);
	mForwardVel *= mSwimParams.mMoveBrake.get();

	f32 rotMinF, rotMaxF;
	if (isUpperPumpingStyle()) {
		rotMinF = (f32)mSwimParams.mPumpingRotSpMin.get();
		rotMaxF = (f32)mSwimParams.mPumpingRotSpMax.get();
	} else {
		rotMinF = (f32)mSwimParams.mSwimmingRotSpMin.get();
		rotMaxF = (f32)mSwimParams.mSwimmingRotSpMax.get();
	}

	s16 rotSp    = mForwardVel * (rotMaxF - rotMinF) * 0.03125f + rotMinF;
	s16 diff     = mIntendedYaw - mFaceAngle.y;
	mFaceAngle.y = mIntendedYaw - IConverge(diff, 0, rotSp, rotSp);

	setPlayerVelocity(mForwardVel);

	mVel.y -= mSwimParams.mGravity.get();

	f32 depthRatio
	    = (mFloorPosition.z - getPosition().y) / mSwimParams.mFloatHeight.get();
	if (depthRatio < 0.0f)
		depthRatio = 0.0f;
	if (depthRatio > 1.0f)
		depthRatio = 1.0f;

	if (mAnimationId == ANIM_SWIM_WAIT || mAnimationId == ANIM_SWIM_START
	    || getStatus() == MARIO_STATUS_SWIM_WAIT)
		depthRatio *= mSwimParams.mWaitBouyancy.get();
	else
		depthRatio *= mSwimParams.mMoveBouyancy.get();

	mVel.y += depthRatio;
	mVel.y *= mSwimParams.mUpDownBrake.get();

	switch (({ typedef __typeof__(jumpProcess(1)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80273198); sms_mod_t_ ? ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TMario::*)(int)>(&TMario::jumpProcess))))sms_mod_t_)(this, 1) : jumpProcess(1); })) {
	case 1:
		break;
	case 2:
		if (checkFlag(MARIO_FLAG_FLUDD_EMITTING)) {
			if (isUnderWater()) {
				mForwardVel = 0.8f * -mForwardVel;
				changePlayerStatus(MARIO_STATUS_SWIM_P_DAMAGE, 0, true);
			} else {
				changePlayerStatus(MARIO_STATUS_JUMP_BACK_DOWN, 0, true);
				mForwardVel = 0.8f * -mForwardVel;
				mVel.y      = 50.0f;
			}
		} else {
			setPlayerVelocity(0.0f);
			mVel.y = 0.0f;
		}
		break;
	}

	if (mFloorPosition.z > mFloorPosition.y + 400.0f
	    && mPosition.y < mFloorPosition.y + 100.0f
	    && getStatus() != MARIO_STATUS_SWIM_WAIT) {
		mFootprintPos   = getPosition();
		mFootprintPos.y = mFloorPosition.y;
		gpMarioParticleManager->emitAndBindToPosPtr(PARTICLE_MS_M_SEASMOKE,
		                                            &mFootprintPos, 1, this);
	}

#ifdef TARGET_PC
	// BetterSunshineEngine writes a nop over this store (retail 0x802732DC).
	unsigned int sms_mod_w_;
	if (sms_mod_word(0x802732DC, &sms_mod_w_) && sms_mod_w_ == 0x60000000)
		return;
#endif
	if (mPosition.y < mFloorPosition.y + 35.0f)
		mPosition.y = mFloorPosition.y + 35.0f;
}

BOOL TMario::checkSwimJump()
{
	if (mInput & 0x2) {
		if (checkFlag(MARIO_FLAG_FLUDD_EMITTING) && !isUnderWater()) {
			mPosition.y = 1.0f + mFloorPosition.z;
			startSoundActor(MSD_SE_MA_SURF_JUMP);
			return changePlayerJumping(MARIO_STATUS_BROAD_JUMP, 0);
		}

		if (mFloorPosition.z - mSwimParams.mCanJumpDepth.get() < mPosition.y) {
			bool doJump = false;
			if (getIntendedMag() == 0.0f)
				doJump = true;
			if (mWallPlane != nullptr)
				doJump = true;
			s16 diff = mModelFaceAngle - mIntendedYaw;
			if (diff < -0x5555 || diff > 0x5555)
				doJump = true;
			if (doJump == true) {
				inOutWaterEffect(mFloorPosition.z);
				changePlayerStatus(MARIO_STATUS_JUMP, 0, false);
				return 1;
			}
		}

		if (getIntendedMag() == 0.0f)
			return changePlayerStatus(MARIO_STATUS_SWIM_UP, 0, false);
		return changePlayerStatus(MARIO_STATUS_SWIM_PADDLE_START, 0, false);
	}
	return 0;
}

BOOL TMario::checkSwimToHangFence()
{
	if (getIntendedMag() > 0.0f && mWallPlane != nullptr
	    && (
#ifdef TARGET_PC
	        // Retail inlines this into swimMain (its only caller). The mods'
	        // canClimbUnderwater (retail 0x80272660, with the words at
	        // 0x80272664: cmpwi r4, 0 and 0x80272668: beq) replaces the fence
	        // test: it gets the wall (and reads this from r31) and returns
	        // its verdict in r4. (Both BetterSunshineEngine's and Eclipse's
	        // copies sit in #if 0 blocks.)
	        SMS_MOD_SITE(0x80272660)
	            ? (SMS_MOD_GPR(31, this),
	               ((TBGCheckData* (*)(TBGCheckData*))SMS_MOD_SITE(0x80272660))(
	                   (TBGCheckData*)mWallPlane),
	               sms_mod_gpr[4] != 0)
	            :
#endif
	            mWallPlane->isFence())) {
		s16 wallAng
		    = matan(mWallPlane->getNormal().z, mWallPlane->getNormal().x);
		s16 diff = mFaceAngle.y - wallAng;
		if (diff < -0x5555 || diff > 0x5555) {
			mFaceAngle.y    = wallAng + 0x8000;
			mModelFaceAngle = mFaceAngle.y;
			mPosition.y += 100.0f;
			return changePlayerStatus(MARIO_STATUS_FENCE_CATCH, 0, false);
		}
	}
	return 0;
}

BOOL TMario::swimStart()
{
	doSwimming();

	if (!checkStatusType(MARIO_STATUS_FLAG_SWIMMING))
		return 1;

	setAnimation(ANIM_PADDLE_SWIM_START, 1.0f);

	if (isLast1AnimeFrame())
		changePlayerStatus(MARIO_STATUS_SWIM_WAIT, 0, false);

	return 0;
}

BOOL TMario::swimWait()
{
	setAnimation(ANIM_PADDLE_SWIM_WAIT, 1.0f);

	if (mInput & 0x1)
		return changePlayerStatus(MARIO_STATUS_SWIM_WAIT_TO_PADDLE, 0, false);

	doSwimming();

	if (!checkStatusType(MARIO_STATUS_FLAG_SWIMMING))
		return 1;

	setAnimation(ANIM_PADDLE_SWIM_WAIT, 1.0f);

	SMSGetMSound()->startSeRandPlay(MSD_SE_MA_WATER_WAIT, 0);
	return 0;
}

BOOL TMario::swimWaitToPaddle()
{
	setAnimation(ANIM_WAIT_TO_PADDLE, 1.0f);

	if (isLast1AnimeFrame())
		changePlayerStatus(MARIO_STATUS_SWIM_PADDLE_START, 0, false);

	doSwimming();

	if (!checkStatusType(MARIO_STATUS_FLAG_SWIMMING))
		return 1;

	return 0;
}

BOOL TMario::swimPaddleStart()
{
	setAnimation(ANIM_PADDLE_START, 1.0f);
	mForwardVel += mSwimParams.mPaddleSpeedUp.get() * swimMovementScale(this);
	mVel.y += mSwimParams.mPaddleJumpUp.get();

	if (isLast1AnimeFrame())
		changePlayerStatus(MARIO_STATUS_SWIM_PADDLE, 0, false);

	doSwimming();

	if (!checkStatusType(MARIO_STATUS_FLAG_SWIMMING))
		return 1;

	return 0;
}

BOOL TMario::swimPaddle()
{
	f32 anmRate = 0.5f;
	if (checkFlag(MARIO_FLAG_FLUDD_EMITTING))
		anmRate = 5.0f;
	setAnimation(ANIM_PADDLE_SWIM, anmRate);

	if (checkFlag(MARIO_FLAG_FLUDD_EMITTING)) {
		f32 dashMax = mDeParams.mDashMax.get();
		({ typedef __typeof__(setPlayerVelocity(dashMax)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80272D40); if (sms_mod_t_) ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TMario::*)(float)>(&TMario::setPlayerVelocity))))sms_mod_t_)(this, dashMax); else setPlayerVelocity(dashMax); });
		startSoundActor(MSD_SE_PO_SPREAD);
		startSoundActor(MSD_SE_MA_SURF_WATER);
	}

	if (getIntendedMag() == 0.0f)
		changePlayerStatus(MARIO_STATUS_SWIM_PADDLE_END, 0, false);

	doSwimming();

	if (!checkStatusType(MARIO_STATUS_FLAG_SWIMMING))
		return 1;

	if (checkFlag(MARIO_FLAG_FLUDD_EMITTING) && !isUnderWater())
		surfingEffect();

	return 0;
}

BOOL TMario::swimPaddleEnd()
{
	setAnimation(ANIM_PADDLE_END, 1.0f);

	if (isLast1AnimeFrame())
		return changePlayerStatus(MARIO_STATUS_SWIM_PADDLE_END_TO_WAIT, 0,
		                          false);

	doSwimming();

	if (!checkStatusType(MARIO_STATUS_FLAG_SWIMMING))
		return 1;

	return 0;
}

BOOL TMario::swimPaddleEndToWait()
{
	setAnimation(ANIM_PADDLE_TO_WAIT, 1.0f);

	if (isLast1AnimeFrame())
		return changePlayerStatus(MARIO_STATUS_SWIM_WAIT, 0, false);

	doSwimming();

	if (!checkStatusType(MARIO_STATUS_FLAG_SWIMMING))
		return 1;

	return 0;
}

BOOL TMario::swimUp()
{
	setAnimation(ANIM_FLOAT, 1.0f);
	mVel.y += mSwimParams.mFloatUp.get();

	if (isLast1AnimeFrame()) {
		setAnimation(ANIM_PADDLE_SWIM_WAIT, 1.0f);
		return changePlayerStatus(MARIO_STATUS_SWIM_WAIT, 0, false);
	}

	doSwimming();

	if (!checkStatusType(MARIO_STATUS_FLAG_SWIMMING))
		return 1;

	return 0;
}

BOOL TMario::swimDive()
{
	setAnimation(ANIM_SWIM_DIVE, 1.0f);

	if (getMotionFrameCtrl().checkPass(16.0f))
		unk366 = mSwimParams.mWaitSinkTime.get();

	if (unk366 > 0) {
		unk366 -= 1;
		mVel.y -= mSwimParams.mWaitSinkSpeed.get();
	}

	if (isLast1AnimeFrame()) {
		setAnimation(ANIM_PADDLE_SWIM_WAIT, 1.0f);
		return changePlayerStatus(MARIO_STATUS_SWIM_PADDLE_END, 0, false);
	}

	doSwimming();

	if (!checkStatusType(MARIO_STATUS_FLAG_SWIMMING))
		return 1;

	return 0;
}

BOOL TMario::swimPDamage()
{
	doSwimming();
	jumpingDemoCommon(MARIO_STATUS_SWIM_P_DAMAGE, ANIM_SWIM_P_DAMAGE, 0.0f);

	if (isLast1AnimeFrame())
		changePlayerStatus(MARIO_STATUS_SWIM_WAIT, 0, false);

	return 0;
}

BOOL TMario::swimDown()
{
	doSwimming();
	jumpingDemoCommon(MARIO_STATUS_SWIM_DOWN, ANIM_SWIM_DOWN, 0.0f);
	return 0;
}

BOOL TMario::swimPDown()
{
	doSwimming();
	jumpingDemoCommon(MARIO_STATUS_SWIM_P_DOWN, ANIM_SWIM_P_DOWN, 0.0f);
	return 0;
}

BOOL TMario::swimMain()
{
	if (checkFlag(MARIO_FLAG_GAME_OVER))
		changePlayerStatus(MARIO_STATUS_SWIM_P_DOWN, 0, false);

	if (checkSwimJump() == 1)
		return 0;

	int result = checkSwimToHangFence();

	f32 floatHeight = mSwimParams.mFloatHeight.get();
	f32 limit       = mFloorPosition.z - floatHeight;
	if (getPosition().y >= limit)
#ifdef TARGET_PC
	{
		// BetterSunshineEngine (patchWaterDownWarp, retail 0x80272710): the
		// call replaces the store (it gets the height in f1 and reads this
		// from r31).
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x80272710)) {
			SMS_MOD_GPR(31, this);
			((void (*)(f32))sms_mod_t_)(limit);
		} else
			mPosition.y = limit;
	}
#else
		mPosition.y = limit;
#endif

	unk2A8.y = mFloorPosition.z;

	if (checkFlag(MARIO_FLAG_FLUDD_EMITTING))
		if (getStatus() != MARIO_STATUS_SWIM_PADDLE_START
		    && getStatus() != MARIO_STATUS_SWIM_PADDLE)
			return changePlayerStatus(MARIO_STATUS_SWIM_PADDLE_START, 0, false);

	switch (getStatus()) {
	case MARIO_STATUS_SWIM_START:
		return swimStart();

	case MARIO_STATUS_SWIM_WAIT:
		return swimWait();

	case MARIO_STATUS_SWIM_WAIT_TO_PADDLE:
		return swimWaitToPaddle();

	case MARIO_STATUS_SWIM_PADDLE_START:
		return swimPaddleStart();

	case MARIO_STATUS_SWIM_PADDLE:
		return swimPaddle();

	case MARIO_STATUS_SWIM_PADDLE_END:
		return swimPaddleEnd();

	case MARIO_STATUS_SWIM_PADDLE_END_TO_WAIT:
		return swimPaddleEndToWait();

	case MARIO_STATUS_SWIM_UP:
		return swimUp();

	case MARIO_STATUS_SWIM_DIVE:
		return swimDive();

	case MARIO_STATUS_SWIM_P_DAMAGE:
		return swimPDamage();

	case MARIO_STATUS_SWIM_DOWN:
		return swimDown();

	case MARIO_STATUS_SWIM_P_DOWN:
		return swimPDown();
	}

	return result;
}
