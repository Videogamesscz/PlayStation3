
#include <dolphin/gx.h>
#include <dolphin/gx/GXGeometry.h>
#include <dolphin/gx/GXLighting.h>
#include <dolphin/gx/GXTev.h>
#include <dolphin/gx/GXTransform.h>
#include <GC2D/BoundPane.hpp>
#include <GC2D/ExPane.hpp>
#include <GC2D/MessageUtil.hpp>
#include <GC2D/SelectMenu.hpp>
#include <GC2D/SelectShine2.hpp>
#include <JSystem/J2D/J2DOrthoGraph.hpp>
#include <JSystem/J2D/J2DPicture.hpp>
#include <JSystem/J2D/J2DScreen.hpp>
#include <JSystem/J2D/J2DScreen.hpp>
#include <JSystem/J2D/J2DTextBox.hpp>
#include <JSystem/JDrama/JDRViewObj.hpp>
#include <JSystem/JKernel/JKRFileLoader.hpp>
#include <JSystem/JParticle/JPAEmitter.hpp>
#include <JSystem/JParticle/JPAEmitterManager.hpp>
#include <JSystem/JUtility/JUTColor.hpp>
#include <JSystem/JUtility/JUTPoint.hpp>
#include <JSystem/JUtility/JUTRect.hpp>
#include <JSystem/JUtility/JUTTexture.hpp>
#include <MarioUtil/DrawUtil.hpp>
#include <MarioUtil/ReinitGX.hpp>
#include <MSound/MSound.hpp>
#include <stdio.h>
#include <System/Application.hpp>
#include <System/MarioGamePad.hpp>
#include <System/SelectDir.hpp>
#include <GC2D/ShineTable.hpp>
#ifdef TARGET_PC
#include <new>
#include <sms_modhook.h>
#ifdef TARGET_PC
#include "port_ext.h"
#endif

// BetterSunshineEngine's shine select (bse/src/area.cpp). Its
// doScenarioCountPatches (initData, retail 0x80174540) gives each area its
// own scenario count: it moves mShineMarks (0xDC) and mShineUnlockStates
// (0x150) of TSelectMenu, and TSelectShineManager::mShines (0x10), to heap
// arrays whose pointers it keeps in their first word, and rewrites the
// instructions that index them (`lwz r12, 0xDC(r31); lwzx r3, r12, r3` and
// the like) to go through those pointers. Each access below names the
// rewritten words and reads through the pointer once they are in place.
static inline J2DPicture** SelectMenuMarks(TSelectMenu* menu, unsigned int addr)
{
	unsigned int w;
	return sms_mod_word(addr, &w) ? *(J2DPicture***)menu->mShineMarks : menu->mShineMarks;
}

static inline u8* SelectMenuStates(TSelectMenu* menu, unsigned int addr)
{
	unsigned int w;
	return sms_mod_word(addr, &w) ? *(u8**)menu->mShineUnlockStates : menu->mShineUnlockStates;
}

static inline TSelectShine** SelectMenuShines(TSelectShineManager* mgr, unsigned int addr)
{
	unsigned int w;
	return sms_mod_word(addr, &w) ? *(TSelectShine***)mgr->mShines : mgr->mShines;
}

// This object's out-of-line copy of SMS_getShineID is replaced by the mod's
// (SMS_PATCH_B at retail 0x80175AF8, its first instruction); the mod's
// returns an s32 and every caller sign-extends the low half. Retail calls
// the copy from selectPrev, selectNext and initData's SMS_isGetShine loop;
// the call at the end of initData is inlined and keeps the original.
// The Shine an episode stands for, as extensions may have it (port_ext.h).
static inline s16 SelectMenuEpisodeShine(u32 stage, u32 scenario, s16 id)
{
#ifdef TARGET_PC
	int sms_ext_id = id;
	port_ext_episode_shine((int)stage, (int)scenario, &sms_ext_id);
	return (s16)sms_ext_id;
#else
	return id;
#endif
}
static inline s16 SelectMenuEpisodeShineID(u32 stage, u32 scenario, bool is_etc_shine)
{
	return SelectMenuEpisodeShine(stage, scenario, SMS_getShineID(stage, scenario, is_etc_shine));
}

static inline s16 SelectMenuShineID(u32 stage, u32 scenario, bool is_etc_shine)
{
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x80175AF8))
		return SelectMenuEpisodeShine(stage, scenario,
		                              (s16)((s32(*)(u32, u32, bool))sms_mod_t_)(stage, scenario, is_etc_shine));
	return SelectMenuEpisodeShineID(stage, scenario, is_etc_shine);
}

// getScenarioNameForSelectScreen reads r31 = the menu and takes no
// arguments; its result replaces SMSGetMessageData's.
static inline const char* SelectMenuScenarioName(TSelectMenu* menu, void* fn)
{
	SMS_MOD_GPR(31, menu);
	return ((const char* (*)())fn)();
}
#endif

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>
// Retail .rodata carries only the DummyStrings pair (@1490/@2111), not the
// four InfectiousStrings mtx-calc names, and its .data has no MtxCalcTypeName.
#include <System/DummyMactorString.hpp>
#include <System/DummyStrings.hpp>
#include <sms_modhook.h>

#ifdef TARGET_PC
#include "port_framerate.h"

// Port: the episode select runs at the gameplay frame rate (SelectDir.cpp).
// Its pane moves and the letterbox already take their lengths from
// SMSGetAnmFrameRate; the rest counts displayed frames as 30 fps frames.
// Steps are spread over a 30 fps frame's worth of displayed frames, and
// lengths in frames last as many of them (both unchanged at 30).
#define PORT_SELECT_STEP(step) port_native_step_share(step, port_select_frame)
#define PORT_SELECT_FRAMES(frames) ((frames) * port_native_frame_divisor())
#else
#define PORT_SELECT_STEP(step) (step)
#define PORT_SELECT_FRAMES(frames) (frames)
#endif

TSelectGrad::TSelectGrad(const char* pName)
    : JDrama::TViewObj(pName)
{
	mRgbAnimCycle[0] = 2;
	mRgbAnimCycle[1] = 0;
	mRgbAnimCycle[2] = 4;
	mTopLeftCol.set(255, 0, 0, 255);
	mBottomRightCol.set(255, 255, 0, 255);
}

void TSelectGrad::setStageColor(u8 stage)
{
	switch (stage) {
	case 2:
		mRgbAnimCycle[0] = 3;
		mRgbAnimCycle[1] = 1;
		mRgbAnimCycle[2] = 5;
		mTopLeftCol.set(255, 255, 0, 255);
		mBottomRightCol.set(0, 255, 0, 255);
		break;
	case 3:
		mRgbAnimCycle[0] = 4;
		mRgbAnimCycle[1] = 2;
		mRgbAnimCycle[2] = 0;
		mTopLeftCol.set(0, 255, 0, 255);
		mBottomRightCol.set(0, 255, 255, 255);
		break;
	case 4:
		mRgbAnimCycle[0] = 2;
		mRgbAnimCycle[1] = 0;
		mRgbAnimCycle[2] = 4;
		mTopLeftCol.set(255, 0, 0, 255);
		mBottomRightCol.set(255, 255, 0, 255);
		break;
	case 13:
		mRgbAnimCycle[0] = 0;
		mRgbAnimCycle[1] = 4;
		mRgbAnimCycle[2] = 2;
		mTopLeftCol.set(0, 0, 255, 255);
		mBottomRightCol.set(255, 0, 255, 255);
		break;
	}
}

// TSelectGrad::perform's two cue blocks are inline levels (the map has no
// symbol for either, so the names are ours). As inliner objects the colour
// loop's `nextCycle`, `i` and the loop's byte offset share one zero (retail's
// `li r8,0; addi r7,r8,0; addi r3,r8,0`, the c-k5 countLivingEnemy shape),
// and the draw block's Mtx and AmbColor temporary take retail's slots, which
// removed the dead `midA` alpha midpoint that used to fill the frame.
// TODO: 99.5%, frame and instructions exact. Left: `nextCycle` and the
// channel pointer `value` are coloured the other way round (retail r8/r6,
// ours r6/r8), and retail loads the top-left cycle into r5 where we reuse r0.
// Inert: nextCycle as u8, BOOL (worse), `value` declared at the top, `i`
// after nextCycle (worse), a second pointer for the top-left channel.
static inline void SelectGradAnimate(TSelectGrad* grad)
{
	s32 i;
	bool nextCycle = false;
	for (i = 0; i < 3; i++) {
		u8* value = (i == 0) ? &grad->mBottomRightCol.r
		                     : ((i == 1) ? &grad->mBottomRightCol.g
		                                 : &grad->mBottomRightCol.b);

		switch (grad->mRgbAnimCycle[i]) {
		case 0: {
			s16 newValue = *value + PORT_SELECT_STEP(2);
			if (newValue > 255) {
				newValue  = 255;
				nextCycle = true;
			}
			*value = newValue;
		} break;
		case 3: {
			s16 newValue = *value - PORT_SELECT_STEP(2);
			if (newValue < 0) {
				newValue  = 0;
				nextCycle = true;
			}
			*value = newValue;
		} break;
		}

		s32 topLeftAnimCycle = grad->mRgbAnimCycle[i] - 1;
		if (topLeftAnimCycle < 0) {
			topLeftAnimCycle = 5;
		}

		value = (i == 0)
		            ? &grad->mTopLeftCol.r
		            : ((i == 1) ? &grad->mTopLeftCol.g : &grad->mTopLeftCol.b);

		switch (topLeftAnimCycle) {
		case 0: {
			s16 newValue = *value + PORT_SELECT_STEP(2);
			if (newValue > 255) {
				newValue = 255;
			}
			*value = newValue;
		} break;
		case 3: {
			s16 newValue = *value - PORT_SELECT_STEP(2);
			if (newValue < 0) {
				newValue = 0;
			}
			*value = newValue;
		} break;
		}
	}

	if (nextCycle) {
		// A bound reference, unrolled: retail materialises
		// `addi r5, r31, 0x10/0x14/0x18` for the zeroing store and
		// keeps the increment in displacement form.
		for (s32 i = 0; i < 3; i++) {
			s32& cycle = grad->mRgbAnimCycle[i];
			cycle++;
			if (cycle >= 6)
				cycle = 0;
		}
	}
}

static inline void SelectGradDraw(TSelectGrad* grad)
{
	GXSetDither(GX_TRUE);

	Mtx mtx;
	PSMTXIdentity(mtx);
	GXLoadPosMtxImm(mtx, GX_PNMTX0);

	GXSetCullMode(GX_CULL_BACK);
	GXSetNumTexGens(0);
	GXSetNumTevStages(1);
	GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	GXSetNumChans(1);
	GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE,
	              GX_AF_NONE);

	GXSetChanCtrl(GX_COLOR1A1, GX_FALSE, GX_SRC_REG, GX_SRC_REG, 0, GX_DF_NONE,
	              GX_AF_NONE);

	GXSetChanAmbColor(GX_COLOR0A0, (GXColor) { 0xff, 0xff, 0xff, 0xff });

	GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
	GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_NRM_XYZ, GX_S8, 0);

	GXClearVtxDesc();
	GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
	GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);

	u8 midR = (grad->mBottomRightCol.r + grad->mTopLeftCol.r) >> 1;
	u8 midG = (grad->mBottomRightCol.g + grad->mTopLeftCol.g) >> 1;
	u8 midB = (grad->mBottomRightCol.b + grad->mTopLeftCol.b) >> 1;

	GXBegin(GX_QUADS, GX_VTXFMT0, 4);
	GXPosition3f32(0.0f, 16.0f, -100.0f);
	GXColor3u8(grad->mTopLeftCol.r, grad->mTopLeftCol.g, grad->mTopLeftCol.b);
	GXPosition3f32(600.0f, 16.0f, -100.0f);
	GXColor3u8(midR, midG, midB);
	GXPosition3f32(600.0f, 464.0f, -100.0f);
	GXColor3u8(grad->mBottomRightCol.r, grad->mBottomRightCol.g,
	           grad->mBottomRightCol.b);
	GXPosition3f32(0.0f, 464.0f, -100.0f);
	GXColor3u8(midR, midG, midB);
	GXEnd();
}

void TSelectGrad::perform(u32 flags, JDrama::TGraphics* gfx)
{
	if (flags & 0x2)
		SelectGradAnimate(this);

	if (flags & 0x8)
		SelectGradDraw(this);
}

TSelectMenu::TSelectMenu(const char* pName)
    : JDrama::TViewObj(pName)
    , mMenuState(CLOSE_MENU)
    , mMenuScreen(nullptr)
    , mLetterBoxTop(nullptr)
    , mLetterBoxBottom(nullptr)
    , mStageName(nullptr)
    , mStageBannerPane(nullptr)
    , mStageBannerShadow(nullptr)
    , unk3C(0)
    , mScenarioPane1(nullptr)
    , mScenarioText1(nullptr)
    , mScenarioImg1(nullptr)
    , mScenarioShadow1(nullptr)
    , unk50(nullptr)
    , mSelectNext(false)
    , unk58()
    , mScenarioPane2(nullptr)
    , mScenarioText2(nullptr)
    , mScenarioImg2(nullptr)
    , mScenarioShadow2(nullptr)
    , unk78(nullptr)
    , mScenarioPaneDist(0)
    , mShineList(nullptr)
    , mScorePane(nullptr)
    , mShineGotMark(nullptr)
    , mShineUnlockedMark(nullptr)
    , mMarkPulseDir(true)
    , mArrowL(nullptr)
    , mArrowR(nullptr)
    , mArrowAnimDir(true)
    , mArrowAnimPos(0)
    , mArrowLBounds()
    , mArrowRBounds()
    , mLetterboxAnimFrame(0)
    , mSelectShineAnimFrame(0)
    , mStage(0)
    , mSelectedShine(0)
    , mNumUnlockedShines(0)
    , mSelectedMarkCol(-1)
    , mMarkCol(-1)
    , mSelectedMarkAlpha(0)
    , mMarkAlpha(0)
    , mCloseMenu(false)
    , unk14B(0)
    , mRcpAnmFrameRate(0.0f)
    , mStageBmg(nullptr)
    , mScenarioBmg2(nullptr)
    , unk160()
    , unk164()
    , unk168(200)
    , unk16A(200)
    , mWaitBeforeCloseTimer(10)
{
}

// TODO: retail copies each `new JUTTexture(...)` result for the two sc_mark
// textures into a second register (`addi r26, r25, 0` for storeTIMG's this),
// ours reuses r25; and every loop counter is r25 in retail but r26/r28 here
// (the loop `new` result takes r25 instead). Inert: header ctor spellings,
// shared/int/outer loop counters, coinDigits placement, getGlbResource.
// The frame is exact (0x538) with getPane() at the three scenario-pane bounds
// reads; before that it was 0x20 short, and a TU-local `JUTTexture* tex = new
// ...; return tex;` loader at all four sites also landed it but is a binder.
void TSelectMenu::initData(u8 stage, JKRArchive* pArch,
                           TSelectShineManager* pShineMgr,
                           TSelectDir* pSelectDir)
{
	mStage           = stage;
	mSelectShineMgr  = pShineMgr;
	mSelectDir       = pSelectDir;
	mRcpAnmFrameRate = 1.0f / SMSGetAnmFrameRate();

	// Some stages skip the menu.
	switch (mStage) {
	case 10:
	case 1:
	case 0:
		mCloseMenu     = true;
		mSelectedShine = 255;
		return;
	}

	mMenuScreen      = new J2DSetScreen("scenario_select_1.blo", pArch);
#ifdef TARGET_PC
	// BetterSunshineEngine (doScenarioCountPatches at retail 0x80174540, in
	// place of the `bl __nw` of this TExPane's 0x54 bytes; it reads r31 =
	// this and returns the memory the pane is built in). It sets up the
	// moved arrays and writes, at run time, the words at 0x80174E84,
	// 0x80174E90, 0x80174E98, 0x80174ED0, 0x80174ED4, 0x80174ED8,
	// 0x8017505C, 0x80175114, 0x801750A4, 0x801750B0, 0x8017515C,
	// 0x80175168, 0x80175020, 0x80175094, 0x80175098, 0x8017514C,
	// 0x80175150, 0x8017529C, 0x801752A0, 0x801752B4, 0x801752B8 (below)
	// and those perform and the other select-screen functions read.
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x80174540)) {
		SMS_MOD_GPR(31, this);
		void* sms_mod_p_ = ((void* (*)())sms_mod_t_)();
		mLetterBoxTop = sms_mod_p_ ? ::new (sms_mod_p_) TExPane(mMenuScreen, 'msk1') : nullptr;
	} else
#endif
	mLetterBoxTop    = new TExPane(mMenuScreen, 'msk1');
	mLetterBoxBottom = new TExPane(mMenuScreen, 'msk2');
	mStageName       = (J2DTextBox*)mMenuScreen->search('map');
	mScenarioPane1   = new TExPane(mMenuScreen, 's_0');
	mScenarioPane2   = new TExPane(mMenuScreen, '0_0');

	mScenarioPane2->getPane()->hide();
	unk58            = mScenarioPane1->getPane()->getBounds();
	mScenarioImg1    = (J2DPicture*)mMenuScreen->search('s_2a');
	mScenarioShadow1 = (J2DPicture*)mMenuScreen->search('s_2b');
	mScenarioImg2    = (J2DPicture*)mMenuScreen->search('0_2a');
	mScenarioShadow2 = (J2DPicture*)mMenuScreen->search('0_2b');
	unk50            = (J2DPicture*)mMenuScreen->search('s_2b');
	unk78            = (J2DPicture*)mMenuScreen->search('0_2b');

	for (s32 i = 0; i < 8; i++) {
		char buf[254];
		snprintf(buf, sizeof(buf), "/select/timg/sc_number_%d.bti", i + 1);
		mScenarioTex[i] = new JUTTexture((const ResTIMG*)JKRGetResource(buf));
	}

	mScenarioText1 = (J2DTextBox*)mMenuScreen->search('sttx');
	SMSMakeTextBuffer(mScenarioText1, 0x80);

	mScenarioText2 = (J2DTextBox*)mMenuScreen->search('0ttx');
	SMSMakeTextBuffer(mScenarioText2, 0x80);

	mScenarioPaneDist = mScenarioPane2->getPane()->getBounds().x1
	                    - mScenarioPane1->getPane()->getBounds().x1;

	mShineList = mMenuScreen->search('i_0');
	mScorePane = mMenuScreen->search('sc_0');

	for (s32 i = 0; i < 10; i++) {
		char buf[256];
		snprintf(buf, sizeof(buf), "/select/timg/coin_number_%d.bti", i);
		mCoinNumTex[i] = new JUTTexture((const ResTIMG*)JKRGetResource(buf));
	}

	J2DPicture* coinDigits[3];
	for (s32 i = 0; i < 3; i++) {
		coinDigits[i] = (J2DPicture*)mMenuScreen->search('sc_1' + i);
	}

	s32 const tags[] = { 0x0,   0x0, 'bi_', 'rc_', 'mm_', 'pi_',
		                 'sr_', 0x0, 'mo_', 'mr_', 0x0 };

	// Unused but still compiled in (@2421).
	s32 const unkArr[]
	    = { 0x0, 0x0, 0x2, 0x3, 0x4, 0x5, 0x6, 0x0, 0x7, 0x8, 0x0 };

	// Indexed by stage number like `tags` above, so Delfino Plaza (1) and
	// the two unused slots are null. Dead here, but retail compiled it in.
	const u8* const stages[] = { nullptr,
		                         nullptr,
		                         scShineTableBiancoEtc,
		                         scShineTableRiccoEtc,
		                         scShineTableMammaEtc,
		                         scShineTablePinnaEtc,
		                         scShineTableSirenaEtc,
		                         nullptr,
		                         scShineTableMonteEtc,
		                         scShineTableMareEtc,
		                         nullptr };

	s32 numCoins = TFlagManager::getInstance()->getFlag(({ typedef __typeof__(SMS_getShineStage(stage)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8017495C); sms_mod_t_ ? ((__typeof__(static_cast<sms_mod_r_ (*)(unsigned char)>(&SMS_getShineStage)))sms_mod_t_)(stage) : SMS_getShineStage(stage); })
	                                                    + 0x20005);
	if (numCoins > 999) {
		numCoins = 999;
	}
	if (numCoins < 0) {
		numCoins = 0;
	}
	mMenuScreen->search('sc_s')->hide();

	if (numCoins < 100) {
		s32 digit1 = numCoins * 0.1f;
		coinDigits[1]->changeTexture(mCoinNumTex[digit1]->getTexInfo(), 0);

		s32 digit2 = numCoins % 10;
		coinDigits[2]->changeTexture(mCoinNumTex[digit2]->getTexInfo(), 0);

		coinDigits[0]->hide();
		goto sharedShineSetup;
	} else {
		f32 hundreds = numCoins * 0.01f;

		s32 digit0 = hundreds;
		coinDigits[0]->changeTexture(mCoinNumTex[digit0]->getTexInfo(), 0);

		numCoins -= 100 * (s32)(hundreds);
		s32 digit1 = 0.1f * numCoins;
		coinDigits[1]->changeTexture(mCoinNumTex[digit1]->getTexInfo(), 0);

		s32 digit2 = numCoins % 10;
		coinDigits[2]->changeTexture(mCoinNumTex[digit2]->getTexInfo(), 0);

#ifdef TARGET_PC
		// BetterSunshineEngine (getShineFlagForSelectScreen1 at retail
		// 0x80174B48, reads r31 = this); the words at 0x80174B40 and
		// 0x80174B44 (nops) drop the loads of its old argument.
		void* sms_mod_f_ = SMS_MOD_SITE(0x80174B48);
		if (sms_mod_f_ ? (SMS_MOD_GPR(31, this), ((bool (*)())sms_mod_f_)())
		               : TFlagManager::getInstance()->getShineFlag(stages[mStage][0]))
#else
		if (TFlagManager::getInstance()->getShineFlag(stages[mStage][0]))
#endif
		{
			mMenuScreen->search('sc_s')->show();
		}

	}

sharedShineSetup:
	{
		s8 count = 0;
#ifdef TARGET_PC
		// BetterSunshineEngine (getShineFlagForSelectScreen2 at retail
		// 0x80174B94, reads r31 = this, r26 = i); the words at 0x80174B8C
		// and 0x80174B90 (nops) drop the loads of its old argument.
		void* sms_mod_f2_ = SMS_MOD_SITE(0x80174B94);
#endif
		for (s32 i = 1; i < 3; i++) {
#ifdef TARGET_PC
			if (sms_mod_f2_ ? (SMS_MOD_GPR(31, this), SMS_MOD_GPR(26, i),
			                   ((bool (*)())sms_mod_f2_)())
			                : TFlagManager::getInstance()->getShineFlag(stages[mStage][i]))
#else
			if (TFlagManager::getInstance()->getShineFlag(stages[mStage][i]))
#endif
			{
				count++;
			}
		}

		if (count == 0) {
			mMenuScreen->search('sc_0')->add(83, 0);
			mMenuScreen->search('r_i')->hide();
		} else if (count == 1) {
			mMenuScreen->search('r_s2')->hide();
		}

		// Mark for a gotten shine, but it's unused here.
		mShineGotMark = new JUTTexture(
		    (const ResTIMG*)JKRGetResource("/select/timg/sc_mark_1.bti"));

		// Mark for an unlocked shine.
		mShineUnlockedMark = new JUTTexture(
		    (const ResTIMG*)JKRGetResource("/select/timg/sc_mark_0.bti"));

		unk160.r = 255;
		unk160.g = 0;
		unk160.b = 0;
		unk160.a = 255;

		unk164.r = 255;
		unk164.g = 255;
		unk164.b = 0;
		unk164.a = 255;

		unk14[0] = 2;
		unk14[1] = 0;
		unk14[2] = 4;

		mMenuScreen->search('bi_0')->hide();

#ifdef TARGET_PC
		// BetterSunshineEngine (constructExPaneForSelectScreen at retail
		// 0x80174D40, constructBoundPaneForSelectScreenA at 0x80174D88 and
		// constructBoundPaneForSelectScreenB at 0x80174DD0, in place of the
		// three constructors): r3 = the new memory, r4 = mMenuScreen; they
		// read r31 = this and pick the pane ids themselves.
		void* sms_mod_c_ = SMS_MOD_SITE(0x80174D40);
		if (sms_mod_c_) {
			void* sms_mod_p_ = ::operator new(sizeof(TExPane));
			if (sms_mod_p_) {
				SMS_MOD_GPR(31, this);
				((TExPane* (*)(void*, J2DScreen*))sms_mod_c_)(sms_mod_p_, mMenuScreen);
			}
			mStageBannerPane = (TExPane*)sms_mod_p_;
		} else
#endif
		mStageBannerPane = new TExPane(mMenuScreen, tags[mStage] * 0x100 + '0');
		mStageBannerPane->getPane()->show();
#ifdef TARGET_PC
		sms_mod_c_ = SMS_MOD_SITE(0x80174D88);
		if (sms_mod_c_) {
			void* sms_mod_p_ = ::operator new(sizeof(TBoundPane));
			if (sms_mod_p_) {
				SMS_MOD_GPR(31, this);
				((TBoundPane* (*)(void*, J2DScreen*))sms_mod_c_)(sms_mod_p_, mMenuScreen);
			}
			mStageBannerText = (TBoundPane*)sms_mod_p_;
		} else
#endif
		mStageBannerText
		    = new TBoundPane(mMenuScreen, tags[mStage] * 0x100 + 'a');
		mStageBannerText->getPane()->show();
#ifdef TARGET_PC
		sms_mod_c_ = SMS_MOD_SITE(0x80174DD0);
		if (sms_mod_c_) {
			void* sms_mod_p_ = ::operator new(sizeof(TBoundPane));
			if (sms_mod_p_) {
				SMS_MOD_GPR(31, this);
				((TBoundPane* (*)(void*, J2DScreen*))sms_mod_c_)(sms_mod_p_, mMenuScreen);
			}
			mStageBannerShadow = (TBoundPane*)sms_mod_p_;
		} else
#endif
		mStageBannerShadow
		    = new TBoundPane(mMenuScreen, tags[mStage] * 0x100 + 'b');
		mStageBannerShadow->getPane()->show();

		// Retail's .rodata carries "/common/2d/stagename.bmg" (@3965) right
		// before "/common/2d/scenarioname.bmg" (@3966). The bank is only
		// loaded here: the whole TU has exactly five strncpy and two
		// J2DTextBox::setFont relocations, all of them accounted for by the
		// scenario text, so nothing in SelectMenu.cpp ever copies the stage
		// name into mStageName (a strncpy/setFont pair guessed here cost
		// initData 91.5 -> 89.8).
		mStageBmg = JKRGetResource("/common/2d/stagename.bmg");

#ifdef TARGET_PC
		// BetterSunshineEngine: the words at 0x80174DFC, 0x80174E00,
		// 0x80174E04, 0x80174E08, 0x80174E0C, 0x80174E10, 0x80174E14 and
		// 0x80174E18 (nops) drop these stores and the one at 0x80174E1C
		// (`b 0x80174E8C`) the loop after them; doScenarioCountPatches has
		// filled the states and mNumUnlockedShines itself. The loop's bound
		// is the `cmpwi` word at 0x80174E84, and the word at 0x80174E50
		// masks the shine id to 16 bits for getShineFlag, whose parameter
		// the port keeps a u8 (as TFlagManager's own hooks do).
		unsigned int sms_mod_w_;
		if (!sms_mod_word(0x80174DFC, &sms_mod_w_)) {
#endif
		mShineUnlockStates[0] = 2;
		mShineUnlockStates[1] = 2;
		mShineUnlockStates[2] = 2;
		mShineUnlockStates[3] = 2;
		mShineUnlockStates[4] = 2;
		mShineUnlockStates[5] = 2;
		mShineUnlockStates[6] = 2;
		mShineUnlockStates[7] = 2;
#ifdef TARGET_PC
		}
#endif

		// Check which shines are unlocked.
#ifdef TARGET_PC
		if (!sms_mod_word(0x80174E1C, &sms_mod_w_))
		for (s8 i = 0; i < (s16)SMS_MOD_WORD(0x80174E84, 0x2C000008); i++)
#else
		for (s8 i = 0; i < 8; i++)
#endif
		{
			u32 stage = SMS_getShineStage(mStage);
#ifdef TARGET_PC
			s16 sms_mod_id_;
			if (SMS_MOD_SITE(0x80175AF8)
			        ? ((sms_mod_id_ = SelectMenuShineID(stage, i, false)) != -1
			           && TFlagManager::getInstance()->getShineFlag(sms_mod_id_))
			        : ((sms_mod_id_ = SelectMenuEpisodeShineID(stage, i, false)) != -1
			           && TFlagManager::getInstance()->getShineFlag(sms_mod_id_)))
#else
			if (SMS_isGetShine(stage, i, false))
#endif
			{
				mShineUnlockStates[i] = 3;
				mNumUnlockedShines    = i + 2;
			}
		}

#ifdef TARGET_PC
		// BetterSunshineEngine (clampSelectScreenEpisodesVisible at retail
		// 0x80174E8C, in place of the clamp's `lbz`; it reads r31 = this and
		// clamps mNumUnlockedShines to the area's scenario count), with the
		// words at 0x80174E90 to 0x80174E9C (nops) dropping this clamp. Later
		// BetterSunshineEngines rewrite its `cmplwi` (0x80174E90) and `li`
		// (0x80174E98) words instead.
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x80174E8C)) {
			SMS_MOD_GPR(31, this);
			((void (*)())sms_mod_t_)();
		} else if (mNumUnlockedShines > (u16)SMS_MOD_WORD(0x80174E90, 0x28000008)) {
			mNumUnlockedShines = (s16)SMS_MOD_WORD(0x80174E98, 0x38000008);
		}
#else
		if (mNumUnlockedShines > 8) {
			mNumUnlockedShines = 8;
		}
#endif

		if (mNumUnlockedShines == 0) {
			mNumUnlockedShines = 1;
		}

		s32 lastShineIdx = mNumUnlockedShines - 1;
		if (lastShineIdx < 0) {
			lastShineIdx = 0;
		}
		mSelectedShine = lastShineIdx;

#ifdef TARGET_PC
		// The word at 0x80174ED8 (`b 0x80174F4C`) skips this loop (the mod
		// cleared the rest itself); its bound is the `cmpwi`/`subfic` words
		// at 0x80174ED0 and 0x80174ED4.
		if (!sms_mod_word(0x80174ED8, &sms_mod_w_))
		for (s32 i = mNumUnlockedShines;
		     i < (s16)SMS_MOD_WORD(0x80174ED0, 0x2C050008); i++) {
			mShineUnlockStates[i] = 0;
		}
#else
		for (s32 i = mNumUnlockedShines; i < 8; i++) {
			mShineUnlockStates[i] = 0;
		}
#endif

		// Show arrows if we have more than one shine unlocked.
		if (mNumUnlockedShines > 1) {
			mArrowL = mMenuScreen->search('a_l0' + mNumUnlockedShines);
			mArrowR = mMenuScreen->search('a_r0' + mNumUnlockedShines);

			// Cache original arrow bounds.
			mArrowLBounds = mArrowL->getBounds();
			mArrowRBounds = mArrowR->getBounds();

			if (mSelectedShine != 0) {
				mArrowL->show();
			}

			if (mSelectedShine != (mNumUnlockedShines - 1)) {
				mArrowR->show();
			}
		}

#ifdef TARGET_PC
		// The word at 0x80175020 (a nop) keeps the moved array's pointer.
		if (!sms_mod_word(0x80175020, &sms_mod_w_))
#endif
		mShineMarks[0] = nullptr;
		mShineMarks[1] = nullptr;
		mShineMarks[2] = nullptr;
		mShineMarks[3] = nullptr;
		mShineMarks[4] = nullptr;
		mShineMarks[5] = nullptr;
		mShineMarks[6] = nullptr;
		mShineMarks[7] = nullptr;

		// This code displays the icons of the unlocked shines at the bottom of
		// the screen. It handles even and odd numbers differently to centre
		// them correctly.
#ifdef TARGET_PC
		// The loops' slot bases are the `subfic` words at 0x8017505C (odd)
		// and 0x80175114 (even); their mShineMarks stores go through the
		// pointer by the words at 0x80175094, 0x80175098 (odd) and
		// 0x8017514C, 0x80175150 (even), their state reads by the words at
		// 0x801750A4, 0x801750B0 (odd) and 0x8017515C, 0x80175168 (even).
		s32 i = 0;
		if ((mNumUnlockedShines & 1) == 1) {
			// Odd number of shines.
			J2DPicture** marks = SelectMenuMarks(this, 0x80175094);
			u8* states         = SelectMenuStates(this, 0x801750A4);
			s32 slot = ((s16)SMS_MOD_WORD(0x8017505C, 0x20030007) - mNumUnlockedShines) / 2;
			s32 lastSlot = slot + mNumUnlockedShines - 1;

			for (; slot <= lastSlot; slot++) {
				marks[i] = (J2DPicture*)mMenuScreen->search('i_o0' + slot);
				marks[i]->show();

				if (states[i] == 2 || states[i] == 1) {
					JUTTexture* mark = mShineUnlockedMark;
					marks[i]->insert(mark, 0, 1.0f);
					marks[i]->remove(1);
				} else if (states[i] == 0) {
					marks[i]->hide();
				}
				i++;
			}
		} else {
			// Even number of shines.
			J2DPicture** marks = SelectMenuMarks(this, 0x8017514C);
			u8* states         = SelectMenuStates(this, 0x8017515C);
			s32 slot = ((s16)SMS_MOD_WORD(0x80175114, 0x20030008) - mNumUnlockedShines) / 2;
			s32 lastSlot = slot + mNumUnlockedShines - 1;

			for (; slot <= lastSlot; slot++) {
				marks[i] = (J2DPicture*)mMenuScreen->search('i_e0' + slot);
				marks[i]->mVisible = true;

				if (states[i] == 2 || states[i] == 1) {
					JUTTexture* mark = mShineUnlockedMark;
					marks[i]->insert(mark, 0, 1.0f);
					marks[i]->remove(1);
				} else if (states[i] == 0) {
					marks[i]->hide();
				}
				i++;
			}
		}
#else
		s32 i = 0;
		if ((mNumUnlockedShines & 1) == 1) {
			// Odd number of shines.
			s32 slot = (7 - mNumUnlockedShines) / 2;
			s32 lastSlot = slot + mNumUnlockedShines - 1;

			for (; slot <= lastSlot; slot++) {
				mShineMarks[i]
				    = (J2DPicture*)mMenuScreen->search('i_o0' + slot);
				mShineMarks[i]->show();

				if (mShineUnlockStates[i] == 2 || mShineUnlockStates[i] == 1) {
					JUTTexture* mark = mShineUnlockedMark;
					mShineMarks[i]->insert(mark, 0, 1.0f);
					mShineMarks[i]->remove(1);
				} else if (mShineUnlockStates[i] == 0) {
					mShineMarks[i]->hide();
				}
				i++;
			}
		} else {
			// Even number of shines.
			s32 slot = (8 - mNumUnlockedShines) / 2;
			s32 lastSlot = slot + mNumUnlockedShines - 1;

			for (; slot <= lastSlot; slot++) {
				mShineMarks[i]
				    = (J2DPicture*)mMenuScreen->search('i_e0' + slot);
				mShineMarks[i]->mVisible = true;

				if (mShineUnlockStates[i] == 2 || mShineUnlockStates[i] == 1) {
					JUTTexture* mark = mShineUnlockedMark;
					mShineMarks[i]->insert(mark, 0, 1.0f);
					mShineMarks[i]->remove(1);
				} else if (mShineUnlockStates[i] == 0) {
					mShineMarks[i]->hide();
				}
				i++;
			}
		}
#endif

		mSelectedMarkCol
		    = ((J2DPicture*)mMenuScreen->search('i_o0'))->getWhite();
		mSelectedMarkAlpha = 255;
		mMarkCol   = ((J2DPicture*)mMenuScreen->search('i_o2'))->getWhite();
		mMarkAlpha = mMenuScreen->search('i_o2')->getAlpha();

		((J2DPicture*)mMenuScreen->search('i_o0'))->setWhite(mMarkCol);
		((J2DPicture*)mMenuScreen->search('i_o0'))->setAlpha(mMarkAlpha);

#ifdef TARGET_PC
		// The words at 0x8017529C, 0x801752A0 and 0x801752B4, 0x801752B8.
		SelectMenuMarks(this, 0x8017529C)[mSelectedShine]->setWhite(mSelectedMarkCol);
		SelectMenuMarks(this, 0x801752B4)[mSelectedShine]->setAlpha(mSelectedMarkAlpha);
#else
		mShineMarks[mSelectedShine]->setWhite(mSelectedMarkCol);
		mShineMarks[mSelectedShine]->setAlpha(mSelectedMarkAlpha);
#endif

		({ typedef __typeof__(mScenarioImg1->changeTexture(
		    mScenarioTex[mSelectedShine]->getTexInfo(), 0)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x801752D8); if (sms_mod_t_) (SMS_MOD_GPR(31, ((char*)(this) + 0x0)), ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (J2DPicture::*)(const ResTIMG*, unsigned char)>(&J2DPicture::changeTexture))))sms_mod_t_)(mScenarioImg1, mScenarioTex[mSelectedShine]->getTexInfo(), 0)); else mScenarioImg1->changeTexture(
		    mScenarioTex[mSelectedShine]->getTexInfo(), 0); });
#ifdef TARGET_PC
		// BetterSunshineEngine: with initMultiDigitEpisodeIndexToUI at
		// retail 0x801752D8 (the call above), the word at 0x801752DC
		// (`b 0x801752FC`) skips this one.
		if (!sms_mod_word(0x801752DC, &sms_mod_w_))
#endif
		mScenarioShadow1->changeTexture(
		    mScenarioTex[mSelectedShine]->getTexInfo(), 0);

		char buf[254];
		snprintf(buf, sizeof(buf), "/common/2d/scenarioname.bmg");
		mScenarioBmg2 = JKRGetResource(buf);

		mScenarioText1->setFont((JUTFont*)gpSystemFont);
		mScenarioText2->setFont((JUTFont*)gpSystemFont);

		s16 shineID
		    = SelectMenuEpisodeShineID(SMS_getShineStage(mStage), mSelectedShine, false);

		strncpy(mScenarioText1->getStringPtr(),
		        ({ typedef __typeof__(SMSGetMessageData(mScenarioBmg2,
		                          (u16)SMS_getNormalStage(shineID))) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8017539C); sms_mod_t_ ? (SMS_MOD_GPR(31, ((char*)(this) + 0x0)), ((__typeof__(static_cast<sms_mod_r_ (*)(void*, u32)>(&SMSGetMessageData)))sms_mod_t_)(mScenarioBmg2,
		                          (u16)SMS_getNormalStage(shineID))) : SMSGetMessageData(mScenarioBmg2,
		                          (u16)SMS_getNormalStage(shineID)); }),
		        127);
	}
}

#ifdef TARGET_PC
// Code mods read this object's copies of the shine tables by their retail
// addresses (platform/mods/eclipse/rawdata.cpp).
extern "C" const u8* const* const sms_port_selectShineConvTable    = scShineConvTable;
extern "C" const u8* const* const sms_port_selectEtcShineConvTable = scEtcShineConvTable;
extern "C" const u32* const sms_port_selectScenarioNameTable       = scScenarioNameTable;
extern "C" const u32* const sms_port_selectNormalStageTable        = scNormalStageTable;
#endif

void TSelectMenu::startMove()
{
	s32 padding[4];
	JPAEmitterManager* emitter = mSelectDir->unk30;
	mSelectShineMgr->initData(mShineUnlockStates, mNumUnlockedShines,
	                          mSelectedShine, emitter);
	mSelectShineMgr->mShines[mSelectedShine]->mSpinning = true;
}


static inline s32 fadeOutArrow(J2DPane* arrow, s32 alpha)
{
	alpha -= PORT_SELECT_STEP(4);
	if (alpha < 0) {
		alpha = 0;
		arrow->hide();
	}
	return alpha;
}

// perform expands two inline members, update() and draw(): retail's stack
// objects for the whole switch are laid out as one inlined callee's
// (temporaries and locals in reverse source order, draw's J2DOrthoGraph
// lowest), and the calls one level down (SMS_getShineID, TColor::set) stay
// out of line. The shine-select, arrow and letterbox-fade blocks are written
// out in update(); as separate inlines at depth 2 they would not be expanded.
// TODO: every stack object is in retail's order, but the frame is 0x98 short
// (0x718 vs 0x7b0): retail has 8 more bytes of update() locals between each
// pair of banner-case `bounds`, 0x10 more temporaries between the letterbox
// TColors and the JUTPoints, and 0x70 more below draw's J2DOrthoGraph.
#ifdef TARGET_PC
// update()'s shine-select blocks (retail's selectPrev and selectNext) call
// this object's SMS_getShineID copy.
#define SMS_getShineID SelectMenuShineID
#endif
inline void TSelectMenu::update()
{
	switch (mMenuState) {
	case LETTERBOX_ANIMATION: {
		bool updated = true;

		// Animate the letterbox bars.
		updated &= mLetterBoxTop->update();
		updated &= mLetterBoxBottom->update();

		if (updated || mLetterboxAnimFrame > (s32)(20 * mRcpAnmFrameRate)) {
			// Slide the stage banner from the right side of the screen to
			// the left.
			mStageBannerPane->getPane()->show();
			mStageBannerPane->setPaneOffset(
			    20 * mRcpAnmFrameRate, 0, 0,
			    601 - mStageBannerPane->mInitialBounds.x1, 0.0f);
			mMenuState = STAGE_BANNER_SLIDE;
		}

		mLetterboxAnimFrame++;
	} break;
	case STAGE_BANNER_SLIDE: {
		bool updated = true;

		// Animate the letterbox bars.
		updated &= mLetterBoxTop->update();
		updated &= mLetterBoxBottom->update();

		// Animate the stage banner.
		updated &= mStageBannerPane->update();

		if (updated) {
			// Squash the stage banner on the left side of the screen.
			JUTRect bounds = mStageBannerText->getPane()->getBounds();
			s32 time       = 15.0f * mRcpAnmFrameRate;
			mStageBannerText->setPanePosition(
			    time, JUTPoint(0, 0), JUTPoint(0, -6), JUTPoint(0, -10));
			mStageBannerText->setPaneSize(time, JUTPoint(0, 0),
			                              JUTPoint(-110, 12),
			                              JUTPoint(-160, 20));
			mStageBannerShadow->setPanePosition(
			    time, JUTPoint(0, 0), JUTPoint(0, -6), JUTPoint(0, -10));
			mStageBannerShadow->setPaneSize(time, JUTPoint(0, 0),
			                                JUTPoint(-110, 12),
			                                JUTPoint(-160, 20));
			mMenuState = STAGE_BANNER_SQUASH;
		}
	} break;
	case STAGE_BANNER_SQUASH: {
		bool updated = true;

		// Animate the stage banner.
		updated &= mStageBannerText->update();
		updated &= mStageBannerShadow->update();

		if (updated) {
			// Stretch the stage banner after squash.
			JUTRect bounds = mStageBannerText->getPane()->getBounds();
			s32 time       = 20.0f * mRcpAnmFrameRate;
			mStageBannerText->setPanePosition(
			    time, JUTPoint(0, -10), JUTPoint(0, -6), JUTPoint(0, 4));
			mStageBannerText->setPaneSize(time, JUTPoint(-160, 20),
			                              JUTPoint(-110, 12),
			                              JUTPoint(40, -8));
			mStageBannerShadow->setPanePosition(
			    time, JUTPoint(0, -10), JUTPoint(0, -6), JUTPoint(0, 4));
			mStageBannerShadow->setPaneSize(time, JUTPoint(-160, 20),
			                                JUTPoint(-110, 12),
			                                JUTPoint(40, -8));
			mMenuState = STAGE_BANNER_STRETCH;
		}
	} break;
	case STAGE_BANNER_STRETCH: {
		bool updated = true;

		// Animate the stage banner.
		updated &= mStageBannerText->update();
		updated &= mStageBannerShadow->update();

		if (updated) {
			// "Bounce" banner size back to normal.
			JUTRect bounds = mStageBannerText->getPane()->getBounds();
			s32 time       = 15.0f * mRcpAnmFrameRate;
			mStageBannerText->setPanePosition(
			    time, JUTPoint(0, 4), JUTPoint(0, 3), JUTPoint(0, 0));
			mStageBannerText->setPaneSize(time, JUTPoint(40, -8),
			                              JUTPoint(15, -6), JUTPoint(0, 0));
			mStageBannerShadow->setPanePosition(
			    time, JUTPoint(0, 4), JUTPoint(0, 3), JUTPoint(0, 0));
			mStageBannerShadow->setPaneSize(
			    time, JUTPoint(40, -8), JUTPoint(15, -6), JUTPoint(0, 0));

			mStageName->show();
			mStageName->setAlpha(0);

			mScenarioPane1->getPane()->show();
			mScenarioPane1->getPane()->setAlpha(0);

			mShineList->show();
			mShineList->setAlpha(0);

			mScorePane->show();
			mScorePane->setAlpha(0);

			mMenuState = APPEAR_MENU;
		}
	} break;
	case APPEAR_MENU: {
		bool updated = true;

		// Animate the stage banner.
		updated &= mStageBannerText->update();
		updated &= mStageBannerShadow->update();

		// Fade the stage name in.
		u16 stageAlpha = mStageName->getAlpha();
		stageAlpha += SMSGetAnmFrameRate() * 6.0f;
		if (stageAlpha > 255u) {
			stageAlpha = 255u;
		}
		mStageName->setAlpha(stageAlpha);

		// Fade the shine menu icons, scenario name, and coin counter in.
		s32 menuAlpha = 0;
		if (stageAlpha > 128) {
			s32 curAlpha = mScenarioPane1->getPane()->getAlpha();
			menuAlpha    = SMSGetAnmFrameRate() * 6.0f + curAlpha > 255.0f
			                   ? 255.0f
			                   : SMSGetAnmFrameRate() * 6.0f + curAlpha;

			mScenarioPane1->getPane()->setAlpha(menuAlpha);
			mShineList->setAlpha(menuAlpha);
			mScorePane->setAlpha(menuAlpha);
		}

		if (updated && (menuAlpha == 255)) {
			mMenuState = MENU_INPUT_LOOP;
		}
	} break;
	case WAIT_BEFORE_CLOSE: {
		if (mSelectShineAnimFrame > PORT_SELECT_FRAMES(mWaitBeforeCloseTimer + 1) - 1) {
			mMenuState = CLOSE_MENU;
		}
		mSelectShineAnimFrame++;
	} break;
	case MENU_INPUT_LOOP: {
		if (mGamePad->checkFrameMeaning(0x20)) {
			SMSGetMSound()->startSoundSystemSE(MSD_SE_SY_SHINE_SELECT, 0,
			                                   nullptr, 0);

			JUTRect bounds = mLetterBoxTop->getPane()->getBounds();
			int time = 30.0f * mRcpAnmFrameRate;

			s32 h = 224;
			mLetterBoxTop->setPaneSize(time, bounds.getWidth(), h,
			                           bounds.getWidth(),
			                           bounds.getHeight());

			mLetterBoxTop->setPaneAlpha(
			    time, 255, mLetterBoxTop->getPane()->getAlpha());

			bounds = mLetterBoxBottom->getPane()->getBounds();

			mLetterBoxBottom->setPaneSize(
			    time, bounds.getWidth(), bounds.y2 - 224, bounds.getWidth(),
			    bounds.getHeight());

			mLetterBoxBottom->setPaneOffset(time, 0.0f, 224 - bounds.y1,
			                                0.0f, 0.0f);

			mLetterBoxBottom->setPaneAlpha(
			    time, 255, mLetterBoxBottom->getPane()->getAlpha());

			mSelectDir->changeOrder();
			mSelectShineMgr->startClose();

			JGeometry::TVec3<f32> emitterPos(300.0f, 244.0f, 0.0f);
			JPAEmitterManager* emitter = mSelectDir->unk34;
#ifdef TARGET_PC
			// The words at 0x801736A8, 0x801736B0, 0x801736B4 read
			// mShineUnlockStates through its pointer.
			if (SelectMenuStates(this, 0x801736B0)[mSelectedShine] == 3)
#else
			if (mShineUnlockStates[mSelectedShine] == 3)
#endif
			{
				emitter->createEmitter(emitterPos, 5, nullptr, nullptr);
			} else {
				emitter->createEmitter(emitterPos, 4, nullptr, nullptr);
			}
			emitter->createEmitter(emitterPos, 6, nullptr, nullptr);
			emitter->createEmitter(emitterPos, 7, nullptr, nullptr);
			emitter->createEmitter(emitterPos, 8, nullptr, nullptr);

			mMenuState = DISAPPEAR_MENU;
			break;
		} else if (mGamePad->checkFrameMeaning(0x8)) {
			if (getPrevIndex() != -1) {
				SMSGetMSound()->startSoundSystemSE(MSD_SE_SY_SHINE_CURSOR,
				                                   0, nullptr, 0);

				u8 prevIndex = getPrevIndex();
				mSelectShineMgr->startDecrease(mSelectedShine - prevIndex);

				mSelectNext = false;

				mScenarioPane2->getPane()->show();
				mScenarioPane2->setPaneAlpha(PORT_SELECT_FRAMES(10), 255, 0);
				mScenarioPane2->setPaneOffset(PORT_SELECT_FRAMES(10), -mScenarioPaneDist, 0,
				                              -mScenarioPaneDist * 2, 0);

				mScenarioPane1->getPane()->show();
				mScenarioPane1->setPaneAlpha(PORT_SELECT_FRAMES(10), 0, 255);
				mScenarioPane1->setPaneOffset(PORT_SELECT_FRAMES(10), mScenarioPaneDist, 0, 0,
				                              0);

#ifdef TARGET_PC
				// BetterSunshineEngine (applyMultiDigitEpisodeIndexToUI at retail
				// 0x80173904, in place of this first changeTexture; it reads
				// r31 = this, r23 = prevIndex), and the word at 0x80173908
				// (`b 0x8017395C`) that skips the other three.
				unsigned int sms_mod_w_;
				void* sms_mod_t_ = SMS_MOD_SITE(0x80173904);
				if (sms_mod_t_) {
					SMS_MOD_GPR(31, this);
					SMS_MOD_GPR(23, prevIndex);
					((void (*)())sms_mod_t_)();
				} else
#endif
				mScenarioImg2->changeTexture(
				    mScenarioTex[prevIndex]->getTexInfo(), 0);
#ifdef TARGET_PC
				if (!(sms_mod_t_ && sms_mod_word(0x80173908, &sms_mod_w_))) {
#endif
				mScenarioShadow2->changeTexture(
				    mScenarioTex[prevIndex]->getTexInfo(), 0);
				mScenarioImg1->changeTexture(
				    mScenarioTex[mSelectedShine]->getTexInfo(), 0);
				mScenarioShadow1->changeTexture(
				    mScenarioTex[mSelectedShine]->getTexInfo(), 0);
#ifdef TARGET_PC
				}
				// BetterSunshineEngine (getScenarioNameForSelectScreen at retail
				// 0x8017398C, in place of SMSGetMessageData).
				void* sms_mod_n_ = SMS_MOD_SITE(0x8017398C);
#endif

				strncpy(mScenarioText1->getStringPtr(),
#ifdef TARGET_PC
				        sms_mod_n_ ? SelectMenuScenarioName(this, sms_mod_n_) :
#endif
				        SMSGetMessageData(
				            mScenarioBmg2,
				            (u16)SMS_getNormalStage(SelectMenuEpisodeShineID(
				                SMS_getShineStage(mStage), mSelectedShine,
				                false))),
				        127);

#ifdef TARGET_PC
				// The words at 0x801739B4, 0x801739B8 and 0x801739CC, 0x801739D0
				// (mShineMarks) and 0x801739E4, 0x801739E8 (the manager's mShines).
				SelectMenuMarks(this, 0x801739B4)[mSelectedShine]->mWhite = mMarkCol;
				SelectMenuMarks(this, 0x801739CC)[mSelectedShine]->setAlpha(mMarkAlpha);

				SelectMenuShines(mSelectShineMgr, 0x801739E4)[mSelectedShine]->mSpinning
				    = false;
#else
				mShineMarks[mSelectedShine]->mWhite = mMarkCol;
				mShineMarks[mSelectedShine]->setAlpha(mMarkAlpha);

				mSelectShineMgr->mShines[mSelectedShine]->mSpinning
				    = false;
#endif

				mSelectedShine = prevIndex;

#ifdef TARGET_PC
				// getScenarioNameForSelectScreen at retail 0x80173A24.
				sms_mod_n_ = SMS_MOD_SITE(0x80173A24);
#endif
				strncpy(mScenarioText2->getStringPtr(),
#ifdef TARGET_PC
				        sms_mod_n_ ? SelectMenuScenarioName(this, sms_mod_n_) :
#endif
				        SMSGetMessageData(
				            mScenarioBmg2,
				            (u16)SMS_getNormalStage(SelectMenuEpisodeShineID(
				                SMS_getShineStage(mStage), mSelectedShine,
				                false))),
				        127);

#ifdef TARGET_PC
				// The words at 0x80173A4C, 0x80173A50 and 0x80173A64, 0x80173A68
				// (mShineMarks) and 0x80173A7C, 0x80173A80 (the manager's mShines).
				SelectMenuMarks(this, 0x80173A4C)[mSelectedShine]->mWhite = mSelectedMarkCol;
				SelectMenuMarks(this, 0x80173A64)[mSelectedShine]->setAlpha(mSelectedMarkAlpha);

				SelectMenuShines(mSelectShineMgr, 0x80173A7C)[mSelectedShine]->mSpinning
				    = true;
#else
				mShineMarks[mSelectedShine]->mWhite = mSelectedMarkCol;
				mShineMarks[mSelectedShine]->setAlpha(mSelectedMarkAlpha);

				mSelectShineMgr->mShines[mSelectedShine]->mSpinning
				    = true;
#endif

				if (mNumUnlockedShines > 1) {
					if ((mSelectedShine != 0) && !mArrowL->isVisible()) {
						mArrowL->show();
					}
					if (mSelectedShine != (mNumUnlockedShines - 1)
					    && !mArrowR->isVisible()) {
						mArrowR->show();
					}
				}

				mMenuState = MENU_ANIM_LOOP;
			} else {
				break;
			}
		} else if (mGamePad->checkFrameMeaning(0x10)) {
			if (getNextIndex() != -1) {
				SMSGetMSound()->startSoundSystemSE(MSD_SE_SY_SHINE_CURSOR,
				                                   0, nullptr, 0);

				u8 nextIndex = getNextIndex();
				mSelectShineMgr->startIncrease(nextIndex - mSelectedShine);

				mSelectNext = true;

				mScenarioPane2->getPane()->show();
				mScenarioPane2->setPaneAlpha(PORT_SELECT_FRAMES(10), 255, 0);
				mScenarioPane2->setPaneOffset(PORT_SELECT_FRAMES(10), -mScenarioPaneDist, 0, 0,
				                              0);

				mScenarioPane1->getPane()->show();
				mScenarioPane1->setPaneAlpha(PORT_SELECT_FRAMES(10), 0, 255);
				mScenarioPane1->setPaneOffset(PORT_SELECT_FRAMES(10), -mScenarioPaneDist, 0, 0,
				                              0);

#ifdef TARGET_PC
				// BetterSunshineEngine (applyMultiDigitEpisodeIndexToUI at retail
				// 0x80173C90, in place of this first changeTexture; it reads
				// r31 = this, r23 = nextIndex), and the word at 0x80173C94
				// (`b 0x80173CE8`) that skips the other three.
				unsigned int sms_mod_w_;
				void* sms_mod_t_ = SMS_MOD_SITE(0x80173C90);
				if (sms_mod_t_) {
					SMS_MOD_GPR(31, this);
					SMS_MOD_GPR(23, nextIndex);
					((void (*)())sms_mod_t_)();
				} else
#endif
				mScenarioImg2->changeTexture(
				    mScenarioTex[nextIndex]->getTexInfo(), 0);
#ifdef TARGET_PC
				if (!(sms_mod_t_ && sms_mod_word(0x80173C94, &sms_mod_w_))) {
#endif
				mScenarioShadow2->changeTexture(
				    mScenarioTex[nextIndex]->getTexInfo(), 0);
				mScenarioImg1->changeTexture(
				    mScenarioTex[mSelectedShine]->getTexInfo(), 0);
				mScenarioShadow1->changeTexture(
				    mScenarioTex[mSelectedShine]->getTexInfo(), 0);
#ifdef TARGET_PC
				}
#endif

#ifdef TARGET_PC
				// BetterSunshineEngine (getScenarioNameForSelectScreen at retail
				// 0x80173D18, in place of SMSGetMessageData).
				void* sms_mod_n_ = SMS_MOD_SITE(0x80173D18);
				const char* scenarioName;
				if (sms_mod_n_) {
					scenarioName = SelectMenuScenarioName(this, sms_mod_n_);
				} else {
#endif
				s16 shineID = SelectMenuEpisodeShineID(SMS_getShineStage(mStage),
				                             mSelectedShine, false);
#ifdef TARGET_PC
				scenarioName = SMSGetMessageData(
				    mScenarioBmg2, (u16)SMS_getNormalStage(shineID));
				}
#else
				const char* scenarioName = SMSGetMessageData(
				    mScenarioBmg2, (u16)SMS_getNormalStage(shineID));
#endif

				strncpy(mScenarioText1->getStringPtr(), scenarioName, 127);

#ifdef TARGET_PC
				// The words at 0x80173D40, 0x80173D44 (the manager's mShines) and
				// 0x80173D58, 0x80173D5C and 0x80173D70, 0x80173D74 (mShineMarks).
				SelectMenuShines(mSelectShineMgr, 0x80173D40)[mSelectedShine]->mSpinning
				    = false;
				SelectMenuMarks(this, 0x80173D58)[mSelectedShine]->mWhite = mMarkCol;
				SelectMenuMarks(this, 0x80173D70)[mSelectedShine]->setAlpha(mMarkAlpha);
#else
				mSelectShineMgr->mShines[mSelectedShine]->mSpinning
				    = false;
				mShineMarks[mSelectedShine]->mWhite = mMarkCol;
				mShineMarks[mSelectedShine]->setAlpha(mMarkAlpha);
#endif

				mSelectedShine = nextIndex;

#ifdef TARGET_PC
				// getScenarioNameForSelectScreen at retail 0x80173DB0.
				sms_mod_n_ = SMS_MOD_SITE(0x80173DB0);
#endif
				strncpy(mScenarioText2->getStringPtr(),
#ifdef TARGET_PC
				        sms_mod_n_ ? SelectMenuScenarioName(this, sms_mod_n_) :
#endif
				        SMSGetMessageData(mScenarioBmg2,
				                          (u16)SMS_getNormalStage(SelectMenuEpisodeShineID(
				                              SMS_getShineStage(mStage),
				                              mSelectedShine, false))),
				        127);

#ifdef TARGET_PC
				// The words at 0x80173DD8, 0x80173DDC (the manager's mShines) and
				// 0x80173DF0, 0x80173DF4 and 0x80173E08, 0x80173E0C (mShineMarks).
				SelectMenuShines(mSelectShineMgr, 0x80173DD8)[mSelectedShine]->mSpinning
				    = true;

				SelectMenuMarks(this, 0x80173DF0)[mSelectedShine]->mWhite = mSelectedMarkCol;
				SelectMenuMarks(this, 0x80173E08)[mSelectedShine]->setAlpha(mSelectedMarkAlpha);
#else
				mSelectShineMgr->mShines[mSelectedShine]->mSpinning
				    = true;

				mShineMarks[mSelectedShine]->mWhite = mSelectedMarkCol;
				mShineMarks[mSelectedShine]->setAlpha(mSelectedMarkAlpha);
#endif

				if (mNumUnlockedShines > 1) {
					if ((mSelectedShine != (mNumUnlockedShines - 1))
					    && !mArrowR->isVisible()) {
						mArrowR->show();
					}
					if (mSelectedShine > 0 && !mArrowL->isVisible()) {
						mArrowL->show();
					}
				}

				mMenuState = MENU_ANIM_LOOP;
			} else {
				break;
			}
		}
	}
		// fall through
	case MENU_ANIM_LOOP: {
		if (mNumUnlockedShines > 1) {
			if (mArrowL->isVisible()) {
				s32 x = mArrowAnimPos * 0.5f * SMSGetAnmFrameRate();
				mArrowL->move(mArrowLBounds.x1 - x, mArrowLBounds.y1);
			}

			if (mArrowR->isVisible()) {
				s32 x = mArrowAnimPos * 0.5f * SMSGetAnmFrameRate();
				mArrowR->move(mArrowRBounds.x1 + x, mArrowRBounds.y1);
			}

			if (mArrowAnimDir) {
				mArrowAnimPos++;
				if (mArrowAnimPos > PORT_SELECT_FRAMES(11) - 1) {
					mArrowAnimDir = false;
				}
			} else {
				mArrowAnimPos--;
				if (mArrowAnimPos == 0) {
					mArrowAnimDir = true;
				}
			}

			int alpha = mArrowL->getAlpha();
			if (mSelectedShine == 0) {
				if (alpha != 0) {
					mArrowL->setAlpha(fadeOutArrow(mArrowL, alpha));
				}
			} else {
				if (alpha < mMarkAlpha) {
					s32 next = alpha + PORT_SELECT_STEP(4);
					if (next > mMarkAlpha) {
						next = mMarkAlpha;
					}
					mArrowL->setAlpha(next);
				}
			}

			alpha = mArrowR->getAlpha();
			if (getNextIndex() == -1) {
				if (alpha != 0) {
					alpha -= PORT_SELECT_STEP(4);
					if (alpha < 0) {
						mArrowR->hide();
						alpha = 0;
					}
					mArrowR->setAlpha(alpha);
				}
			} else {
				u8 alphaRef = mMarkAlpha;
				if (alpha < alphaRef) {
					alpha = alpha + PORT_SELECT_STEP(4);
					if (alpha > alphaRef) {
						alpha = alphaRef;
					}
					mArrowR->setAlpha(alpha);
				}
			}
		}

		if (mMenuState != MENU_INPUT_LOOP) {

			bool updated = true;
			updated &= mScenarioPane1->update();
			updated &= mScenarioPane2->update();

			if (updated) {
				mScenarioPane1->getPane()->hide();
				mMenuState = MENU_INPUT_LOOP;
			}
		}
#ifdef TARGET_PC
		// The words at 0x801740B4, 0x801740B8 (and 0x80174108,
		// 0x8017410C below) read mShineMarks through its pointer.
		s32 alpha = SelectMenuMarks(this, 0x801740B4)[mSelectedShine]->getAlpha();
#else
		s32 alpha = mShineMarks[mSelectedShine]->getAlpha();
#endif
		if (mMarkPulseDir) {
			u8 alphaRef = mSelectedMarkAlpha;
			alpha       = alpha + PORT_SELECT_STEP(6);
			if (alpha > alphaRef) {
				mMarkPulseDir = false;
				alpha         = alphaRef;
			}
		} else {
			alpha = alpha - PORT_SELECT_STEP(6);
			if (alpha < 64) {
				mMarkPulseDir = true;
				alpha         = 64;
			}
		}
#ifdef TARGET_PC
		SelectMenuMarks(this, 0x80174108)[mSelectedShine]->setAlpha(alpha);
#else
		mShineMarks[mSelectedShine]->setAlpha(alpha);
#endif

	} break;
	case DISAPPEAR_MENU: {
		bool updated = true;
		s16 alpha    = mStageName->getAlpha() - PORT_SELECT_STEP(16);
		if (alpha <= 0) {
			alpha = 0;
		} else {
			updated = false;
		}
		mStageName->setAlpha(alpha);

		mStageBannerText->getPane()->setAlpha(alpha);

		if (alpha < mStageBannerShadow->getPane()->getAlpha()) {
			mStageBannerShadow->getPane()->setAlpha(alpha);
		}

		mScenarioPane1->getPane()->setAlpha(alpha);
		mScenarioPane2->getPane()->setAlpha(alpha);
		mShineList->setAlpha(alpha);
		mScorePane->setAlpha(alpha);

		updated &= mLetterBoxTop->update();
		updated &= mLetterBoxBottom->update();

		// Fade the letterbox bars to black.
		// TODO: in the first block ours gives var1 r21 and the u8 conversion
		// of var2 r22; retail swaps them (its var1 is colored after the
		// TColor argument bindings, as the second block's IRO-split copy is).
		u32 var1, var2;
		{
			u32 ccol1 = ((J2DPicture*)mLetterBoxTop->getPane())->mCornerColor[0];
			u32 ccol2 = ((J2DPicture*)mLetterBoxTop->getPane())->mCornerColor[2];

			var1 = (ccol1 & 0xFFu) + PORT_SELECT_STEP(16);
			if (var1 > 255u) {
				var1 = 255u;
			} else {
				updated = false;
			}

			var2 = (ccol2 & 0xFFu) + PORT_SELECT_STEP(16);
			if (var2 > 255u) {
				var2 = 255u;
			} else {
				updated = false;
			}

			((J2DPicture*)mLetterBoxTop->getPane())
			    ->setCornerColor(JUtility::TColor(0, 0, 0, var1),
			                     JUtility::TColor(0, 0, 0, var1),
			                     JUtility::TColor(0, 0, 0, var2),
			                     JUtility::TColor(0, 0, 0, var2));
		}
		{
			u32 ccol1 = ((J2DPicture*)mLetterBoxBottom->getPane())->mCornerColor[0];
			u32 ccol2 = ((J2DPicture*)mLetterBoxBottom->getPane())->mCornerColor[2];

			var1 = (ccol1 & 0xFFu) + PORT_SELECT_STEP(16);
			if (var1 > 255u) {
				var1 = 255u;
			} else {
				updated = false;
			}

			var2 = (ccol2 & 0xFFu) + PORT_SELECT_STEP(16);
			if (var2 > 255u) {
				var2 = 255u;
			} else {
				updated = false;
			}

			((J2DPicture*)mLetterBoxBottom->getPane())
			    ->setCornerColor(JUtility::TColor(0, 0, 0, var1),
			                     JUtility::TColor(0, 0, 0, var1),
			                     JUtility::TColor(0, 0, 0, var2),
			                     JUtility::TColor(0, 0, 0, var2));
		}

		if (updated) {
			mMenuState            = WAIT_BEFORE_CLOSE;
			mSelectShineAnimFrame = 0;
		}
	} break;

	case CLOSE_MENU:
		mCloseMenu = true;
		break;

	default:
		break;
	}
}
#ifdef TARGET_PC
#undef SMS_getShineID
#endif

inline void TSelectMenu::draw(JDrama::TGraphics* gfx)
{
	ReInitializeGX();
	SMS_DrawInit();
	J2DOrthoGraph graph(gfx->getViewport());
	graph.setup2D();
	graph.setup2D();
	mMenuScreen->draw(0, 0, &graph);
}

void TSelectMenu::perform(u32 flags, JDrama::TGraphics* gfx)
{
	if (flags & 0x1)
		update();

	if (flags & 0x8) {
		if (mMenuState >= 10 || mMenuState < 0)
			return;

		draw(gfx);
	}
}

s8 TSelectMenu::getNextIndex()
{
	s8 res    = -1;
	u32 index = mSelectedShine;

	if (index >= 8) {
		return -1;
	}

	for (s32 i = index + 1; i < 8; i++) {
		if (mShineUnlockStates[i] == 2 || mShineUnlockStates[i] == 3) {
			res = i;
			break;
		}
	}
	return res;
}

s8 TSelectMenu::getPrevIndex()
{
	s8 res    = -1;
	u32 index = mSelectedShine;

	if (index == 0) {
		return -1;
	}

	for (s32 i = index - 1; i >= 0; i--) {
		if (mShineUnlockStates[i] == 2 || mShineUnlockStates[i] == 3) {
			res = i;
			break;
		}
	}
	return res;
}

void TSelectMenu::startOpenWindow()
{
	if (mCloseMenu == false) {
		mMenuState = LETTERBOX_ANIMATION;
		mStageName->hide();
		mStageBannerPane->getPane()->hide();
		mScenarioPane1->getPane()->hide();
		mShineList->hide();
		mScorePane->hide();

		s32 time = 30.0f * mRcpAnmFrameRate;

		// Set the target positions of the top and bottom letterbox bars.
		JUTRect rect = mLetterBoxTop->getPane()->getBounds();
		mLetterBoxTop->setPaneSize(time, rect.getWidth(), rect.getHeight(),
		                           rect.getWidth(), 0);

		rect = mLetterBoxBottom->getPane()->getBounds();
		mLetterBoxBottom->setPaneSize(time, rect.getWidth(), rect.getHeight(),
		                              rect.getWidth(), 0);
		mLetterBoxBottom->setPaneOffset(time, 0, 0, 0, rect.getHeight());

		// NOTE: the id 0x80010024 lands inside TBeeHive::doWait() in the
		// retail image, so dtk used to turn the target's literal into a
		// relocation and objdiff scored a permanent `~` here. Fixed by the
		// `target: 0x80010000` entry in config/GMSE01/config.yml.
		MSBgm::startBGM(MSD_BGM_SCENARIO_SELECT);
		mLetterboxAnimFrame = 0u;
	}
}

void TSelectMenu::startCloseWindow()
{
	// This function is deadstripped so this a complete guess to make the symbol
	// size match.
	mCloseMenu = false;
}
