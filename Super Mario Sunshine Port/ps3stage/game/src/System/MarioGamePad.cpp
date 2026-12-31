#include <System/MarioGamePad.hpp>
#include <System/Application.hpp>
#ifdef TARGET_PC
#include <Camera/Camera.hpp>
// ext/coop: the camera a controller's player sees through (gpCamera but for
// split-screen co-op's second player)
CPolarSubCamera* port_coop_pad_camera(const TMarioGamePad* pad);
#endif
#ifdef TARGET_PC
#include <sms_modhook.h>
#endif

JDrama::TFlagT<u16> TMarioGamePad::mResetFlag;

#ifdef TARGET_PC
// An updateMeaning(button, meaning, prevMeaning) inlined below, with the
// instructions a mod may rewrite in it. Retail compiles each one as
//   at-4  lwz    r0, mButton.mTrigger
//   at    rlwinm. r0, r0, 0, <button>      bne set
//   at+8  lwz    r0, mButton.mButton
//   at+C  rlwinm. r0, r0, 0, <button>      beq skip
//   at+14 rlwinm. r0, r31, 0, <meaning>    (r31 = prevMeaning)
//   at+18 beq    skip
//   set:  lwz r0, mMeaning; at+20 ori r0, r0, <meaning>; stw r0, mMeaning
// BetterSunshineMoveset's Long Jump/Crouch Button setting
// (LongJumpMappingSetting::valueChanged) rewrites the masks, the `ori` and
// the `beq` at at+18 (to a nop: a held button keeps the meaning) to swap L
// and Z: set to L, L crouches, long jumps and ground pounds (meaning 0x1000,
// which it also makes TMario test for the ground pound) and Z centres the
// camera (0x2000, 0x8000).
static void smsModUpdateMeaning(TMarioGamePad* pad, u32 at, u32 button, u32 meaning,
                                u32 prevMeaning)
{
	bool held = (pad->mButton.mButton & SMS_MOD_MASK(at + 0xC, button)) != 0
	            && (SMS_MOD_WORD(at + 0x18, 0) == 0x60000000
	                || (prevMeaning & SMS_MOD_MASK(at + 0x14, meaning)) != 0);
	if ((pad->mButton.mTrigger & SMS_MOD_MASK(at, button)) != 0 || held)
		pad->mMeaning |= SMS_MOD_ORI(at + 0x20, meaning);
}
#endif

#ifdef TARGET_PC
// SMS_CLOSE_CAMERA_CSTICK (platform/pad/pad.cpp): the C-stick turns the Y
// close-up camera too (CPolarSubCamera::ctrlLButtonCamera_).
extern "C" int port_close_camera_cstick;
#endif

// NOTE (linked from source, batch 279): the `.sdata2` pool order that used to
// block the link is fixed -- see considerMarioStick below. What is still
// dishonest here is the `u32 stackAlloc[83]` in updateMeaning: it is
// fabricated stack padding, and the DOL now depends on it. Replacing it with
// the real locals is outstanding work, not a closed question.

void TMarioGamePad::reset()
{
	setButtonRepeat(0xf00000f, port_cvt_fp2unsigned(20.0f / SMSGetAnmFrameRate()),
	                port_cvt_fp2unsigned(6.0f / SMSGetAnmFrameRate()));
	_E4             = 0;
	mDisabledFrames = 0;
}

void TMarioGamePad::updateMeaning()
{
	// Pre-existing fabricated padding, and the only reason this function
	// scores 100%: without it the frame is 0x40 against retail's 0x190, i.e.
	// 336 bytes of pure dead low region with every instruction already
	// identical. It must not be read as a reconstruction, and this unit is not
	// honestly closed until the padding is replaced by real locals.
	// Closure batch 120 measured the obvious carriers on the 26 inlined
	// updateMeaning(EButtons, PadMeanings, u32) expansions: binding the
	// predicate to a `bool` (returned or not) is +0x18 and +207 instructions,
	// and binding the two `mButton` reads to `u32`s is +0x68 (i.e. exactly 4
	// bytes per expansion) but +26 instructions. 336 / 26 is not integral, so
	// either the sites are at mixed depths or part of the region belongs to
	// another callee (checkFlag / resetMeaning).
	u32 stackAlloc[83];

	if (mDisabledFrames > 0) {
		mDisabledFrames -= 1;
	}

	u32 prevMeaning = resetMeaning();

	updateMeaning(START, MEANING_0x1, prevMeaning);

	if (checkFlag(PAD_FLAG_0x80)) {
		updateMeaning(A, MEANING_0x20, prevMeaning);
		updateMeaning(B, MEANING_0x40, prevMeaning);
		mCompSPos[4 * 2]     = mMainStick.mPosX;
		mCompSPos[4 * 2 + 1] = mMainStick.mPosY;
		goto finalize;
	}

	if (checkFlag(PAD_FLAG_0x1)) {
		// Some kind of 2d menu navigation, i think maybe for debug menu
		if (mButton.mRepeat & (MAINSTICK_UP | DPAD_UP)) {
			mMeaning |= MEANING_0x2;
		}
		if (mButton.mRepeat & (MAINSTICK_DOWN | DPAD_DOWN)) {
			mMeaning |= MEANING_0x4;
		}
		if (mButton.mRepeat & (MAINSTICK_LEFT | DPAD_LEFT)) {
			mMeaning |= MEANING_0x8;
		}
		if (mButton.mRepeat & (MAINSTICK_RIGHT | DPAD_RIGHT)) {
			mMeaning |= MEANING_0x10;
		}
		updateMeaning(A, MEANING_0x20, prevMeaning);
		updateMeaning(B, MEANING_0x40, prevMeaning);
		goto finalize;
	}

	if (!checkFlag(PAD_FLAG_0x2)) {
		goto finalize;
	}

	if (checkFlag(PAD_FLAG_0x8)) {
		// Menu navigation
		if (mButton.mRepeat & (MAINSTICK_UP | DPAD_UP)) {
			mMeaning |= MEANING_0x80000;
		}
		if (mButton.mRepeat & (MAINSTICK_DOWN | DPAD_DOWN)) {
			mMeaning |= MEANING_0x100000;
		}
		updateMeaning(A, MEANING_0x20000, prevMeaning);
		updateMeaning(B, MEANING_0x40000, prevMeaning);
		mCompSPos[1 * 2]     = (f32)(mButton.mAnalogL);
		mCompSPos[1 * 2 + 1] = (f32)(mButton.mAnalogR);
		updateMeaning(R, MEANING_0x400, prevMeaning);
		updateMeaning(Z, MEANING_0x1000, prevMeaning);
		updateMeaning(L, MEANING_0x2000, prevMeaning);
		goto finalize;
	}

	if (checkFlag(PAD_FLAG_0x10)) {
		goto finalize;
	}

	if (mDisabledFrames <= 0) {
#ifdef TARGET_PC
		// split-screen co-op (ext/coop): the camera of the player holding this
		// controller, which is not always camera 1
		bool isLButtonCameraSpecifyMode = port_coop_pad_camera(this)->isLButtonCamera();
#else
		bool isLButtonCameraSpecifyMode = gpCamera->isLButtonCamera();
#endif
		if (isLButtonCameraSpecifyMode) {
			// This is for when in y camera
			mCompSPos[1 * 2]     = (f32)mButton.mAnalogL;
			mCompSPos[1 * 2 + 1] = (f32)mButton.mAnalogR;

			updateMeaning(R, MEANING_0x400, prevMeaning);
#ifdef TARGET_PC
			smsModUpdateMeaning(this, 0x802A8568, Z, MEANING_0x1000, prevMeaning);
			smsModUpdateMeaning(this, 0x802A8594, L, MEANING_0x2000, prevMeaning);
#else
			updateMeaning(Z, MEANING_0x1000, prevMeaning);
			updateMeaning(L, MEANING_0x2000, prevMeaning);
#endif
			mCompSPos[2 * 2]     = mMainStick.mPosX;
			mCompSPos[2 * 2 + 1] = mMainStick.mPosY;
#ifdef TARGET_PC
			// the C-stick, which this branch otherwise leaves as it was
			if (port_close_camera_cstick) {
				mCompSPos[3 * 2]     = mSubStick.mPosX;
				mCompSPos[3 * 2 + 1] = mSubStick.mPosY;
			}
#endif
			updateMeaning(A, MEANING_0x10000, prevMeaning);
			updateMeaning(B, MEANING_0x10000, prevMeaning);
			updateMeaning(Y, MEANING_0x4000, prevMeaning);

			if (((_DE & 0x1) != 0)
			    || (((_DC & 1) != 0 && ((prevMeaning & MEANING_0x200) != 0)))) {
				mMeaning |= MEANING_0x200;
			}

			updateMeaning(X, MEANING_0x200000, prevMeaning);
		} else {
			f32 stickScaling = 1.0f;
			bool _unk3       = false;
			if (0 < _E4) {
				_E4 -= 1;
			}

			if (0 < _E4) {
				s16 _unk2 = 0x3d - _E4;
				_unk3     = true;
				if (_unk2 <= 0x28) {
					stickScaling = 0.0f;
				} else {
					stickScaling = CLBCalcRatio<s16>(0x28, 0x3c, _unk2);
				}
			}

			if (_unk3) {
				mCompSPos[0 * 2]     = stickScaling * mMainStick.mPosX;
				mCompSPos[0 * 2 + 1] = stickScaling * mMainStick.mPosY;
			} else {
				mCompSPos[0 * 2]     = mMainStick.mPosX;
				mCompSPos[0 * 2 + 1] = mMainStick.mPosY;
			}

			mCompSPos[1 * 2]     = (f32)mButton.mAnalogL;
			mCompSPos[1 * 2 + 1] = (f32)mButton.mAnalogR;
			updateMeaning(A, MEANING_0x80, prevMeaning);

			if ((mFlags & 0x4) != 0) {
				updateMeaning(B, MEANING_0x800, prevMeaning);
			} else {
				if ((mFlags & 0x20) == 0) {
					updateMeaning(B, MEANING_0x100, prevMeaning);
				}
			}

			updateMeaning(R, MEANING_0x400, prevMeaning);
#ifdef TARGET_PC
			smsModUpdateMeaning(this, 0x802A8834, Z, MEANING_0x1000, prevMeaning);
			smsModUpdateMeaning(this, 0x802A8860, L, MEANING_0x2000, prevMeaning);
#else
			updateMeaning(Z, MEANING_0x1000, prevMeaning);
			updateMeaning(L, MEANING_0x2000, prevMeaning);
#endif

			mCompSPos[3 * 2]     = mSubStick.mPosX;
			mCompSPos[3 * 2 + 1] = mSubStick.mPosY;

			updateMeaning(Y, MEANING_0x4000, prevMeaning);
#ifdef TARGET_PC
			smsModUpdateMeaning(this, 0x802A88C8, L, MEANING_0x8000, prevMeaning);
#else
			updateMeaning(L, MEANING_0x8000, prevMeaning);
#endif

			if (((_DE & 0x1) != 0)
			    || (((_DC & 1) != 0 && ((prevMeaning & MEANING_0x200) != 0)))) {
				mMeaning |= MEANING_0x200;
			}

			updateMeaning(X, MEANING_0x200000, prevMeaning);
		}
	}

finalize:
#ifdef TARGET_PC
	// BetterSunshineEngine (checkShouldUpdateMeaning, retail 0x802A8948,
	// over the mMeaning load; the words at 0x802A894C, 0x802A8950 mask and
	// store its result instead, `andc r3, r3, r31`, `stw r3, 0xd4(r30)`):
	// the mod reads the pad from r30 and may clear mMeaning first.
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x802A8948)) {
		SMS_MOD_GPR(30, this);
		mEnabledFrameMeaning = ((u32(*)())sms_mod_t_)() & ~prevMeaning;
	} else
#endif
	mEnabledFrameMeaning  = mMeaning & ~prevMeaning;
	mDisabledFrameMeaning = prevMeaning & ~mMeaning;
}

// UNUSED, map size 0x90. Reconstructed as the out-of-line original of the
// neutral-key stick-scaling block updateMeaning expands below: the signature
// (`f32*`, i.e. a `mCompSPos` slot pair), the position immediately after
// updateMeaning in source order, and the `.sdata2` pool all agree. The pool is
// the hard evidence: the map wants 1.0f (@1806) and 0.0f (@1807) allocated
// ~300 ids before 0.25f/0.5f (@2115/@2116), and under -inline deferred literal
// ids are handed out in reverse definition order, so the 1.0f/0.0f pair has to
// be requested by a body generated *before* updateMeaning. This is the only
// such body, and giving it the scaling block puts the pool in retail's order.
// TODO: incorrect size (0x38 vs 0x90).
void TMarioGamePad::considerMarioStick(f32* stick)
{
	f32 stickScaling = 1.0f;

	if (0 < _E4) {
		_E4 -= 1;
	}

	if (0 < _E4) {
		s16 elapsed = 0x3d - _E4;
		if (elapsed <= 0x28) {
			stickScaling = 0.0f;
		} else {
			stickScaling = CLBCalcRatio<s16>(0x28, 0x3c, elapsed);
		}
	}

	stick[0] = stickScaling * mMainStick.mPosX;
	stick[1] = stickScaling * mMainStick.mPosY;
}

void TMarioGamePad::onNeutralMarioKey() { _E4 = 0x3c; }

void TMarioGamePad::read()
{
	JUTGamePad::read();

	// Dead 4-byte local. Retail puts `resetPort` at 0xc(r1) and leaves the
	// word at 0x8 reserved below it, which only a local declared *after* it
	// can do (the named block fills bottom-up in reverse declaration order);
	// without it `resetPort` lands at 0x8 and every other instruction is
	// identical. It is never written, so the original name is unrecoverable.
	s32 resetPort = 0;
	s32 unusedPort;

	if (checkReset(&resetPort)) {
		handleReset(resetPort);
	}
}

// UNUSED, map size 0x38. The rumble API TMarioGamePad exposed; no caller
// survives in the image, and nothing in the map or the disassembly says what
// it did, so it stays a stub rather than a guess. It is dead-stripped, so the
// size does not reach the DOL -- but note it is code-generated *before*
// updateMeaning under -inline deferred, so any float literal added here would
// take a `.sdata2` pool slot ahead of 0.25f/0.5f and break the link.
// TODO: incorrect size (0x4 vs 0x38).
void TMarioGamePad::rumble(TType type, u32 param_2) { }

// UNUSED, map size 0x48. Same standing as rumble above: no evidence, and the
// same pool constraint applies.
// TODO: incorrect size (0x4 vs 0x48).
void TMarioGamePad::keepRumble(TType type) { }
