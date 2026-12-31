#include <Camera/Camera.hpp>
#include <Strategic/LiveActor.hpp>
#include <System/MarioGamePad.hpp>
#include <System/PositionHolder.hpp>
#include <MarioUtil/MathUtil.hpp>
#include <Player/Mario.hpp>
#include <Player/MarioAccess.hpp>
#include <Enemy/FireWanwan.hpp>
#include <Camera/camerasave.hpp>
#ifdef TARGET_PC
#include <sms_modhook.h>
#endif
#include <Camera/cameralib.hpp>
#include <Camera/CameraKindParam.hpp>
#include <Camera/CameraMarioData.hpp>
#include <sms_modhook.h>

#ifdef TARGET_PC
// PC camera options (platform/pad): with the free camera the normal camera no
// longer swings back behind Mario by itself (L still recentres it), and mouse
// look adds the mouse's motion to the C-stick's.
extern "C" int port_free_camera;
extern "C" int port_camera_take_mouse(f32* dx, f32* dy);
// Mouse orbit (zzz-camera-02): the mouse's up/down tilts the camera around
// Mario instead of moving it nearer or further as the C-stick's does.
extern "C" int port_mouse_orbit;
extern "C" f32 port_camera_mouse_pitch, port_camera_speed_y;
// C-stick orbit (zzz-camera-06): the C-stick's up/down tilts the camera the
// same way, unless CAMERA_ZOOM is held (platform/pad, SMS_CSTICK_ORBIT).
extern "C" int port_cstick_orbit;
// "Aim with the C-stick" (zzz-camera-07, SMS_CLOSE_CAMERA_CSTICK): in the
// spray-in-place stance the C-stick turns Mario and tilts FLUDD
// (TMario::squating, TNozzleBase::calcGunAngle) instead of moving the camera,
// which follows behind him, walking sideways (L) and with the free camera too.
extern "C" int port_close_camera_cstick;
// Mouse aim in the stance (zzz-camera-08, Mouse Aim in Mario Cam,
// SMS_CLOSE_CAMERA_MOUSE): while the mouse is in use there it turns Mario and
// tilts FLUDD instead of moving the camera, which follows behind him as with
// the C-stick's aim. platform/pad keeps the motion for TMario::squating and
// TNozzleBase::calcGunAngle; split-screen's second player has no mouse.
extern "C" int port_close_camera_mouse, port_camera_mouse_busy, port_coop_in_p2;
extern "C" int port_stance_mouse_turn;
extern "C" f32 port_stance_mouse_tilt, port_camera_speed_x;
#endif

static const char* dummyMactorStringValue1 = "\0\0\0\0\0\0\0\0\0\0\0";
static const char* SMS_NO_MEMORY_MESSAGE   = "メモリが足りません\n";

static const char* MtxCalcTypeName[] = {
	"MActorMtxCalcType_Basic クラシックスケールＯＮ",
	"MActorMtxCalcType_Softimage クラシックスケールＯＦＦ",
	"MActorMtxCalcType_MotionBlend モーションブレンド",
	"MActorMtxCalcType_User ユーザー定義",
};

// Binding level over a raw member read, worth +8 of low region in
// CPolarSubCamera::calcTowerCenterPos_ (batch 127).
static inline int CameraNormalMode(const CPolarSubCamera* p)
{
	int mode = p->mMode;
	return mode;
}

// `inline` here is what the map asks for: the symbol is weak and its
// function-local static is spelled
// `sPositionNameTable$localstatic0$calcTowerCenterPos___15CPolarSubCameraFP3Vec`,
// the mangling MWCC uses only inside an inline function (an ordinary one gets
// `$NNN`). On its own `inline` also expanded the body into
// ctrlNormalOrTowerCamera_'s tower branch (98.1 -> 78.4), because an inline
// callee has no statement budget at depth 1; the in-class
// CPolarSubCamera::ctrlTowerCamera_ wrapper added in <Camera/Camera.hpp> puts
// this body at depth 2, where the budget is 9 statements and it is a `bl`
// again. Unit data 93.3 -> 100 with the weak mangling.
// TODO: every instruction is exact; the residue is 8 bytes of low-region
// frame (0x18 vs 0x20) with no candidate object left in the body.
inline void CPolarSubCamera::calcTowerCenterPos_(Vec* result)
{
	static const char* sPositionNameTable[5] = {
		"塔カメラＡ中心", "塔カメラＢ中心", "塔カメラＣ中心",
		"塔カメラＤ中心", "塔カメラＥ中心",
	};

	const char* name;
	switch (CameraNormalMode(this)) {
	case CAMERA_MODE_TOWER_A:
		name = sPositionNameTable[0];
		break;
	case CAMERA_MODE_TOWER_B:
		name = sPositionNameTable[1];
		break;
	case CAMERA_MODE_TOWER_C:
		name = sPositionNameTable[2];
		break;
	case CAMERA_MODE_TOWER_D:
		name = sPositionNameTable[3];
		break;
	case CAMERA_MODE_TOWER_E:
		name = sPositionNameTable[4];
		break;
	default:
		result->x = 0.0f;
		result->y = 0.0f;
		result->z = 0.0f;
		return;
	}

	TStagePositionInfo* info = (TStagePositionInfo*)gpPositionHolder->searchF(
	    JDrama::TNameRef::calcKeyCode(name), name);
	if (info != nullptr) {
		*result = info->unkC;
	} else {
		result->x = 0.0f;
		result->y = 0.0f;
		result->z = 0.0f;
	}
}

// TODO (closure batch 131): 98.1%, three residues, one of which is now closed.
//   1. CLOSED. The 56 missing low bytes (frame 0xb0 against 0x70) are a single
//      binding level over the raw `mCurrentParams` read, taken at all ten of
//      this function's parameter reads: +0x40 exactly, no instruction change,
//      and the differing rows drop from 34 to 16. So this is not the missing
//      `ctrlTowerCamera_` expansion that batch 87 suspected -- that wrapper
//      already expands correctly (there is no `bl` for it in either build and
//      the map has no symbol for it, as an in-class body that is always
//      inlined should not). Per-lever measurements at the other raw reads, for
//      the record: `unk120` +0x20, `gpMarioAngleY` +0x20, `mSaveEx` +0x18,
//      `unk288` +0x18, `unk258` +0x10, `unk64` +0x28 (and one extra
//      instruction), `mCurrentTarget.unk28` +8.
//   2. `fVar2` is retail's f29 and ours f30 (f31 for fVar3 is right).
//      Swapping the two declarations swaps the *loads* instead, so it is
//      allocator ranking, not declaration order. Unmoved by the frame fix.
//   3. the `*gpMarioAngleY - 0x8000` block: PARTLY CLOSED (cc25). Retail
//      keeps the **raw** int in r31 and narrows lazily at each use, which is
//      what an `s16` *parameter* of an inlined callee does: moving the
//      diving/hovering switch into `CNBackRatio(this, sVar9)` gets the raw
//      r31 and the narrowing at the CLBAbs site (98.1 -> 98.3). Left: retail
//      narrows (angle - unk258) lazily inside CLBAbs as well (`extsh.` for
//      the test, one `extsh` per arm, no re-narrowing after `neg`), and uses
//      raw r31 in the default arm where we still `extsh` first.
//      `CLBAbs<s16>` gets the in-arm `extsh`s but adds a materialised copy
//      and a trailing `extsh` (97.0); an `int` parameter, a named `s16 d`,
//      and re-reading the global in the default arm are all worse.
//      c-h18: an `int f(s16 d)` inline called with `angle - unk258` gives
//      retail's `extsh r3, r31` first but materialises d once (98.2), inert.
//      The f29/f30 pair (item 2 and the two block locals) is inert to
//      declaration order, C-style declarations and initialised declarations.
// The 4-byte `Vec v` slot (0x74 vs retail's 0x70) is CLOSED by reading the
// camera Mario through SMSGetCameraMario() and the held object raw; items 2
// and 3 above are what is left.
static inline TCameraKindParam* CNParams(const CPolarSubCamera* p)
{
	TCameraKindParam* v = p->mCurrentParams;
	return v;
}

// Case helper for the back-angle ratio; see item 3 above.
static inline f32 CNBackRatio(const CPolarSubCamera* cam, int angle)
{
	switch (cam->mMode) {
	case CAMERA_MODE_DIVING:
	case CAMERA_MODE_HOVERING:
		return CLBAbs<int>((s16)((s16)angle - cam->unk258)) * (2.0f / 65536.0f);
	default:
		return (1.0f - JMASCos((angle - cam->unk258) * 2)) * 0.5f;
	}
}

// The behind-Mario chase. Retail keeps the raw `*gpMarioAngleY - 0x8000` in
// r31 and narrows it only at its uses, which is an s16 parameter of an
// inlined callee: with this block as that callee the f29/f30 pair (item 2)
// closes (98.3 -> 98.8). Left: the diving arm narrows the difference lazily
// in both CLBAbs arms, and the default arm reads r31 raw where the int
// binding of CNBackRatio narrows it first; the camera-Mario `Vec v` slot is
// 8 high (0x78 vs 0x70) at the same frame. Inert here: CLBAbs<s16>, a named
// `s16 d`, the switch written in this body, an int parameter on this level.
static inline void CNChaseBack(CPolarSubCamera* cam, s16 angle)
{
	f32 f29;
	f32 f30;

	f30 = CNBackRatio(cam, angle);

	f29 = 1.0f;
	if (cam->unk2CA != -1) {
		f29 = CLBLinearInbetween(
		    CNParams(cam)->mInHouseMaginfXmin,
		    CNParams(cam)->mInHouseMaginfXmax,
		    cam->mCurrentTarget.unk28);
	} else if (SMS_CheckMarioFlag(MARIO_FLAG_OCCLUDED)) {
		f29 = CLBLinearInbetween(
		    CNParams(cam)->mObstructMaginfXmin,
		    CNParams(cam)->mObstructMaginfXmax,
		    cam->mCurrentTarget.unk28);
	}

	int uVar1 = cam->unk120->mCompSPos[2];
	if (uVar1 & 0xff) {
		f29 *= CLBLinearInbetween(
		    CNParams(cam)->mLFollowMaginfXmin,
		    CNParams(cam)->mLFollowMaginfXmax,
		    cam->mCurrentTarget.unk28);
	}
	f32 fVar4;
	switch (cam->mMode) {
	case CAMERA_MODE_DIVING:
	case CAMERA_MODE_HOVERING:
		fVar4 = 100.0f;
		break;
	default:
		fVar4 = SMSGetCameraMario()->mFrameMoveDistHorizontal;
		break;
	}
	f32 kek = cam->unk250 * f30 * f29 * fVar4 * cam->unk288;
	if (kek > 32766.998f)
		kek = 32766.998f;
	CLBChaseGeneralConstantSpecifySpeed<s16>(
	    &cam->mCurrentTarget.mYaw, angle, CLBRoundf<s16>(kek));
}

void CPolarSubCamera::ctrlNormalOrTowerCamera_()
{
	f32 fVar2 = unk120->mCompSPos[6];
	f32 fVar3 = unk120->mCompSPos[7];
#ifdef TARGET_PC
	f32 portMouseX = 0.0f, portMouseY = 0.0f;
	const bool portMouseMoved = port_camera_take_mouse(&portMouseX, &portMouseY);
	const bool portSquat = SMS_GetMarioStatus() == MARIO_STATUS_SQUAT;
	// the mouse moved within the last few frames (port_camera_take_mouse
	// counts them), so a controller's player keeps the stance's own camera
	const bool portMouseStance = portSquat && port_close_camera_mouse
	                             && port_camera_mouse_busy > 0 && !port_coop_in_p2;
	const bool portStanceAim = portSquat && (port_close_camera_cstick || portMouseStance);
	if (!portMouseStance && !port_coop_in_p2) {
		port_stance_mouse_turn = 0;
		port_stance_mouse_tilt = 0.0f;
	}
	// how far Mario turned since the last frame, which the camera turns too
	// following him, so that it keeps up (not after a frame out of the stance,
	// and no more than he can turn in one)
	static s16 portLastMarioYaw;
	static bool portWasStanceAim;
	s16 portMarioTurn = 0;
	if (portStanceAim && portWasStanceAim)
		portMarioTurn = MsClamp<s16>(*gpMarioAngleY - portLastMarioYaw, -0x800, 0x800);
	portLastMarioYaw = *gpMarioAngleY;
	portWasStanceAim = portStanceAim;
	if (portSquat && port_close_camera_cstick) {
		fVar2 = 0.0f;
		fVar3 = 0.0f;
	}
	{
		// The C-stick's up/down tilts the camera around Mario at the same
		// distance, as fast as it turns (rotateY_ByStickX_), instead of moving
		// it nearer and lower or further and higher (rotateX_ByStickY_ then
		// sees the stick at rest). Invert camera Y has flipped it already.
		if (port_cstick_orbit && fVar3 != 0.0f) {
			if (!SMS_IsMarioOpeningDoor())
				port_camera_mouse_pitch
				    -= fVar3 * port_camera_speed_y
				       * CLBLinearInbetween(
				           mCurrentParams->mYAngleManualSpeedXMin,
				           mCurrentParams->mYAngleManualSpeedXMax,
				           mCurrentTarget.unk28);
			fVar3 = 0.0f;
		}
		const f32 mouseX = portMouseX, mouseY = portMouseY;
		if (portMouseStance) {
			// as far as it would have turned the camera (rotateY_ByStickX_)
			port_stance_mouse_turn += (s16)(mouseX * port_camera_speed_x
			                                * CLBLinearInbetween(
			                                    mCurrentParams->mYAngleManualSpeedXMin,
			                                    mCurrentParams->mYAngleManualSpeedXMax,
			                                    mCurrentTarget.unk28));
			port_stance_mouse_tilt += mouseY;
		} else if (portMouseMoved) {
			fVar2 += mouseX;
			if (!port_mouse_orbit)
				fVar3 += mouseY;
			else if (!SMS_IsMarioOpeningDoor())
				// tilts as fast as it turns (rotateY_ByStickX_)
				port_camera_mouse_pitch
				    -= mouseY * port_camera_speed_y
				       * CLBLinearInbetween(
				           mCurrentParams->mYAngleManualSpeedXMin,
				           mCurrentParams->mYAngleManualSpeedXMax,
				           mCurrentTarget.unk28);
		}
		// L (or Y) swinging the camera behind Mario levels the tilt again
		if (unk64 & CAMERA_FLAG_UNK4)
			port_camera_mouse_pitch *= 0.8f;
	}
#endif

	unk250 = 0.0f;

	if (mTargetFreezeFrames == 0)
		mCurrentTarget.mTarget.set(SMSGetCameraMario()->unk0);

	if (mPosFreezeFrames == 0) {
		if (unk64 & CAMERA_FLAG_UNK4) {
			if (!CLBChaseAngleDecrease(&mCurrentTarget.mYaw, unk274, unk276)) {
				unk64 &= ~CAMERA_FLAG_UNK4;
				if (unk64 & CAMERA_FLAG_UNK8) {
					unk64 &= ~CAMERA_FLAG_UNK8;
					unk64 |= CAMERA_FLAG_UNK10;
				}
			}
		} else if (isTowerCameraSpecifyMode(mMode)) {
#ifdef TARGET_PC
			// BetterSunshineEngine (checkInvertCamCStickX at retail
			// 0x80029E44, the tower branch's `bl rotateY_ByStickX_` inside
			// ctrlTowerCamera_): r3 = this, f1 = the stick X.
			void* sms_mod_t_ = SMS_MOD_SITE(0x80029E44);
			if (sms_mod_t_ && fVar2 != 0.0f) {
				((void (*)(CPolarSubCamera*, f32))sms_mod_t_)(this, fVar2);
				execInvalidAutoChase_();
				unk64 |= CAMERA_FLAG_UNK80;
			} else
#endif
			ctrlTowerCamera_(fVar2);
		} else if (fVar2 != 0.0f) {
#ifdef TARGET_PC
			// BetterSunshineEngine (checkInvertCamCStickX at retail
			// 0x80029EAC, `bl rotateY_ByStickX_`): r3 = this, f1 = the stick X.
			if (void* sms_mod_t_ = SMS_MOD_SITE(0x80029EAC))
				((void (*)(CPolarSubCamera*, f32))sms_mod_t_)(this, fVar2);
			else
#endif
			rotateY_ByStickX_(fVar2);
			execInvalidAutoChase_();
		} else if (mMode == CAMERA_MODE_BOSS_GESO) {
			if (isChangeToBossGesoCamera_())
				calcNoticeTargetYrot_(unk2A8->mPosition);
		} else if (mMode == CAMERA_MODE_CANCAN) {
			if (isChangeToCancanCamera_())
				calcNoticeTargetYrot_(
				    ((TFireWanwanTailHit*)gpMarioOriginal->mHeldObject)
				        ->getHostPos());
		} else
#ifdef TARGET_PC
		if (portStanceAim) {
			// turns as he does, and closes the rest as when R aims (below)
			if (unk288 != 0.0f) {
				mCurrentTarget.mYaw += portMarioTurn;
				f32 ease = CLBEaseInInbetween(0.0f, 1.0f, mCurrentTarget.unk28);
				s16 ratio = CLBEaseInInbetween(
				    mSaveEx->mSLAimAngleYChaseMin.get(),
				    mSaveEx->mSLAimAngleYChaseMax.get(), ease);
				CLBChaseAngleDecrease(&mCurrentTarget.mYaw,
				                      *gpMarioAngleY - 0x8000, ratio);
			}
		} else if (!port_free_camera)
#endif
		{
			if (!SMS_IsMarioTouchGround4cm()) {
				unk250 = CLBLinearInbetween(
				    CNParams(this)->mJumpFollowSpeedXmin,
				    CNParams(this)->mJumpFollowSpeedXmax, mCurrentTarget.unk28);
			} else {
				unk250 = CLBLinearInbetween(CNParams(this)->mFollowSpeedXmin,
				                            CNParams(this)->mFollowSpeedXmax,
				                            mCurrentTarget.unk28);
			}

			if (isMomentDefinite_()) {
				mCurrentTarget.mYaw = matan(
				    mPreviousTarget.mPosition.z - mCurrentTarget.mTarget.z,
				    mPreviousTarget.mPosition.x - mCurrentTarget.mTarget.x);
			} else if (!(unk64 & CAMERA_FLAG_UNK80) && !isMarioCrabWalk_()) {
				if (isMarioAimWithGun_() && !isChangeToParallelCameraByMoveBG_()
				    && !isChangeToParallelCameraCByMoveBG_()) {
					if (unk288 != 0.0f) {
						f32 fVar15 = CLBEaseInInbetween(0.0f, 1.0f,
						                                mCurrentTarget.unk28);
						s16 uVar9  = CLBEaseInInbetween(
                            mSaveEx->mSLAimAngleYChaseMin.get(),
                            mSaveEx->mSLAimAngleYChaseMax.get(), fVar15);
						CLBChaseAngleDecrease(&mCurrentTarget.mYaw,
						                      *gpMarioAngleY - 0x8000, uVar9);
					}
				} else {
					CNChaseBack(this, *gpMarioAngleY - 0x8000);
				}
			}
		}

		({ typedef __typeof__(rotateX_ByStickY_(fVar3)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8002A1E0); if (sms_mod_t_) ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (CPolarSubCamera::*)(float)>(&CPolarSubCamera::rotateX_ByStickY_))))sms_mod_t_)(this, fVar3); else rotateX_ByStickY_(fVar3); });
	}

	calcPosAndAt_();
}
