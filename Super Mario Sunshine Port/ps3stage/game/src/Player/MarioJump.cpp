#include <Player/Mario.hpp>
#include <JSystem/JMath.hpp>
#include <Strategic/LiveActor.hpp>
#include <MarioUtil/MathUtil.hpp>
#include <MarioUtil/RumbleMgr.hpp>
#include <Map/MapData.hpp>
#include <Camera/CameraShake.hpp>
#include <System/Particles.hpp>
#include <System/MarDirector.hpp>
#include <MarioUtil/DrawUtil.hpp>
#ifdef TARGET_PC
#include <sms_modhook.h>
#include "port_ext.h"

// port: extensions hear of each ground pound this game's player lands on what
// it stands on (port_ext.h: ext/multiplayer passes them to the other games)
static inline BOOL portGroundHit(THitActor* to, THitActor* from, u32 message)
{
	if (port_ext_object_hit(to, from, message))
		return FALSE;
	const BOOL sms_ext_r = to->receiveMessage(from, message);
	port_ext_object_hit_done(to, from, message, sms_ext_r);
	return sms_ext_r;
}

// checkBackTrig as retail inlines it into jumpMain's handlers, stayWall and
// landing: each inlined copy has its own setPlayerVelocity call, which a mod
// may redirect on its own (moveset's uncapDiveAirSpeed at 0x802496AC,
// 0x8024976C, 0x8024999C, 0x80249C70 and 0x8024C284; it reads the player from
// r30, which holds `this` at all of them). `site` is what is registered at the
// copy's call, or null for a copy no mod touches. `at` is the copy's test of
// the ground pound's meaning, `rlwinm. r0, r0, 0, 18, 18` (0x2000), which in four
// of them moveset's Long Jump/Crouch Button setting rewrites to test the crouch
// meaning (0x1000, from L when it is set to L).
static BOOL smsCheckBackTrigAt(TMario* mario, u32 at, void* site)
{
	if (mario->mInput & 0x8000) {
		if (mario->mGamePad->mEnabledFrameMeaning & SMS_MOD_MASK(at, 0x2000)) {
			return mario->changePlayerStatus(MARIO_STATUS_HIP_DROP, 0, 0);
		}
		if (mario->onYoshi() == 0) {
			if (site) {
				SMS_MOD_GPR(30, mario);
				((void (*)(f32))site)(mario->mJumpParams.mJumpJumpCatchSp.get());
			} else {
				mario->setPlayerVelocity(mario->mJumpParams.mJumpJumpCatchSp.get());
			}
			return mario->changePlayerStatus(MARIO_STATUS_JUMP_CATCH, 0, 0);
		}
	}
	return 0;
}
#endif

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>
#include <sms_modhook.h>

// TU-local binder: +8 of low-region frame over getFludd() at the site.
static inline TWaterGun* MarioJumpBindFludd(TMario* mario)
{
	TWaterGun* fludd = mario->getFludd();
	return fludd;
}

// TODO: frame 0x20 vs 0x28. stayWall, which shares the wall-normal matan and
// the mFloorPosition.x ceiling test, is short by the same 8 bytes; the named
// normal reference and getGroundPlane()/getIntendedMag() are all worth zero
// here, so the missing local is elsewhere in the pair.
BOOL TMario::startJumpWall()
{
	if (mWallPlane != NULL) {
		const JGeometry::TVec3<f32>& normal = mWallPlane->getNormal();
		s16 angle = matan(normal.z, normal.x) + 0x8000;
		emitParticle(PARTICLE_MS_WALLKICK_A, angle);
		emitParticle(PARTICLE_MS_WALLKICK_B, angle);
	}

	mVel.y = 52.0f;
	mFaceAngle.y += 0x8000;
	if (mVel.y + (160.0f + getPosition().y) >= mFloorPosition.x)
		mVel.y = 1.0f;

	return changePlayerStatus(MARIO_STATUS_WALL_JUMP, 0, 0);
}

void TMario::checkJumpingThrowStart()
{
	if (mHeldObject != nullptr)
		if (mInput & 0x2000 ? true : false)
			changePlayerStatus(MARIO_STATUS_JUMP_THROW, 0, 0);
}

// UNUSED (0x180 in the map): slipFalling's air control, which it inlines.
// Placed here because the map emits it between checkJumpingThrowStart and
// doSpinJumping, i.e. after them in source order under -inline deferred.
void TMario::doSlipJumping()
{
	mForwardVel *= mJumpParams.mJumpSpeedBrake.get();
	if (mInput & 1) {
		u16 angleDiff    = mIntendedYaw - mFaceAngle.y;
		f32 velIncrement = 0.03125f * getIntendedMag();

		mForwardVel
		    += velIncrement * JMASCos(angleDiff) * getJumpAccelControl();

		mFaceAngle.y
		    += velIncrement * JMASSin(angleDiff) * getJumpSlideControl();
	}

	if (mForwardVel > 32.0f)
		mForwardVel -= 0.2f;

	if (mForwardVel < -16.0f)
		mForwardVel += 0.4f;

	mVel.x = mSlideVelX = mForwardVel * JMASSin(mFaceAngle.y);
	mVel.z = mSlideVelZ = mForwardVel * JMASCos(mFaceAngle.y);
}

// TODO: UNUSED, 0x148 in the map. Fully inlined; body still unknown.
void TMario::doSpinJumping() { }

// UNUSED (0x7c in the map): the trample/pushup attack box both doJumping
// and boardJumping set before running jumpProcess.
void TMario::setJumpingAttackArea()
{
	if (mVel.y < 0.0f) {
		setAttackRadius(mDeParams.mTrampleRadius.get());
		setAttackHeight(mDeParams.mAttackHeight.get());
	} else {
		setAttackRadius(mDeParams.mPushupRadius.get());
		setAttackHeight(mDeParams.mPushupHeight.get());
	}
}

void TMario::doJumping()
{
	f32 sideVel = 0.0f;
	mForwardVel *= mJumpParams.mJumpSpeedBrake.get();

	if (mInput & 1) {
		f32 mag       = getIntendedMag();
		s16 angleDiff = mIntendedYaw - mFaceAngle.y;

		if (getStatus() == MARIO_STATUS_ROCKET
		    && checkFlag(MARIO_STATUS_FLAG_UNK8000)) {
			if (getFludd()->isEmitting())
				mag = 2.5f * getIntendedMag();
		}

		if (getStatus() == MARIO_STATUS_WALL_JUMP && mVel.y > 0.0f
		    && (angleDiff < -0x4000 || angleDiff > 0x4000)) {
			mag = 0.0f;
		}

		f32 accelControl;
		if (onYoshi() && (mYoshi->mFlutterState == 1 ? true : false)) {
			if (angleDiff > -0x4000 && angleDiff < 0x4000)
				accelControl = mYoshiParams.mHoldOutAccCtrlF.get();
			else
				accelControl = mYoshiParams.mHoldOutAccCtrlB.get();
		} else {
			accelControl = getJumpAccelControl();
		}

#ifdef TARGET_PC
		// moveset checkJumpSpeedMulti, retail 0x8024CC2C (the fmadds becomes
		// a call taking f1 = accelControl, f2 = mag * cos; the word at
		// 0x8024CC30 restores r5 after it). The words at 0x8024CB00,
		// 0x8024CC50, 0x8024CCF8 and 0x8024CD24 only move sideVel from f2 to
		// f11 so it survives the inserted calls; 0x8024CB00 loads the same
		// 0.0f (@3364, r2-0x1090), so the arithmetic is unchanged.
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x8024CC2C))
			((TMario* (*)(TMario*, f32, f32))sms_mod_t_)(
			    this, accelControl, mag * JMASCos(angleDiff));
		else
			mForwardVel += mag * JMASCos(angleDiff) * accelControl;
#else
		mForwardVel += mag * JMASCos(angleDiff) * accelControl;
#endif
		sideVel = mag * JMASSin(angleDiff) * getJumpSlideControl();
	}

#ifdef TARGET_PC
	// moveset checkJumpSpeedLimit, retail 0x8024CC6C (with the nops at
	// 0x8024CC60, 0x8024CC64, 0x8024CC68): the > 32 test and the -0.2 are
	// gone and the call gets f1 = mForwardVel, reading r31 = this.
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x8024CC6C)) {
		SMS_MOD_GPR(31, this);
		((void (*)(f32))sms_mod_t_)(mForwardVel);
	} else if (mForwardVel > 32.0f)
		mForwardVel -= 0.2f;
#else
	if (mForwardVel > 32.0f)
		mForwardVel -= 0.2f;
#endif
	if (mForwardVel < -16.0f)
		mForwardVel += 0.4f;

	mSlideVelX = mForwardVel * JMASSin(mFaceAngle.y);
	mSlideVelZ = mForwardVel * JMASCos(mFaceAngle.y);
	mSlideVelX += sideVel * JMASSin(mFaceAngle.y + 0x4000);
	mSlideVelZ += sideVel * JMASCos(mFaceAngle.y + 0x4000);
	mVel.x = mSlideVelX;
	mVel.z = mSlideVelZ;

	setJumpingAttackArea();
}

// UNUSED (0x168 in the map): jumpingBasic's landing-strength test, which
// it inlines in full.
bool TMario::askStrongGroundTouch()
{
	bool isStrong = true;
	if (checkUnk114(UNK114_FLAG_UNK100) == true)
		isStrong = false;

	if (unk2A8.y - mPosition.y <= mDeParams.mDamageFallHeight.get())
		isStrong = false;

	if (onYoshi())
		isStrong = false;

	if (mGroundPlane->isThing4())
		isStrong = false;

	if (mVel.y > -70.0f)
		isStrong = false;

	if (!isMario())
		isStrong = false;

	return isStrong;
}

// The 0xa0 frame is the plane accessors (getGroundPlane(), getActor(),
// getWallPlane()), getCurrentNozzleIndex() and the short wall-sound overload,
// whose dead reference and result words fill 0x48 no stack access touches.
BOOL TMario::jumpingBasic(int statusOnGround, int animation, int processArg)
{
	doJumping();
	int result = jumpProcess(processArg);
	switch (result) {
	case 0:
		setAnimation(animation, 1.0f);
		break;

	case 1: {
		if (getGroundPlane()->getActor() != nullptr)
			((THitActor*)getGroundPlane()->getActor())->receiveMessage(this, 0);

		bool didTrample = false;

		if (askStrongGroundTouch()) {
			if (checkFlag(MARIO_FLAG_ON_SAND)) {
				sinkInSandEffect();
				return changePlayerStatus(MARIO_STATUS_FOOT_DOWN, 0, 0);
			}
			if (checkFlag(MARIO_FLAG_HAS_FLUDD)
			    && (int)mWaterGun->getCurrentNozzleIndex() != 2) {
				mTrembleModelEffect->tremble(mJumpParams.mTremblePower.get(),
				                             mJumpParams.mTrembleAccele.get(),
				                             mJumpParams.mTrembleBrake.get(),
				                             mJumpParams.mTrembleTime.get());
				changePlayerStatus(MARIO_STATUS_BROAD_JUMP_SLIP, 0, 0);
				rumbleStart(0x15, mMotorParams.mMotorHipDrop.get());
				didTrample = true;
				startVoice(0x789EU);
				SMSGetMSound()->startSoundActor(MSD_SE_MA_FALL_AFTER,
				                                &mPosition, 0, nullptr, 0, 4);
				strongTouchDownEffect();
				({ typedef __typeof__(floorDamageExec(1, 3, 0, mMotorParams.mMotorReturn.get())) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8024C73C); if (sms_mod_t_) ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TMario::*)(int, int, int, int)>(&TMario::floorDamageExec))))sms_mod_t_)(this, 1, 3, 0, mMotorParams.mMotorReturn.get()); else floorDamageExec(1, 3, 0, mMotorParams.mMotorReturn.get()); });
			}
		}

		unk2A8.y = mPosition.y;
		changePlayerStatus(statusOnGround, 0, 0);
		if (!didTrample) {
			rumbleStart(0x14, (s16)mMotorParams.mMotorWall.get() / 2);
			stopVoice();
		}

		if (mPrevStatus == MARIO_STATUS_U_TURN_JUMP
		    || mPrevStatus == MARIO_STATUS_LEFT_ROTATE_JUMP
		    || mPrevStatus == MARIO_STATUS_RIGHT_ROTATE_JUMP)
			strongTouchDownEffect();
		else
			smallTouchDownEffect();
		break;
	}

	case 2:
		if (mStatus != MARIO_STATUS_WIRE_ROLL_JUMP
		    && mForwardVel > mDeParams.mClashSpeed.get()) {
			emitParticle(PARTICLE_MS_DMG_C);
			changePlayerDropping(MARIO_STATUS_JUMP_SHORT_BACK_DOWN, 0U);
			return result;
		}
		setAnimation(animation, 1.0f);
		if (onYoshi()) {
			setPlayerVelocity(0.0f);
			break;
		}
		if (getWallPlane() != nullptr) {
			if (getWallPlane()->isNoWallJump()) {
				changePlayerStatus(MARIO_STATUS_ROCKET_LANDING, 0, 0);
				setPlayerVelocity(0.0f);
				break;
			}
		}
		if (getWallPlane() != nullptr) {
#ifdef TARGET_PC
			// BetterSunshineEngine canJumpClingWall, retail 0x8024C88C (with
			// the words at 0x8024C888, 0x8024C890, 0x8024C894, 0x8024C898,
			// 0x8024C89C, 0x8024C8A0): called with (wall, wall->type),
			// reading r28 = this; its result replaces the 0x10A test.
			bool sms_fence_;
			if (void* sms_mod_t_ = SMS_MOD_SITE(0x8024C88C)) {
				SMS_MOD_GPR(28, this);
				sms_fence_ = ((bool (*)(TBGCheckData*, u16))sms_mod_t_)(
				    const_cast<TBGCheckData*>(getWallPlane()), getWallPlane()->mBGType);
			} else {
				sms_fence_ = getWallPlane()->isFence();
			}
			if (sms_fence_) {
#else
			if (getWallPlane()->isFence()) {
#endif
				const JGeometry::TVec3<f32>& normal = getWallPlane()->getNormal();
				mFaceAngle.y    = matan(normal.z, normal.x) + 0x8000;
				mModelFaceAngle = mFaceAngle.y;
				if (mStatus == MARIO_STATUS_U_TURN_JUMP)
					mModelFaceAngle -= 0x8000;
				rumbleStart(0x15, mMotorParams.mMotorWall.get());
				return changePlayerStatus(MARIO_STATUS_FENCE_JUMP_CATCH, 0, 0);
			}
		}
		if (mForwardVel > 16.0f && mStatus != MARIO_STATUS_ROCKET_LANDING) {
			playerRefrection(0);
			mFaceAngle.y += 0x8000;
			if (getWallPlane() != nullptr) {
				changePlayerStatus(MARIO_STATUS_WALL_SLIDE, 0, 0);
				if (isMario()) {
					rumbleStart(0x15, mMotorParams.mMotorWall.get());
					gpCameraShake->startShake((EnumCamShakeMode)1, 1.0f);
					u32 sfx
					    = gpMSound->getWallSound(getWallPlane()->unk6, mForwardVel);
					SMSGetMSound()->startSoundActor(sfx, &mPosition);
				}
				break;
			}
			if (mVel.y > 0.0f)
				mVel.y = 0.0f;
			if (mForwardVel >= 38.0f) {
				changePlayerStatus(MARIO_STATUS_JUMP_SHORT_BACK_DOWN, 0, 0);
				break;
			}
			if (mForwardVel > 8.0f)
				setPlayerVelocity(-8.0f);
			return changePlayerStatus(MARIO_STATUS_LAND_SAFE_DOWN, 0, 0);
		}
		setPlayerVelocity(0.0f);
		break;

	case 3:
		setAnimation(ANIM_HANG, 1.0f);
		changePlayerDropping(MARIO_STATUS_HANGING, 0U);
		break;

	case 4:
		rumbleStart(0x15, mMotorParams.mMotorWall.get());
		changePlayerStatus(MARIO_STATUS_HANG_ROOF, 0, 0);
		break;
	}
	return result;
}

BOOL TMario::considerJumpRotate()
{
	int spC;

	if (({ typedef __typeof__(checkStickRotate(&spC)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8024C3F8); sms_mod_t_ ? ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TMario::*)(int*)>(&TMario::checkStickRotate))))sms_mod_t_)(this, &spC) : checkStickRotate(&spC); }) == 1) {
#ifdef TARGET_PC
		const u32 sms_ext_from = mStatus;
#endif
		switch (spC) {
		case 2:
			mStatus = MARIO_STATUS_RIGHT_ROTATE_JUMP;
			break;
		case 3:
			mStatus = MARIO_STATUS_LEFT_ROTATE_JUMP;
			break;
		}
#ifdef TARGET_PC
		// a spin jump starts in the air: extensions hear of it (port_ext.h)
		if (mStatus != sms_ext_from)
			port_ext_player_status_changed(this, sms_ext_from, mStatus, mStatusArg);
#endif
		return 1;
	}
	return 0;
}

BOOL TMario::checkBackTrig()
{
	if (mInput & 0x8000) {
#ifdef TARGET_PC
		// moveset's Long Jump/Crouch Button setting rewrites this test, retail
		// 0x8024C36C, to any of the meanings 0x1000 to 0x8000 when set to L.
		if (mGamePad->mEnabledFrameMeaning & SMS_MOD_MASK(0x8024C36C, 0x2000)) {
#else
		if (mGamePad->mEnabledFrameMeaning & 0x2000) {
#endif
			return changePlayerStatus(MARIO_STATUS_HIP_DROP, 0, 0);
		}
		if (({ typedef __typeof__(onYoshi()) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8024C394); sms_mod_t_ ? ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TMario::*)() const>(&TMario::onYoshi))))sms_mod_t_)(this) : onYoshi(); }) == 0) {
			({ typedef __typeof__(setPlayerVelocity(mJumpParams.mJumpJumpCatchSp.get())) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8024C3A8); if (sms_mod_t_) (SMS_MOD_GPR(30, this), ((sms_mod_r_ (*)(float))sms_mod_t_)(mJumpParams.mJumpJumpCatchSp.get())); else setPlayerVelocity(mJumpParams.mJumpJumpCatchSp.get()); });
			return changePlayerStatus(MARIO_STATUS_JUMP_CATCH, 0, 0);
		}
	}
	return 0;
}

BOOL TMario::jumpingCommonEvents()
{
	if (checkBackTrig())
		return 1;
	if (rocketCheck())
		return 1;
	if (considerJumpRotate())
		return 1;

	return 0;
}

BOOL TMario::jumping()
{
	if (jumpingCommonEvents())
		return 1;

	switch (mStatus) {
	case 0x89C:
		jumpingBasic(MARIO_STATUS_THROWN_DOWN, ANIM_THROWN, 0);
		break;
	case MARIO_STATUS_FORCE_JUMP: {
		int anim = mVel.y >= 0.0f ? ANIM_2JMP1 : ANIM_2JMP2;
		jumpingBasic(MARIO_STATUS_JUMP_SLIP, anim, 3);
		break;
	}
	default:
#ifdef TARGET_PC
		// moveset processJumpOrLongJumpAnim, retail 0x80249554 (this copy
		// inlined into jumpMain).
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x80249554)) {
			((void (*)(TMario*, int, int, int))sms_mod_t_)(
			    this, MARIO_STATUS_JUMP_SLIP, ANIM_JUMP, 3);
			break;
		}
#endif
		jumpingBasic(MARIO_STATUS_JUMP_SLIP, ANIM_JUMP, 3);
		break;
	}
	return 0;
}

BOOL TMario::secJumping()
{
	if (mStatusTimer == 0) {
		mStatusTimer += 1;
		rumbleStart(0x14, mMotorParams.mMotorWall.get());
	}

	int anim = mVel.y >= 0.0f ? ANIM_2JMP1 : ANIM_2JMP2;

	if (jumpingCommonEvents())
		return 1;

#ifdef TARGET_PC
	// moveset playDoubleOrTripleAnim, retail 0x80249618 (this copy inlined
	// into jumpMain).
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x80249618)) {
		((void (*)(TMario*, int, int, int))sms_mod_t_)(
		    this, MARIO_STATUS_SEC_JUMP_SLIP, anim, 3);
		return 0;
	}
#endif
	jumpingBasic(MARIO_STATUS_SEC_JUMP_SLIP, anim, 3);
	return 0;
}

BOOL TMario::ultraJumping()
{
	if (mStatusTimer == 0) {
		mStatusTimer += 1;
		rumbleStart(0x15, mMotorParams.mMotorWall.get());
	}

#ifdef TARGET_PC
	// checkBackTrig inlined into jumpMain; its setPlayerVelocity is retail 0x802496AC.
	if (smsCheckBackTrigAt(this, 0x80249670, SMS_MOD_SITE(0x802496AC)))
#else
	if (checkBackTrig())
#endif
		return 1;

	if (rocketCheck())
		return 1;

	jumpingBasic(MARIO_STATUS_ULTRA_JUMP_SLIP, ANIM_ROLL, 0);
	return 0;
}

BOOL TMario::backJumping()
{
#ifdef TARGET_PC
	// checkBackTrig inlined into jumpMain; its setPlayerVelocity is retail 0x8024976C.
	if (smsCheckBackTrigAt(this, 0x80249730, SMS_MOD_SITE(0x8024976C)))
#else
	if (checkBackTrig())
#endif
		return 1;

	if (rocketCheck())
		return 1;

	if (mStatusState == 0 && isLast1AnimeFrame())
		mStatusState = 1;

	if (mStatusState == 0)
		jumpingBasic(MARIO_STATUS_SEC_JUMP_SLIP, 0xF7, 0);
	else
		jumpingBasic(MARIO_STATUS_SEC_JUMP_SLIP, ANIM_LAND, 0);

	return 0;
}

BOOL TMario::landing()
{
	if (mVel.y < 0.0f && mStatusArg < 3) {
		if (mStatusTimer++ > 240) {
			mStatusTimer = 240;
			startVoice(MSD_SE_MV10B_CRY_JUMP_01);
			mStatusArg = 3;
		}
	}

#ifdef TARGET_PC
	// checkBackTrig inlined into landing; its setPlayerVelocity is retail 0x8024C284.
	if (smsCheckBackTrigAt(this, 0x8024C248, SMS_MOD_SITE(0x8024C284)))
#else
	if (checkBackTrig())
#endif
		return true;

	if (rocketCheck())
		return true;

	int r31;
	switch (mStatusArg) {
	case 0:
		r31 = ANIM_LAND;
		break;
	case 1:
		r31 = ANIM_SLPLA;
		break;
	case 3:
		r31 = ANIM_THROWN;
		break;
	}

	jumpingBasic(MARIO_STATUS_LAND_SLIP, r31, 3);
	return 0;
}

BOOL TMario::uTurnJumping()
{
	if (jumpingCommonEvents())
		return 1;

#ifdef TARGET_PC
	// the second checkBackTrig, inlined into jumpMain (setPlayerVelocity at
	// retail 0x802498D4, which no mod patches); the first, in
	// jumpingCommonEvents, calls the out-of-line one.
	if (smsCheckBackTrigAt(this, 0x80249898, nullptr))
#else
	if (checkBackTrig())
#endif
		return 1;

	if (jumpingBasic(MARIO_STATUS_U_TURN_JUMP_SLIP, ANIM_TJMP1, 1) != 3) {
		mFaceAngle.x = 0;
		mModelFaceAngle += 0x8000;
	}
	return 0;
}

BOOL TMario::jumpWall()
{
#ifdef TARGET_PC
	// checkBackTrig inlined into jumpMain; its setPlayerVelocity is retail 0x8024999C.
	if (smsCheckBackTrigAt(this, 0x80249960, SMS_MOD_SITE(0x8024999C)))
#else
	if (checkBackTrig())
#endif
		return 1;
	if (considerJumpRotate())
		return 1;
	if (rocketCheck())
		return 1;

	jumpingBasic(MARIO_STATUS_JUMP_SLIP, ANIM_WJMP, 3);
	return 0;
}

BOOL TMario::jumpCatch()
{
#ifdef TARGET_PC
	// moveset's Long Jump/Crouch Button setting moves the test of the ground
	// pound's meaning (retail 0x8024BF30, 0x2000) to the crouch meaning (0x1000).
	if ((getInput() & 0x8000) != 0
	    && ((mGamePad->mEnabledFrameMeaning & SMS_MOD_MASK(0x8024BF30, 0x2000)) != 0)) {
#else
	if ((getInput() & 0x8000) != 0
	    && ((mGamePad->mEnabledFrameMeaning & 0x2000) != 0)) {
#endif
		return changePlayerStatus(MARIO_STATUS_HIP_DROP, 0, false);
	}
	setAnimation(ANIM_SLDCT, 1.0);
	doJumping();

	switch (jumpProcess(0)) {
	case 0:
		break;

	case 1: {
		if (askStrongGroundTouch() && checkFlag(MARIO_FLAG_ON_SAND)) {
			sinkInSandEffect();
			changePlayerStatus(MARIO_STATUS_FOOT_DOWN, 1, false);
		} else {
			changePlayerStatus(MARIO_STATUS_CATCH, 0, false);
		}
		break;
	}

	case 2:
		if (getWallPlane() && getWallPlane()->isFence())
			return changePlayerDropping(MARIO_STATUS_FENCE_JUMP_CATCH, 0);
		playerRefrection(1);
		if (getVel().y > 0.0f) {
			mVel.y = 0.0f;
		}
		emitParticle(PARTICLE_MS_DMG_C);
		changePlayerDropping(MARIO_STATUS_JUMP_SHORT_BACK_DOWN, 0);
		break;
	}

	return 0;
}

BOOL TMario::jumpingThrow()
{
	BOOL result = 0;
	setAnimation(ANIM_THROW, 1.0f);
	checkThrowObject();
	doJumping();

	switch (jumpProcess(0)) {
	case 1:
		mStatus = MARIO_STATUS_JUMP_THROW_END;
		break;

	case 2:
		setPlayerVelocity(0.0f);
		break;
	}

	return result;
}

BOOL TMario::jumpDownCommon(int param_1, int animation, float velocity)
{
	setPlayerVelocity(velocity);
	int result = jumpProcess(0);
	switch (result) {
	case 0:
		setAnimation(animation, 1.0f);
		break;
	case 1:
		changePlayerStatus(param_1, mStatusArg, 0);
		break;
	case 2:
		checkWallJumping();
		setPlayerVelocity(-velocity);
		break;
	}
	return result;
}

// UNUSED (0x60 in the map): jumpDownCommon's wall-hit reaction, factored
// out; it takes no argument, so the velocity flip stays at the call site.
// TODO: 84 bytes against the map's 0x60, so three instructions of the body
// are still missing; jumpDownCommon matches either way.
void TMario::checkWallJumping()
{
	setAnimation(ANIM_BKDWN, 1.0f);
	playerRefrection(0);
	if (mVel.y > 0.0f)
		mVel.y = 0.0f;
}

BOOL TMario::jumpShortBackDown()
{
	BOOL result = 0;
	if (mStatusTimer == 0) {
		mStatusTimer += 1;
		rumbleStart(0x15, 0x14);
	}
	jumpDownCommon(MARIO_STATUS_SHORT_BACK_DOWN, ANIM_BKDWN, -16.0f);
	return result;
}

BOOL TMario::jumpShortForeDown()
{
	BOOL result = 0;
	if (mStatusTimer == 0) {
		mStatusTimer += 1;
		rumbleStart(0x15, 0x14);
	}
	jumpDownCommon(MARIO_STATUS_SHORT_FORE_DOWN, ANIM_JFDWN, 16.0f);
	return result;
}

BOOL TMario::jumpBackDown()
{
	BOOL result = 0;
	if (mStatusTimer == 0) {
		mStatusTimer += 1;
		rumbleStart(0x15, 0x14);
	}
	jumpDownCommon(MARIO_STATUS_BACK_DOWN, ANIM_BKDWN, -16.0f);
	return result;
}

BOOL TMario::jumpForeDown()
{
	BOOL result = 0;
	if (mStatusTimer == 0) {
		mStatusTimer += 1;
		rumbleStart(0x15, 0x14);
	}
	jumpDownCommon(MARIO_STATUS_FORE_DOWN, ANIM_JFDWN, 16.0f);
	return result;
}

BOOL TMario::landSafeDown()
{
	BOOL result = 0;
	jumpDownCommon(MARIO_STATUS_LAND_SLIP, ANIM_LAND, mForwardVel);
	return result;
}

BOOL TMario::stayWall()
{
	mStatusTimer += 1;
	if (mStatusTimer > 60)
		mStatusTimer = 60;

	if (mInput & 2) {
		if (mWallPlane) {
			s16 sVar5
			    = matan(mWallPlane->getNormal().z, mWallPlane->getNormal().x)
			      + 0x8000;
			emitParticle(PARTICLE_MS_WALLKICK_A, sVar5);
			emitParticle(PARTICLE_MS_WALLKICK_B, sVar5);
		}

		mVel.y = 52.0f;
		mFaceAngle.y += 0x8000;
		if (mVel.y + (mPosition.y + 160.0f) >= mFloorPosition.x)
			mVel.y = 1.0f;
		return changePlayerStatus(MARIO_STATUS_WALL_JUMP, 0, false);
	}

#ifdef TARGET_PC
	// checkBackTrig inlined here (setPlayerVelocity at retail 0x8024BC58, no
	// mod redirects it). moveset writes `b .L_8024BC78` (0x48000068) over
	// the `beq` at 0x8024BC10 that tests mInput & 0x8000, which skips the
	// whole check.
	if (SMS_MOD_WORD(0x8024BC10, 0x41820068) != 0x48000068
	    && smsCheckBackTrigAt(this, 0x8024BC1C, nullptr))
		return true;
#else
	if (checkBackTrig())
		return true;
#endif

	if (mStatusTimer < 20) {
		mStatusTimer += 1;
		mVel.set(0.0f, 0.0f, 0.0f);
	} else {
		mVel.y = -mStatusTimer * 0.5f;
	}

	if (mWallPlane) {
		mPosition.x -= mWallPlane->getNormal().x;
		mPosition.z -= mWallPlane->getNormal().z;
	}

	switch (jumpProcess(0)) {
	case 1:
		mFaceAngle.y += 0x8000;
		return changePlayerStatus(MARIO_STATUS_LANDING, 0, false);
	}

	if (mWallPlane == nullptr) {
		mFaceAngle.y += 0x8000;
		setPlayerVelocity(0.0f);
		mVel.y = 0.0f;
		return changePlayerStatus(MARIO_STATUS_LANDING, 0, false);
	}

	setAnimation(ANIM_WSLD, 1.0f);
	if (mVel.y < -10.0f) {
		wallSlipEffect();
		SMSGetMSound()->startSoundActor(MSD_SE_MA_SLIP_WALL, &mPosition);
	}

	return false;
}

BOOL TMario::catchStop()
{
	if (mStatusState == 0) {
		mVel.y       = 30.0f;
		mStatusState = 1;
	}
	doJumping();
	switch (jumpProcess(0)) {
	case 0:
		if (mStatusState == 1)
			setAnimation(ANIM_ROLL, 1.0f);
		else
			setAnimation(ANIM_LAND, 1.0f);
		break;
	case 1:
		changePlayerStatus(MARIO_STATUS_LAND_END, 0, 0);
		break;
	case 2:
		setPlayerVelocity(0.0f);
		break;
	}
	if (mStatusState == 1 && isLast1AnimeFrame()) {
		mStatusState = 2;
	}
	return 0;
}

BOOL TMario::slipFalling()
{
	mStatusTimer += 1;
	if (getStatusTimer() > 120 && mPosition.y - mFloorPosition.y > 500.0f)
		return changePlayerStatus(MARIO_STATUS_LANDING, 1, false);

	doSlipJumping();

	switch (jumpProcess(0)) {
	case 1:
		if (mStatusState == 0 && getVel().y < 0.0f
		    && mGroundPlane->mNormal.y >= 0.9848077f) {
			mVel.y       = -getVel().y / 2.0f;
			mStatusState = 1;
		} else {
			changePlayerStatus(MARIO_STATUS_SLIP_FORE, 0, false);
		}
		break;

	case 2:
		if (getVel().y > 0.0f)
			mVel.y = 0.0f;
		rumbleStart(0x15, mMotorParams.mMotorWall.get());
		changePlayerStatus(MARIO_STATUS_JUMP_SHORT_BACK_DOWN, 0, false);
		break;
	}
	setAnimation(ANIM_SLIP, 1.0f);
	return false;
}

BOOL TMario::fireDowning()
{
	if (mStatusTimer == 1)
		startVoice(MSD_SE_MV05_DAMAGE_FIRE_01);
	mStatusTimer += 1;

	if (!(mInput & 1))
		mForwardVel = FConverge(mForwardVel, 0.0f, 0.35f, 0.35f);

	if (mInput & 1) {
		u16 angleDiff = mIntendedYaw - mFaceAngle.y;
		f32 velIncrement
		    = 0.03125f * getIntendedMag() * mJumpParams.mFireDownControl.get();

		mForwardVel += velIncrement * JMASCos(angleDiff);
		mFaceAngle.y += 1024.0f * (velIncrement * JMASSin(angleDiff));

		if (mForwardVel < 0.0f) {
			mFaceAngle.y += 0x8000;
			mForwardVel *= -1.0f;
		}
		if (mForwardVel > 32.0f)
			mForwardVel -= 2.0f;
	}

	mVel.x = mSlideVelX = mForwardVel * JMASSin(mFaceAngle.y);
	mVel.z = mSlideVelZ = mForwardVel * JMASCos(mFaceAngle.y);

	switch (jumpProcess(0)) {
	case 1:
		if (mStatusState < 2 && mVel.y < 0.0f) {
			mVel.y = 0.4f * -mVel.y;
			setPlayerVelocity(0.5f * mForwardVel);
			mStatusState += 1;
		} else {
			startVoice(MSD_SE_MV07_DAMAGE_REACT_01);
			changePlayerStatus(MARIO_STATUS_FIRE_JUMP_END, 0, 0);
		}
		break;

	case 2:
		playerRefrection(0);
		break;
	}
	setAnimation(ANIM_FIREJMP, 1.0f);
	return 0;
}

BOOL TMario::thrownDowning()
{
	u16 angleDiff    = mIntendedYaw - mFaceAngle.y;
	f32 velIncrement = 0.03125f * mIntendedMag;

	mForwardVel
	    += velIncrement * JMASCos(angleDiff) * mJumpParams.mThrownAccel.get();

	mFaceAngle.y
	    += velIncrement * JMASSin(angleDiff) * mJumpParams.mThrownSlide.get();

	mForwardVel *= mJumpParams.mThrownBrake.get();

	mVel.x = mSlideVelX = mForwardVel * JMASSin(mFaceAngle.y);
	mVel.z = mSlideVelZ = mForwardVel * JMASCos(mFaceAngle.y);

	switch (jumpProcess(0)) {
	case 1:
		if (mStatusState < 2 && mVel.y < 0.0f) {
			mVel.y = 0.4f * -mVel.y;
			setPlayerVelocity(0.5f * mForwardVel);
			mStatusState += 1;
		} else {
			return changePlayerStatus(MARIO_STATUS_THROWN_END, 0, 0);
		}
		break;

	case 2:
		playerRefrection(0);
		break;
	}
	setAnimation(ANIM_THROWN, 1.0f);
	return 0;
}

BOOL TMario::trample()
{
	if (jumpingCommonEvents())
		return 1;

	jumpingBasic(MARIO_STATUS_SEC_JUMP_SLIP, mAnimationId, 3);
	return 0;
}

BOOL TMario::missJumping()
{
	if (mInput & 0x8000)
		return changePlayerStatus(MARIO_STATUS_JUMP_CATCH, 0, 0);

	setPlayerVelocity(0.98f * mForwardVel);
	switch (jumpProcess(0)) {
	case 1: {
		u32 nextStatus;
		if (mForwardVel < 0.0f)
			nextStatus = MARIO_STATUS_SLIP;
		else
			nextStatus = MARIO_STATUS_JUMP_SLIP;
		changePlayerStatus(nextStatus, 0, 0);
		break;
	}
	case 2:
		setPlayerVelocity(0.0f);
		break;
	}

	setAnimation(ANIM_JUMP, 1.0f);
	return 0;
}

BOOL TMario::fireJumping()
{
	if (mStatusTimer == 1)
		startVoice(MSD_SE_MV05_DAMAGE_FIRE_01);

	mStatusTimer += 1;
	setPlayerVelocity(mForwardVel);

	if (jumpProcess(0) == 1)
		changePlayerStatus(MARIO_STATUS_FIRE_DASH, 0, 0);

	int anim;
	if (mStatusArg == 0)
		anim = ANIM_JUMP;
	else
		anim = ANIM_FIREJMP;

	setAnimation(anim, 1.0f);
	return 0;
}

BOOL TMario::fireLanding()
{
	setPlayerVelocity(mForwardVel);
	if (jumpProcess(0) == 1)
		changePlayerStatus(MARIO_STATUS_FIRE_DASH, 0, 0);
	setAnimation(ANIM_LAND, 1.0f);
	return 0;
}

BOOL TMario::broadJumping()
{
	jumpingBasic(MARIO_STATUS_RUN, ANIM_BROAD_JUMP, 1);
	onFlag(MARIO_FLAG_FLUDD_EMITTING);
	return 0;
}

BOOL TMario::rotateBroadJumping()
{
	jumpingBasic(MARIO_STATUS_RUN, ANIM_ROLL_JUMP, 1);
	return 0;
}

BOOL TMario::boardJumping()
{
	setAnimation(ANIM_RIDE_SHELL, 1.0f);
	setJumpingAttackArea();
	switch (jumpProcess(0)) {
	case 1:
		if (getVel().y < 0.0f)
			changePlayerStatus(MARIO_STATUS_SURF, 0, 0);
		break;
	case 2:
		if (getWallPlane() == nullptr) {
			setPlayerVelocity(0.0f);
			loserExec();
			gpMSound->startSoundSystemSE(MSD_SE_SY_DAMAGE, 0, nullptr, 0);
		} else {
			s16 diff = matan(getWallPlane()->getNormal().z,
			                 getWallPlane()->getNormal().x)
			           - mFaceAngle.y;
			s16 max = mSurfingParamsWaterRed.mClashAngle.get();
			if ((diff < -max || max < diff)
			    && mForwardVel > mSurfingParamsWaterRed.mClashSpeed.get()) {
				loserExec();
				gpMSound->startSoundSystemSE(MSD_SE_SY_DAMAGE, 0, nullptr, 0);
			} else {
				setPlayerVelocity(0.0f);
			}
		}
		break;
	}
	return 0;
}

BOOL TMario::rocketCheck()
{
	bool bVar2 = true;
	if (getStatus() == MARIO_STATUS_ROCKET)
		bVar2 = false;
	if (getStatus() == MARIO_STATUS_ROCKET_LANDING)
		bVar2 = false;

	if (checkFlag(MARIO_FLAG_HAS_FLUDD)) {
		if (getFludd()->getEmitParams().mRocketType.get() != 1)
			bVar2 = false;

		if (!isUpperState(UPPER_STATE_PUMPING))
			bVar2 = false;

		if (!getFludd()->isEmitting())
			bVar2 = false;
	} else {
		bVar2 = false;
	}

	if (bVar2 == true) {
		unk314 = mPosition.y + getFludd()->mWatergunParams.mHHoverHeight.get();
		return changePlayerStatus(MARIO_STATUS_ROCKET, 0, false);
	}

	return 0;
}

#ifdef TARGET_PC
extern "C" int port_cheat_movement_speed;
#endif

static f32 hoverMovementScale(TMario* mario)
{
#ifdef TARGET_PC
	if (mario->isMario())
		return (f32)port_cheat_movement_speed;
#endif
	return 1.0f;
}

BOOL TMario::rocketing()
{
	if (!checkFlag(MARIO_FLAG_HAS_FLUDD))
		return changePlayerStatus(MARIO_STATUS_ROCKET_LANDING, 0, 0);

	{
		if (MarioJumpBindFludd(this)->getEmitParams().mRocketType.get() != 1)
			return changePlayerStatus(MARIO_STATUS_ROCKET_LANDING, 0, 0);
	}

	if (!isUpperState(UPPER_STATE_PUMPING) || !getFludd()->isEmitting())
		return changePlayerStatus(MARIO_STATUS_ROCKET_LANDING, 0, 0);

	if (mInput & 1) {
		switch (getFludd()->mCurrentNozzle) {
		case TWaterGun::Hover:
			f32 mag       = getIntendedMag();
			s16 angleDiff = mIntendedYaw - mFaceAngle.y;

			if ((angleDiff > -0x1555 && angleDiff < 0x1555)
			    || angleDiff < -0x6AAA || angleDiff > 0x6AAA) {
				s16 nozzleAngle;
				if (angleDiff >= -0x4000 && angleDiff <= 0x4000) {
					nozzleAngle = (s16)(0.03125f * -mag
					                    * getFludd()->getEmitParams()
					                          .mSideAngleMaxFront.get()
					                    * JMASCos(angleDiff));
				} else {
					nozzleAngle = (s16)(0.03125f * -mag
					                    * getFludd()->getEmitParams()
					                          .mSideAngleMaxBack.get()
					                    * JMASCos(angleDiff));
				}
				getFludd()->unk1CC2 = nozzleAngle;
				getFludd()->unk1CC4 = nozzleAngle;
				mForwardVel += mag * JMASCos(angleDiff)
				               * mDivingParams.mAccelControl.get() * hoverMovementScale(this);
			} else {
				s16 nozzleAngle
				    = (s16)(0.03125f * -mag
				            * getFludd()->getEmitParams().mSideAngleMaxSide.get()
				            * JMASSin(angleDiff));
				if (checkFlag(MARIO_FLAG_HAS_FLUDD)) {
					getFludd()->unk1CC2 = -nozzleAngle;
					getFludd()->unk1CC4 = nozzleAngle;
					s16 rotSp          = mHoverParams.mRotSp.get();
					mFaceAngle.y
					    = mIntendedYaw
					      - IConverge((s16)(mIntendedYaw - mFaceAngle.y), 0,
					                  rotSp, rotSp);
				}
			}
			break;
		}
	} else {
		getFludd()->unk1CC2 = 0;
		getFludd()->unk1CC4 = 0;
	}

	mSlideVelX = mForwardVel * JMASSin(mFaceAngle.y);
	mSlideVelZ = mForwardVel * JMASCos(mFaceAngle.y);
	mVel.x     = mSlideVelX;
	mVel.z     = mSlideVelZ;

	switch (getFludd()->mCurrentNozzle) {
	case TWaterGun::Hover:
		mVel.y = (unk314 - mPosition.y) * mHoverParams.mAccelRate.get();
		mForwardVel *= mHoverParams.mBrake.get();
		break;
	}

	switch (jumpProcess(2)) {
	case 1:
	case 2:
		break;

	case 4:
		rumbleStart(0x15, mMotorParams.mMotorWall.get());
		changePlayerStatus(MARIO_STATUS_HANG_ROOF, 0, 0);
		break;
	}

	if (mRoofPlane != nullptr)
		if (160.0f + mPosition.y > mFloorPosition.x)
			mPosition.y = mFloorPosition.x - 160.0f;

	setAnimation(ANIM_LAND, 1.0f);
	return 0;
}

BOOL TMario::rotateJumping()
{
#ifdef TARGET_PC
	// checkBackTrig inlined into jumpMain; its setPlayerVelocity is retail 0x80249C70.
	if (smsCheckBackTrigAt(this, 0x80249C34, SMS_MOD_SITE(0x80249C70)))
#else
	if (checkBackTrig())
#endif
		return 1;

	if (rocketCheck())
		return 1;

	setAnimation(ANIM_SPIN_P, 1.0f);
	emitBlurSpinJump();
	jumpingBasic(MARIO_STATUS_SEC_JUMP_SLIP, mAnimationId, 0);
	mStatusTimer += 1;

	if (mStatus == MARIO_STATUS_RIGHT_ROTATE_JUMP)
		mModelFaceAngle = mStatusTimer * 4096;
	else
		mModelFaceAngle = mStatusTimer * -4096;

	if (!(gpMarDirector->unk58 & 0x3F))
		rumbleStart(0x14, mMotorParams.mMotorWall.get() / 2);

	return 0;
}

BOOL TMario::wireJumping()
{
	if (mPrevStatus == MARIO_STATUS_WIRE_ROLLING) {
		if (mStatusArg == 0U)
			setAnimation(ANIM_GIANT_ROLLING, 1.0f);
		else
			setAnimation(ANIM_ROLL, 1.0f);
	} else {
		setAnimation(ANIM_JUMP, 1.0f);
	}

	if (jumpingCommonEvents())
		return 1;

	jumpingBasic(MARIO_STATUS_SEC_JUMP_SLIP, mAnimationId, 3);
	return 0;
}

BOOL TMario::pullJumping()
{
	if (mAnimationId == ANIM_HOLD_TO_HANG && isLast1AnimeFrame())
		setAnimation(ANIM_HOLD_HANG, 1.0f);

	mForwardVel  = 0.0f;
	mIntendedMag = 0.0f;
	jumpingBasic(MARIO_STATUS_PULLING, mAnimationId, 3);

	if (mStatus == MARIO_STATUS_PULLING)
		setAnimation(ANIM_HANG_TO_HOLD, 1.0f);

	JGeometry::TVec3<f32> pos = mPosition;
	if (mHeldObject->moveRequest(pos) == 1)
		mPosition = pos;
	return 0;
}

// TODO: frame is 0x58, retail 0xa0; every instruction matches. The int
// conversion slot sits 0x48 low, so retail reserves 0x48 of inline temporaries
// this body lacks (not the collision loop's distance spelling: tried).
BOOL TMario::hipAttacking()
{
	for (int i = 0; i < mColCount; i++) {
		if (mCollisions[i]->isActorType(0x4000000B)) {
			if (mCollisions[i]->mPosition.distance(mPosition) > 70.0f) {
				mPosition.x = mCollisions[i]->mPosition.x;
				mPosition.z = mCollisions[i]->mPosition.z;
			}
		}
	}

	switch (mStatusState) {
	case 0:
		startVoice(MSD_SE_MV15_EXERT_INST_01);
		mStatusState = 1;
		// fallthrough

	case 1:
#ifdef TARGET_PC
		// BetterSunshineEngine checkIfHipAttackingValid, retail 0x8024A7BC
		// (with the words at 0x8024A7C0 `cmpwi r3, 0` and 0x8024A7C4 `beq`):
		// called with f1 = mFloorPosition.y, reading r31 = this; its result
		// replaces the floor-above test.
		bool sms_hit_;
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x8024A7BC)) {
			SMS_MOD_GPR(31, this);
			sms_hit_ = ((bool (*)(f32))sms_mod_t_)(mFloorPosition.y);
		} else {
			sms_hit_ = mFloorPosition.y > mPosition.y;
		}
		if (sms_hit_) {
#else
		if (mFloorPosition.y > mPosition.y) {
#endif
			mPosition.y = 1.0f + mFloorPosition.y;
			changePlayerStatus(MARIO_STATUS_HIP_ATTACK_END, 0, 0);
		}
		if (getStatusTimer() < 0x28) {
			f32 lift = (f32)(0x28 - getStatusTimer());
			lift *= 0.5f;
			if (160.0f + (mPosition.y + lift) < mFloorPosition.x) {
				mPosition.y += lift / 4.0f;
				unk104      = mPosition.y;
			}
		}
		setPlayerVelocity(0.0f);
		setAttackRadius(0.0f);
		setAnimation(ANIM_HIPSR, 1.0f);
		mStatusTimer += 1;
		if (getStatusTimer() >= 60) {
			mStatusTimer = 0;
			mStatusState = 2;
		}
		mVel.y = 0.0f;
		{
			int r = jumpProcess(0);

			if (r == 1)
				return changePlayerStatus(MARIO_STATUS_JUMP_END, 0, 0);

			if (r == 2) {
				setPlayerVelocity(-16.0f);
				if (mVel.y > 0.0f)
					mVel.y = 0.0f;
				return changePlayerStatus(MARIO_STATUS_JUMP_SHORT_BACK_DOWN, 0,
				                          0);
			}
		}
		break;

	case 2:
	case 3:
		setAnimation(ANIM_HIPAT, 1.0f);
		mStatusTimer += 1;
		if (getStatusTimer() > mJumpParams.mSuperHipAttackCt.get())
			mStatusState = 3;

		if (mStatusState == 2)
			mVel.y = mJumpParams.mHipAttackSpeedY.get();
		else
			mVel.y = mJumpParams.mSuperHipAttackSpeedY.get();

		if (mStatusState == 2)
			emitBlurHipDrop();
		else
			emitBlurHipDropSuper();

		setAttackRadius(mDeParams.mHipdropRadius.get());
		setAttackHeight(mDeParams.mAttackHeight.get());

		int r = jumpProcess(0);

		if (r == 1) {
			if (isMario()) {
				if (mStatusState == 2) {
					SMSRumbleMgr->start(0, (f32*)nullptr);
					gpCameraShake->startShake((EnumCamShakeMode)0, 1.0f);
				} else {
					rumbleStart(0x15, 0x1E);
					gpCameraShake->startShake((EnumCamShakeMode)0x27, 1.0f);
				}
			}

			if (mGroundPlane->getActor() != nullptr) {
				if (!onYoshi()
				    && mGroundPlane->getActor()->mActorType == 0x4000006A) {
					emitParticle(PARTICLE_MS_M_AMIATTACK, &mPosition);
					f32 oldY    = mPosition.y;
					mPosition.y = oldY - 160.0f;
					portGroundHit((THitActor*)mGroundPlane->getActor(), this,
					                  HIT_MESSAGE_SUPER_HIP_DROP);
					startVoice(MSD_SE_MV28_SPRISE_SMALL_01);
					return changePlayerStatus(MARIO_STATUS_KICK_ROOF_ROLL_DOWN,
					                          0, 0);
				}
				if (mStatusState == 2) {
					portGroundHit((THitActor*)mGroundPlane->getActor(), this,
					                  HIT_MESSAGE_HIP_DROP);
				} else {
					portGroundHit((THitActor*)mGroundPlane->getActor(), this,
					                  HIT_MESSAGE_SUPER_HIP_DROP);
					portGroundHit((THitActor*)mGroundPlane->getActor(), this,
					                  HIT_MESSAGE_HIP_DROP);
				}
			}

			if (mStatusState == 2) {
				emitParticle(PARTICLE_MS_HIPDROP_C);
				emitParticle(PARTICLE_MS_HIPDROP_B);
				emitParticle(PARTICLE_MS_HIPDROP_A);
			} else {
				emitParticle(PARTICLE_MS_M_SPHIPD_HIT_A);
				emitParticle(PARTICLE_MS_M_SPHIPD_HIT_B);
				emitParticle(PARTICLE_MS_M_SPHIPD_HIT_C);
				emitParticle(PARTICLE_MS_M_SPHIPD_HIT_D);
			}
			changePlayerStatus(MARIO_STATUS_HIP_ATTACK_END, 0, 0);
		} else if (r == 2) {
			setPlayerVelocity(-16.0f);
			if (mVel.y > 0.0f)
				mVel.y = 0.0f;
			changePlayerStatus(MARIO_STATUS_JUMP_SHORT_BACK_DOWN, 0, 0);
			rumbleStart(0x15, mMotorParams.mMotorWall.get());
			SMSGetMSound()->startSoundActor(MSD_SE_MA_HIP_ATTACK, &mPosition, 0,
			                                nullptr, 0, 4);
		}
		break;
	}

	mModelFaceAngle = mFaceAngle.y;
	return 0;
}

BOOL TMario::diving()
{
	if (mHolder != nullptr) {
		MtxPtr mtx      = mHolder->getTakingMtx();
		mPosition.x     = mtx[0][3];
		mPosition.y     = mtx[1][3];
		mPosition.z     = mtx[2][3];
		mFaceAngle.x    = 0;
		mModelFaceAngle = mFaceAngle.y;
		mFaceAngle.z    = 0;
		setAnimation(ANIM_THROWN, 1.0f);
		return 0;
	}

	if (mInput & 1) {
		f32 mag       = getIntendedMag();
		s16 angleDiff = mIntendedYaw - mFaceAngle.y;

		if ((angleDiff > -0x1555 && angleDiff < 0x1555) || angleDiff < -0x6AAA
		    || angleDiff > 0x6AAA) {
			s16 nozzleAngle
			    = (s16)(0.03125f * -mag
			            * MarioJumpBindFludd(this)
			                  ->getEmitParams()
			                  .mSideAngleMaxSide.get()
			            * JMASCos(angleDiff));
			if (checkFlag(MARIO_FLAG_HAS_FLUDD)) {
				getFludd()->unk1CC2 = nozzleAngle;
				getFludd()->unk1CC4 = nozzleAngle;
				mForwardVel += mag * JMASCos(angleDiff)
				               * mDivingParams.mAccelControl.get();
			}
		} else {
			s16 nozzleAngle
			    = 0.03125f * -mag
			      * MarioJumpBindFludd(this)
			            ->getEmitParams()
			            .mSideAngleMaxSide.get()
			      * JMASSin(angleDiff);
			if (checkFlag(MARIO_FLAG_HAS_FLUDD)) {
				getFludd()->unk1CC2 = -nozzleAngle;
				getFludd()->unk1CC4 = nozzleAngle;
				s16 rotSp          = mDivingParams.mRotSp.get();
				mFaceAngle.y       = mIntendedYaw
				               - IConverge((s16)(mIntendedYaw - mFaceAngle.y),
				                           0, rotSp, rotSp);
			}
		}
		setAnimation(ANIM_DIVE_WAIT, 1.0f);
	} else {
		if (mPosition.y <= mFloorPosition.y + 4.0f ? true : false) {
			setPlayerVelocity(0.0f);
			switch (mAnimationId) {
			case ANIM_WAIT:
				break;
			case ANIM_DIVE_LAND:
				if (isLast1AnimeFrame())
					setAnimation(ANIM_WAIT, 1.0f);
				break;
			default:
				setAnimation(ANIM_DIVE_LAND, 1.0f);
				break;
			}
		} else {
			setAnimation(ANIM_DIVE_WAIT, 1.0f);
		}
		if (checkFlag(MARIO_FLAG_HAS_FLUDD)) {
			getFludd()->unk1CC2 = 0;
			getFludd()->unk1CC4 = 0;
		}
	}

	SMSGetMSound()->startSoundActor(MSD_SE_MA_DIVE_IN_MAHRE, nullptr, 0,
	                                nullptr, 0, 4);

	bubbleFromBody();
	mForwardVel *= mDivingParams.mSeaBrake.get();
	mSlideVelX = mForwardVel * JMASSin(mFaceAngle.y);
	mSlideVelZ = mForwardVel * JMASCos(mFaceAngle.y);
	mVel.x     = mSlideVelX;
	mVel.y *= mDivingParams.mSeaBrakeY.get();
	mVel.z = mSlideVelZ;
	jumpProcess(0);
	return 0;
}

BOOL TMario::fallDead()
{
	BOOL result = FALSE;
	jumpProcess(0);
	return result;
}

// The frame (0x88) comes from the handlers inlined after pullJumping: each of
// jumpingThrow, the four jump*Down handlers, landSafeDown and fallDead keeps
// its return value in a named `result`, which leaves that local and the
// handler's result object dead in the frame (8 bytes for the straight-line
// bodies, 4 for those whose result object already existed). Handlers inlined
// before pullJumping must not: their objects sit above pullJumping's `pos`,
// which is already at retail's 0x60.
BOOL TMario::jumpMain()
{
	int result;

	checkJumpingThrowStart();

	switch (mStatus) {
	case MARIO_STATUS_FORCE_JUMP:
	case 0x89C:
	case MARIO_STATUS_JUMP:
		result = jumping();
		break;

	case MARIO_STATUS_SECOND_JUMP:
		result = secJumping();
		break;

	case MARIO_STATUS_LANDING:
	case MARIO_STATUS_ROCKET_LANDING:
		result = landing();
		break;

	case MARIO_STATUS_ULTRA_JUMP:
		result = ultraJumping();
		break;

	case MARIO_STATUS_BACK_JUMP:
		result = backJumping();
		break;

	case MARIO_STATUS_U_TURN_JUMP:
		result = uTurnJumping();
		break;

	case MARIO_STATUS_WALL_JUMP:
		result = jumpWall();
		break;

	case MARIO_STATUS_MISS_JUMP:
		result = missJumping();
		break;

	case MARIO_STATUS_FIRE_JUMP:
		result = fireJumping();
		break;

	case MARIO_STATUS_FIRE_LAND:
		result = fireLanding();
		break;

	case MARIO_STATUS_BROAD_JUMP:
		result = broadJumping();
		break;

	case MARIO_STATUS_ROTATE_BROAD_JUMP:
		result = rotateBroadJumping();
		break;

	case 0x281089A:
	case 0x81089B:
		result = boardJumping();
		break;

	case MARIO_STATUS_ROCKET:
		result = rocketing();
		break;

	case MARIO_STATUS_LEFT_ROTATE_JUMP:
	case MARIO_STATUS_RIGHT_ROTATE_JUMP:
		result = rotateJumping();
		break;

	case MARIO_STATUS_WIRE_JUMP:
		result = wireJumping();
		break;

	case MARIO_STATUS_WIRE_ROLL_JUMP:
		result = wireJumping();
		break;

	case MARIO_STATUS_PULL_JUMP:
		result = pullJumping();
		break;

	case MARIO_STATUS_JUMP_CATCH:
		result = jumpCatch();
		break;

	case MARIO_STATUS_JUMP_THROW:
		result = jumpingThrow();
		break;

	case MARIO_STATUS_JUMP_SHORT_BACK_DOWN:
		result = jumpShortBackDown();
		break;

	case MARIO_STATUS_JUMP_SHORT_FORE_DOWN:
		result = jumpShortForeDown();
		break;

	case MARIO_STATUS_JUMP_FORE_DOWN:
		result = jumpForeDown();
		break;

	case MARIO_STATUS_JUMP_BACK_DOWN:
		result = jumpBackDown();
		break;

	case MARIO_STATUS_LAND_SAFE_DOWN:
		result = landSafeDown();
		break;

	case MARIO_STATUS_WIRE_HANG_LAND_SAFE_DOWN:
		result = landSafeDown();
		break;

	case MARIO_STATUS_WALL_SLIDE:
		result = stayWall();
		break;

	case MARIO_STATUS_CATCH_STOP:
		result = catchStop();
		break;

	case MARIO_STATUS_SLIP_FALL:
		result = slipFalling();
		break;

	case MARIO_STATUS_FIRE_DOWN:
		result = fireDowning();
		break;

	case MARIO_STATUS_THROWN_DOWN:
		result = thrownDowning();
		break;

	case MARIO_STATUS_TRAMPLE:
		result = trample();
		break;

	case MARIO_STATUS_HIP_DROP:
		result = hipAttacking();
		break;

	case MARIO_STATUS_DIVE:
		result = diving();
		break;

	case MARIO_STATUS_FALL_DEAD:
		result = fallDead();
		break;
	}

	return result;
}
