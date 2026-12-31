#include <GC2D/ConsoleStr.hpp>
#include <GC2D/BoundPane.hpp>
#include <GC2D/ExPane.hpp>
#include <GC2D/MessageUtil.hpp>
#include <System/Application.hpp>
#include <System/MarDirector.hpp>
#include <GC2D/ShineTable.hpp>
#include <System/FlagManager.hpp>
#include <JSystem/J2D/J2DPicture.hpp>
#include <JSystem/J2D/J2DTextBox.hpp>
#include <JSystem/J2D/J2DScreen.hpp>
#include <JSystem/J2D/J2DOrthoGraph.hpp>
#include <JSystem/JKernel/JKRFileLoader.hpp>
#include <JSystem/JParticle/JPAEmitterManager.hpp>
#include <JSystem/JParticle/JPAEmitter.hpp>
#include <JSystem/JUtility/JUTResFont.hpp>
#include <dolphin/gx/GXCull.h>
#ifdef TARGET_PC
#include <sms_modhook.h>
#endif
#include <stdio.h>

// rogue include needed for matching the .rodata string pool prefix
#include <System/DummyMactorString.hpp>
#include <System/DummyStrings.hpp>
#include <sms_modhook.h>

JUTPoint TConsoleStr::cShineGetRight1(150, -50);
JUTPoint TConsoleStr::cShineGetLeft1(-21, 7);
JUTPoint TConsoleStr::cShineGetRight2(0, 0);
JUTPoint TConsoleStr::cShineGetLeft2(-21, 7);
JUTPoint TConsoleStr::cShineGetRight3(0, 0);
JUTPoint TConsoleStr::cShineGetLeft3(-200, 65);

TConsoleStr::TConsoleStr(const char* name)
    : JDrama::TViewObj(name)
    , unk10(nullptr)
    , unk14(nullptr)
    , unk20(0xB4)
    , unk24(0)
    , unk2A4(0)
    , unk2B4(0)
    , unk2B8(7)
{
}

#ifdef TARGET_PC
// At 120 fps the shared timing helpers use quarter-frame steps and
// four frames per native count; the 60 fps case below uses half steps.
// Port: the stage-entry close wipe starts this many seconds before the intro
// camera ends (TMarDirector compares it against the camera's remaining time).
// The console runs in real time at either frame rate, so with frame_rate = 60
// the lead stays what it is at 30.
#include "port_framerate.h"
f32 TConsoleStr::getWipeCloseTime()
{
	f32 rate = SMSGetVSyncTimesPerSec();
	if (port_high_fps_active)
		rate *= port_frame_scale();
	return 30.0f / rate;
}
#else
f32 TConsoleStr::getWipeCloseTime() { return 30.0f / SMSGetVSyncTimesPerSec(); }
#endif

#ifdef TARGET_PC
// SMS_WIDESCREEN (platform): the displayed width over the GameCube's 4:3, 1
// when off.
extern "C" float port_widescreen;
// sms_gx: draw the following 2D at the 4:3 frame's scale, centred, and past
// its edges (0 goes back).
extern "C" void GXPC_SetWide2D(int on);

// Widescreen: the stage-entry title card's black panes (the bars that close
// over the intro camera, msk1/msk2, and the halves that slide open onto the
// stage, wp_l/wp_r) run on past the 4:3 frame's edges they touch, so with
// GXPC_SetWide2D they cover the wide frame; the halves slide out by their
// widened width. The stage and episode names stay where they are. Run on the
// fresh layout; the panes' TExPanes then start from the widened bounds.
static void ConsoleStrWiden(J2DScreen* screen, TExPane** masks,
                            TExPane** wipes)
{
	J2DPane* root = screen->search('ROOT');
	if (port_widescreen <= 1.0f || root == nullptr)
		return;
	const int w     = screen->getWidth(); // the 4:3 frame (600 x 480)
	const int extra = (int)(w * (port_widescreen - 1.0f) / 2.0f + 0.999f) + 1;
	for (JSUTreeIterator<J2DPane> it = root->getFirstChild();
	     it != root->getEndChild(); ++it) {
		JUTRect& b = it.getObject()->mBounds;
		if (b.x1 <= 0)
			b.x1 -= extra;
		if (b.x2 >= w)
			b.x2 += extra;
	}
	for (int i = 0; i < 2; ++i) {
		masks[i]->mInitialBounds = masks[i]->getPane()->getBounds();
		wipes[i]->mInitialBounds = wipes[i]->getPane()->getBounds();
	}
}
#endif

// ShineTable.hpp indexes with the full u32; retail's expansion here masks to
// u8 before lbzx (clrlwi r0, scenario, 24).
static inline s16 ConsoleStrGetShineID(u32 stage, u32 scenario)
{
	const u8* table;

	if (stage > 9)
		return -1;

	table = scShineConvTable[stage];
	if (table == nullptr)
		return -1;

	return table[(u8)scenario];
}

// Port: the panes 'xx00', 'xx01', ... of one of the shouts, as many as the
// layout has (English: GO! 3, SHINE! 6, TOO BAD! 7; a language pack's up to
// TConsoleStr::cMaxLetters).
static int ConsoleStrLetters(J2DScreen* screen, char a, char b, TBoundPane** panes)
{
	int n = 0;
	while (n < TConsoleStr::cMaxLetters) {
		u32 tag = (u32)a << 24 | (u32)b << 16 | (u32)('0' + n / 10) << 8 | (u32)('0' + n % 10);
		if (!screen->search(tag))
			break;
		panes[n++] = new TBoundPane(screen, tag);
	}
	return n;
}

// Port: where GO!'s letter `i` of `n` flies once it has landed: English's
// three go up-left, up and up-right; longer words spread over the same arc.
static void ConsoleStrGoFlight(int i, int n, JUTPoint& mid, JUTPoint& end)
{
	f32 t  = n > 1 ? (f32)i / (n - 1) : 0.5f;
	f32 x  = t < 0.5f ? -170.0f * (1.0f - 2.0f * t) : 160.0f * (2.0f * t - 1.0f);
	f32 up = 1.0f - (t < 0.5f ? 1.0f - 2.0f * t : 2.0f * t - 1.0f);
	int mx = (int)x, my = (int)(-180.0f - 40.0f * up);
	mid.set(mx, my);
	end.set(mx * 2, my * 2);
}

void TConsoleStr::load(JSUMemoryInputStream& stream)
{
	JKRArchive* arch = SMSSwitch2DArchive("guide", gArBkConsole);
	JDrama::TViewObj::load(stream);
	unk10 = new J2DSetScreen("big_tx_1.blo", arch);
	unk10->setCullBack(GX_CULL_BACK);
	unk14 = new J2DSetScreen("scenario_demo_1.blo", arch);
	unk14->setCullBack(GX_CULL_BACK);

	mGoCount = ConsoleStrLetters(unk10, 'g', 'o', mGoPanes);
	for (int i = 0; i < mGoCount; ++i)
		mGoPanes[i]->getPane()->hide();
	mShineCount = ConsoleStrLetters(unk10, 's', 'g', mShinePanes);
	mMissCount  = ConsoleStrLetters(unk10, 'm', 's', mMissPanes);
	// the original fields, for anything that reads them
	for (int i = 0; i < 3; ++i)
		unk28[i] = i < mGoCount ? mGoPanes[i] : nullptr;
	for (int i = 0; i < 6; ++i)
		unk244[i] = i < mShineCount ? mShinePanes[i] : nullptr;
	for (int i = 0; i < 7; ++i)
		unk25C[i] = i < mMissCount ? mMissPanes[i] : nullptr;

	for (int i = 0; i < 5; ++i) {
		unk278[i] = new TExPane(unk10, 're00' + i);
	}

	unk29C[0] = (J2DTextBox*)unk14->search('\0map');
	SMSMakeTextBuffer(unk29C[0], 0x80);
	unk29C[1] = (J2DTextBox*)unk14->search('stry');
	SMSMakeTextBuffer(unk29C[1], 0x80);

	for (int i = 0; i < 2; ++i) {
		unk28C[i] = new TExPane(unk14, 'msk1' + i);
		unk29C[i]->setFont(gpSystemFont);
	}

	mWipePanes[0] = new TExPane(unk14, 'wp_l');
	mWipePanes[1] = new TExPane(unk14, 'wp_r');
#ifdef TARGET_PC
	ConsoleStrWiden(unk14, unk28C, mWipePanes);
#endif

	u32 uVar1        = SMS_getShineStage(SMSGetMarDirector()->getCurrentMap());
	TFlagManager* fm = TFlagManager::getInstance();
	u32 uVar9        = fm->getFlag(0x40003);
	void* pvVar10    = JKRGetResource("/common/2d/stagename.bmg");
	unk29C[0]->setString(({ typedef __typeof__(SMSGetMessageData(pvVar10, uVar1)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80172704); sms_mod_t_ ? ((__typeof__(static_cast<sms_mod_r_ (*)(void*, u32)>(&SMSGetMessageData)))sms_mod_t_)(pvVar10, uVar1) : SMSGetMessageData(pvVar10, uVar1); }));

	if (SMSGetMarDirector()->getCurrentMap() != 15) {
		void* pvVar10 = JKRGetResource("/common/2d/scenarioname.bmg");

		s16 uVar2 = ConsoleStrGetShineID(uVar1, uVar9);

		const void* puVar15;
#ifdef TARGET_PC
		// BetterSunshineEngine: the word at 0x80172734 (`b 0x801727A0`)
		// goes straight to the scenario-name call, past the null and id
		// checks; that call is loadScenarioNameFromBMG at retail 0x801727A0
		// (r3 = the bmg; it looks the name up itself).
		unsigned int sms_mod_w_;
		void* sms_mod_t_ = SMS_MOD_SITE(0x801727A0);
		if (sms_mod_t_ && sms_mod_word(0x80172734, &sms_mod_w_))
			puVar15 = ((const char* (*)(void*))sms_mod_t_)(pvVar10);
		else
#endif
		if (pvVar10 == nullptr || uVar2 == -1)
			puVar15 = "";
		else
			puVar15 =
#ifdef TARGET_PC
			    sms_mod_t_ ? ((const char* (*)(void*))sms_mod_t_)(pvVar10) :
#endif
			    SMSGetMessageData(
			    pvVar10, (u16)SMS_getNormalStage(uVar2));

#ifdef TARGET_PC
		// MSL's printf prints a null %s as nothing, the host's as "(null)";
		// BetterSunshineEngine's scenario name (above) is null for an area
		// it has no scenarios for, Delfino Plaza among them.
		if (puVar15 == nullptr)
			puVar15 = "";
#endif
		snprintf(unk29C[1]->getStringPtr(), 0x80, "%s", puVar15);
	}
}

static inline JPABaseEmitter** ConsoleStrEmitters(TConsoleStr* p)
{
	JPABaseEmitter** emitters = p->mGoEmitters;
	return emitters;
}

void TConsoleStr::loadAfter()
{
	JDrama::TViewObj::loadAfter();
	for (int i = 0; i < cMaxLetters; ++i)
		ConsoleStrEmitters(this)[i] = nullptr;
}

// An inline level: retail lays trail/bounds/shrunk out ascending, as an
// expanded callee's objects, not as perform's own named block.
static inline void drawGoTrail(TConsoleStr* self, int i)
{
	int trail[3] = { 4, 10, 20 };

	u8 alpha       = self->mGoPanes[i]->getPane()->getAlpha();
	u8 fadedAlpha  = alpha;
	JUTRect bounds = self->mGoPanes[i]->getPane()->getBounds();

	for (int j = 0; j < 3; ++j) {
		int slot = trail[j];
		JUTPoint& pt = self->mGoTrail[i][slot];
		if (pt.x != 0) {
			fadedAlpha = fadedAlpha * 0.7f;
			self->mGoPanes[i]->getPane()->setAlpha(fadedAlpha);
			self->mGoPanes[i]->getPane()->resize(
			    bounds.getWidth() - slot * 3,
			    bounds.getHeight() - slot * 3);

			JUTRect shrunk = self->mGoPanes[i]->getPane()->getBounds();
			((J2DPicture*)self->mGoPanes[i]->getPane())
			    ->draw(pt.x, pt.y,
			           shrunk.getWidth(), shrunk.getHeight(), false,
			           false, false);
		}
	}

	self->mGoPanes[i]->getPane()->setAlpha(alpha);
	self->mGoPanes[i]->getPane()->resize(bounds.getWidth(),
	                            bounds.getHeight());
}

// TODO: the trail test's `bne next; beq skip` pair and `&pt` computed before
// the load are missing (bool/else/continue/pointer/raw spellings inert; only a
// raw test and raw .y with pt.x scores higher); frame 0x2e8 vs 0x300, the trail
// block sitting below the J2DOrthoGraph instead of above it.
// The wipe loop indexes mWipePanes, so the two wipe panes are one array.
void TConsoleStr::perform(u32 cue, JDrama::TGraphics* graphics)
{
	if (cue & CUE_MOVE) {
		if (gpMarDirector->mState != 5) {
			bool bVar6 = false;

			switch (unk2B4) {
			case 1:
				bVar6 = processGo(unk18);
				break;

			case 2:
				if (unk18 == unk20) {
					mShinePanes[0]->setPanePosition(0x28, cShineGetRight1,
					                           cShineGetLeft1, cShineGetLeft1);
					mShinePanes[0]->getPane()->show();
				} else if (unk18 > unk20) {
					bVar6 = processShineGet((unk18 - unk20) * 2.0f);
				}
				break;

			case 3:
				bVar6 = processMiss(unk18 * 2.0f);
				break;

			case 4:
				bVar6 = processScenario(unk18);
				break;

			case 5:
				bVar6 = processReady(unk18 * 2.0f);
				if (unk18 >= 60.0f) {
					if (unk18 == 60.0f) {
						for (int i = 0; i < mGoCount; ++i) {
							mGoPanes[i]->getPane()->hide();
							mGoPanes[i]->getPane()->setAlpha(0xff);
						}
					}
					bVar6 &= processGo(unk18 - 60.0f);
				}
				break;
			}

			if (unk2B8 == 2) {
				bool uVar13 = true;

				for (int i = 0; i < 2; ++i) {
					uVar13 &= unk28C[i]->update();
					unk29C[i]->setAlpha(0xff
					                    - unk28C[i]->getPane()->getAlpha());
				}

				if (uVar13) {
					unk2B8 = 3;
					unk18  = 0.0f;
				}
			} else if (unk2B8 == 8) {
				bool uVar13 = true;

				for (int i = 0; i < 2; ++i)
					uVar13 &= unk28C[i]->update();

				if (uVar13) {
					unk2B8 = 3;
					unk18  = 0.0f;
				}
			} else if (unk2B8 == 5) {
				bool uVar13 = true;
				for (int i = 0; i < 2; ++i)
					uVar13 &= mWipePanes[i]->update();
				if (uVar13) {
					unk2B8 = 6;
					bVar6  = true;
					mWipePanes[0]->getPane()->hide();
					mWipePanes[1]->getPane()->hide();
				}
			} else if (unk2B8 == 3) {
				unk18 += 1.0f;
				if (unk18 > 60.0f) {
					unk18  = 0.0f;
					unk2B8 = 4;
				}
			} else if (unk2B8 == 1) {
				if (unk2A4 != 0)
					startCloseWipe(false);
			}

			if (bVar6)
				unk2B4 = 0;

			unk18 += 0.5f;
		}

		// The "GO!" emitters are paused while the game is paused.
		if (!unk2A5 && gpMarDirector->mState != 4) {
			for (int i = 0; i < mGoCount; ++i)
				if (mGoEmitters[i])
					mGoEmitters[i]->stopCreateParticle();

			unk2A5 = true;
		}

		if (unk2A5 && gpMarDirector->mState == 4) {
			for (int i = 0; i < mGoCount; ++i)
				if (mGoEmitters[i])
					mGoEmitters[i]->playCreateParticle();

			unk2A5 = false;
		}
	}

	if ((cue & CUE_DRAW) && unk2B4 != 0) {
		const JDrama::TRect& rect = graphics->getScissor();

		J2DOrthoGraph local_1a0(graphics->getViewport());
		local_1a0.setup2D();

		if (unk2B4 == 1 && unk18 > 60.0f) {
			for (int i = 0; i < mGoCount; ++i)
				drawGoTrail(this, i);
		}

		local_1a0.setup2D();
		if (unk2B4 == 4) {
#ifdef TARGET_PC
			GXPC_SetWide2D(1);
			unk14->draw(0, 0, &local_1a0);
			GXPC_SetWide2D(0);
#else
			unk14->draw(0, 0, &local_1a0);
#endif
		} else {
			unk10->draw(0, 0, &local_1a0);
		}

		local_1a0.setup2D();
		graphics->setScissor(rect);
	}
}

void TConsoleStr::startAppearReady()
{
#ifdef TARGET_PC
	// Eclipse (generic.cpp): the `cmpwi r0, 1` word at 0x80171C30 and the
	// `li r0, 1` word at 0x80171C38 take other immediates.
	if (unk2B4 == (s16)SMS_MOD_WORD(0x80171C30, 0x2C000001))
		return;

	unk2B4 = (s16)SMS_MOD_WORD(0x80171C38, 0x38000001);
#else
	if (unk2B4 == 1)
		return;

	unk2B4 = 1;
#endif
	unk18  = 0.0f;
	unk2A5 = 0;
	for (int i = 0; i < mGoCount; ++i) {
		mGoPanes[i]->unk0->hide();
		mGoPanes[i]->unk0->mAlpha = 0xff;
	}
}

void TConsoleStr::startAppearGo()
{
	if (unk2B4 == 1)
		return;

	unk2B4 = 1;
	unk18  = 0.0f;
	unk2A5 = 0;
	for (int i = 0; i < mGoCount; ++i) {
		mGoPanes[i]->getPane()->hide();
		mGoPanes[i]->getPane()->setAlpha(0xff);
	}
}

void TConsoleStr::startAppearShineGet()
{
	if (unk2B4 != 0)
		return;

	unk2B4 = 2;
	unk18  = 0.0f;
	unk24  = 0;
}

void TConsoleStr::startAppearMiss()
{
	if (unk2B4 == 3)
		return;

	if (unk2B4 == 1) {
		for (int i = 0; i < mGoCount; ++i)
			mGoPanes[i]->getPane()->hide();
	}

	unk2B4 = 3;
	unk18  = 0.0f;

	for (int i = 0; i < mMissCount; ++i) {
		mMissPanes[i]->getPane()->hide();
		mMissPanes[i]->getPane()->setAlpha(0);
	}

	mMissPanes[0]->setPanePosition(0x28, JUTPoint(0, -270), JUTPoint(0, -270),
	                           JUTPoint(0, 30));

	mMissPanes[0]->getPane()->show();
}

void TConsoleStr::startAppearScenario()
{
	if (unk2B4 != 0)
		return;

	unk2B4 = 4;
	unk2B8 = 0;
	unk18  = 0.0f;
	unk1C  = -200;

	for (int i = 0; i < 2; ++i) {
		unk29C[i]->setAlpha(0);
		unk28C[i]->getPane()->show();
	}

	unk28C[0]->setPaneOffset(0x1E, 0.0f, 0.0f, 0.0f,
	                         -(unk28C[0]->getInitialBounds().y2 + 1));
	unk28C[1]->setPaneOffset(0x1E, 0.0f, 0.0f, 0.0f,
	                         465 - unk28C[1]->getInitialBounds().y1);
}

bool TConsoleStr::processReady(int param_1)
{
	bool result = false;

	for (int i = 0; i < 5; ++i) {
		if (param_1 == i * 10) {
			JUTRect rect = unk278[i]->getPane()->getBounds();
			int w        = rect.getWidth();
			int h        = rect.getHeight();
			unk278[i]->setCenteredSize(0x1E, w, h, w + 80, h + 80);
			unk278[i]->getPane()->show();
			unk278[i]->getPane()->setAlpha(0);
		} else if (param_1 < i * 10 + 30) {
			unk278[i]->update();
			u16 alpha = unk278[i]->getPane()->getAlpha();
			alpha += 9;
			if (alpha > 0xFF)
				alpha = 0xFF;
			unk278[i]->getPane()->setAlpha(alpha);
		} else if (param_1 >= i * 10 + 130) {
			if (param_1 == i * 10 + 130) {
				JUTRect rect = unk278[i]->getPane()->getBounds();
				int w        = rect.getWidth();
				int h        = rect.getHeight();
				unk278[i]->setCenteredSize(0x1E, w - 20, h - 20, w, h);
			} else if (param_1 < i * 10 + 160) {
				unk278[i]->update();
				J2DPane* pane = unk278[i]->getPane();
				s16 alpha     = pane->getAlpha();
				alpha -= 9;
				if (alpha < 0)
					alpha = 0;
				pane->setAlpha(alpha);
			} else if (i == 4) {
				result = true;
			}
		}
	}

	return result;
}

extern JPAEmitterManager* gpEmitterManager4D2;

// Emits a particle at the centre of a rectangle.
static inline void EmitAtRectCentre(const JUTRect& rect, s32 id)
{
	JGeometry::TVec3<f32> pos(rect.x1 + rect.getWidth() * 0.5f,
	                          rect.y1 + rect.getHeight() * 0.5f, 0.0f);
	JPAEmitterManager* manager = gpEmitterManager4D2;
	manager->createEmitter(pos, id, nullptr, nullptr);
}

// TODO: the frame is 0x30 short, all in the dead low region below the
// setPanePosition points; the 95.0f branch also swaps r28/r29 (the 0x4330
// conversion constant and the unk34 row base). The 0x1FD emitter pos spellings
// (swapped sum, 0.5f first, set(), / 2.0f) are inert.
bool TConsoleStr::processGo(f32 param_1)
{
	bool result = false;

	if (param_1 < 90.0f) {
		// English's letters start 10 frames apart; a longer word's closer
		// together, so that its last one still lands before frame 90.
		int step = mGoCount <= 3 ? 10 : (20 / (mGoCount - 1) > 2 ? 20 / (mGoCount - 1) : 2);
		for (int i = 0; i < mGoCount; ++i) {
			if (param_1 == i * step) {
				mGoPanes[i]->setPanePosition(0x28, JUTPoint(0, 60),
				                          JUTPoint(0, -40), JUTPoint(0, -40));
				mGoPanes[i]->getPane()->show();
			}
		}

		for (int i = 0; i < mGoCount; ++i) {
			JUTRect rect = mGoPanes[i]->getPane()->getBounds();
			if (mGoPanes[i]->update()) {
				// The test is on TBoundPane's own target rect, not on the
				// pane's bounds: the ROM reads +0x14/+0x18 off the
				// TBoundPane itself.
				bool landed
				    = mGoPanes[i]->unk14.x == 0 && mGoPanes[i]->unk14.y == 0;
				if (!landed) {
					mGoPanes[i]->setPanePosition(0x1E, JUTPoint(0, -40),
					                          JUTPoint(0, -40),
					                          JUTPoint(0, 0));
				}
			}
		}
	} else if (param_1 < 95.0f) {
		// nothing: the letters hold still for five frames
	} else {
		if (95.0f == param_1) {
			// The three letters fly apart, each trailing a particle emitter.
			for (int i = 0; i < mGoCount; ++i) {
				JUTPoint mid, end;
				ConsoleStrGoFlight(i, mGoCount, mid, end);
				mGoPanes[i]->setPanePosition(0x50, JUTPoint(0, 0), mid, end);
			}

			for (int i = 0; i < mGoCount; ++i) {
				for (int j = 0; j < 16; ++j) {
					JUTRect global = mGoPanes[i]->getPane()->getGlobalBounds();
					mGoTrail[i][j].set(global.x1, global.y1);
				}

				JUTRect rect = mGoPanes[i]->getPane()->getBounds();
				EmitAtRectCentre(rect, 0x1FD);
				mGoEmitters[i] = gpEmitterManager4D2->unkC8[0][0];
			}
		} else if (param_1 < 175.0f) {
			// Every other frame the trail shifts one slot down and the current
			// global position is pushed in at the front.
			int frame = param_1;

			for (int i = 0; i < mGoCount; ++i) {
				int alpha = mGoPanes[i]->getPane()->getAlpha() - 4;
				if (alpha < 0)
					alpha = 0;

				JUTRect global = mGoPanes[i]->getPane()->getGlobalBounds();
				mGoPanes[i]->getPane()->setAlpha(alpha);
#ifdef TARGET_PC
				// Port: the letters grow to their global bounds plus two on
				// every movement tick, but the global bounds are only updated
				// when a frame is drawn: once in four ticks at 30 fps, every
				// tick at 120. They grew two or four times as fast at 60/120
				// fps and kept the excess after the shrink at 175, so every
				// later GO! (Eclipse's race starts) was drawn that much bigger.
				// Grow once per native frame.
				if (port_native_frame_step(gpMarDirector->unk5C))
#endif
				mGoPanes[i]->getPane()->resize(global.getWidth() + 2,
				                            global.getHeight() + 2);

				JGeometry::TVec3<f32> pos(global.x1 + global.getWidth() * 0.5f,
				                          global.y1 + global.getHeight() * 0.5f,
				                          0.0f);
				mGoEmitters[i]->setGlobalTranslation(pos);

				mGoPanes[i]->update();

				if (frame % 2 == 0) {
					for (int j = 14; j >= 0; --j)
						mGoTrail[i][j + 1] = mGoTrail[i][j];

					mGoTrail[i][0].set(global.x1, global.y1);
				}
			}
		} else if (param_1 == 175.0f) {
			for (int i = 0; i < mGoCount; ++i) {
				JUTRect rect = mGoPanes[i]->getPane()->getBounds();
				mGoPanes[i]->getPane()->resize(rect.getWidth() - 80,
				                            rect.getHeight() - 80);
			}
		} else {
			for (int i = 0; i < mGoCount; ++i) {
				mGoPanes[i]->getPane()->hide();
				if (mGoEmitters[i])
					mGoEmitters[i]->stopCreateParticle();
#ifdef TARGET_PC
				// Port: perform restarts every GO! emitter it holds when a
				// pause ends, so a finished one would sparkle on where its
				// letter flew off for the rest of the stage.
				mGoEmitters[i] = nullptr;
#endif
			}

			result = true;
		}
	}

	return result;
}

// TODO: instructions exact (the named manager fixed the conversion schedule);
// frame 0x158 vs 0x168: one dead word between the first vec and the second
// rect plus three below the second vec (c-e1). A TU-local manager accessor
// adds one bottom word per site (0x160) and is not landed.
bool TConsoleStr::processShineGet(int param_1)
{
	bool result = true;

	for (int i = 0; i < mShineCount; ++i) {
		if (param_1 == 6 * i) {
			mShinePanes[i]->getPane()->show();
			mShinePanes[i]->setPanePosition(0x28, cShineGetRight1, cShineGetLeft1,
			                           cShineGetLeft1);
			JUTRect local_74 = mShinePanes[i]->getPane()->getBounds();
			EmitAtRectCentre(local_74, 0x1FE);
		}

		if (param_1 == i * 6 + 40) {
			mShinePanes[i]->setPanePosition(0x14, cShineGetLeft2, cShineGetLeft2,
			                           cShineGetRight2);
		}

		if (param_1 == i * 6 + 60) {
			JUTRect local_94 = mShinePanes[i]->getPane()->getBounds();
			EmitAtRectCentre(local_94, 0x1FF);
		}

		if (param_1 == i * 6 + 200) {
			mShinePanes[i]->setPanePosition(0x28, cShineGetRight3, cShineGetRight3,
			                           cShineGetLeft3);
		}

		if (param_1 < i * 6 + 40) {
			u16 alpha = mShinePanes[i]->getPane()->getAlpha();
			alpha += 7;
			if (alpha > 0xff)
				alpha = 0xff;
			mShinePanes[i]->getPane()->setAlpha(alpha);
		}

		if (param_1 > i * 6 + 200) {
			s16 alpha = mShinePanes[i]->getPane()->getAlpha();
			alpha -= 7;
			if (alpha < 0)
				alpha = 0;
			mShinePanes[i]->getPane()->setAlpha(alpha);
		}

		if (mShinePanes[i]->update()) {
			if (param_1 > i * 6 + 280) {
				mShinePanes[i]->getPane()->hide();
				result &= true;
			} else {
				result = 0;
			}
		} else {
			result = 0;
		}
	}

	return result;
}

// TODO: instructions exact with the named vec and manager; frame 0x190 vs
// 0x1a0 (the unnamed vec was 0x198 but misschedules the conversions). A
// TU-local manager accessor gives 0x198; a `PaneCentre(JUTRect)` helper
// returning the vec landed the frame at the old schedule (95.4).
// EmitAtRectCentre at all four emitter sites takes slots here (99.6 -> 99.8)
// but no frame; named int width/height inside it or in the caller, the
// centre passed as two floats, and a J2DPane-taking level are inert (c-hs4).
bool TConsoleStr::processMiss(int param_1)
{
	bool result = true;

	for (int i = 0; i < mMissCount; ++i) {
		if (param_1 == i * 10) {
			mMissPanes[i]->getPane()->show();
			mMissPanes[i]->setPanePosition(0x3C, JUTPoint(0, -270),
			                           JUTPoint(0, -270), JUTPoint(0, 30));
		}

		if (param_1 == i * 10 + 1) {
			JUTRect local_9c = mMissPanes[i]->getPane()->getBounds();
			EmitAtRectCentre(local_9c, 0x1F9);
		}

		if (param_1 == i * 10 + 60) {
			mMissPanes[i]->getPane()->mRotation = 0.0f;
			mMissPanes[i]->setPanePosition(0x28, JUTPoint(0, 30), JUTPoint(0, -80),
			                           JUTPoint(0, -80));
		}

		if (param_1 == i * 10 + 100) {
			mMissPanes[i]->setPanePosition(0x28, JUTPoint(0, -80), JUTPoint(0, -80),
			                           JUTPoint(0, 0));
		}

		if (param_1 == i * 10 + 300) {
			mMissPanes[i]->setPanePosition(0x1E, JUTPoint(0, 0), JUTPoint(0, 0),
			                           JUTPoint(0, 150));
		}

		if (param_1 < i * 10 + 60) {
			u16 alpha = mMissPanes[i]->getPane()->getAlpha();
			alpha += 12;
			if (alpha > 0xff)
				alpha = 0xff;
			mMissPanes[i]->getPane()->setAlpha(alpha);
		}

		if (mMissPanes[i]->update()) {
			if (param_1 > i * 10 + 360) {
				mMissPanes[i]->getPane()->hide();
				result &= true;
			} else {
				result = false;
			}
		} else {
			if (param_1 < i * 10 + 60) {
				mMissPanes[i]->getPane()->mRotation = (i * 10 - param_1) * 6;
			}

			result = false;
		}
	}

	return result;
}

bool TConsoleStr::processScenario(int)
{
	if (unk2B8 > 0 && unk2B8 != 7)
		return 0;

	bool uVar2 = true;
	uVar2 &= unk28C[0]->update();
	uVar2 &= unk28C[1]->update();

	unk1C += 2;

	if (unk1C > 355) {
		unk1C = 355;
		uVar2 &= true;
	} else {
		uVar2 = false;
	}

	int alpha = unk1C > 100 ? unk1C - 100 : 0;

	unk29C[0]->setAlpha(alpha);
	unk29C[1]->setAlpha(alpha);
	if (uVar2)
		unk2B8 = 1;

	return false;
}

// TODO: retail's frame is 0x40 larger (low region, plus a 4-byte gap between
// the two branches' rects), and it adds 224 to a run-time 465 - y1 where this
// spelling folds 224 + 465 into one subfic. `centerY + (465 - y1)` and
// `465 - y1 + centerY` emit the addi but reschedule (97.8); a shared named
// `465 - y1` local for the offset and size is worse (95.1).
void TConsoleStr::startCloseWipe(bool param_1)
{
	if (param_1) {
		unk28C[0]->getPane()->show();
		unk28C[1]->getPane()->show();
		unk29C[0]->hide();
		unk29C[1]->hide();

		// centerY has to be a local declared after the bounds copy: the ROM
		// converts it to float at run time rather than folding a 224.0f
		// constant, and the other branch computes 464 - centerY.
		JUTRect rect = unk28C[0]->getPane()->getBounds();
		int centerY  = 224;
		unk28C[0]->setPaneSize(0x2D, rect.getWidth(), centerY, rect.getWidth(),
		                       0);
		unk28C[0]->setPaneAlpha(0x2D, 255, 0);

		rect = unk28C[1]->getPane()->getBounds();
		unk28C[1]->setPaneOffset(0x2D, 0, 224 - rect.y1, 0,
		                         465 - unk28C[1]->getInitialBounds().y1);
		unk28C[1]->setPaneSize(
		    0x2D, rect.getWidth(),
		    centerY + 465 - unk28C[1]->getInitialBounds().y1, rect.getWidth(),
		    0);
		unk28C[1]->setPaneAlpha(0x2D, 255, 0);

		unk2B8 = 8;
		unk2B4 = 4;
		unk2A4 = 1;
	} else if (unk2B8 != 1) {
		unk2A4 = 1;
	} else {
		unk2B8 = 2;

		JUTRect rect = unk28C[0]->getPane()->getBounds();
		int centerY  = 224;
		unk28C[0]->setPaneSize(0x2D, rect.getWidth(), centerY,
		                       rect.getWidth(), rect.getHeight());
		unk28C[0]->setPaneAlpha(0x2D, 255, unk28C[0]->getPane()->getAlpha());

		rect = unk28C[1]->getPane()->getBounds();
		unk28C[1]->setPaneOffset(0x2D, 0, 224 - rect.y1, 0, 0);
		unk28C[1]->setPaneSize(0x2D, rect.getWidth(), 464 - centerY,
		                       rect.getWidth(), rect.getHeight());
		unk28C[1]->setPaneAlpha(0x2D, 255, unk28C[1]->getPane()->getAlpha());
	}
}

void TConsoleStr::startOpenWipe()
{
	unk2A4 = 0;
	unk2B8 = 5;
	unk28C[0]->mPane->hide();
	mWipePanes[0]->mPane->show();
	unk28C[1]->getPane()->hide();
	mWipePanes[1]->getPane()->show();

	JUTRect local_3c = mWipePanes[0]->getPane()->getBounds();
	mWipePanes[0]->setPaneOffset(0x1E, -local_3c.getWidth(), 0, 0, 0);
	mWipePanes[0]->setPaneAlpha(30, 100, 255);

	local_3c = mWipePanes[1]->getPane()->getBounds();
	mWipePanes[1]->setPaneOffset(0x1E, local_3c.getWidth(), 0, 0, 0);
	mWipePanes[1]->setPaneAlpha(30, 100, 255);
}
