#include <System/MarDirector.hpp>
#ifdef TARGET_PC
#include "port_ext.h"
#endif
#include <JSystem/JDrama/JDRNameRefGen.hpp>
#include <JSystem/JKernel/JKRFileLoader.hpp>
#include <JSystem/JDrama/JDRCamera.hpp>
#include <System/Application.hpp>
#include <System/MSoundMainSide.hpp>
#include <System/MarioGamePad.hpp>
#include <System/PerformList.hpp>
#include <System/FlagManager.hpp>
#include <System/CardManager.hpp>
#include <Player/Mario.hpp>
#include <Player/WaterGun.hpp>
#include <Strategic/ObjHitCheck.hpp>
#include <MarioUtil/DrawUtil.hpp>
#include <MarioUtil/RumbleMgr.hpp>
#include <THPPlayer/THPPlayer.h>
#include <GC2D/GCConsole2.hpp>
#include <GC2D/ConsoleStr.hpp>
#include <GC2D/ScrnFader.hpp>
#include <GC2D/PauseMenu2.hpp>
#include <GC2D/CardSave.hpp>
#include <GC2D/Guide.hpp>
#include <GC2D/SunGlass.hpp>
#include <GC2D/Talk2D2.hpp>
#include <MSound/MSound.hpp>
#include <MSound/MSoundSE.hpp>
#include <Player/MarioAccess.hpp>
#include <Player/MarioPositionObj.hpp>
#include <MoveBG/Item.hpp>
#include <MoveBG/MapObjDolpic.hpp>
#include <NPC/NpcBase.hpp>
#include <dolphin/gx.h>

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>
#include <M3DUtil/InfectiousStrings.hpp>
#include <Map/MapCollisionEntry.hpp>

#include <System/StageUtil.hpp>
#ifdef TARGET_PC
#include <sms_modhook.h>
#include <sms_modhook.h>
#endif
#ifdef TARGET_PC
// BetterSunshineEngine (moveStageHandler, at each moveStage call in
// changeState and updateGameMode): its registered next-stage handler moves
// the stage instead.
#define SMS_MOD_MOVE_STAGE(addr)                                                                   \
	do {                                                                                           \
		if (void* sms_mod_t_ = SMS_MOD_SITE(addr))                                                 \
			((void (*)(TMarDirector*))sms_mod_t_)(this);                                           \
		else                                                                                       \
			moveStage();                                                                           \
	} while (0)
#endif
#ifdef TARGET_PC
// Split-screen co-op (ext/coop): what ends a Shine Get that keeps the players
// in the stage (BetterSunshineEngine's checkBootOut) is about whoever took
// the Shine, player 2 too.
extern "C" void port_coop_shine_get_player(void* director, int after);
#endif

extern OSThread gSetupThread;

#ifdef TARGET_PC
// At 120 fps the shared timing helpers use quarter-frame steps and
// four frames per native count; the 60 fps case below uses half steps.
// Port: MSound::mainLoop does JAI's frame work every other frame at
// frame_rate = 60 (see MSound.cpp), so a fade given in frames must be given
// in 30 fps frames. The stage-exit fade below is the one gameplay caller
// that scales its length by SMSGetVSyncTimesPerSec(); at 60 that asked for
// 24 frames of work, 0.8 s. Halve it to keep its 0.4 s.
#include "port_framerate.h"
static inline f32 MarDirectorPortSoundFrames(f32 frames)
{
	return port_frame_scale() * frames;
}
#endif

#ifdef TARGET_PC
extern "C" void GXPC_PrepareStage(int stage) __attribute__((weak));
#endif

// TODO: 99.7%, frame 0x158 vs retail 0x198 (TGraphics sits 0x40 higher, a
// dead low region) and r29/r30 swapped. Body from upstream (98.5 -> 99.7).
int TMarDirector::direct()
{
	int dt = 600 / (int)SMSGetVSyncTimesPerSec();

	if (!unk260) {
		if (!OSIsThreadTerminated(&gSetupThread))
			return 0;

		void* local_40;
		OSJoinThread(&gSetupThread, &local_40);
		if (local_40)
			return 4;

		({ typedef __typeof__(setupObjects()) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x802998B8); if (sms_mod_t_) ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TMarDirector::*)()>(&TMarDirector::setupObjects))))sms_mod_t_)(this); else setupObjects(); });
#ifdef TARGET_PC
		if (GXPC_PrepareStage)
			GXPC_PrepareStage(gpApplication.mCurrArea.getStage());
#endif
		unk260 = true;
	}

	u32 desiredAppState = TApplication::APP_STATE_DEFAULT;

	JDrama::TGraphics local_140;

	u8 prevSeGateMask = SMSGetMSound()->mSeGateMask;
	unk54 += dt;

	int i = 0;
	for (;;) {
		if (!checkFlag(DIRECTOR_FLAG_LAST_SIMULATION_TICK)) {
			++i;
			if (i == 1)
				onFlag(DIRECTOR_FLAG_FIRST_SIMULATION_TICK);
			unk54 -= 5;
			if (unk54 < 5)
				onFlag(DIRECTOR_FLAG_LAST_SIMULATION_TICK);

			// inline?
			u32 blacklistedCues = 0;
			u8 seGateMask       = prevSeGateMask;
			if (checkFlag(DIRECTOR_FLAG_LAST_SIMULATION_TICK)) {
				if (unk258)
					unk258->stageLoop();
			} else {
				blacklistedCues |= CUE_CALC_ANIM;
				seGateMask &= ~MSSeGate_Continuous;
			}
			SMSGetMSound()->mSeGateMask = seGateMask;

#ifdef TARGET_PC
			// BetterSunshineEngine (animationFreezeCheck, retail 0x802999D8,
			// and the word at 0x802999DC, `b 0x80299A10`): the mod's function
			// takes over this switch. It is PowerPC assembly (empty on the
			// port), reading this from r26 and setting bits of blacklistedCues
			// (r27):
			// states 5, 10 and 12 freeze as before, 11 only while Mario's
			// status is not 0x1302.
			bool sms_mod_skip_switch_ = false;
			if (SMS_MOD_SITE(0x802999D8)) {
				u8 st = mState;
				bool freeze;
				if (st == 10)
					freeze = true;
				else if ((st < 10 && st != 5) || st >= 13)
					freeze = false;
				else if (!gpMarioAddress || ((TMario*)gpMarioAddress)->mStatus != 0x1302)
					freeze = true;
				else
					freeze = st != 11;
				if (freeze)
					blacklistedCues |= 3;
				sms_mod_skip_switch_ = SMS_MOD_WORD(0x802999DC, 0) == 0x48000034;
			}
			if (!sms_mod_skip_switch_)
#endif
			switch (mState) {
			case STATE_PAUSE_MENU:
			case STATE_CARD_SAVE:
			case STATE_UNK12:
				blacklistedCues |= CUE_CALC_ANIM;
				blacklistedCues |= CUE_MOVE;
				break;

			case STATE_GUIDE:
				blacklistedCues |= CUE_CALC_ANIM;
				blacklistedCues |= CUE_MOVE;
				break;
			}

			if (!(blacklistedCues & CUE_MOVE))
				++unk58;
			++unk5C;
			if (checkFlag(DIRECTOR_FLAG_FIRST_SIMULATION_TICK)) {
				if (mState == STATE_UNK4 || mState == STATE_UNK7)
					SMSRumbleMgr->update();
			} else {
				for (int i = 0; i < 4; ++i) {
					TMarioGamePad* pad = unk18[i];
					pad->resetButtons();

					getGamePad(i)->updateMeaning();
					getGamePad(i)->offFlag(TMarioGamePad::PAD_FLAG_0x40);
				}
			}

			u32 tmp = 0;
			if (checkFlag(DIRECTOR_FLAG_FIRST_SIMULATION_TICK))
				tmp |= 1;
			if (checkFlag(DIRECTOR_FLAG_LAST_SIMULATION_TICK))
				tmp |= 2;
			local_140.unk0 = tmp;

			// inline
			bool bVar1 = true;
			if ((unk58 & 1) || (unk58 & 2))
				bVar1 = false;

			if (bVar1)
				gpObjHitCheck->checkActorsHit();
			else
				gpObjHitCheck->clearHitNum();

			u32 movementCue = ~blacklistedCues;
			if (unk58 & 1)
				movementCue &= ~CUE_MOVEMENT_GATE_A;
			if (unk58 & 2)
				movementCue &= ~CUE_MOVEMENT_GATE_B;
			if (checkDemoFlag(DEMO_FLAG_SHINE_GET_STOP_THE_WORLD))
				mShinePfLstMov->perform(movementCue, &local_140);
			else
				mPerformListMovement->perform(movementCue, &local_140);

			u32 someCue = 0;
			if (!checkFlag(DIRECTOR_FLAG_LAST_SIMULATION_TICK))
				someCue |= CUE_CALC_ANIM;
			u32 unk30Cue = ~someCue;
			unk30->perform(unk30Cue, &local_140);
			movement();
#ifdef TARGET_PC
			// everything has moved this tick; nothing is drawn from it yet
			port_ext_after_movement();
#endif
			if (!(blacklistedCues & CUE_CALC_ANIM)) {
				if (checkDemoFlag(DEMO_FLAG_SHINE_GET_STOP_THE_WORLD))
					mShinePfLstAnm->perform(~blacklistedCues, &local_140);
				else
					mPerformListCalcAnim->perform(~blacklistedCues, &local_140);
			}

			if (checkFlag(DIRECTOR_FLAG_LAST_SIMULATION_TICK)) {
				local_140.unk0 = 0;
				unk34->perform(CUE_ALL, &local_140);
				break;
			}
		} else {
			local_140.unk0 = 0;
#ifdef TARGET_PC
			// an extension may draw the stage its own way (port_ext.h)
			if (port_ext_draw_stage(this, &local_140)) {
				GXInvalidateTexAll();
			} else {
#endif
			unk40->perform(CUE_ALL, &local_140);
			unk38->perform(CUE_ALL, &local_140);
			unk3C->perform(CUE_ALL, &local_140);
			mPerformListGX->perform(CUE_ALL, &local_140);
			if ((gpSilhouetteManager->unk48 > 0.0f ? true : false)
			    || gpCamera->unk2C8 != -1) {
				mPerformListSilhouette->perform(CUE_ALL, &local_140);
			}
	#ifdef TARGET_PC
		{
			// BetterSunshineEngine's debug mode rewrites the cue this list
			// gets (`li r4, imm` at retail 0x80299CF0) to hide the 2D UI.
			unsigned int sms_mod_w_;
			u32 sms_mod_cue_ = CUE_ALL;
			if (sms_mod_word(0x80299CF0, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x3880)
				sms_mod_cue_ = (u32)(s32)(s16)sms_mod_w_;
			mPerformListGXPost->perform(sms_mod_cue_, &local_140);
		}
#else
		mPerformListGXPost->perform(CUE_ALL, &local_140);
#endif
			GXInvalidateTexAll();
#ifdef TARGET_PC
			}
#endif
		}
		desiredAppState = ({ typedef __typeof__(changeState()) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80299D0C); sms_mod_t_ ? ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TMarDirector::*)()>(&TMarDirector::changeState))))sms_mod_t_)(this) : changeState(); });
		offFlag(DIRECTOR_FLAG_LAST_SIMULATION_TICK
		        | DIRECTOR_FLAG_FIRST_SIMULATION_TICK);
	}

	gpMSound->mSeGateMask = prevSeGateMask;
	return desiredAppState;
}

// TODO: 99.6%, instruction-exact; retail's frame is 8 bytes larger (one more
// stack temporary, the same open class as TApplication::TApplication's
// +0x10). Spelling the copy as `gpApplication.mNextArea = local_3C` or a
// direct three-argument `set` is worse (84%) and breaks the expanded copies
// in changeState/updateGameMode.
#ifdef TARGET_PC
// sms_mod_standalone_ is false where retail expands this function into its
// caller: the code mods patch those copies at their own addresses.
static void decideNextStage(bool sms_mod_standalone_ = true)
#else
static void decideNextStage()
#endif
{
	TGameSequence local_3C;

	int stage = SMS_getShineStage(gpApplication.mCurrArea.getStage());
	switch (stage) {
	case 0:
		local_3C.set(1, 0xff, JDrama::TFlagT<u16>());
		break;
	case 1:
	case 2:
	default:
		local_3C.set(1, 0xff, JDrama::TFlagT<u16>());
		break;
	}
#ifdef TARGET_PC
	// Eclipse (assignOnDeathDestination, retail 0x80299808): after the stage
	// and scenario stores, the TFlagT::set call storing the flag becomes a
	// call of the mod's function, given (&mNextArea's flag, flag value;
	// r5/r6 hold nothing it may rely on).
	if (sms_mod_standalone_) {
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x80299808)) {
			TGameSequence& next = gpApplication.mNextArea;
			next.unk0           = local_3C.unk0;
			next.unk1           = local_3C.unk1;
			((void (*)(TGameSequence*, u8, u8, u16))sms_mod_t_)(
			    (TGameSequence*)&next.unk2, (u8)local_3C.unk2.mValue, 0, 0);
			return;
		}
	}
#endif
	SMSGetApplication()->setNextArea(local_3C);
}

#ifdef TARGET_PC
// decideNextStage's next area, for the copies of it retail expands into
// TMarDirector::changeState and updateGameMode, which code mods patch.
static TGameSequence decideNextStageArea()
{
	TGameSequence local_3C;

	int stage = SMS_getShineStage(gpApplication.mCurrArea.getStage());
	switch (stage) {
	case 0:
		local_3C.set(1, 0xff, JDrama::TFlagT<u16>());
		break;
	case 1:
	case 2:
	default:
		local_3C.set(1, 0xff, JDrama::TFlagT<u16>());
		break;
	}
	return local_3C;
}

// changeState's copy (pause menu exit). Eclipse (assignExitAreaDestination,
// retail 0x80299230) takes its TGameSequence::set call on mNextArea; the mod
// declares the flag a u16 (retail passes the copy's address), given here as
// the flag's value.
static void decideNextStageOfExit()
{
	void* sms_mod_t_ = SMS_MOD_SITE(0x80299230);
	if (!sms_mod_t_) {
		decideNextStage(false);
		return;
	}
	TGameSequence next = decideNextStageArea();
	((void (*)(TGameSequence*, u8, u8, u16))sms_mod_t_)(&gpApplication.mNextArea, next.unk0,
	                                                    next.unk1, next.unk2.mValue);
}

// updateGameMode's copy (shine get). Eclipse (assignShineExitDestination,
// retail 0x80297C80) replaces the `addi r3, r3, 0x12` forming &mNextArea, so
// it gets (&gpApplication, stage, scenario, flag), and writes a nop at
// 0x80297C84 over the TGameSequence::set call that BetterSunshineEngine
// redirects to thinkSetNextSequence there; Eclipse loads after
// BetterSunshineEngine, so its nop is the word left at 0x80297C84.
static void decideNextStageOfShineGet()
{
	void* sms_mod_t_  = SMS_MOD_SITE(0x80297C80);
	void* sms_mod_t2_ = SMS_MOD_SITE(0x80297C84);
	unsigned int sms_mod_w_;
	bool sms_mod_nop_ = sms_mod_word(0x80297C84, &sms_mod_w_) && sms_mod_w_ == 0x60000000;
	if (!sms_mod_t_ && !sms_mod_t2_ && !sms_mod_nop_) {
		decideNextStage(false);
		return;
	}
	TGameSequence next = decideNextStageArea();
	if (sms_mod_t_)
		((void (*)(TApplication*, u8, u8, JDrama::TFlagT<u16>))sms_mod_t_)(
		    &gpApplication, next.unk0, next.unk1, next.unk2);
	if (sms_mod_nop_)
		return;
	if (sms_mod_t2_)
		((void (*)(TGameSequence*, u8, u8, JDrama::TFlagT<u16>))sms_mod_t2_)(
		    &gpApplication.mNextArea, next.unk0, next.unk1, next.unk2);
	else
		gpApplication.mNextArea.set(next.unk0, next.unk1, next.unk2);
}
#endif

// UNUSED, 0x10c.
// TODO: dead in the shipped game and 67 instructions in the map, with no call
// site and no literal of its own to read; the body is unrecovered.
static void decideNextStageOfMiss() { }

// UNUSED, 0x64: the shine flags of the seven shadow-Mario episodes, one per
// stage. Its `stages` array is the map's `stages$3013` .sdata object, which
// places it here in source order.
static bool checkDefeatShadowMarioAll()
{
	static u8 stages[] = { 0x6, 0x10, 0x1A, 0x24, 0x2E, 0x38, 0x42 };

	int i = 0;
	do {
#ifdef TARGET_PC
		// Eclipse (checkIsFloodedPlazaCriteria, retail 0x80299644) takes the
		// getShineFlag call (retail expands this function into
		// decideNextScenario); its `b 0x80299670` at 0x8029964C, over the
		// loop's `bne`, makes the first result the answer.
		bool sms_mod_r_;
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x80299644))
			sms_mod_r_ = (u8)((u32(*)())sms_mod_t_)() != 0;
		else
			sms_mod_r_ = TFlagManager::smInstance->getShineFlag(stages[i]);
		if (SMS_MOD_SITE(0x8029964C))
			return sms_mod_r_;
		if (!sms_mod_r_)
			return false;
#else
		if (!TFlagManager::smInstance->getShineFlag(stages[i]))
			return false;
#endif
		++i;
	} while (i < 7);

	return true;
}

// TODO: instruction-exact; frame 0x18 vs retail 0x30 (5-7 dead words with no
// stack access, none of them in ours). The result variable gives retail's
// `li r3, 0` hoisted above the first branch and the separate final zero.
// Inert: TFlagManager::getInstance()/SMSGetFlagManager() receivers at every
// site (call receivers keep their register), a compared shadow-Mario result.
#ifdef TARGET_PC
// Eclipse: the word at retail 0x8029961C (`addi r4, r4, 0x3ae`) tests another
// flag, and getScenarioForLateDolpic (0x8029962C, over `li r3, 2`) supplies
// the scenario.
static u32 sms_mod_late_dolpic_flag()
{
	unsigned int sms_mod_w_;
	if (sms_mod_word(0x8029961C, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x3884)
		return 0x10000 + (s16)sms_mod_w_;
	return 0x103AE;
}
static int sms_mod_late_dolpic_scenario()
{
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x8029962C))
		return ((u32(*)())sms_mod_t_)();
	return 2;
}
#endif

static int decideNextScenario(u8 param_1)
{
	int scenario = 0;
	switch (param_1) {
	case 1:
#ifdef TARGET_PC
		if (TFlagManager::smInstance->getBool(sms_mod_late_dolpic_flag()))
			scenario = sms_mod_late_dolpic_scenario();
#else
		if (TFlagManager::smInstance->getBool(0x103AE))
			scenario = 2;
#endif
		else if (checkDefeatShadowMarioAll())
			scenario = 9;
		else if (TFlagManager::smInstance->getBool(0x10389))
			scenario = 8;
		else if (TFlagManager::smInstance->getBool(0x10386)
		    && TFlagManager::smInstance->getBool(0x10387)) {
			if (TFlagManager::smInstance->getFlag(0x40000) >= 10)
				scenario = 7;
			else
				scenario = 6;
		} else if (TFlagManager::smInstance->getBool(0x10385))
			scenario = 5;
		else if (TFlagManager::smInstance->getBool(0x10384))
			scenario = 1;
		else
			scenario = 0;
		break;
	}
	return scenario;
}

// fabricated: retail forms &gpApplication.mNextArea as a pointer before the
// inlined TGameSequence::set (`stbu`/`addi r4, r3, 0x12`), which a
// reference-returning level reproduces.
static inline TGameSequence& getNextArea() { return gpApplication.mNextArea; }

// fabricated: a case helper retail expands in changeState. Its level puts
// decideNextStage at depth 2, over the budget there, so retail calls it from
// here while its other two sites expand it.
static inline void decideNextStageOfClear()
{
	const TGameSequence& curArea = gpApplication.mCurrArea;
	if (SMS_isExMap() || curArea.getStage() == 0 || curArea.getStage() == 60) {
#ifdef TARGET_PC
		// Eclipse (assignOnDeathExDestination, retail 0x8029943C, with nops
		// at 0x80299440, 0x80299444, 0x80299448, 0x8029944C, 0x80299450 over
		// the rest of the inlined set): the mod reads &curArea from r28 and
		// sets the next area itself.
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x8029943C)) {
			SMS_MOD_GPR(28, &curArea);
			((void (*)())sms_mod_t_)();
		} else
#endif
		getNextArea().set(curArea.getStage(), 0, 0);
	} else {
		decideNextStage();
	}
}

// TODO: every instruction and register right, frame 0x148 against 0x168
// (research c-r29: `str` declared at the top fixed the r27/r29 swap in the
// STATE_UNK1 wipe test; getFader() and getGamePad() at every pad read moved
// the frame from 0x100). Body from upstream (its accessor levels put `this`
// in r31, 98.8 -> 99.9), with our decideNextStageOfClear in STATE_UNK7:
// retail inlines the SMS_isExMap test there.
int TMarDirector::changeState()
{
	TConsoleStr* str;
	int desiredAppState = TApplication::APP_STATE_DEFAULT;
	u8 nextState        = mState;
	switch (mState) {
	case STATE_UNK0:
		switch (SMSGetApplication()->mCurrArea.getStage()) {
		case 0xf:
			nextState = STATE_UNK4;
			onTransitionFlag(TRANSITION_FLAG_STAGE_BGM_STARTED);
			break;

		case 0x2:
		case 0x3:
		case 0x4:
		case 0x5:
		case 0x6:
		case 0x8:
		case 0x9:
		case 0x34:
			nextState = STATE_UNK1;
			onTransitionFlag(TRANSITION_FLAG_GO_BANNER_PENDING
			                 | TRANSITION_FLAG_SCENARIO_NAME_BANNER_PENDING);
			break;

		case 1:
			if (checkDemoFlag(DEMO_FLAG_CAMERA_DEMO_ON_START)) {
				nextState = STATE_UNK1;
				onTransitionFlag(
				    TRANSITION_FLAG_GO_BANNER_PENDING
				    | TRANSITION_FLAG_SCENARIO_NAME_BANNER_PENDING);
			} else {
				nextState = STATE_UNK2;
			}
			break;

		default:
			if (({ typedef __typeof__(JKRGetResource("/scene/map/camera/startcamera.bck")) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80298F64); sms_mod_t_ ? ((__typeof__(static_cast<sms_mod_r_ (*)(const char*)>(&JKRFileLoader::getGlbResource)))sms_mod_t_)("/scene/map/camera/startcamera.bck") : JKRGetResource("/scene/map/camera/startcamera.bck"); })) {
				nextState = STATE_UNK1;
				onTransitionFlag(TRANSITION_FLAG_GO_BANNER_PENDING
				                 | TRANSITION_FLAG_OPENING_WIPE_PENDING);
			} else {
				nextState = STATE_UNK4;
			}
			break;
		}
		break;

	case STATE_UNK1:
		if (checkDemoFlag(DEMO_FLAG_CAMERA_DEMO_WIPE_STARTED)) {
			if (getConsole()->unk94->unk2B8 == 4) {
				nextState = STATE_UNK3;
				offDemoFlag(DEMO_FLAG_CAMERA_DEMO_WIPE_STARTED);
			}
		} else {
			TGameSequence& curArea = SMSGetApplication()->mCurrArea;
			str                    = getConsole()->unk94;
			f32 iVar2              = gpCamera->getRestDemoFrames() / 120.0f;
			if (iVar2 <= str->getWipeCloseTime()
			    || ((curArea.getStage() != 1 || curArea.getScenario() != 1)
			        && (curArea.getStage() != 1 || curArea.getScenario() != 9)
			        && getGamePad()->checkFrameMeaning(
			            TMarioGamePad::MEANING_0x1
			            | TMarioGamePad::MEANING_0x20
			            | TMarioGamePad::MEANING_0x40))) {
				onDemoFlag(DEMO_FLAG_CAMERA_DEMO_WIPE_STARTED);
				getConsole()->unk94->startCloseWipe(
				    checkTransitionFlag(TRANSITION_FLAG_OPENING_WIPE_PENDING)
				    != FALSE);
				offTransitionFlag(TRANSITION_FLAG_OPENING_WIPE_PENDING);
			}
		}
		break;

	case STATE_UNK3:
		if (SMSGetApplication()->mCurrArea.getStage() == 1) {
			if (getConsole()->unk94->unk2B8 == 6)
				nextState = STATE_UNK2;
		} else if (getConsole()->unk94->unk2B8 == 6
		           && !gpMarioOriginal->checkStatusType(
		               MARIO_STATUS_FLAG_UNK1000)) {
			nextState = STATE_UNK4;
		}
		break;

	case STATE_UNK2:
		if (!unkE0->unk26
		    && !gpMarioOriginal->checkStatusType(MARIO_STATUS_FLAG_UNK1000))
			nextState = STATE_UNK4;
		break;

	case STATE_UNK4:
		nextState = updateGameMode();
		break;

	case STATE_PAUSE_MENU:
		switch (unkAC->getNextState()) {
		case 0:
			nextState = STATE_UNK4;
			break;
		case 1:
			unkE4     = 4;
			nextState = STATE_UNK12;
			unkB4     = TApplication::APP_STATE_DONE;
			break;
		case 5:
#ifdef TARGET_PC
			decideNextStageOfExit();
#else
			decideNextStage();
#endif
			unk4C &= ~DIRECTOR_FLAG_MOVIE_PENDING;
#ifdef TARGET_PC
			SMS_MOD_MOVE_STAGE(0x80299244);
#else
			moveStage();
#endif
			unkE4     = 2;
			nextState = STATE_UNK9;
			break;
		}
		break;

	case STATE_GUIDE:
		if (unk78->unkC4 && SMSGetApplication()->getFader()->isFullyFadedIn())
			nextState = STATE_UNK4;
		break;

	case STATE_CARD_SAVE: {
		switch (unkAC->mCardSave->getNextState()) {
		case 0:
			if (unk261 == 7) {
				TFlagManager::getInstance()->restore();
				TFlagManager::getInstance()->setBool(true, 0x30001);
				if (!TFlagManager::getInstance()->getFlag(0x40000)) {
					SMSGetApplication()->mNextArea.set(0, 0, 0);
				} else {
					SMSGetApplication()->mNextArea.set(1, 0xff, 0);
				}
#ifdef TARGET_PC
				// Eclipse (assignGameOverDestination, retail 0x8029932C, with
				// nops at 0x80299334, 0x80299338 over the flag store): the mod
				// reads this from r31, clears the flag and redirects the next
				// area itself.
				if (void* sms_mod_t_ = SMS_MOD_SITE(0x8029932C)) {
					SMS_MOD_GPR(31, this);
					((void (*)())sms_mod_t_)();
				} else
#endif
				unk4C &= ~DIRECTOR_FLAG_MOVIE_PENDING;
#ifdef TARGET_PC
				SMS_MOD_MOVE_STAGE(0x8029933C);
#else
				moveStage();
#endif
				SMSGetApplication()->getFader()->setFadeStatus(
				    TSMSFader::FADE_STATUS_FULLY_FADED_OUT);
				desiredAppState = TApplication::APP_STATE_GAMEPLAY;
			} else {
				nextState = STATE_UNK4;
			}
			break;
		case 1:
			if (unk261 == 7) {
				SMSGetApplication()->getFader()->setFadeStatus(
				    TSMSFader::FADE_STATUS_FULLY_FADED_OUT);
				desiredAppState = TApplication::APP_STATE_DONE;
			} else {
				unkE4     = 4;
				nextState = STATE_UNK12;
				unkB4     = TApplication::APP_STATE_DONE;
			}
			break;
		}
		break;
	}

	case STATE_UNK7:
		if (SMSGetApplication()->getFader()->isFullyFadedOut()
		    && (MSBgm::getHandle(2) == 0 || unk5C - unk60 >= 1200)) {
#ifdef TARGET_PC
			// an extension may carry on past the last life (port_ext.h)
			if (TFlagManager::getInstance()->getFlag(0x20001) >= 0 || port_ext_take_game_over()) {
#else
			if (TFlagManager::getInstance()->getFlag(0x20001) >= 0) {
#endif
				TFlagManager::getInstance()->setBool(true, 0x30002);
				decideNextStageOfClear();
#ifdef TARGET_PC
				// where Mario goes after losing a life (port_ext.h)
				port_ext_miss_next_area();
#endif
				unk4C &= ~DIRECTOR_FLAG_MOVIE_PENDING;
#ifdef TARGET_PC
				SMS_MOD_MOVE_STAGE(0x8029946C);
#else
				moveStage();
#endif
				unkE4 = 0xf;
				SMSGetApplication()->getFader()->setColor(
				    JUtility::TColor(0, 0, 0, 0xff));
				nextState = STATE_UNK12;
			} else {
				SMSGetApplication()->getFader()->startWipe(0xE, 0.3f, 0.0f);
				SMSGetApplication()->getFader()->setColor(
				    JUtility::TColor(0, 0, 0, 0xff));
				unk261    = 7;
				nextState = STATE_CARD_SAVE;
				getConsole()->startDisappearStar();
				getConsole()->startDisappearCoin();
			}
		}
		break;

	case STATE_UNK9:
	case STATE_UNK12:
		if (SMSGetApplication()->getFader()->isFullyFadedOut()
		    && gpMSound->checkWaveOnAram(MS_WAVE_DEFAULT))
			desiredAppState = unkB4;
		break;
	}

	if (getGamePad()->isSomethingPushed()
	    && gpCardManager->getLastStatus() != CARD_RESULT_BUSY
	    && (unk4C & DIRECTOR_FLAG_LAST_SIMULATION_TICK)
	    && !checkTransitionFlag(TRANSITION_FLAG_RESET_HANDLED)) {
		nextState = STATE_UNK12;
		onTransitionFlag(TRANSITION_FLAG_RESET_HANDLED);
		unkE4 = 4;
		unkB4 = TApplication::APP_STATE_DONE;
	}

#ifdef TARGET_PC
	// BetterSunshineEngine (checkBootOut, retail 0x802995A8, and the word at
	// 0x802995AC, `cmpwi r3, 0`): the mod reads nextState from r28 and
	// decides whether the state changes.
	bool sms_mod_change_;
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x802995A8)) {
		// (with the player who took the Shine as "the player": the mod puts
		// gpMarioAddress back in play when the Shine Get is over)
		port_coop_shine_get_player(this, 0);
		SMS_MOD_GPR(28, nextState);
		sms_mod_change_ = ((bool (*)())sms_mod_t_)();
		port_coop_shine_get_player(this, 1);
	} else {
		sms_mod_change_ = nextState != mState;
	}
	if (sms_mod_change_) {
#else
	if (nextState != mState) {
#endif
		currentStateFinalize(nextState);
#ifdef TARGET_PC
		// Eclipse (extendedNextStateInitialize, retail 0x802995C8): its own
		// start-of-stage camera and music for its extra areas.
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x802995C8))
			((void (*)(TMarDirector*, u8))sms_mod_t_)(this, nextState);
		else
#endif
		nextStateInitialize(nextState);
		mState = nextState;
	}

	return desiredAppState;
}

void TMarDirector::currentStateFinalize(u8 next_state)
{
	// TODO: frame 0xd0 vs retail 0x120 (instruction-exact otherwise; 0x90
	// before getFader(), getGamePad()->offFlag() and getStage(), c-r29).
	// MSMainProc dual-u8 args need scenario-then-stage named locals for RTL.
	switch (mState) {
	case STATE_UNK0:
		JDrama::TNameRefGen::search<JDrama::TViewObj>("Group 2D")
		    ->unkC.off(CUE_MOVE | CUE_CALC_ANIM | CUE_DRAW);
		JDrama::TNameRefGen::search<JDrama::TViewObj>("Guide")->unkC.on(
		    CUE_MOVE | CUE_CALC_ANIM | CUE_DRAW);

		gpApplication.getFader()->startWipe(unkE4, 0.4f, 0.0f);
		SMSRumbleMgr->reset();
		break;

	case STATE_UNK1:
		getGamePad()->offFlag(0x1);
		gpCamera->endDemoCamera();
		mConsole->unk94->startOpenWipe();
		{
		u8 scenario = gpApplication.mCurrArea.getScenario();
		u8 stage    = gpApplication.mCurrArea.getStage();
		MSMainProc::endStageEntranceDemo(stage, scenario);
		}
		break;

	case STATE_UNK4:
		if (unk124 == 0)
			OSStopStopwatch(&unkE8);
		getGamePad()->offFlag(0x2);
		break;

	case STATE_UNK5:
		getGamePad()->offFlag(0x1);
		SMSRumbleMgr->finishPause();
		if (gpApplication.mCurrArea.getStage() == 1)
			THPPlayerPlay();
		break;

	case STATE_UNK10:
		getGamePad()->offFlag(0x1);
		SMSRumbleMgr->finishPause();

		JDrama::TNameRefGen::search<JDrama::TViewObj>("Group 2D")
		    ->unkC.off(CUE_MOVE | CUE_CALC_ANIM | CUE_DRAW);
		JDrama::TNameRefGen::search<JDrama::TViewObj>("Guide")->unkC.on(
		    CUE_MOVE | CUE_CALC_ANIM | CUE_DRAW);

		SMSSwitch2DArchive("guide", gArBkConsole);
		if (gpApplication.mCurrArea.getStage() == 1)
			THPPlayerPlay();
		break;

	case STATE_UNK11:
		getGamePad()->offFlag(0x1);
		SMSRumbleMgr->finishPause();
		if (gpApplication.mCurrArea.getStage() == 1)
			THPPlayerPlay();
		switch (unk261) {
		case 3:
			mConsole->startAppearBalloon(0x4B, true);
			break;

		case 4:
			mConsole->startAppearBalloon(0x4C, true);
			break;
		}
		break;
	}
}

// TODO: every instruction and register matches; frame 0x78 vs retail 0xb0.
// Naming the previous area's stage as a u8 for SMS_getShineStage adds 8
// (c-hs6, one lone named value, not taken).
void TMarDirector::setMario()
{
	bool cVar4 = false;
	f32 fVar1;
	const JGeometry::TVec3<f32>* pos;
	int iVar9;
	TWaterGun* waterGun;
	if (TFlagManager::getInstance()->getBool(0x30006)) {
		TFlagManager::getInstance()->setBool(false, 0x30006);
		cVar4 = true;
	}

	u8 uVar10 = unkD0;

	TMarioPositionObj* marioSetPosition
	    = JDrama::TNameRefGen::search<TMarioPositionObj>("マリオセット位置");
	if (!marioSetPosition || marioSetPosition->unkD0 == 0)
		uVar10 = 0;

#ifdef TARGET_PC
	// extensions may put him elsewhere (port_ext.h): the start's place and
	// turn, or where the scene file has him when there is none
	JGeometry::TVec3<f32> sms_ext_pos = gpMarioOriginal->mPosition;
	f32 sms_ext_yaw = (f32)gpMarioOriginal->mFaceAngle.y * (360.0f / 65536.0f);
	int sms_ext_has = uVar10 != 0;
	if (uVar10) {
		sms_ext_pos = marioSetPosition->getUnk10(uVar10 - 1);
		sms_ext_yaw = unkD1 == 0 ? 0.0f : marioSetPosition->getUnk70(uVar10 - 1).y;
	}
	const JGeometry::TVec3<f32> sms_ext_was = sms_ext_pos;
	const f32 sms_ext_yaw_was               = sms_ext_yaw;
	const int sms_ext_has_was               = sms_ext_has;
	// the start's kind (PORT_START_*): Pinna Park's coaster where waitingStart
	// and rollingStart would take it (TMario::isUnUsualStageStart); another a
	// hook names is the start taken (from the coaster: a stage start like any)
	port_ext_no_coaster_start = 0;
	int sms_ext_kind          = unkD1;
	if (unkD1 != 2 && SMSGetMarDirector()->getCurrentMap() == 0x3A
	    && (SMSGetMarDirector()->getCurrentStage() == 0 || SMSGetMarDirector()->getCurrentStage() == 1))
		sms_ext_kind = PORT_START_COASTER;
	const int sms_ext_kind_was = sms_ext_kind;
	port_ext_player_spawn(&sms_ext_pos.x, &sms_ext_yaw, &sms_ext_has, &sms_ext_kind);
	if (sms_ext_kind != sms_ext_kind_was && sms_ext_kind >= 0 && sms_ext_kind <= 2) {
		if (sms_ext_kind_was == PORT_START_COASTER)
			port_ext_no_coaster_start = 1;
		unkD1 = sms_ext_kind;
	}
	const bool sms_ext_moved = sms_ext_has
	                           && (!sms_ext_has_was || sms_ext_pos.x != sms_ext_was.x || sms_ext_pos.y != sms_ext_was.y
	                               || sms_ext_pos.z != sms_ext_was.z || sms_ext_yaw != sms_ext_yaw_was);
#define SMS_EXT_SPAWN()              \
	if (sms_ext_moved) {             \
		pos   = &sms_ext_pos;          \
		fVar1 = sms_ext_yaw;           \
	}
#else
#define SMS_EXT_SPAWN()
#endif

	switch (unkD1) {
	case 1: {
		fVar1 = 0.0f;

		pos = nullptr;

		if (uVar10) {
			fVar1 = marioSetPosition->getUnk70(uVar10 - 1).y;
			pos   = &marioSetPosition->getUnk10(uVar10 - 1);
		}
		SMS_EXT_SPAWN()
		gpMarioOriginal->rollingStart(pos, fVar1);
	} break;

	case 2: {
		iVar9 = 0;
		switch (SMS_getShineStage(gpApplication.mPrevArea.getStage())) {
		case 5:
		case 6:
		case 7:
			iVar9 = 1;
			break;
		case 8:
			iVar9 = 2;
			break;
		}
		fVar1 = 0.0f;

		pos = nullptr;

		if (uVar10) {
			fVar1 = marioSetPosition->getUnk70(uVar10 - 1).y;
			pos   = &marioSetPosition->getUnk10(uVar10 - 1);
		}
		SMS_EXT_SPAWN()
		gpMarioOriginal->returnStart(pos, fVar1, cVar4, iVar9);
	} break;

	case 4:
		gpMarioOriginal->toroccoStart();
		break;

	case 0:
	default:
		pos = nullptr;
		if (uVar10)
			pos = &marioSetPosition->getUnk10(uVar10 - 1);
		fVar1 = 0.0f;
		SMS_EXT_SPAWN()
		gpMarioOriginal->waitingStart(pos, fVar1);
		break;
	}
#undef SMS_EXT_SPAWN

	const TGameSequence& currArea = gpApplication.mCurrArea;

	// Every stage that is not one of the listed exceptions restores the
	// nozzle the save file remembers; the exception list is read off the
	// ROM's comparison tree (groups 1-6, 8-9, 0x10, 0x2C, 0x34, 0x39).
	if (gpMarioOriginal->checkFlag(MARIO_FLAG_HAS_FLUDD)) {
		switch (currArea.getStage()) {
		case 1:
		case 2:
		case 3:
		case 4:
		case 5:
		case 6:
		case 8:
		case 9:
		case 0x10:
		case 0x2C:
		case 0x34:
		case 0x39:
			break;

		case 0x3C:
#ifdef TARGET_PC
		{
			// extensions may give FLUDD another nozzle, or none (port_ext.h)
			int to = TWaterGun::Rocket;
			if (port_ext_player_nozzle(gpMarioOriginal, 0, &to, 1, PORT_NOZZLE_STAGE_START))
				break;
			port_ext_nozzle_asked++;
			gpMarioOriginal->getFludd()->changeNozzle((TWaterGun::TNozzleType)to, true);
			port_ext_nozzle_asked--;
		}
#else
			gpMarioOriginal->getFludd()->changeNozzle(TWaterGun::Rocket, true);
#endif
			break;

		default: {
#ifdef TARGET_PC
			// extensions may give FLUDD another nozzle, or none (port_ext.h)
			int to = TFlagManager::getInstance()->getFlag(0x40004);
			if (port_ext_player_nozzle(gpMarioOriginal, 0, &to, 1, PORT_NOZZLE_STAGE_START))
				break;
			port_ext_nozzle_asked++;
			waterGun = gpMarioOriginal->getFludd();
			waterGun->changeNozzle((TWaterGun::TNozzleType)to, true);
			gpMarioOriginal->getFludd()->changeNozzle(TWaterGun::Spray, true);
			port_ext_nozzle_asked--;
#else
			waterGun = gpMarioOriginal->getFludd();
			waterGun->changeNozzle(
			    (TWaterGun::TNozzleType)TFlagManager::getInstance()->getFlag(
			        0x40004),
			    true);
			gpMarioOriginal->getFludd()->changeNozzle(TWaterGun::Spray, true);
#endif
		} break;
		}
	}

	u8 uVar6 = ({ typedef __typeof__(SMS_getShineIDofExStage(currArea.getStage())) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80298B64); sms_mod_t_ ? ((__typeof__(static_cast<sms_mod_r_ (*)(unsigned char)>(&SMS_getShineIDofExStage)))sms_mod_t_)(currArea.getStage()) : SMS_getShineIDofExStage(currArea.getStage()); });
	if (uVar6 != 0xff && TFlagManager::getInstance()->getShineFlag(uVar6) == 0)
		gpMarioOriginal->offFlag(MARIO_FLAG_HAS_FLUDD);
}

#ifdef TARGET_PC
extern "C" int port_cheat_infinite_lives;
#endif

// TODO: every instruction matches except the saved-register rotation (retail
// r31 this, r30 pool, r29 currSeq, r28 camera name, r27 gpApplication) and the
// frame (retail 0x160, ours 0x130 with the header accessors getGamePad(),
// getStage(), getConsole() and getPortNum() at every site, research c-r29).
// Top-declared name, const/ref-to-app spellings were inert.
void TMarDirector::nextStateInitialize(u8 next_state)
{
	TGameSequence& currSeq = gpApplication.mCurrArea;

	switch (next_state) {
	case 1: {
		const char* pcVar8 = "startcamera";
		getGamePad()->onFlag(0x1);
		unk68 = 0;
		if (currSeq.getStage() == 1 && checkUnk4EFlag(2)) {
			if (currSeq.unk1 == 8) {
				switch (TFlagManager::smInstance->getFlag(0x60003)) {
				case 0:
					if (TFlagManager::smInstance->getFlag(0x40000) >= 0x14)
						pcVar8 = "mareopen_startcamera";
					break;
				case 1:
					pcVar8 = "yoshi_startcamera";
					break;
				case 2:
					pcVar8 = "turbo_startcamera";
					break;
				case 3:
					pcVar8 = "rocket_startcamera";
					break;
				}
			} else {
				if (TFlagManager::smInstance->getBool(0x50001)) {
					pcVar8 = "sinkricco";
				} else {
					if (TFlagManager::smInstance->getBool(0x50002))
						pcVar8 = "sinkmamma";
				}
			}
		}
		SMSGetCamera()->startDemoCamera(pcVar8, nullptr, -1, 0.0f, true);
		if (unk50 & 4) {
			getConsole()->unk94->startAppearScenario();
			unk50 &= ~0x4;
		}
		{
			u8 scenario = currSeq.unk1;
			u8 stage    = currSeq.getStage();
			MSMainProc::startStageEntranceDemo(stage, scenario);
		}
		break;
	}

	case 3:
		unk68 = 0;
		if (!(unk50 & 1)) {
			u8 scenario = currSeq.unk1;
			u8 stage    = currSeq.getStage();
			({ typedef __typeof__(MSMainProc::startStageBGM(stage, scenario)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x802983F0); if (sms_mod_t_) ((__typeof__(static_cast<sms_mod_r_ (*)(unsigned char, unsigned char)>(&MSMainProc::startStageBGM)))sms_mod_t_)(stage, scenario); else MSMainProc::startStageBGM(stage, scenario); });
			setMario();
			unk50 |= 1;
		}
		break;

	case 2:
		if (!(unk50 & 1)) {
			u8 scenario = currSeq.unk1;
			u8 stage    = currSeq.getStage();
			({ typedef __typeof__(MSMainProc::startStageBGM(stage, scenario)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80298420); if (sms_mod_t_) ((__typeof__(static_cast<sms_mod_r_ (*)(unsigned char, unsigned char)>(&MSMainProc::startStageBGM)))sms_mod_t_)(stage, scenario); else MSMainProc::startStageBGM(stage, scenario); });
			setMario();
			unk50 |= 1;
		}
		if (mMap != 0xf)
			getConsole()->unkC.off(CUE_MOVE | CUE_CALC_ANIM | CUE_DRAW);
		if (currSeq.getStage() == 1)
			THPPlayerPlay();
		break;

	case 4:
		if (mState <= STATE_UNK3 && mMap != 0xf)
			getConsole()->unkC.off(CUE_MOVE | CUE_CALC_ANIM | CUE_DRAW);
		if (unk50 & 2) {
			getConsole()->unk94->startAppearGo();
			unk50 &= ~0x2;
		}
		if (!(unk50 & 1)) {
			u8 scenario = currSeq.unk1;
			u8 stage    = currSeq.getStage();
			({ typedef __typeof__(MSMainProc::startStageBGM(stage, scenario)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x802984D0); if (sms_mod_t_) ((__typeof__(static_cast<sms_mod_r_ (*)(unsigned char, unsigned char)>(&MSMainProc::startStageBGM)))sms_mod_t_)(stage, scenario); else MSMainProc::startStageBGM(stage, scenario); });
			setMario();
			unk50 |= 1;
		}
		if (!unk124)
			OSStartStopwatch(&unkE8);
		getGamePad()->onFlag(0x2);
		break;

	case 12:
		if (currSeq.getStage() == 1)
			THPPlayerStop();
	// !!!fallthrough!!!
	case 9: {
		gpApplication.getFader()->startWipe(unkE4, 0.4f, 0.0f);
		if (unkE4 == 8)
			SMSGetMSound()->startSoundSystemSE(MSD_SE_MA_INTO_DOKAN, 0, nullptr,
			                                   0);
		MSound* sound = gpMSound;
#ifdef TARGET_PC
		sound->fadeOutAllSound(port_cvt_fp2unsigned(
		    MarDirectorPortSoundFrames(SMSGetVSyncTimesPerSec() * 0.4f)));
#else
		sound->fadeOutAllSound(SMSGetVSyncTimesPerSec() * 0.4f);
#endif
		SMSRumbleMgr->reset();
		for (int i = 0; i < 4; ++i)
			JUTGamePad::CRumble::stopMotor(getGamePad(i)->getPortNum());
		break;
	}

	case 5:
		if (currSeq.getStage() == 1)
			THPPlayerPause();
		SMSRumbleMgr->startPause();
		unkAC->setDrawStart();
		for (int i = 0; i < 4; ++i)
			JUTGamePad::CRumble::stopMotor(getGamePad(i)->getPortNum());
		getGamePad()->onFlag(0x1);
		break;

	case 10:
		if (currSeq.getStage() == 1)
			THPPlayerPause();
		SMSRumbleMgr->startPause();
		for (int i = 0; i < 4; ++i)
			JUTGamePad::CRumble::stopMotor(getGamePad(i)->getPortNum());
		getGamePad()->onFlag(0x1);
		JDrama::TNameRefGen::search<JDrama::TViewObj>("Group 2D")
		    ->unkC.on(CUE_MOVE | CUE_CALC_ANIM | CUE_DRAW);
		JDrama::TNameRefGen::search<JDrama::TViewObj>("Guide")->unkC.off(
		    CUE_MOVE | CUE_CALC_ANIM | CUE_DRAW);
		SMSGetMSound()->startSoundSystemSE(MSD_SE_SY_WIPE_IN, 0, nullptr, 0);
		gpApplication.getFader()->startWipe(6, 1.0f, 0.0f);
		unk78->setup(nullptr);
		unk78->startMoveCursor();
		break;

	case 11:
		if (currSeq.getStage() == 1)
			THPPlayerPause();
		SMSRumbleMgr->startPause();
		unkAC->mCardSave->init(unk261);
		for (int i = 0; i < 4; ++i)
			JUTGamePad::CRumble::stopMotor(getGamePad(i)->getPortNum());
		switch (unk261) {
		case 3:
		case 4:
			SMSGetMSound()->startSoundSystemSE(MSD_SE_SY_COLLECT_DELIGHT, 0,
			                                   nullptr, 0);
			break;
		}
		getGamePad()->onFlag(0x1);
		break;

	case 7:
		gpMarDirector->getConsole()->unk94->startAppearMiss();
#ifdef TARGET_PC
		if (!port_cheat_infinite_lives)
#endif
		{
			TFlagManager::smInstance->decFlag(0x20001, 1);
		}
		unk60 = unk5C;
		gpApplication.getFader()->setColor(JUtility::TColor(0, 0, 0, 0xff));
		if (TFlagManager::smInstance->getFlag(0x20001) >= 0) {
			({ typedef __typeof__(MSBgm::startBGM(MSD_BGM_MISS)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80298868); if (sms_mod_t_) ((__typeof__(static_cast<sms_mod_r_ (*)(u32)>(&MSBgm::startBGM)))sms_mod_t_)(MSD_BGM_MISS); else MSBgm::startBGM(MSD_BGM_MISS); });
			if (checkUnk4EFlag(8))
				gpApplication.getFader()->startWipe(2, 0.0f, 2.0f);
			else
				gpApplication.getFader()->startWipe(10, 0.0f, 2.2f);
		} else {
			({ typedef __typeof__(MSBgm::startBGM(MSD_BGM_GAMEOVER)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x802988B0); if (sms_mod_t_) ((__typeof__(static_cast<sms_mod_r_ (*)(u32)>(&MSBgm::startBGM)))sms_mod_t_)(MSD_BGM_GAMEOVER); else MSBgm::startBGM(MSD_BGM_GAMEOVER); });
			gpApplication.getFader()->startWipe(0xD, 0.0f, 2.0f);
		}
		break;
	}
}

// TODO: instructions exact; frame 0xf0 vs retail 0x130 (0xa8 before
// getGamePad() at the pad reads and getTalkMode()/getTalkingNPC() at the
// talk reads, research c-r29; 0xe0 before getCurrentMap() and getConsole(),
// c-hs5; the NPC accessor as openTalkWindow's
// argument changes code). Body from upstream
// (its flag accessors fixed the r29/r30 swap, 99.8 -> 99.93), with the ROM's
// GET_SHINE fanfare, the `1` demo flag and the 0x40 clear kept from ours.
u8 TMarDirector::updateGameMode()
{
	u8 r29 = mState;

	switch (unk124) {
	case 0:
		if (!checkFlag(~(DIRECTOR_FLAG_SHINE_TAKEN
		                 | DIRECTOR_FLAG_LAST_SIMULATION_TICK
		                 | DIRECTOR_FLAG_FIRST_SIMULATION_TICK))) {
			if (SMS_CheckMarioFlag(MARIO_FLAG_GAME_OVER)) {
				unk4C |= DIRECTOR_FLAG_GAME_OVER_PENDING;
				break;
			}

#ifdef TARGET_PC
			// BetterSunshineEngine (shouldNotUpdateMarDirector, retail
			// 0x80297A48, over the mMap load; the word at 0x80297A4C compares
			// its result instead, `cmplwi r3, 1`): the mod reads this from r31.
			bool sms_mod_update_;
			if (void* sms_mod_t_ = SMS_MOD_SITE(0x80297A48)) {
				SMS_MOD_GPR(31, this);
				u32 sms_mod_r_ = ((bool (*)())sms_mod_t_)();
				unsigned int sms_mod_w_;
				u32 sms_mod_imm_ = 1;
				if (sms_mod_word(0x80297A4C, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x2803)
					sms_mod_imm_ = sms_mod_w_ & 0xFFFF;
				sms_mod_update_ = sms_mod_r_ != sms_mod_imm_;
			} else {
				sms_mod_update_ = mMap != 15;
			}
			if (sms_mod_update_) {
				// BetterSunshineMoveset (word at retail 0x80297A60: another
				// `rlwinm.` mask for the button) and Eclipse (word at
				// 0x80297A64: the `beq` becomes `b 0x80297A70`, so this
				// branch is never taken).
				unsigned int sms_mod_w_;
				u32 sms_mod_mask_ = 0x10;
				if (sms_mod_word(0x80297A60, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x5400
				    && ((sms_mod_w_ >> 11) & 31) == 0
				    && ((sms_mod_w_ >> 6) & 31) == ((sms_mod_w_ >> 1) & 31))
					sms_mod_mask_ = 0x80000000u >> ((sms_mod_w_ >> 6) & 31);
				bool sms_mod_never_ = sms_mod_word(0x80297A64, &sms_mod_w_) && sms_mod_w_ == 0x4800000C;
				if (!sms_mod_never_ && unk18[0]->testTrigger(sms_mod_mask_)) {
					r29 = STATE_GUIDE;
					break;
				}

				if (unk18[0]->checkFrameMeaning(TMarioGamePad::MEANING_0x1)) {
					// Eclipse (checkForPauseValidFilter, retail 0x80297AA8,
					// over the mStatus load; the word at 0x80297AAC tests its
					// result, `cmpwi r3, 0`): the mod gets gpMarioOriginal
					// (r3) and replaces checkActionThing3's jumping test.
					bool sms_mod_act_;
					if (void* sms_mod_t_ = SMS_MOD_SITE(0x80297AA8)) {
						TMario* mario = gpMarioOriginal;
						sms_mod_act_  = mario->checkFlag(MARIO_FLAG_HELMET_FLW_CAMERA)
						             || !((bool (*)(TMario*))sms_mod_t_)(mario);
					} else {
						sms_mod_act_ = gpMarioOriginal->checkActionThing3();
					}
					if (sms_mod_act_) {
#else
			if (getCurrentMap() != 15) {
				if (getGamePad()->testTrigger(0x10)) {
					r29 = STATE_GUIDE;
					break;
				}

				if (getGamePad()->checkFrameMeaning(TMarioGamePad::MEANING_0x1)) {
					if (gpMarioOriginal->checkActionThing3()) {
#endif
						r29 = STATE_PAUSE_MENU;
						break;
					}

					SMSGetMSound()->startSoundSystemSE(MSD_SE_SY_NOT_COLLECT, 0,
					                                   nullptr, 0);
				}
			}
		} else {
			if (checkFlag(DIRECTOR_FLAG_GAME_OVER_PENDING)) {
				offFlag(DIRECTOR_FLAG_GAME_OVER_PENDING);
				r29 = STATE_UNK7;
#ifdef TARGET_PC
				if (!port_ext_keep_coins_on_miss())
#endif
				TFlagManager::getInstance()->setFlag(0x40002, 0);
				break;
			}

			if (checkFlag(DIRECTOR_FLAG_SHINE_GET_PENDING)) {
				offFlag(DIRECTOR_FLAG_SHINE_GET_PENDING);
				unk126 = 3;

				TGCConsole2* console = gpMarDirector->getConsole();
				console->unk94->startAppearShineGet();
				console->unk47 = 1;
				({ typedef __typeof__(MSBgm::startBGM(MSD_BGM_GET_SHINE)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80297B7C); if (sms_mod_t_) ((__typeof__(static_cast<sms_mod_r_ (*)(u32)>(&MSBgm::startBGM)))sms_mod_t_)(MSD_BGM_GET_SHINE); else MSBgm::startBGM(MSD_BGM_GET_SHINE); });
				TFlagManager::getInstance()->setBool(true, 0x30006);
#ifdef TARGET_PC
				{
					// BetterSunshineEngine (word at retail 0x80297BA0: the
					// event id's mask widens, `clrlwi r4, r0, 16`) and Eclipse
					// (TFlagManager_setShineFlag_override at 0x80297BA4, given
					// (flag manager, id)).
					u32 sms_mod_id_ = unk25C->getEventId();
					unsigned int sms_mod_w_;
					if (sms_mod_word(0x80297BA0, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x5404
					    && ((sms_mod_w_ >> 11) & 31) == 0 && ((sms_mod_w_ >> 1) & 31) == 31)
						sms_mod_id_ &= 0xFFFFFFFFu >> ((sms_mod_w_ >> 6) & 31);
					else
						sms_mod_id_ &= 0xFF;
					if (void* sms_mod_t_ = SMS_MOD_SITE(0x80297BA4))
						((void (*)(TFlagManager*, u32))sms_mod_t_)(TFlagManager::getInstance(), sms_mod_id_);
					else
						TFlagManager::getInstance()->setShineFlag(sms_mod_id_);
				}
#else
				TFlagManager::getInstance()->setShineFlag(unk25C->getEventId());
#endif
				f32 fVar3     = unkDC->mRate;
				f32 fadeInSec = 1.0f;
				({ typedef __typeof__(unkDC->registFadeout(fadeInSec * fVar3, fVar3 * 5.3333333f)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80297BD8); if (sms_mod_t_) (SMS_MOD_GPR(31, this), ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TShineFader::*)(unsigned short, unsigned short)>(&TShineFader::registFadeout))))sms_mod_t_)(unkDC, fadeInSec * fVar3, fVar3 * 5.3333333f)); else unkDC->registFadeout(fadeInSec * fVar3, fVar3 * 5.3333333f); });
#ifdef TARGET_PC
				{
					// BetterSunshineEngine (word at retail 0x80297BE8: another
					// `ori r4, r4, ...` mask).
					unsigned int sms_mod_w_;
					if (sms_mod_word(0x80297BE8, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x6084)
						onUnk4CFlag(sms_mod_w_ & 0xFFFF);
					else
						onFlag(DIRECTOR_FLAG_SHINE_TAKEN
						       | DIRECTOR_FLAG_CARD_SAVE_PENDING
						       | DIRECTOR_FLAG_STAGE_TRANSITION_PENDING);
				}
				unk261 = 6;
				decideNextStageOfShineGet();
#else
				onFlag(DIRECTOR_FLAG_SHINE_TAKEN
				       | DIRECTOR_FLAG_CARD_SAVE_PENDING
				       | DIRECTOR_FLAG_STAGE_TRANSITION_PENDING);
				unk261 = 6;
				decideNextStage();
#endif
				break;
			}

			if (checkFlag(DIRECTOR_FLAG_DEMO_PENDING)) {
				unk126 = 3;
				break;
			}

			if (checkFlag(DIRECTOR_FLAG_CARD_SAVE_PENDING)) {
				offFlag(DIRECTOR_FLAG_CARD_SAVE_PENDING);
#ifdef TARGET_PC
				// an extension may save without asking (port_ext.h): the
				// stage goes on as after the prompt, with the nozzle's
				// jingle the prompt opens with and the help balloon it
				// shows when it closes
				if (port_ext_save_prompt(unk261)) {
					if (unk261 == 3 || unk261 == 4) {
						SMSGetMSound()->startSoundSystemSE(
						    MSD_SE_SY_COLLECT_DELIGHT, 0, nullptr, 0);
						mConsole->startAppearBalloon(unk261 == 3 ? 0x4B : 0x4C,
						                             true);
					}
					break;
				}
#endif
				r29 = STATE_CARD_SAVE;
				break;
			}

			if (checkFlag(DIRECTOR_FLAG_GATE_DEMO_STAGE_TRANSITION_PENDING)) {
				offFlag(DIRECTOR_FLAG_GATE_DEMO_STAGE_TRANSITION_PENDING);
				onFlag(DIRECTOR_FLAG_STAGE_TRANSITION_PENDING);
				unk126                        = 3;
				const TGameSequence& nextArea = SMSGetApplication()->mNextArea;
				if (nextArea.getStage() == 5) {
					fireStartDemoCamera("hodai_dpt_pinna1", nullptr, -1, 0.0f,
					                    false, nullptr, 0, nullptr, 0);
					if (unk254 != nullptr)
						unk254->startDemo();
					break;
				}

				if (nextArea.getStage() == 6) {
					fireStartDemoCamera("camera_sirena_gate_in", nullptr, -1,
					                    0.0f, false, nullptr, 0, nullptr, 0);
					break;
				}

				if (nextArea.getStage() == 8) {
					fireStartDemoCamera("camera_monte_gate_in", nullptr, -1,
					                    0.0f, false, nullptr, 0, nullptr, 0);
					break;
				}

				break;
			}

			if (checkFlag(DIRECTOR_FLAG_ACTOR_DEMO_STAGE_TRANSITION_PENDING)) {
				offFlag(DIRECTOR_FLAG_ACTOR_DEMO_STAGE_TRANSITION_PENDING);
				onFlag(DIRECTOR_FLAG_STAGE_TRANSITION_PENDING);
				unk126 = 3;
				fireStartDemoCamera(nullptr, nullptr, -1, 0.0f, false, nullptr,
				                    0, unk250, 1);
				break;
			}

			if (checkFlag(DIRECTOR_FLAG_STAGE_TRANSITION_PENDING)) {
#ifdef TARGET_PC
				SMS_MOD_MOVE_STAGE(0x80297E40);
#else
				moveStage();
#endif
				r29 = STATE_UNK9;
				break;
			}
		}
		break;

	case 2:
		if (checkFlag(DIRECTOR_FLAG_DEMO_PENDING)) {
			unk126 = 4;
		} else {
			if (unkB0->getTalkMode() == 0)
				unk126 = 0;
		}
		break;

	case 3:
	case 4: {
		bool bVar5  = false;
		bool uVar15 = 0;
		if (checkFlag(DIRECTOR_FLAG_END_DEMO_PENDING)) {
			uVar15 = 1;
			bVar5  = true;
			offFlag(DIRECTOR_FLAG_END_DEMO_PENDING);
		} else {
			if (!gpCamera->getRestDemoFrames()) {
				if (!MSBgm::getHandle(2) || unk5C - unk60 >= 720) {
					bVar5  = true;
					uVar15 = unk12C[unk24D].unk10;
				}
			}
		}

		if (bVar5) {
			u32 prev = unk24D++;
			unk24D &= 0x7;
			TDemoInfo* info = &unk12C[prev];
#ifdef TARGET_PC
			// extensions hear of the cutscene's end (port_ext.h)
			port_ext_demo_camera_end(info->unk0, info->unk1C, uVar15 ? 1 : 0);
#endif
			if (unk24D != unk24C) {
				gpCamera->endDemoCamera();
				if (info->unk14 != nullptr)
					(*info->unk14)(info->unk18, 1);

				TDemoInfo* next = &unk12C[unk24D];
				gpCamera->startDemoCamera(next->unk0, next->unk4, next->unk8,
				                          next->unkC, next->unk10);
				if (next->unk14 != nullptr)
					(*next->unk14)(next->unk18, 0);
			} else {
				offFlag(DIRECTOR_FLAG_DEMO_PENDING);
				unk126 = unk124 == 4 ? 2 : 0;
				if (uVar15 != 0)
					gpCamera->endDemoCamera();
				if (info->unk14 != nullptr)
					(*info->unk14)(info->unk18, 1);
			}
		}
	} break;
	}

	if (unk24D == unk24C)
		offFlag(DIRECTOR_FLAG_DEMO_PENDING);

	unk125 = unk124;

	if (unk124 != unk126) {
		switch (unk124) {
		case 2:
			if (unk126 == 0) {
#ifdef TARGET_PC
				// extensions hear of the talk's end (port_ext.h)
				port_ext_talk(PORT_TALK_END, unkA0, 0, 0);
#endif
				unkA0 = 0;
				unkA4 = 0;
				getGamePad()->offFlag(TMarioGamePad::PAD_FLAG_0x8);
				OSStartStopwatch(&unkE8);
			}
			break;

		case 3:
		case 4:
			if (unk124 == 4)
				MSMainProc::fromTalkingCameraDemo(unk124 == 4);
			else
				MSMainProc::fromInnerCameraDemo();
			getGamePad()->offFlag(TMarioGamePad::PAD_FLAG_0x10);
			OSStartStopwatch(&unkE8);
			break;
		}

		switch (unk126) {
		case 0:
			break;

		case 1:
#ifdef TARGET_PC
			// extensions hear of the talk's start (port_ext.h)
			port_ext_talk(PORT_TALK_START, getTalkingNPC(), 0, 0);
#endif
			getTalkingNPC()->onLiveFlag(LIVE_FLAG_UNK40000);
			getTalkingNPC()->unkC.off(CUE_MOVE | CUE_CALC_ANIM);
			getGamePad()->onFlag(TMarioGamePad::PAD_FLAG_0x8);
			OSStopStopwatch(&unkE8);
			break;

		case 2:
			if (unk124 == 1)
				unkB0->openTalkWindow(unkA0);
			break;

		case 3:
		case 4:
			if (unk126 == 4)
				MSMainProc::toTalkingCameraDemo();
			else
				MSMainProc::toInnerCameraDemo();
			getGamePad()->onFlag(TMarioGamePad::PAD_FLAG_0x10);
			if ((int)unk12C[unk24D].unk20.get() == 1) {
				gpCamera->startGateDemoCamera(unk12C[unk24D].unk1C);
			} else {
				gpCamera->startDemoCamera(unk12C[unk24D].unk0,
				                          unk12C[unk24D].unk4,
				                          unk12C[unk24D].unk8,
				                          unk12C[unk24D].unkC,
				                          unk12C[unk24D].unk10);
				if (unk12C[unk24D].unk14 != nullptr)
					(*unk12C[unk24D].unk14)(
					    unk12C[unk24D].unk18, 0);
			}
			OSStopStopwatch(&unkE8);
			unk60 = unk5C;
			break;
		}

		unk124 = unk126;
	}

	if (unk128 & 0x1) {
		unk128 &= ~0x1;
		unk128 |= 0x2;
	} else {
		unk128 &= ~0x2;
	}

	return r29;
}

// Body from upstream, whose accessor levels (SMSGetApplication()->getFader(),
// getStage()) fixed the register assignment; the nozzle store keeps the
// ROM's `mr r5, r0`. The frame closed with the binder-shaped getFader(), raw
// `unk1` for the two scenario tests (as the stores beside them) and
// getFludd() for the nozzle read (research c-r29, hsearch).
void TMarDirector::moveStage()
{
#ifdef TARGET_PC
	// an extension may send the game elsewhere (port_ext.h)
	port_ext_move_stage();
#endif
	unkB4 = TApplication::APP_STATE_GAMEPLAY;
	unkE4 = 15;
	SMSGetApplication()->getFader()->setColor(JUtility::TColor(0, 0, 0, 0xff));

	u8 sVar4 = SMS_getShineStage(SMSGetApplication()->mNextArea.getStage());
	u8 sVar5 = SMS_getShineStage(SMSGetApplication()->mCurrArea.getStage());
	if (sVar4 != sVar5)
		TFlagManager::getInstance()->setFlag(0x40002, 0);

	TGameSequence& nextArea = SMSGetApplication()->mNextArea;

	if (nextArea.unk1 == 0xff)
		switch (nextArea.getStage()) {
		case 1:
			unkE4         = 2;
			nextArea.unk1 = decideNextScenario(nextArea.getStage());
			TFlagManager::getInstance()->setFlag(0x40003, 0);
			break;

		case 13: {
			unkE4     = 2;
			u32 thing = 0;
			switch (TFlagManager::getInstance()->getFlag(0x40003)) {
			case 0:
				thing = 0;
				break;
			case 2:
				thing = 1;
				break;
			case 4:
				thing = 2;
				break;
			case 5:
				thing = 3;
				break;
			case 6:
				thing = 4;
				break;
			case 7:
				thing = 5;
				break;
			}
			nextArea.unk1 = thing;
			break;
		}

		case 0x3A: {
			unkE4     = 2;
			u32 thing = 0;
			switch (TFlagManager::getInstance()->getFlag(0x40003)) {
			case 0:
				thing = 1;
				break;
			case 7:
				thing = 0;
				break;
			}
			nextArea.unk1 = thing;
			break;
		}

		case 7: {
			unkE4     = 2;
			u32 thing = 0;
			switch (TFlagManager::getInstance()->getFlag(0x40003)) {
			case 1:
				thing = 0;
				break;
			case 2:
				thing = 1;
				break;
			case 3:
			case 4:
				thing = 2;
				break;
			case 6:
				thing = 3;
				break;
			case 7:
				thing = 4;
				break;
			}
			nextArea.unk1 = thing;
			break;
		}

		case 14: {
			unkE4     = 2;
			u32 thing = 0;
			switch (TFlagManager::getInstance()->getFlag(0x40003)) {
			case 3:
				thing = 0;
				break;
			case 4:
				thing = 1;
				break;
			}
			nextArea.unk1 = thing;
			break;
		}

		case 2:
		case 3:
		case 4:
		case 5:
		case 6:
		case 8:
#if defined(VERSION_GMSE01)
			unkE4 = 8;
			unkB4 = TApplication::APP_STATE_TITLE;
#else
			unkE4 = 2;
			unkB4 = TApplication::APP_STATE_BOOT;
#endif
			break;

		case 9:
			SMSGetApplication()->getFader()->setColor(
			    JUtility::TColor(0xD2, 0xD2, 0xD2, 0xFF));
			unkB4 = TApplication::APP_STATE_TITLE;
			break;

		case 0x34:
			unkE4         = 8;
			nextArea.unk1 = 0;
			TFlagManager::getInstance()->setFlag(0x40003, 0);
			break;

		case 0:
			nextArea.unk1 = 0;
			TFlagManager::getInstance()->setFlag(0x40003, 0);
			break;

		default:
			unkE4         = 2;
			nextArea.unk1 = 0;
			break;
		}

	if (nextArea.unk1 != 0xff) {
		if (unk4C & DIRECTOR_FLAG_MOVIE_PENDING) {
			unkE4 = 15;
			SMSGetApplication()->getFader()->setColor(
			    JUtility::TColor(0, 0, 0, 0xff));
			unkB4 = TApplication::APP_STATE_MOVIE;
		} else {
			unkB4 = TApplication::APP_STATE_GAMEPLAY;
		}
	}

	if (gpMarioOriginal->checkFlag(MARIO_FLAG_HAS_FLUDD)) {
		int nozzle      = gpMarioOriginal->getFludd()->mSecondNozzle;
		s32 savedNozzle = nozzle;
		if (nozzle == 3)
			savedNozzle = 4;
		TFlagManager::getInstance()->setFlag(0x40004, savedNozzle);
	}
}

JStage::TObject* TMarDirector::JSGFindObject(const char* param_1,
                                             JStage::TEObject param_2) const
{
	if (strcmp("cam_int1", param_1) == 0) {
		TMarDirector* self = const_cast<TMarDirector*>(this);
		return (JDrama::TCamera*)self->search("camera 1");
	}

	if (strcmp("mario", param_1) == 0) {
		TMarDirector* self = const_cast<TMarDirector*>(this);
		return (JDrama::TActor*)self->search("マリオ");
	}

	return JDrama::TDirector::JSGFindObject(param_1, param_2);
}
