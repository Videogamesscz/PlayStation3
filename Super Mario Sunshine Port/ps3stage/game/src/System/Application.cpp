#include <System/Application.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <dolphin/types.h>
#include <dolphin/os.h>
#include <dolphin/vi.h>
#include <dolphin/gx.h>
#include <dolphin/card.h>
#include <THPPlayer/THPPlayer.h>
#include <JSystem/JKernel/JKRDvdRipper.hpp>
#include <JSystem/JKernel/JKRDvdAramRipper.hpp>
#include <JSystem/JKernel/JKRExpHeap.hpp>
#include <JSystem/JKernel/JKRAram.hpp>
#include <JSystem/JKernel/JKRAramStream.hpp>
#include <JSystem/JKernel/JKRMemArchive.hpp>
#include <JSystem/JUtility/JUTGamePad.hpp>
#include <JSystem/JUtility/JUTRomFont.hpp>
#include <JSystem/JUtility/JUTDirectPrint.hpp>
#include <JSystem/JUtility/JUTAssert.hpp>
#include <JSystem/ResTIMG.hpp>
#include <JSystem/JMath.hpp>
#include <JSystem/JDrama/JDRDisplay.hpp>
#include <JSystem/JDrama/JDRNameRefGen.hpp>
#include <JSystem/JDrama/JDRVideo.hpp>
#include <JSystem/JAudio/JAInterface/JAIGlobalParameter.hpp>
#include <JSystem/J2D/J2DPrint.hpp>
#include <MarioUtil/RumbleMgr.hpp>
#include <MarioUtil/DrawUtil.hpp>
#include <GC2D/ScrnFader.hpp>
#include <System/MarDirector.hpp>
#include <System/RenderModeObj.hpp>
#include <System/TexCache.hpp>
#include <System/DrawSyncManager.hpp>
#include <System/MarioGamePad.hpp>
#include <System/Resolution.hpp>
#include <System/FlagManager.hpp>
#include <System/TimeRec.hpp>
#include <System/ProcessMeter.hpp>
#include <System/CardManager.hpp>
#include <System/ScenarioArchiveName.hpp>
#include <System/MarNameRefGen.hpp>
#include <System/StageUtil.hpp>
#include <System/GCLogoDir.hpp>
#include <System/MovieDirector.hpp>
#include <System/SelectDir.hpp>
#include <System/MenuDir.hpp>
#include <MSound/MSound.hpp>

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>
#include <System/DummyMactorString.hpp>
#include <System/DummyStrings.hpp>

TMarDirector* gpMarDirector;
MSound* gpMSound;

OSThread gSetupThread;
u8* gpSetupThreadStack;

TCardManager* gpCardManager;
JUTResFont* gpSystemFont;
JUTRomFont* gpRomFont;

static int sGameInit;
static void* arcBufNLogo;
static void* arcBufMario;
#ifdef TARGET_PC
// Code mods (sms_mod/modhooks.h) name this by its retail map name.
#if defined(__APPLE__)
__asm__(".globl _arcBufMario\n.set _arcBufMario, __ZL11arcBufMario");
#else
extern void* portExport_arcBufMario __asm__("arcBufMario") __attribute__((alias("_ZL11arcBufMario")));
#endif
#endif
static void* arcBufCmn;
static void* bufStageArcBin;
static void* spGameHeapBlock;

TARAMBlock gArBkConsole;
TARAMBlock gArBkGuide;

#ifdef TARGET_PC
extern "C" void sms_mod_start(void);
#include "port_ext.h"
// The stage's opening movie (checkAdditionalMovie) was this pass's: the next
// pass loads that stage (port_ext_stage_loading's afterMovie).
static bool portStageMovie;
#endif
#ifdef TARGET_PC
#include <sms_modhook.h>
#include <sms_modhook.h>
#endif
extern "C" void ReInitializeGX();

#ifdef TARGET_PC
// At 120 fps the shared timing helpers use quarter-frame steps and
// four frames per native count; the 60 fps case below uses half steps.
// Port: frame_rate = 60 runs gameplay at one retrace per frame instead of
// two. The game times its animations, fades and menus by
// SMSGetVSyncTimesPerSec, so doubling what it returns keeps them in real
// time; the pieces that count frames instead are adjusted where they are.
// Other directors (logos, menus, movies) stay at 30.
extern "C" int port_frame_rate;
#include "port_framerate.h"
f32 SMSGetVSyncTimesPerSec();
f32 SMSGetAnmFrameRate();

// At 120 fps the shared timing helpers use quarter-frame steps and
// four frames per native count; the 60 fps case below uses half steps.
// Port: TMarioGamePad::reset (in its constructor, at boot, at 30) sets the
// menu auto-repeat to 20 / SMSGetAnmFrameRate() pad reads before the first
// repeat and 6 / SMSGetAnmFrameRate() between repeats, i.e. 1/3 s and 1/10 s
// at 30. The pads are read once per displayed frame, so at 60 a held cursor
// in the pause menu and the talk choices repeated twice as fast. When the
// rate changes, recompute both from the rate in force, as reset() would; a
// held button's count is rescaled rather than restarted.
static void portRescalePadRepeat(JUTGamePad::CButton& button, u32 delay,
                                 u32 rate)
{
	if (button.mRepeatDelay != 0)
		button.mRepeatCount = button.mRepeatCount * delay / button.mRepeatDelay;
	button.mRepeatDelay = delay;
	button.mRepeatRate  = rate;
}

static void portSetPadRepeat(TApplication* app)
{
	u32 delay = port_cvt_fp2unsigned(20.0f / SMSGetAnmFrameRate());
	u32 rate  = port_cvt_fp2unsigned(6.0f / SMSGetAnmFrameRate());
	for (int i = 0; i < 4; ++i) {
		TMarioGamePad* pad = app->mGamePads[i];
		if (pad == nullptr)
			continue;
		portRescalePadRepeat(pad->mButton, delay, rate);
		if (pad->getPortNum() >= 0)
			portRescalePadRepeat(JUTGamePad::mPadButton[pad->getPortNum()],
			                     delay, rate);
	}
}

static void portSetGameplayFrameRate(TApplication* app, bool gameplay)
{
	int was             = port_active_frame_rate;
	port_active_frame_rate = gameplay ? port_frame_rate : 30;
	port_high_fps_active = port_active_frame_rate > 30;
	app->mDisplay->unk4C = port_vi_retrace_multiplier() * 60 / port_active_frame_rate;
	// the root fader outlives directors; it was made with the boot-time rate
	app->mFader->mRate = SMSGetVSyncTimesPerSec();
	if (port_active_frame_rate != was)
		portSetPadRepeat(app);
}

// BetterSunshineEngine replaces proc with its own loop
// (BetterApplicationProcess), which fixup_sources.py has switch the frame
// rate where proc does: 30 for each director, the setting for a stage.
extern "C" void sms_port_set_gameplay_frame_rate(TApplication* app, int gameplay)
{
	portSetGameplayFrameRate(app, gameplay != 0);
}
#endif

f32 SMSGetVSyncTimesPerSec()
{
	f32 result = 60.0f;
	switch (VIGetTvFormat()) {
	case VI_MPAL:
	case VI_NTSC:
	case VI_EURGB60:
		result = 60.0f;
		break;
	case VI_PAL:
		result = 50.0f;
		break;
	}
#ifdef TARGET_PC
	if (port_high_fps_active)
		return result * (port_active_frame_rate / 60);
#endif
	return result / 2.0f;
}

f32 SMSGetAnmFrameRate() { return 60.0f / SMSGetVSyncTimesPerSec(); }

TApplication::TApplication()
    : mSelf(this)
    , mDirector(nullptr)
    , mDisplay(nullptr)
    , unk30(nullptr)
    , unk3C(0)
    , mHeap(nullptr)
    , unk44(0)
    , unk46(0)
{
}

void* SMSLoadArchive(const char* param_1, void* param_2, u32 param_3,
                     JKRHeap* param_4)
{
	if (param_4 == nullptr)
		param_4 = JKRGetCurrentHeap();

	void* result = nullptr;

	// Try to load a compressed version of the archive first
	char compressedArcPath[64];
	strcpy(compressedArcPath, param_1);
	char* loc = strstr(compressedArcPath, ".arc");
	if (loc != nullptr) {
		strcpy(loc, ".szs");
		s32 entryNum = DVDConvertPathToEntrynum(compressedArcPath);
		if (entryNum != -1) {
			result = JKRDvdRipper::loadToMainRAM(
			    compressedArcPath, (u8*)param_2, EXPAND_SWITCH_DECOMPRESS,
			    param_3, param_4, JKRDvdRipper::ALLOC_DIRECTION_FORWARD, 0,
			    nullptr);
		}
	}

	// If that fails, then try to load the uncompressed version
	if (result == nullptr)
		result = JKRDvdRipper::loadToMainRAM(
		    param_1, (u8*)param_2, EXPAND_SWITCH_DEFAULT, param_3, param_4,
		    JKRDvdRipper::ALLOC_DIRECTION_FORWARD, 0, nullptr);

	return result;
}

void SMSLoadArchiveARAM(TARAMBlock* param_1, const char* param_2)
{
	// Try to load a compressed version of the archive first
	char compressedArcPath[64];
	strcpy(compressedArcPath, param_2);
	char* loc = strstr(compressedArcPath, ".arc");
	if (loc != nullptr) {
		strcpy(loc, ".szs");
		s32 entryNum = DVDConvertPathToEntrynum(compressedArcPath);
		if (entryNum != -1) {
			param_1->unk0 = JKRDvdAramRipper::loadToAram(
			    compressedArcPath, 0, EXPAND_SWITCH_DEFAULT, 0, 0);
			param_1->unk4 = true;
		}
	}

	// If that fails, then try to load the uncompressed version
	if (param_1->unk0 == nullptr) {
		param_1->unk0 = JKRDvdAramRipper::loadToAram(
		    (char*)param_2, 0, EXPAND_SWITCH_DEFAULT, 0, 0);
		param_1->unk4 = false;
	}
}

static inline void* SMSMountAramArchiveGetUnkD4()
{
	TMarDirector* director = gpMarDirector;
	void* unkD4            = director->getUnkD4();
	return unkD4;
}

void SMSMountAramArchive(JKRMemArchive* param_1, TARAMBlock& param_2)
{
	if (param_2.unk4) {
		JKRAram::aramToMainRam(param_2.unk0,
		                       (u8*)SMSMountAramArchiveGetUnkD4(), 0, 0,
		                       EXPAND_SWITCH_DECOMPRESS, 0x64000, nullptr, -1,
		                       nullptr);
	} else {
		JKRAram::aramToMainRam(param_2.unk0,
		                       (u8*)SMSMountAramArchiveGetUnkD4(), 0, 0,
		                       EXPAND_SWITCH_DEFAULT, 0, nullptr, -1, nullptr);
	}
	param_1->mountFixed(gpMarDirector->getUnkD4(), MBF_0);
#ifdef TARGET_PC
	// The 2D archives (game_6 and guide) take turns in one buffer, and the
	// screens built from either keep pointers into it. The ARAM copy just
	// put big-endian bytes back, so convert every file again (conversion is
	// idempotent) instead of waiting for fetches that will not come.
	for (u32 i = 0; i < param_1->countFile(); i++)
		if (param_1->getFileAttribute(i) & 1)
			param_1->getIdxResource(i);
#endif
}

JKRArchive* SMSSwitch2DArchive(const char* param_1, TARAMBlock& param_2)
{
	JKRMemArchive* arch = (JKRMemArchive*)JKRFileLoader::getVolume(param_1);
	arch->unmountFixed();
	SMSMountAramArchive(arch, param_2);
	return arch;
}

void* TApplication::setupThreadFuncBoot()
{
	arcBufNLogo = SMSLoadArchive("/data/nintendo.arc", nullptr, 0, nullptr);
	return nullptr;
}

static void* SetupThreadFuncBoot(void* param)
{
	return ((TApplication*)param)->setupThreadFuncBoot();
}

extern void MarErrInit();

// The ROM binds the address of the flag word (`addi r7, r4, 0x81c`) before
// the read-modify-write, which a plain `->unk81C |= 1` does not produce.
static inline u16& ApplicationTimeRecFlags(TTimeRec* rec)
{
	return rec->unk81C;
}

void TApplication::initialize()
{
	OSProtectRange(0, nullptr, 0x80000000, 0);
	OSProtectRange(1, (void*)0x83000000, 0x7d000000, 0);
	OSInitFastCast();
	JKRDvdRipper::setSzpBufferSize(0x1000);
	JKRDvdAramRipper::setSzpBufferSize(0x1000);
	JKRExpHeap::createRoot(1, false);
	JKRExpHeap::create(PORT_HEAP64(0x20000), JKRGetRootHeap(), false)->becomeSystemHeap();
	JKRGetRootHeap()->becomeCurrentHeap();
	DVDInit();
	MarErrInit();
	VIInit();
	JUTGamePad::init();
	GXInit(JKRAllocFromHeap(nullptr, 0x80000, 0x20), 0x80000);
	SMS_ResetTexCacheRegion();
	GXPokeAlphaRead(GX_READ_NONE);
	void* pvVar3 = new (0x20) u8[0xa5000];
	GXRenderModeObj rmode;
	SMSSetupTitleRenderMode(&rmode);
	mDisplay = new JDrama::TDisplay(2, pvVar3, pvVar3, rmode);

	JKRHeap* prevHeap = JKRGetCurrentHeap();

	spGameHeapBlock = new (-0x20) u8[PORT_HEAP64(0x500000)];
	mHeap = JKRExpHeap::create(spGameHeapBlock, PORT_HEAP64(0x500000), JKRGetCurrentHeap(),
	                           true);

	gpRomFont = new JUTRomFont(JKRGetCurrentHeap());
	prevHeap->becomeCurrentHeap();

	JKRAram::create(0xf40000, -1, 8, 8, 8);
	JKRAramStream::setTransBuffer(new (0x20) u8[0x8000], 0x8000, nullptr);
	TDrawSyncManager::start(5, 0x28, 0xf);
	GXSetDrawSyncCallback(&TDrawSyncManager::drawSyncCallback);

	mGamePads[0] = new TMarioGamePad(JUTGamePad::EPort1);
	mGamePads[1] = new TMarioGamePad(JUTGamePad::EPort2);
	mGamePads[2] = new TMarioGamePad(JUTGamePad::EPort3);
	mGamePads[3] = new TMarioGamePad(JUTGamePad::EPort4);

	SMSRumbleMgr = new RumbleMgr(true, true, true, true);
	SMSRumbleMgr->init();
	mFader = new TSmplFader(JUtility::TColor(0, 0, 0, 0xff),
	                        SMSGetVSyncTimesPerSec(), "ルートフェーダー");
	mFader->setDisplaySize(SMSGetGCLogoRenderWidth(),
	                       SMSGetGCLogoRenderHeight());
	TFlagManager::start(JKRGetCurrentHeap());
	TTimeRec::start(0xDFC0);
	ApplicationTimeRecFlags(TTimeRec::instance()) |= 1;
	TDrawSyncManager::smInstance->setCallback(0, 0xDFC0, 0xDFFF,
	                                          TTimeRec::instance());
	mMeter = new TProcessMeter(2);
	srand(OSGetTick());
	gpSetupThreadStack = new (0x20) u8[0x10000];

#ifdef TARGET_PC
	// Code mods start here, with the game's heaps, DVD and GX up and before
	// the boot thread runs (on the GameCube, Kuribo loads them during boot).
	sms_mod_start();
#endif

	mAppState = APP_STATE_BOOT;

	mHeap->becomeCurrentHeap();
	OSCreateThread(&gSetupThread, &SetupThreadFuncBoot, this,
	               gpSetupThreadStack + 0x10000, 0x10000, 0x11, 0);
	OSResumeThread(&gSetupThread);
}

// Heap accessor; inside JKRDvdToMainRam it is the depth-2 level that puts
// one word of setupThreadFuncLogo's frame below the ARAM path buffers.
static inline JKRHeap* ApplicationHeap(const TApplication* p)
{
	return p->mHeap;
}

void* TApplication::setupThreadFuncLogo()
{
	void* arc = nullptr;

	while (!gpMSound->checkWaveOnAram(MS_WAVE_UNK0))
		OSYieldThread();
	while (!gpMSound->checkWaveOnAram(MS_WAVE_UNK210))
		OSYieldThread();

#ifdef TARGET_PC
	// Eclipse (words at retail 0x802A7148, 0x802A71A8): in the inlined
	// SMSLoadArchive, `beq` after the .szs lookup becomes `b 0x802A71A0`, so
	// neither archive is loaded and r29 takes the lookup's entry number;
	// the store of the result to arcBufMario is a nop.
	unsigned int sms_mod_w_;
	if (sms_mod_word(0x802A7148, &sms_mod_w_) && sms_mod_w_ == 0x48000058)
		arc = (void*)(intptr_t)DVDConvertPathToEntrynum("/data/mario.szs");
	else
		arc = SMSLoadArchive("/data/mario.arc", nullptr, 0, JKRGetRootHeap());
	if (SMS_MOD_WORD(0x802A71A8, 0) != 0x60000000)
		arcBufMario = arc;
#else
	arc = SMSLoadArchive("/data/mario.arc", nullptr, 0, JKRGetRootHeap());
	arcBufMario = arc;
#endif

	arc = SMSLoadArchive("/data/common.arc", nullptr, 0, JKRGetRootHeap());
	arcBufCmn = arc;

	arc = JKRDvdToMainRam("/data/stageArc.bin", nullptr, EXPAND_SWITCH_DEFAULT,
	                      0, ApplicationHeap(this),
	                      JKRDvdRipper::ALLOC_DIRECTION_FORWARD, 0, nullptr);
	bufStageArcBin = arc;

	SMSLoadArchiveARAM(&gArBkConsole, "/data/game_6.arc");

	SMSLoadArchiveARAM(&gArBkGuide, "/data/guide.arc");

	return nullptr;
}

static void* SetupThreadFuncLogo(void* param)
{
	return ((TApplication*)param)->setupThreadFuncLogo();
}

void TApplication::initialize_bootAfter()
{
	JKRGetRootHeap()->becomeCurrentHeap();
	JKRMemArchive* this_01 = new (JKRGetSystemHeap(), 0) JKRMemArchive;
	this_01->mountFixed(arcBufNLogo, MBF_0);

	this_01->becomeCurrent("/font");
	void* fontRes = this_01->getResource("standard_fontEx.bfn");
	u32 uVar1     = this_01->getResSize(fontRes);
	ResFONT* font = (ResFONT*)new (0x20) u8[uVar1];
	this_01->readResource(font, uVar1, "standard_fontEx.bfn");
	gpSystemFont = new JUTResFont(font, nullptr);

	this_01->becomeCurrent("/audi");
	void* soundRes = this_01->getResource("mSound.aaf");
	u32 uVar3      = this_01->getResSize(soundRes);
	u8* buf   = new u8[uVar3];
	this_01->readResource(buf, uVar3, "mSound.aaf");
	JKRHeap* prevHeap = JKRGetCurrentHeap();
	gpMSound = new MSound(prevHeap, nullptr, 0xF40000, buf, nullptr, 0xb00000);

	JAIGlobalParameter::setParamSoundOutputMode(!OSGetSoundMode() ? 0 : 1);
	gpMSound->loadWave(MS_WAVE_UNK0);
	gpMSound->loadWave(MS_WAVE_UNK210);
	prevHeap->becomeCurrentHeap();

	CARDInit();

	void* sectorWorkArea    = new (0x20) u8[0x2000];
	void* cardWorkArea      = new (0x20) u8[0xA000];
	void* workerThreadStack = new (0x20) u8[0x1000];
	gpCardManager = new TCardManager(sectorWorkArea, cardWorkArea, 0, 14,
	                                 workerThreadStack, 0x1000);
	gpCardManager->readOptionBlock();

	mHeap->becomeCurrentHeap();

	OSCreateThread(&gSetupThread, SetupThreadFuncLogo, this,
	               gpSetupThreadStack + 0x10000, 0x10000, 0x11, 0);
	OSResumeThread(&gSetupThread);
}

// TODO: instructions match; frame 8 short, the option stream 4 low (0x50 vs
// 0x54) and the name-ref stream's ctor temp at 0x48 vs 0x4c. Tried:
// status/outputMode hoisted, lVar3 inlined, a default-ctor stream spelled
// (nullptr, 0). An identity binder over gpCardManager in the status loop
// supplies the 8 bytes but is a fabricated level (refused). Measured (c-d8):
// without the `this_00` name and with the stage-archive search behind a
// TU-local binder (`{ TNameRef* ref = TNameRefGen::search2(name); return
// ref; }`) the frame is 0xa0 and every slot lands except the option stream's
// ctor binding (0x44 vs 0x40): retail has one more depth-1 object between the
// two stream constructions and one fewer below them. Not committed.
void TApplication::initialize_nlogoAfter()
{
	JKRMemArchive* arch = (JKRMemArchive*)JKRFileLoader::getVolume("nintendo");
	arch->unmountFixed();
	delete arch;

	JKRGetRootHeap()->becomeCurrentHeap();

	JKRMemArchive* piVar2 = new JKRMemArchive(arcBufCmn, 0, MBF_0);

	{
		JDrama::TNameRefGen::instance
		    = new (JKRGetSystemHeap(), 0) TMarNameRefGen;

		u32 lVar3 = JKRGetRootHeap()->getSize(bufStageArcBin);
		JSUMemoryInputStream stream(bufStageArcBin, lVar3);
		JDrama::TNameRefGen::getInstance()->load(stream);
		unk30 = JDrama::TNameRefGen::search<
		    TNameRefPtrAryT<TNameRefAryT<TScenarioArchiveName> > >(
		    "ステージ毎シナリオアーカイブ名群");

		delete JDrama::TNameRefGen::getInstance();
		JDrama::TNameRefGen::instance = nullptr;
	}

	gpRomFont = nullptr;
	((JKRExpHeap*)mHeap)->destroy();
	// destroy() on a create(void*, ...)-style heap (mIsRoot) does not
	// release the backing block; retail vcalls slot 0x10 (free).
	JKRGetRootHeap()->free(spGameHeapBlock);

#ifdef TARGET_PC
	// Eclipse (word at retail 0x802A6C4C): a nop replaces the
	// JKRMemArchive constructor call; the block is allocated, not built.
	JKRMemArchive* this_00;
	if (SMS_MOD_WORD(0x802A6C4C, 0) == 0x60000000)
		this_00 = (JKRMemArchive*)::operator new(sizeof(JKRMemArchive));
	else
		this_00 = new JKRMemArchive(arcBufMario, 0, MBF_0);
#else
	JKRMemArchive* this_00 = new JKRMemArchive(arcBufMario, 0, MBF_0);
#endif
	gpCardManager->mIcons
	    = (ResTIMG*)piVar2->getResource("/card/mario_icon.bti") + 1;
	gpCardManager->mBanner
	    = (ResTIMG*)piVar2->getResource("/card/mariobnr.bti") + 1;

	int status;
	while ((status = gpCardManager->getLastStatus()) == -1)
		OSYieldThread();

	if (status == 0) {
		JSUMemoryInputStream stream;
		gpCardManager->getOptionReadStream(&stream);
		TFlagManager::getInstance()->loadOption(stream);
	}

	gpCardManager->unmount();

	int outputMode = 1;
	switch (TFlagManager::getInstance()->getFlag(0xA0000)) {
	case 0:
		outputMode = 0;
		break;
	case 2:
		outputMode = 2;
		break;
	}

	JAIGlobalParameter::setParamSoundOutputMode(outputMode);

	JMANewSinTable(0xC);

	mHeap = JKRSolidHeap::create(JKRGetCurrentHeap()->getFreeSize(), JKRGetCurrentHeap(), true);
	mHeap->becomeCurrentHeap();
}

void TApplication::initialize_processMeter() { }

void TApplication::finalize()
{
	SMSRumbleMgr->reset();
	if (gpMSound != nullptr)
		gpMSound->resetAudioAll(0x3C);
	JUTGamePad::clearForReset();
	if (gpCardManager != nullptr)
		gpCardManager->~TCardManager();
	VISetBlack(TRUE);
	VIFlush();
	VIWaitForRetrace();
	if (gpMSound != nullptr)
		while (!gpMSound->resetAudioAll(0x3C))
			VIWaitForRetrace();
	OSResetSystem(unk44 & 2 ? 1 : 0, 0, FALSE);
}

// TODO: frame 0x38 short with no stack references. Tried (cc50):
// SMSGetFlagManager() at all eleven reads with setMovie() at the five stores
// (inert), and a flag/movie helper per block (77.7%).
bool TApplication::checkAdditionalMovie()
{
	bool result = false;

	const TGameSequence& currArea = gpApplication.mCurrArea;

	int scenario = currArea.unk0;
	u8 uVar1     = ({ typedef __typeof__(SMS_getShineIDofExStage(scenario)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x802A681C); sms_mod_t_ ? ((__typeof__(static_cast<sms_mod_r_ (*)(unsigned char)>(&SMS_getShineIDofExStage)))sms_mod_t_)(scenario) : SMS_getShineIDofExStage(scenario); });
	if (uVar1 != 0xFF) {
		if (!TFlagManager::getInstance()->getShineFlag(uVar1)) {
			if (!TFlagManager::getInstance()->getBool(0x3000D)) {
				mMovie = 5;
				TFlagManager::getInstance()->setBool(true, 0x3000D);
				result = true;
			}
		}
	} else {
		switch (currArea.unk0) {
		case 0:
			if (currArea.unk1 == 0) {
				if (!TFlagManager::getInstance()->getBool(0x30009)) {
					mMovie = 1;
					TFlagManager::getInstance()->setBool(true, 0x30009);
					result = true;
				}
			}
			break;

		case 1:
			if (currArea.unk1 == 0) {
				if (!TFlagManager::getInstance()->getBool(0x3000B)) {
					mMovie = 3;
					TFlagManager::getInstance()->setBool(true, 0x3000B);
					result = true;
				}
			} else if (currArea.unk1 == 1) {
				if (!TFlagManager::getInstance()->getBool(0x3000C)) {
					mMovie = 4;
					TFlagManager::getInstance()->setBool(true, 0x3000C);
					result = true;
				}
			}
			break;

		case 8:
			if (currArea.unk1 == 2) {
				if (!TFlagManager::getInstance()->getBool(0x3000D)) {
					mMovie = 5;
					TFlagManager::getInstance()->setBool(true, 0x3000D);
					result = true;
				}
			}
			break;
		}
	}

	return result;
}

#ifdef SMS_PS3
extern "C" void port_log(const char*, ...);
#endif
void TApplication::proc()
{
	while (mAppState != APP_STATE_QUIT) {
		u8 nextState = APP_STATE_DEFAULT;
		int iVar9    = 0;
#ifdef SMS_PS3 // ps3 app state
		port_log("[app] state %d, stage %d scenario %d\n", (int)mAppState, (int)mCurrArea.getStage(), (int)mCurrArea.getScenario());
#endif
#ifdef TARGET_PC
		portSetGameplayFrameRate(this, false);
#endif

		switch (mAppState) {
		case APP_STATE_BOOT:
			SMSSetupGCLogoRenderingInfo(mDisplay);
			break;

		case APP_STATE_NLOGO: {
			SMSSetupGCLogoRenderingInfo(mDisplay);
			TGCLogoDir* dir = new TGCLogoDir;
			mDirector       = dir;
			dir->setup(mDisplay, mGamePads[0]);
		} break;

		case APP_STATE_MENU: {
			SMSSetupTitleRenderingInfo(mDisplay);
			mFader->setDisplaySize(SMSGetTitleRenderWidth(),
			                       SMSGetTitleRenderHeight());
			TMenuDirector* dir = new TMenuDirector;
			mDirector          = dir;
			dir->setup(mDisplay, mGamePads[0]);
			TFlagManager::getInstance()->setFlag(0x20001, 3);
			mCurrArea.set(1, 0, 0);
		} break;

		case APP_STATE_GAMEPLAY:
#ifdef TARGET_PC
			// extensions hear of the stage about to load, its episode chosen,
			// and may load another, before the movie it opens with is decided
			// (port_ext.h's chooseStageLoad); not again after that movie
			port_ext_stage_loading(portStageMovie);
			portStageMovie = false;
#endif
			if (checkAdditionalMovie()) {
#ifdef TARGET_PC
				portStageMovie = true;
#endif
				// Show a movie before entering a stage, e.g. the secret levels
				SMSSetupMovieRenderingInfo(mDisplay);
				mFader->setDisplaySize((u16)SMSGetGameRenderWidth(),
				                       (u16)SMSGetGameRenderHeight());
				TMovieDirector* dir = new TMovieDirector;
				mDirector           = dir;
				dir->setup(mDisplay, mGamePads[0]);
			} else {
#ifdef TARGET_PC
				portSetGameplayFrameRate(this, true);
#endif
				SMSSetupGameRenderingInfo(mDisplay, (unk44 & 1) != 0);
				mFader->setDisplaySize((u16)SMSGetGameRenderWidth(),
				                       (u16)SMSGetGameRenderHeight());
				TMarDirector* dir = new TMarDirector;
				mDirector         = dir;
				iVar9 = dir->setup(mDisplay, mGamePads, mCurrArea.getStage(),
				                   mCurrArea.getScenario());
				if (iVar9)
					nextState = APP_STATE_DONE;
			}
			break;

		case APP_STATE_TITLE: {
			SMSSetupTitleRenderingInfo(mDisplay);
			mFader->setDisplaySize(SMSGetTitleRenderWidth(),
			                       SMSGetTitleRenderHeight());
			TSelectDir* selectDir = new TSelectDir;
			mDirector             = selectDir;
			selectDir->setup(mDisplay, mGamePads[0], mCurrArea.getStage());
		} break;

		case APP_STATE_DONE:
			gpApplication.mMovie = 9;
			mNextArea.set(15, 0, 0);
			// FALLTHROUGH

		case APP_STATE_MOVIE: {
			SMSSetupMovieRenderingInfo(mDisplay);
			mFader->setDisplaySize((u16)SMSGetGameRenderWidth(),
			                       (u16)SMSGetGameRenderHeight());
			TMovieDirector* dir = new TMovieDirector;
			mDirector           = dir;
			dir->setup(mDisplay, mGamePads[0]);
		} break;
		}

		if (!iVar9)
			nextState = gameLoop();

		// The director lives in mHeap, which the switch below frees wholesale,
		// so retail destroys it in place (dtor flag -1) instead of deleting it.
		if (mDirector)
			mDirector->~TDirector();
		mDirector = nullptr;

		switch (mAppState) {
		case APP_STATE_BOOT:
			if (mGamePads[0]->isSomethingPushed() == 0)
				initialize_bootAfter();
			break;

		case APP_STATE_NLOGO:
			if (mGamePads[0]->isSomethingPushed() == 0)
				initialize_nlogoAfter();
			break;

		default:
			mHeap->freeAll();
			break;
		}

		SMSRumbleMgr->reset();
		if (mGamePads[0]->isSomethingPushed() != 0) {
			TMarioGamePad::mResetFlag = 0;
			JUTGamePad::recalibrate(0xf0000000);
			if (!DVDCheckDisk()) {
				nextState = APP_STATE_QUIT;
				unk44 |= 2;
			} else if (mAppState == APP_STATE_BOOT
			           || mAppState == APP_STATE_NLOGO) {
				nextState = APP_STATE_QUIT;
			} else if (nextState != APP_STATE_QUIT) {
				nextState = APP_STATE_DONE;
#ifdef TARGET_PC
				// BetterSunshineEngine's level select (word at retail
				// 0x802A6788): `li r30, 4` loads another state.
				unsigned int sms_mod_w_;
				if (sms_mod_word(0x802A6788, &sms_mod_w_)
				    && (sms_mod_w_ >> 16) == 0x3BC0)
					nextState = (u8)(s16)sms_mod_w_;
#endif
				gpCardManager->unmount();
			}
		}

#ifdef TARGET_PC
		// BetterSunshineEngine (isLevelSelectAvailable, retail 0x802A6794):
		// the `stb r30, 0x8(r31)` storing the next state becomes a call; the
		// mod reads the state from r30 and stores it itself.
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x802A6794)) {
			SMS_MOD_GPR(30, nextState);
			((void (*)())sms_mod_t_)();
		} else
#endif
		mAppState = nextState;
		mPrevArea = mCurrArea;
		mCurrArea = mNextArea;
	}
}

// Three forwarding levels over only the second crTimeAry() so that site
// sits at depth 5 and retail's `bl crTimeAry` appears; the first append
// still expands (codegen-tells.md Header round 40).
static inline TTimeArray* ApplicationCrTimeAry3(TTimeRec* inst)
{
	return inst->crTimeAry();
}

static inline TTimeArray* ApplicationCrTimeAry2(TTimeRec* inst)
{
	return ApplicationCrTimeAry3(inst);
}

static inline TTimeArray* ApplicationCrTimeAry1(TTimeRec* inst)
{
	return ApplicationCrTimeAry2(inst);
}

static inline void ApplicationStartTimerTwice(u32 tick, u32 param)
{
	TTimeRec* inst = TTimeRec::_instance;
	if (!inst)
		return;
	inst->crTimeAry()[0].append(tick, param);
	ApplicationCrTimeAry1(inst)[1].append(tick, param);
}

#ifdef TARGET_PC
#include "port_presence.h"

// Port: what Discord shows (platform/presence), read once a frame. The flag
// manager exists from the setup thread on; the director only in gameplay.
static void ApplicationPresenceFrame(TApplication* app)
{
	PortPresence p;
	TFlagManager* flags = TFlagManager::smInstance;
	TMarDirector* dir
	    = app->mAppState == TApplication::APP_STATE_GAMEPLAY ? gpMarDirector : nullptr;
	p.state     = app->mAppState;
	p.area      = app->mCurrArea.getStage();
	p.episode   = flags ? flags->getFlag(0x40003) : 0;
	p.shines    = flags ? flags->getFlag(0x40000) : 0;
	p.blueCoins = flags ? flags->getFlag(0x40001) : 0;
	p.lives     = flags ? flags->getFlag(0x20001) : 0;
	p.saveFile  = app->mSaveFile;
	p.paused    = dir && dir->mState == TMarDirector::STATE_PAUSE_MENU;
	p.cutscene  = dir && dir->isDemoModeNow();
	port_presence_frame(&p);
}
#endif

#ifdef TARGET_PC
#include "port_warp.h"
#include <GC2D/MessageUtil.hpp>
#include <GC2D/ShineTable.hpp>
#include <JSystem/JKernel/JKRFileLoader.hpp>
#include <dolphin/dvd.h>

// Port: the warp menu (platform/gx, port_warp.h). A message as the overlay's
// font can draw it: the bank's escape sequences (0x1A, then their length)
// left out, accented letters without their accents, one line.
static void ApplicationWarpText(char* out, size_t n, const char* msg)
{
	static const char kFold[] = "AAAAAAACEEEEIIIIDNOOOOO OUUUUY saaaaaaaceeeeiiiidnooooo ouuuuy y";
	size_t len = 0;
	const u8* p = (const u8*)msg;
	while (p && *p && len + 1 < n) {
		u8 c = *p;
		if (c == 0x1A) {
			const u8 size = p[1];
			if (size < 2)
				break;
			for (u8 i = 0; i < size && *p; i++)
				p++;
			continue;
		}
		p++;
		if (c == '\n' || c == '\r' || c == '\t')
			c = ' ';
		else if (c >= 0xC0)
			c = kFold[c - 0xC0];
		if (c < 0x20 || c >= 0x7F || (c == ' ' && (len == 0 || out[len - 1] == ' ')))
			continue;
		out[len++] = c;
	}
	while (len && out[len - 1] == ' ')
		len--;
	out[len] = 0;
}

static bool ApplicationWarpMessage(char* out, size_t n, void* bmg, int index)
{
	out[0] = 0;
	if (bmg && index >= 0)
		ApplicationWarpText(out, n, SMSGetMessageData(bmg, index));
	return out[0] != 0;
}

// Whether the scene an episode loads (mountStageArchive) is on the disc, and
// its name without the extension.
static bool ApplicationWarpScene(const char* arcName, char* base, size_t n)
{
	if (!arcName || !*arcName)
		return false;
	snprintf(base, n, "%s", arcName);
	if (char* dot = strrchr(base, '.'))
		*dot = 0;
	char path[128];
	snprintf(path, sizeof path, "/data/scene/%s", arcName);
	if (DVDConvertPathToEntrynum(path) >= 0)
		return true;
	char* ext = strstr(path, ".arc");
	if (!ext)
		return false;
	strcpy(ext, ".szs");
	return DVDConvertPathToEntrynum(path) >= 0;
}

// The area's world: the game's shine stage. Retail's table has an entry for
// each of its areas only; a code mod that adds areas replaces the function.
static u8 ApplicationWarpWorld(int area)
{
	if (area >= 0x3D && !SMS_MOD_SITE(0x802A8AC8))
		return 0xFF;
	return SMS_getShineStage(area);
}

// A secret course: one of retail's (dolpic_ex0 to coro_ex6) or a code mod's
// with a Shine of its own.
static bool ApplicationWarpIsEx(int area)
{
	return (area >= 0x14 && area <= 0x34) || SMS_getShineIDofExStage(area) != 0xFF;
}

// The episode's name in scenarioname.bmg, as the pause menu finds it.
static int ApplicationWarpNameId(int area, int episode, u8 world)
{
	if (port_warp_scenario_name_id)
		return port_warp_scenario_name_id(area, episode);
	s16 shine = -1;
	if (ApplicationWarpIsEx(area)) {
		const u8 ex = SMS_getShineIDofExStage(area);
		shine       = ex == 0xFF ? -1 : ex;
	} else if (world <= 9 && episode < (world == 0 ? 1 : 8)) {
		shine = SMS_getShineID(world, episode, false);
	}
	if (shine < 0 || shine >= (s16)(sizeof scScenarioNameTable / sizeof scScenarioNameTable[0]))
		return -1;
	return SMS_getNormalStage(shine);
}

// Every episode whose scene is on the disc, world by world (in the order of
// their shine stages), each world's areas first, then its secret courses.
static void ApplicationWarpBuildList(TApplication* app)
{
	TNameRefPtrAryT<TNameRefAryT<TScenarioArchiveName> >* stages = app->unk30;
	void* stageBmg    = JKRFileLoader::getGlbResource("/common/2d/stagename.bmg");
	void* scenarioBmg = JKRFileLoader::getGlbResource("/common/2d/scenarioname.bmg");
	if (!stages || !stageBmg || !scenarioBmg)
		return; // not loaded yet: asked again next frame
	const int areas = (int)stages->getChildren().size();
	port_warp_list_begin();
	for (int world = 0; world < 0x100; world++) {
		char worldName[PORT_WARP_WORLD_LEN];
		if (world == 0xFF)
			snprintf(worldName, sizeof worldName, "Other");
		else if (!ApplicationWarpMessage(worldName, sizeof worldName, stageBmg, world))
			snprintf(worldName, sizeof worldName, "Stage %d", world);
		for (int pass = 0; pass < 2; pass++) {
			for (int area = 0; area < areas && area < 0xFF; area++) {
				if (ApplicationWarpWorld(area) != world || ApplicationWarpIsEx(area) != (pass == 1))
					continue;
				TNameRefAryT<TScenarioArchiveName>* episodes = stages->getChildren()[area];
				const int count = episodes ? (int)episodes->size() : 0;
				for (int episode = 0; episode < count && episode < 0xFF; episode++) {
					char scene[PORT_WARP_SCENE_LEN];
					if (!ApplicationWarpScene(episodes->getChildren()[episode].mArcName, scene, sizeof scene))
						continue;
					char name[PORT_WARP_NAME_LEN];
					if (!ApplicationWarpMessage(name, sizeof name, scenarioBmg,
					                            ApplicationWarpNameId(area, episode, world)))
						snprintf(name, sizeof name, pass ? "Secret course" : "Episode %d", episode + 1);
					port_warp_list_add(worldName, name, scene, area, episode);
				}
			}
		}
	}
	port_warp_list_end();
}

// Once a frame: the list when the menu asks for it, and the warp picked, which
// goes as the game's own stage changes do (TMarDirector::setNextStage, then
// moveStage), straight to the episode.
static void ApplicationWarpFrame(TApplication* app)
{
	if (port_warp_list_wanted())
		ApplicationWarpBuildList(app);
	TMarDirector* dir
	    = app->mAppState == TApplication::APP_STATE_GAMEPLAY ? gpMarDirector : nullptr;
	const bool ready = dir && dir->mState == TMarDirector::STATE_UNK4
	                   && !dir->checkUnk4CFlag(TMarDirector::DIRECTOR_FLAG_STAGE_TRANSITION_PENDING);
	port_warp_set_ready(ready);
	int area, episode;
	if (!port_warp_take(&area, &episode) || !ready)
		return;
	OSReport("[warp] area %d episode %d\n", area, episode);
	TFlagManager::getInstance()->setFlag(0x40003, episode);
	dir->setNextStage((u16)(((area + 1) << 8) | episode), nullptr);
}
#endif

#ifdef TARGET_PC
#include "port_savestate.h"
#include "port_ext.h"
#include "port_savestate_menu.h"
#include "port_settings_menu.h"
#include <Camera/Camera.hpp>
#include <GC2D/GCConsole2.hpp>
#include <Player/Mario.hpp>
#include <Player/WaterGun.hpp>
#include <string.h>

// patch zzzz-savestate-02: closes the pause menu as Continue does.
void PauseMenuCloseForStateLoad();

// Port: save states (port_savestate.h), saved and loaded here, at the top of
// the frame loop. Nothing of a frame is under way then, and this function's
// callers hold only their loop state, so an exact load can replace the game's
// memory wholesale and the loop carries on in the state's moment. A state
// this build cannot load exactly loads its portable part instead: its flags,
// a warp to its area (as ApplicationWarpFrame does), then Mario put back. The
// warp happens even into the area already loaded: the level's objects (a
// blue coin, a Shine) and the HUD's counters only follow the flags when the
// stage loads.
enum {
	STATE_LOAD_IDLE,
	STATE_LOAD_FADE_OUT, // the screen going black before an exact load
	STATE_LOAD_UNPAUSE,  // the pause menu closing first
	STATE_LOAD_ARRIVE,   // on the way to the state's area
};
// the fades around an exact load, as long as the game's own (TMovieDirector)
static const f32 kStateFadeSeconds = 0.25f;
static char sStateLoadPath[PORT_SAVESTATE_PATH_LEN];
static PortSaveStatePortable sStateLoad;
static u8 sStateLoadPhase;
static u16 sStateLoadFrames;
static bool sStateLoadLeft; // the old stage has stopped playing

// A save time no file on the card has (zzzz-savestate-04): the game will not
// save over a file with it, as with another memory card's, until the file
// select reads a file and its time.
static const s64 kStateNoFileTime = -1;
static bool sStateFileUnknown; // the state loading doesn't say its file: no file's time is taken

// The file being played, as a state keeps it: 1 to 3 (A to C), 0 when there
// is none (the title, or a game a state without its file was loaded into).
static s8 ApplicationStateFileOf(TApplication* app)
{
	if (app->mCurrArea.getStage() == 15 || app->mSaveFile < 0 || app->mSaveFile > 2
	    || TFlagManager::getInstance()->getLastSaveTime() == kStateNoFileTime)
		return 0;
	return (s8)(app->mSaveFile + 1);
}

static void ApplicationStateCollect(TApplication* app, PortSaveStatePortable* p)
{
	memset(p, 0, sizeof *p);
	p->area    = app->mCurrArea.getStage();
	p->episode = app->mCurrArea.getScenario();
	if (TMario* m = gpMarioOriginal) {
		p->pos[0]       = m->mPosition.x;
		p->pos[1]       = m->mPosition.y;
		p->pos[2]       = m->mPosition.z;
		p->vel[0]       = m->mVel.x;
		p->vel[1]       = m->mVel.y;
		p->vel[2]       = m->mVel.z;
		p->forwardVel   = m->mForwardVel;
		p->faceAngle[0] = m->mFaceAngle.x;
		p->faceAngle[1] = m->mFaceAngle.y;
		p->faceAngle[2] = m->mFaceAngle.z;
		p->status       = m->mStatus;
		p->statusArg    = m->mStatusArg;
		p->health       = m->mHealth;
		p->hasFludd     = m->checkFlag(MARIO_FLAG_HAS_FLUDD);
		p->onYoshi      = m->onYoshi() != 0;
		if (TWaterGun* gun = m->mWaterGun) {
			p->water        = gun->mCurrentWater;
			p->nozzle       = gun->mCurrentNozzle;
			p->secondNozzle = gun->mSecondNozzle;
		}
	}
	if (gpCamera) {
		p->cameraPos[0] = gpCamera->unk124.x;
		p->cameraPos[1] = gpCamera->unk124.y;
		p->cameraPos[2] = gpCamera->unk124.z;
		p->cameraAt[0]  = gpCamera->unk148.x;
		p->cameraAt[1]  = gpCamera->unk148.y;
		p->cameraAt[2]  = gpCamera->unk148.z;
	}
	TFlagManager* flags = TFlagManager::getInstance();
	p->saveFile = ApplicationStateFileOf(app);
	for (int i = 0; i < PORT_SAVESTATE_CARD_BOOLS; i++)
		p->cardBools[i] = (u8)flags->getFlag(0x10000 + i);
	for (int i = 0; i < PORT_SAVESTATE_CARD_INTS; i++)
		p->cardInts[i] = flags->getFlag(0x20000 + i);
	for (int i = 0; i < PORT_SAVESTATE_GAME_BOOLS; i++)
		p->gameBools[i] = (u8)flags->getFlag(0x30000 + i);
	for (int i = 0; i < PORT_SAVESTATE_GAME_INTS; i++)
		p->gameInts[i] = flags->getFlag(0x40000 + i);
	// the names the pause menu shows: the episode is the one the episode
	// flag names, as there (TPauseMenu2::load)
	const u8 world = ApplicationWarpWorld(p->area);
	if (!ApplicationWarpMessage(p->stageName, sizeof p->stageName,
	                            JKRFileLoader::getGlbResource("/common/2d/stagename.bmg"), world))
		snprintf(p->stageName, sizeof p->stageName, "Area %d", (int)p->area);
	ApplicationWarpMessage(p->episodeName, sizeof p->episodeName,
	                       JKRFileLoader::getGlbResource("/common/2d/scenarioname.bmg"),
	                       ApplicationWarpNameId(p->area, flags->getFlag(0x40003), world));
}

static void ApplicationStateApplyFlags(const PortSaveStatePortable& p)
{
	TFlagManager* flags = TFlagManager::getInstance();
	for (int i = 0; i < PORT_SAVESTATE_CARD_BOOLS; i++)
		flags->setFlag(0x10000 + i, p.cardBools[i]);
	for (int i = 0; i < PORT_SAVESTATE_CARD_INTS; i++)
		flags->setFlag(0x20000 + i, p.cardInts[i]);
	for (int i = 0; i < PORT_SAVESTATE_GAME_BOOLS; i++)
		flags->setFlag(0x30000 + i, p.gameBools[i]);
	for (int i = 0; i < PORT_SAVESTATE_GAME_INTS; i++)
		flags->setFlag(0x40000 + i, p.gameInts[i]);
}

// The HUD's counters as the flags now say, as a stage's HUD sets them when it
// loads. The blue coin and Shine counters only ever count up to their flag, a
// step a frame, so a flag below them would have them count on for good (to
// 1000 blue coins, then a crash); the old stage's HUD still runs while it
// fades out.
static void ApplicationStateSyncConsole(TMarDirector* dir)
{
	TGCConsole2* console = dir ? dir->getConsole() : nullptr;
	if (!console)
		return;
	// as TGCConsole2's own setup reads them: blue coins less those spent
	// (Shine flags 0x46..0x55 and 0x6C..0x73, ten each), coins and Shines
	// within 0..999, lives up to 99
	TFlagManager* flags = TFlagManager::getInstance();
	console->unk168 = flags->getFlag(0x40001);
	int spent = 0;
	for (int flag = 0x46; flag < 0x56; ++flag)
		spent += flags->getFlag(0x10000 + flag) != 0;
	for (int flag = 0x6C; flag <= 0x73; ++flag)
		spent += flags->getFlag(0x10000 + flag) != 0;
	const int blue   = (int)console->unk168 - spent * 10;
	console->unk170  = blue < 0 ? 0 : blue;
	int coins        = flags->getFlag(0x40002);
	coins            = coins > 999 ? 999 : coins < 0 ? 0 : coins;
	console->unk20   = coins;
	console->unk6C   = coins;
	int shines       = flags->getFlag(0x40000);
	shines           = shines > 999 ? 999 : shines < 0 ? 0 : shines;
	console->unk24   = shines;
	console->unk64   = shines;
	const int lives  = flags->getFlag(0x20001);
	console->unk3AC  = (u8)(lives > 99 ? 99 : lives < 0 ? 0 : lives);
}

// Mario where the state had him, facing the same way (warpRequest also moves
// the camera with him), with his health and FLUDD's nozzle and water.
static void ApplicationStateFinish()
{
	sStateLoadPhase = STATE_LOAD_IDLE;
	// the stage change reset the coins (the HUD takes a new count as it is)
	TFlagManager::getInstance()->setFlag(0x40002, sStateLoad.gameInts[2]);
	if (TMario* m = gpMarioOriginal) {
		JGeometry::TVec3<f32> pos(sStateLoad.pos[0], sStateLoad.pos[1], sStateLoad.pos[2]);
		m->warpRequest(pos, sStateLoad.faceAngle[1] * (360.0f / 65536.0f));
		m->mHealth = sStateLoad.health;
		TWaterGun* gun = m->mWaterGun;
		if (gun && sStateLoad.hasFludd) {
			if (gun->mCurrentNozzle != sStateLoad.nozzle)
				gun->changeNozzle((TWaterGun::TNozzleType)sStateLoad.nozzle, true);
			gun->mSecondNozzle = sStateLoad.secondNozzle;
			gun->mCurrentWater = sStateLoad.water;
		}
	}
	port_savestate_notify(sStateFileUnknown ? "State loaded (position only). Its file is unknown, so no file is saved over"
	                                        : "State loaded (position only)");
}

static void ApplicationStateStartWarp(TApplication* app, TMarDirector* dir)
{
	sStateLoadPhase  = STATE_LOAD_ARRIVE;
	sStateLoadFrames = 0;
	sStateLoadLeft   = false;
	ApplicationStateApplyFlags(sStateLoad);
	ApplicationStateSyncConsole(dir);
	OSReport("[savestate] warping to area %d episode %d\n", (int)sStateLoad.area, (int)sStateLoad.episode);
	TFlagManager::getInstance()->setFlag(0x40003, sStateLoad.episode);
	dir->setNextStage((u16)(((sStateLoad.area + 1) << 8) | sStateLoad.episode), nullptr);
}

// The game remembers when its file was last saved (TFlagManager's save time)
// and saves only over a file the card says was saved then, so a card swapped
// for another is not saved over (TCardSave, ext/autosave). A state keeps the
// time of its own moment: one from before the file's latest save, or from
// another run, would then never save again ("unable to save", and an auto
// save that falls back to that), and progress made after it is lost when the
// game is reset. So once a state has loaded, the game takes the time the card
// has for its file, as if it had just read the file, and saves over it as
// ever. The card is read between frames, as the prompt reads it, when no save
// is under way.
static TCardBookmarkInfo sStateCardMarks[3];
static bool sStateCardReading;

static void ApplicationStateCardStart()
{
	if (!gpCardManager || gpCardManager->mIsMounted || gpCardManager->getLastStatus() == CARD_RESULT_BUSY)
		return;
	gpCardManager->getBookmarkInfos(sStateCardMarks);
	sStateCardReading = true;
}

static void ApplicationStateCardFrame(TApplication* app)
{
	if (!sStateCardReading || gpCardManager->getLastStatus() == CARD_RESULT_BUSY)
		return;
	sStateCardReading = false;
	const int slot    = app->mSaveFile;
	if (gpCardManager->getLastStatus() == CARD_RESULT_READY && slot >= 0 && slot < 3 && !sStateFileUnknown) {
		// a damaged file, or one never saved, the prompt asks about as ever
		const TCardBookmarkInfo& mark = sStateCardMarks[slot];
		if (mark.unk0 != 1 && mark.unk18 != 0 && TFlagManager::getInstance()->getLastSaveTime() != (s64)mark.unk8) {
			OSReport("[savestate] file %c was saved after this state: its next save goes over that one\n", 'A' + slot);
			TFlagManager::getInstance()->setLastSaveTime((s64)mark.unk8);
		}
	}
	gpCardManager->unmount();
}

// A state loaded by position only puts its file's progress (its flags) into
// the game, which then saves it over the file being played. That is the
// state's own file when the state says which it is: the game goes back to
// that file, whichever was being played. A state from before states said
// (or saved at the title) is taken as the file being played's, as ever, but
// at the title no file is being played (only the last one's number is left),
// so the game then saves over no file until the file select reads one.
static void ApplicationStateTakeFile(TApplication* app)
{
	sStateFileUnknown = false;
	const int file    = sStateLoad.saveFile - 1;
	if (file >= 0 && file < 3) {
		if (app->mSaveFile != file)
			OSReport("[savestate] this state is file %c's: playing file %c\n", 'A' + file, 'A' + file);
		app->mSaveFile = (s8)file;
		return;
	}
	if (ApplicationStateFileOf(app) == 0) {
		OSReport("[savestate] this state doesn't say which file it is from: no file is saved over\n");
		sStateFileUnknown = true;
		TFlagManager::getInstance()->setLastSaveTime(kStateNoFileTime);
	}
}

// Loads `path`: exactly when this build can (the screen is black for it, and
// fades back in), else its portable part.
static void ApplicationStateLoad(TApplication* app, TMarDirector* dir, bool paused, const char* path)
{
	int hasPortable = 0;
	const bool faded = app->mFader->isFullyFadedOut();
	// an exact load is done once this returns: the game is at the state's
	// moment, its fader too (as it was, not black)
	if (port_savestate_load_exact(path, &sStateLoad, &hasPortable)) {
		sStateLoadPhase = STATE_LOAD_IDLE;
		if (faded) {
			app->mFader->setColor(JUtility::TColor(0, 0, 0, 0));
			app->mFader->setFadeStatus(TSMSFader::FADE_STATUS_FULLY_FADED_OUT);
			app->mFader->startFadeinT(kStateFadeSeconds);
		}
		port_savestate_notify("State loaded");
		sStateFileUnknown = false;
		ApplicationStateCardStart();
		return;
	}
	if (faded)
		app->mFader->startFadeinT(kStateFadeSeconds);
	if (!hasPortable)
		return;
	ApplicationStateTakeFile(app);
	ApplicationStateCardStart();
	if (paused) {
		sStateLoadPhase  = STATE_LOAD_UNPAUSE;
		sStateLoadFrames = 0;
		PauseMenuCloseForStateLoad();
	} else {
		ApplicationStateStartWarp(app, dir);
	}
}

static void ApplicationSaveStateFrame(TApplication* app)
{
	// an extension can switch save states off (multiplayer shares one world)
	const char* offReason = nullptr;
	if (!port_ext_allow_save_states(&offReason)) {
		char ignored[PORT_SAVESTATE_PATH_LEN];
		port_savestate_set_ready(0);
		if (port_savestate_take(ignored, sizeof ignored) != PORT_SAVESTATE_NONE)
			port_savestate_notify(offReason);
		return;
	}
	TMarDirector* dir
	    = app->mAppState == TApplication::APP_STATE_GAMEPLAY ? gpMarDirector : nullptr;
	const bool playing = dir && gpMarioOriginal && dir->mState == TMarDirector::STATE_UNK4
	                     && !dir->checkUnk4CFlag(TMarDirector::DIRECTOR_FLAG_STAGE_TRANSITION_PENDING);
	const bool paused = dir && dir->mState == TMarDirector::STATE_PAUSE_MENU;
	ApplicationStateCardFrame(app);
	port_savestate_set_ready((playing || paused) && sStateLoadPhase == STATE_LOAD_IDLE);

	if (sStateLoadPhase == STATE_LOAD_FADE_OUT) {
		// black, or a second at most (a fade the game took over)
		if (app->mFader->isFullyFadedOut() || ++sStateLoadFrames > 60) {
			char path[PORT_SAVESTATE_PATH_LEN];
			snprintf(path, sizeof path, "%s", sStateLoadPath);
			sStateLoadPhase = STATE_LOAD_IDLE;
			if (playing || paused) {
				ApplicationStateLoad(app, dir, paused, path);
			} else {
				// the stage stopped meanwhile (Mario lost a life, a stage change)
				app->mFader->startFadeinT(kStateFadeSeconds);
				port_savestate_notify("Could not load the state");
			}
		}
		return;
	}
	if (sStateLoadPhase != STATE_LOAD_IDLE) {
		// about 20 seconds at 60 frames a second, in case the warp never happens
		if (++sStateLoadFrames > 1200) {
			sStateLoadPhase = STATE_LOAD_IDLE;
			port_savestate_notify("Could not load the state");
		} else if (playing && sStateLoadPhase == STATE_LOAD_UNPAUSE) {
			ApplicationStateStartWarp(app, dir);
		} else if (sStateLoadPhase == STATE_LOAD_ARRIVE && !playing) {
			sStateLoadLeft = true;
		} else if (playing && sStateLoadLeft && app->mCurrArea.getStage() == sStateLoad.area
		           && app->mCurrArea.getScenario() == sStateLoad.episode) {
			ApplicationStateFinish();
		}
		return;
	}

	char path[PORT_SAVESTATE_PATH_LEN];
	switch (port_savestate_take(path, sizeof path)) {
	case PORT_SAVESTATE_SAVE:
		if (playing) {
			PortSaveStatePortable state;
			ApplicationStateCollect(app, &state);
			port_savestate_save(&state);
		} else if (paused) {
			// the pause menu's hint: SAVE_STATE there opens the state menu
			SaveStateMenuOpen();
		} else {
			port_savestate_notify("Save states work in a level, once it has loaded");
		}
		break;
	case PORT_SAVESTATE_LOAD:
		if (!playing && !paused)
			break;
		if (port_savestate_can_load_exact(path)) {
			// the screen fades to black, the state loads behind it, and it
			// fades back in (ApplicationStateLoad)
			snprintf(sStateLoadPath, sizeof sStateLoadPath, "%s", path);
			sStateLoadPhase  = STATE_LOAD_FADE_OUT;
			sStateLoadFrames = 0;
			app->mFader->setColor(JUtility::TColor(0, 0, 0, 0));
			app->mFader->startFadeoutT(kStateFadeSeconds);
		} else {
			ApplicationStateLoad(app, dir, paused, path);
		}
		break;
	default:
		break;
	}
}
#endif

// TODO: frame 0x50 short (0x70 before the display's video was read through
// getVideo()): retail's low region runs to 0xac (the TRect temp) where ours
// ended at 0x38, i.e. inline temporaries from an expansion this body lacks;
// plus the gpMSound reload noted below.
int TApplication::gameLoop()
{
	u32 nextState = APP_STATE_DEFAULT;
	while (nextState <= APP_STATE_DEFAULT) {
#ifdef TARGET_PC
		// extensions (port_ext.h), then save states
		port_ext_frame();
		ApplicationSaveStateFrame(this);
#endif
		mDisplay->startRendering();

		ApplicationStartTimerTwice(mDisplay->getVideo()->mLastRetraceTime, 0);
		TTimeRec::snapGxTimeStatic(0);

		TMarioGamePad::read();
		for (int i = 0; i < 4; i++) {
			mGamePads[i]->updateMeaning();
			mGamePads[i]->onFlag(0x40);
		}

		if (int dvderr = drawDVDErr()) {
			SMSRumbleMgr->reset();
			if (dvderr != 'em_1') {
				if (mGamePads[0]->isSomethingPushed()) {
					nextState = APP_STATE_QUIT;
					unk44 |= 2;
				}
			}
		} else {
			if (mAppState == APP_STATE_BOOT) {
				nextState = APP_STATE_WAIT;
				if (OSIsThreadTerminated(&gSetupThread)) {
					void* val;
					OSJoinThread(&gSetupThread, &val);
					nextState = APP_STATE_NLOGO;
				}
			} else if (mAppState == APP_STATE_NLOGO) {
				nextState = APP_STATE_WAIT;
				if (!(sGameInit & 1)) {
					if (mDirector->direct() == APP_STATE_DONE)
						sGameInit |= 1;
				}
				if (!(sGameInit & 2) && OSIsThreadTerminated(&gSetupThread)) {
					void* val;
					OSJoinThread(&gSetupThread, &val);
					sGameInit |= 2;
				}

				if (sGameInit == 3)
					nextState = APP_STATE_DONE;
			} else {
#ifdef TARGET_PC
				// BetterSunshineEngine (gameLoopCallbackHandler, retail
				// 0x802A616C): the director's virtual direct() call becomes a
				// call of the mod's handler with the director (r3), which
				// runs the mod's loop callbacks and calls direct() itself.
				if (void* sms_mod_t_ = SMS_MOD_SITE(0x802A616C))
					nextState = ((s32(*)(JDrama::TDirector*))sms_mod_t_)(mDirector);
				else
#endif
				nextState = mDirector->direct();
			}

			JDrama::TGraphics graphics;
			graphics.unk0 = 0;

			JDrama::TVideo* video = mDisplay->getVideo();
			GXRenderModeObj& mode = video->mNextRenderMode;
			GXSetViewport(0.0f, 0.0f, mode.fbWidth, mode.efbHeight, 0.0f,
			              1.0f);
			GXSetScissor(0, 0, mode.fbWidth, mode.efbHeight);
			Mtx44 afStack_1ac;
			C_MTXOrtho(afStack_1ac, 0.0f, (f32)mode.efbHeight, 0.0f,
			           (f32)mode.fbWidth, -1.0f, 1.0f);
			GXSetProjection(afStack_1ac, GX_ORTHOGRAPHIC);
			mFader->update();
			mFader->draw(
			    JDrama::TRect(0, 0, mode.fbWidth, mode.efbHeight));
#ifdef TARGET_PC
			// extensions' 2D over the picture (port_ext.h's draw)
			port_ext_draw((f32)mode.fbWidth, (f32)mode.efbHeight);
			// the save state menu over everything (port_savestate_menu.h)
			SaveStateMenuDraw(JDrama::TRect(0, 0, mode.fbWidth, mode.efbHeight));
			// and the settings menu (port_settings_menu.h)
			SettingsMenuDraw(JDrama::TRect(0, 0, mode.fbWidth, mode.efbHeight));
#endif
			// TODO: the ROM loads gpMSound twice here (once for the test,
			// once for the call); neither this spelling nor SMSGetMSound()
			// per use reproduces the reload.
			if (gpMSound != nullptr)
				gpMSound->mainLoop();
		}

#ifdef TARGET_PC
		ApplicationPresenceFrame(this);
		ApplicationWarpFrame(this);
#endif
		TTimeRec::endTimer();

		({ typedef __typeof__(THPPlayerDrawDone()) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x802A630C); if (sms_mod_t_) ((__typeof__(&THPPlayerDrawDone))sms_mod_t_)(); else THPPlayerDrawDone(); });
		mDisplay->endRendering();

		if (TTimeRec::_instance)
			TTimeRec::_instance->flip();

		JDrama::TVideo* video = mDisplay->getVideo();
		if (video->mCurFrameBuffer) {
			JUTDirectPrint::getManager()->changeFrameBuffer(
			    (void*)video->mCurFrameBuffer, video->mCurRenderMode.fbWidth,
			    video->mCurRenderMode.xfbHeight);
			JUTAssertion::flushMessage();
		}
	}

#ifdef TARGET_PC
	// Eclipse (flagCharacterSelectMenu, retail 0x802A637C): the final blr
	// becomes a tail branch to the mod's function, which gets the state
	// being returned (r3) and returns the one the caller sees.
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x802A637C))
		return ((int (*)(u8))sms_mod_t_)((u8)nextState);
#endif
	return nextState;
}

static inline void DrawInitFullViewport(TApplication* app)
{
	SMS_DrawInit();
	JDrama::TVideo* video = app->mDisplay->unk60;

	GXRenderModeObj& mode = video->mNextRenderMode;
	GXSetViewport(0.0f, 0.0f, mode.fbWidth, mode.efbHeight, 0.0f, 1.0f);
}

int TApplication::drawDVDErr()
{
	char message[512];
	u32 error = 0;

	switch (DVDGetDriveStatus()) {
	case -1:
		snprintf(message, 512,
		         "An error has occurred. Turn the\n"
		         "power OFF and check the\n"
		         "NINTENDO GAMECUBE\x99\n"
		         "Instruction Booklet for further instructions.");
		error = 'em_1';
		break;

	case 11:
		snprintf(message, 512,
		         "The Disc could not be read.\n"
		         "Please read the NINTENDO GAMECUBE\x99\n"
		         "Instruction Booklet for\n"
		         "more information.\n");
		error = 'em_2';
		break;

	case 1:
		if (DVDCheckDisk() == 0) {
			snprintf(message, 512, "Reading Disc...");
			error = 'em_3';
		}
		break;

	case 5:
		snprintf(message, 512,
		         "The Disc Cover is open.\n"
		         "To continue playing,\n"
		         "please close the\n"
		         "Disc Cover.");
		error = 'em_4';
		break;

	case 4:
		snprintf(message, 512,
		         "Please insert a Super Mario Sunshine\n"
		         "Game Disc.");
		error = 'em_5';
		break;

	case 6:
		snprintf(message, 512,
		         "This Disc is not\n"
		         "Super Mario Sunshine.\n"
		         "Please insert a Super\n"
		         "Mario Sunshine Game Disc.");
		error = 'em_6';
		break;
	}

	if (error != 0) {
		ReInitializeGX();
		DrawInitFullViewport(this);
		Mtx44 afStack_260;
		C_MTXOrtho(afStack_260, 16.0f, 464.0f, 0.0f, 600.0f, -1.0f, 1.0f);
		GXSetProjection(afStack_260, GX_ORTHOGRAPHIC);
		MTXIdentity(afStack_260);
		GXLoadPosMtxImm(afStack_260, GX_PNMTX0);
		GXSetCullMode(GX_CULL_BACK);
		GXSetNumTexGens(1);
		GXSetNumTevStages(1);
		GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA,
		               GX_LO_NOOP);
		GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_U16, 0);
		GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
		GXClearVtxDesc();
		GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
		GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
		GXSetNumChans(1);
		GXSetChanCtrl(GX_COLOR0A0, GX_TRUE, GX_SRC_REG, GX_SRC_VTX, 0,
		              GX_DF_NONE, GX_AF_NONE);
		GXSetChanAmbColor(GX_COLOR0A0, (GXColor) { 0xff, 0xff, 0xff, 0xff });
		GXSetChanCtrl(GX_COLOR1A1, GX_FALSE, GX_SRC_REG, GX_SRC_REG, 0,
		              GX_DF_NONE, GX_AF_NONE);
		GXBegin(GX_TRIANGLES, GX_VTXFMT0, 6);
		GXPosition2u16(0, 166);
		GXColor4u8(255, 0, 0, 200);
		GXPosition2u16(600, 166);
		GXColor4u8(255, 0, 0, 200);
		GXPosition2u16(600, 316);
		GXColor4u8(255, 0, 0, 200);
		GXPosition2u16(0, 166);
		GXColor4u8(255, 0, 0, 200);
		GXPosition2u16(600, 316);
		GXColor4u8(255, 0, 0, 200);
		GXPosition2u16(0, 316);
		GXColor4u8(255, 0, 0, 200);
		GXEnd();

		JUTFont* font = gpRomFont;
		if (gpSystemFont != nullptr)
			font = gpSystemFont;
		J2DPrint print(font, 0);
		// TODO: frame and every slot but two exact (0x318). The draw-init
		// and viewport level (DrawInitFullViewport, hsearch c-k12) put the
		// J2DPrint/Mtx44 block on retail's 0x54/0xb8. Still open: retail's
		// second copy of the colour pair is one 8-byte object
		// at 0x2c with 8 bytes between it and the by-value parameter at
		// 0x3c, where ours has the two TColor conversion temporaries apart.
		// Named `display`, `getVideo()`, and a caller-side pointer local
		// all grow the frame. Tried (cc50): the pair as a compound-literal
		// argument, assigned later, const, or compound-initialised;
		// TColor/named amb colour; the render-mode read without the `mode`
		// reference. Tried (c-d8): unnamed or getVideo() video crossed with
		// per-colour TColor/GXColor setters, a pair-copying inner setter and
		// a local pair copy (all +8 or worse).
		J2DPrint::TColorPair colors
		    = { { 0xff, 0xff, 0, 0xff }, { 0xff, 0xff, 0, 0xff } };
		print.setEscapeColors(colors);
		f32 msgWidth = print.getWidth(message);
		f32 x        = (600.0f - msgWidth) * 0.5f;
		print.print(x, 230, message);
	}

	return error;
}

// TODO: frame 8 short (the path buffer sits 0x14 low); and retail reloads the
// outer vector's begin through the base pointer (`lwz r4, 4(r5)`) where ours
// reuses the null-check load. Tried (cc50): raw `tmp.size()`, a pointer or
// `unk30` receiver, getChildren() on each level, begin()[i], and archBlob as a
// separate declaration or `!= nullptr` test.
JKRMemArchive* TApplication::mountStageArchive()
{
	JKRMemArchive* result = nullptr;

	TNameRefPtrAryT<TNameRefAryT<TScenarioArchiveName> >& tmp = *unk30;
	if (mCurrArea.getStage() < tmp.getChildren().size()) {
		TNameRefAryT<TScenarioArchiveName>* stageAry = tmp.getChildren()[mCurrArea.getStage()];
		if (mCurrArea.getScenario() < stageAry->size()) {
			const char* scenarioArcName
			    = stageAry->getChildren()[mCurrArea.getScenario()].mArcName;

			DVDChangeDir("/data/scene");
			if (void* archBlob
			    = SMSLoadArchive(scenarioArcName, nullptr, 0, nullptr)) {
				JKRMemArchive* arch = new JKRMemArchive;
				arch->mountFixed(archBlob, MBF_0);
				result = arch;
			}

			DVDChangeDir("/");
		}
	}

	return result;
}
