#include <GC2D/CardSave.hpp>
#ifdef TARGET_PC
#include <sms_modhook.h>
#ifdef TARGET_PC
#include "port_ext.h"
#endif
#endif
#include <GC2D/GCConsole2.hpp>
#include <GC2D/MessageUtil.hpp>
#include <GC2D/PauseMenu2.hpp>
#include <JSystem/J2D/J2DOrthoGraph.hpp>
#include <JSystem/J2D/J2DPicture.hpp>
#include <JSystem/J2D/J2DScreen.hpp>
#include <JSystem/J2D/J2DTextBox.hpp>
#include <JSystem/JDrama/JDRNameRefGen.hpp>
#include <JSystem/JDrama/JDRViewObj.hpp>
#include <JSystem/JGeometry/JGVec3.hpp>
#include <JSystem/JKernel/JKRArchive.hpp>
#include <JSystem/JKernel/JKRFileLoader.hpp>
#include <JSystem/JParticle/JPAEmitter.hpp>
#include <JSystem/JParticle/JPAEmitterManager.hpp>
#include <JSystem/JSupport/JSUMemoryInputStream.hpp>
#include <JSystem/JUtility/JUTColor.hpp>
#include <JSystem/JUtility/JUTRect.hpp>
#include <JSystem/JUtility/JUTResFont.hpp>
#include <JSystem/JUtility/JUTTexture.hpp>
#include <MarioUtil/RumbleMgr.hpp>
#include <MSound/MSound.hpp>
#include <System/Application.hpp>
#include <System/Application.hpp>
#include <System/FlagManager.hpp>
#include <System/MarDirector.hpp>
#include <System/MarDirector.hpp>
#include <System/MarioGamePad.hpp>
#include <GC2D/ShineTable.hpp>
#include <stdio.h>
#include <version.h>

extern JPAEmitterManager* gpEmitterManager4D2;

#ifdef TARGET_PC
#include "port_pause_quit.h"
#include "port_pause_tracker.h"
#include "port_savestate.h"
#include "port_savestate_menu.h"
#include "port_settings_menu.h"
#include <string.h>

// sms_gx widescreen: with the HUD at the screen edges (SMS_WIDESCREEN_HUD=edges)
// the hint goes to the right edge
extern "C" void GXPC_HudPieceBegin(float x1, float x2);
extern "C" void GXPC_HudPieceEnd(void);

// Port: the save state hint at the pause menu's top right (save states,
// port_savestate.h): SAVE_STATE's buttons, L1 + R1 by default, and "LOAD SAVE
// STATE". Pressing them while paused opens the state menu (patch
// zzzz-savestate-01). The buttons are the launcher's prompt icons, drawn
// through the system font as the HUD's are (patch zzz-prompts-01), or their
// names where there are none.
static f32 PauseHintTextWidth(JUTFont* font, const char* text, f32 size)
{
	f32 width = 0.0f;
	for (; *text; text++)
		width += font->getWidth((u8)*text) * (size / font->getWidth());
	return width;
}

#include <GC2D/BoundPane.hpp>

// Where the hints go: the save state hint's buttons and label, and the
// settings hint under them, right-aligned at `right`. `edge` is the corner's
// right, which they go with to the screen edge with widescreen_hud = edges.
struct PauseHintPlace {
	f32 right, edge;
	f32 buttonsLine, labelLine, settingsLine;
};

// At the top right corner, clear of the lives counter at the top centre. The
// life meter comes down in that corner when Mario is hurt or under water (the
// HUD's l_ba, its back, in the group l_0 that slides in and out; the radar
// makes room for it too, patch zzzz-radar-01), and the game is paused where it
// is. While it is there the hints go beside it, to its left, and a little
// lower, so the label is under the lives counter and the settings hint over
// the PAUSE lettering (in 4:3 units, the tightest; wider frames with
// widescreen_hud = edges have more room, as the meter and the hints go to the
// edge and the lives counter and lettering stay at the middle).
static PauseHintPlace PauseHintPlaceNow(const JDrama::TRect& viewport)
{
	PauseHintPlace place;
	place.edge         = viewport.getWidth() - 28.0f;
	place.right        = place.edge;
	place.buttonsLine  = 50.0f;
	place.labelLine    = 74.0f;
	place.settingsLine = 112.0f;
	const TGCConsole2* console = gpMarDirector ? gpMarDirector->mConsole : nullptr;
	if (!console || !console->unk1C4 || !console->unk174)
		return place;
	const J2DPane* group = console->unk1C4->getPane();
	const J2DPane* back  = console->unk174->getPane();
	if (!group || !back || !group->isVisible() || !back->isVisible())
		return place;
	const JUTRect& b = back->getGlobalBounds();
	// its rays reach past its back: its round width, as a part of the back's
	const f32 kRays = 1.25f, kGap = 8.0f;
	const f32 left  = (b.x1 + b.x2) * 0.5f - (b.x2 - b.x1) * 0.5f * kRays;
	// in the hints' way: in their corner (not where it first comes in, at the middle)
	if (b.x2 <= b.x1 || b.y2 <= b.y1 || b.x2 < place.edge - 200.0f || b.y1 > place.settingsLine)
		return place;
	if (left - kGap < place.right)
		place.right = left - kGap;
	place.buttonsLine  = 88.0f;
	place.labelLine    = 112.0f;
	place.settingsLine = 136.0f;
	return place;
}

static void PauseStateHintDraw(TPauseMenu2* menu, JDrama::TGraphics* gfx)
{
	if (menu->mState == TPauseMenu2::MENU_SAVING || menu->mState == TPauseMenu2::MENU_CLOSED
	    || SaveStateMenuIsOpen())
		return;
	const u8 alpha = menu->mMenuPane->getAlpha(); // fades with the menu
	PortSaveStateHint hint;
	port_savestate_hint(&hint);
	if (!hint.count || !alpha)
		return;
	JUTResFont* font = gpSystemFont;
	const char* const kLabel = "LOAD SAVE STATE";
	const f32 textSize = 18.0f, iconSize = 34.0f, gap = 6.0f;
	// two lines in the top right corner, right-aligned: the buttons, and under
	// them what they do, clear of the lives counter at the top centre
	f32 widths[2];
	f32 buttons = 0.0f;
	for (int i = 0; i < hint.count; i++) {
		widths[i] = hint.hasImage[i] ? iconSize : PauseHintTextWidth(font, hint.label[i], textSize);
		buttons += widths[i];
	}
	// the plus between two buttons is an image too: the system font's "+" is the X button
	const f32 plusWidth = 16.0f;
	if (hint.count == 2)
		buttons += plusWidth + 2.0f * gap;
	// the orthograph runs from 0 to the viewport's size
	const JDrama::TRect& viewport = gfx->getViewport();
	const PauseHintPlace place = PauseHintPlaceNow(viewport);
	const f32 right       = place.right;
	const f32 buttonsLine = place.buttonsLine, labelLine = place.labelLine;

	J2DOrthoGraph graph(viewport);
	graph.setPort(); // the menu's screen left its own projection
	graph.setup2D();
	const f32 label = PauseHintTextWidth(font, kLabel, textSize);
	GXPC_HudPieceBegin(right - (buttons > label ? buttons : label), place.edge);
	// a drop shadow, then the hint (the icons' shadow is their shape in black)
	for (int pass = 0; pass < 2; pass++) {
		const f32 offset = pass == 0 ? 2.0f : 0.0f;
		const JUtility::TColor colour
		    = pass == 0 ? JUtility::TColor(0, 0, 0, alpha / 2) : JUtility::TColor(255, 255, 255, alpha);
		f32 x = right - buttons + offset;
		const f32 y = buttonsLine + offset;
		font->setGX();
		font->setCharColor(colour);
		for (int i = 0; i < hint.count; i++) {
			if (i == 1) {
				font->drawChar_scale(x + gap, y - 2.0f, plusWidth, plusWidth, PORT_PROMPT_PLUS, false);
				x += plusWidth + 2.0f * gap;
			}
			if (hint.hasImage[i])
				font->drawChar_scale(x, y + 4.0f, iconSize, iconSize, PORT_PROMPT_SAVESTATE + i, false);
			else
				font->drawString_size_scale(x, y, textSize, textSize, hint.label[i], strlen(hint.label[i]), false);
			x += widths[i];
		}
		font->drawString_size_scale(right - label + offset, labelLine + offset, textSize, textSize, kLabel,
		                            strlen(kLabel), false);
	}
	GXPC_HudPieceEnd();
	gfx->setScissor(gfx->getScissor());
}

// Port: the settings hint under the save state one (settings menu,
// src/settings_menu.cpp): the Y button, which the system font draws as the
// controller in use labels it, and "SETTINGS". Pressing it while
// paused opens the menu (move below).
static void PauseSettingsHintDraw(TPauseMenu2* menu, JDrama::TGraphics* gfx)
{
	if (menu->mState == TPauseMenu2::MENU_SAVING || menu->mState == TPauseMenu2::MENU_CLOSED
	    || SaveStateMenuIsOpen() || SettingsMenuIsOpen())
		return;
	const u8 alpha = menu->mMenuPane->getAlpha(); // fades with the menu
	if (!alpha)
		return;
	JUTResFont* font = gpSystemFont;
	const char* const kLabel = "\xA5 SETTINGS";
	const f32 textSize = 18.0f;
	const JDrama::TRect& viewport = gfx->getViewport();
	const PauseHintPlace place = PauseHintPlaceNow(viewport);
	const f32 right = place.right;
	const f32 labelLine = place.settingsLine;
	const f32 width = PauseHintTextWidth(font, kLabel, textSize);
	J2DOrthoGraph graph(viewport);
	graph.setPort(); // the menu's screen left its own projection
	graph.setup2D();
	// at the right edge with the save state hint (widescreen_hud = edges)
	GXPC_HudPieceBegin(right - width, place.edge);
	// a drop shadow, then the hint
	for (int pass = 0; pass < 2; pass++) {
		const f32 offset = pass == 0 ? 2.0f : 0.0f;
		font->setGX();
		font->setCharColor(pass == 0 ? JUtility::TColor(0, 0, 0, alpha / 2) : JUtility::TColor(255, 255, 255, alpha));
		font->drawString_size_scale(right - width + offset, labelLine + offset,
		                            textSize, textSize, kLabel, strlen(kLabel), false);
	}
	GXPC_HudPieceEnd();
	gfx->setScissor(gfx->getScissor());
}

// A position-only state load closes the menu as Continue does (patch
// zzzz-savestate-01).
void PauseMenuCloseForStateLoad()
{
	TPauseMenu2* menu = gpMarDirector ? gpMarDirector->unkAC : nullptr;
	if (!menu || menu->mState != TPauseMenu2::MENU_OPEN)
		return;
	menu->mSelectedItem       = 0;
	menu->mSelectionConfirmed = true;
	menu->setDrawEnd();
}

// Port: QUIT GAME (src/pause_quit.cpp), an item after the menu's own: after
// EXIT AREA, or after SAVE where there is none (Delfino Plaza), in EXIT
// AREA's place. It is a picture as theirs are, made from EXIT AREA's (tx_3's
// PIC1 in pause_1.blo) with its own lettering. The menu's fields stay where
// retail has them (Eclipse's code reads and sets them, mNumItems among them),
// so it is kept here, as item mNumItems.
static J2DPicture* sQuitItem;
static JUTRect sQuitBounds;
static s32 sMenuPaneY; // t_0's y in the layout, before the moves in load()

static inline bool PauseIsQuitItem(const TPauseMenu2* menu, s32 i)
{
	return sQuitItem && i == menu->mNumItems;
}

static inline s32 PauseItemCount(const TPauseMenu2* menu)
{
	return menu->mNumItems + (sQuitItem ? 1 : 0);
}

static inline J2DPicture* PauseItem(TPauseMenu2* menu, s32 i)
{
	return PauseIsQuitItem(menu, i) ? sQuitItem : menu->mMenuItems[i];
}

static inline JUTRect& PauseItemBounds(TPauseMenu2* menu, s32 i)
{
	return PauseIsQuitItem(menu, i) ? sQuitBounds : menu->mOrigItemBounds[i];
}

static u32 PauseBE32(const u8* p)
{
	return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

// The menu gets the item when there is a picture for it.
static void PauseQuitItemMake(TPauseMenu2* menu, J2DPicture* exitArea)
{
	sQuitItem             = nullptr;
	int artWidth          = 0;
	const ResTIMG* art    = PauseQuitArt(&artWidth);
	const u8* blo         = (const u8*)JKRGetResource("/game_6/scrn/pause_1.blo");
	if (!art || !exitArea || !exitArea->getTexture(0) || !blo || memcmp(blo, "SCRNblo1", 8) != 0)
		return;
	// tx_3's PIC1 (the layout is big-endian, as J2DScreen reads it)
	const u32 size = PauseBE32(blo + 8);
	for (u32 at = 0x20; at + 16 <= size;) {
		const u32 n = PauseBE32(blo + at + 4);
		if (n < 8 || at + n > size)
			return;
		if (!memcmp(blo + at, "PIC1", 4) && !memcmp(blo + at + 12, "tx_3", 4)) {
			JSUMemoryInputStream stream(blo + at, n);
			J2DPicture* item = new J2DPicture(menu->mMenuPane, &stream, true);
			item->hide();
			if (!item->getTexture(0))
				return;
			item->changeTexture(art, 0);
			item->setUserInfo('tx_4');
			// as wide as its lettering, at EXIT AREA's scale; placed in loadAfter()
			const JUTRect& bounds = exitArea->getBounds();
			const s32 w           = artWidth * bounds.getWidth() / exitArea->getTexture(0)->getWidth();
			item->setBounds(JUTRect(0, 0, w, bounds.getHeight()));
			// it turns about its own middle (the layout's base position was
			// worked out for EXIT AREA's size)
			item->setBasePosition(item->mBasePosition);
			sQuitItem = item;
			return;
		}
		at += n;
	}
}

// The items lean 12 degrees, their centres on a slant down and to the right.
// QUIT GAME goes on under the others: in EXIT AREA's place without it, else
// a fourth row, the rows a little closer (36 apart, not 40 and 39) to keep
// it clear of the stage name under them; and where the menu comes down 30 for
// a stage with no episode name (load(), and Eclipse's own), only 15.
static void PauseQuitItemLayout(TPauseMenu2* menu)
{
	if (!sQuitItem)
		return;
	const JUTRect& first = menu->mMenuItems[0]->getBounds();
	const JUTRect& third = menu->mMenuItems[2]->getBounds();
	const f32 x0 = (first.x1 + first.x2) * 0.5f, y0 = (first.y1 + first.y2) * 0.5f;
	const f32 slant = ((third.x1 + third.x2) * 0.5f - x0) / ((third.y1 + third.y2) * 0.5f - y0);
	const bool closer = menu->mNumItems == 3;
	const f32 pitch   = closer ? 36.0f : ((third.y1 + third.y2) * 0.5f - y0) / 2;
	if (closer) {
		const s32 down = menu->mMenuPane->getBounds().y1 - sMenuPaneY;
		if (down > 15)
			menu->mMenuPane->add(0, 15 - down);
	}
	for (s32 i = 1; i < PauseItemCount(menu); i++) {
		if (!closer && !PauseIsQuitItem(menu, i))
			continue; // the game's own rows stay where they are
		J2DPicture* item = PauseItem(menu, i);
		const JUTRect& r = item->getBounds();
		const s32 w = r.getWidth(), h = r.getHeight();
		const s32 x = (s32)(x0 + slant * pitch * i - w * 0.5f + 0.5f);
		const s32 y = (s32)(y0 + pitch * i - h * 0.5f + 0.5f);
		item->setBounds(JUTRect(x, y, x + w, y + h));
	}
}
#endif

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>
#include <System/DummyMactorString.hpp>
#include <System/DummyStrings.hpp>
#include <sms_modhook.h>

// fabricated: the draw switch, inlined at each perform site (retail lays the
// two orthographs of each site out in reverse source order).
void TPauseMenu2::draw(JDrama::TGraphics* gfx)
{
#ifdef TARGET_PC
	// under the save state menu only the paused game shows
	if (mState == MENU_OPEN && SaveStateMenuIsOpen()) {
		SaveStateMenuSetAlpha(mMenuPane->getAlpha());
		return;
	}
	// and under the settings menu
	if (mState == MENU_OPEN && SettingsMenuIsOpen()) {
		SettingsMenuSetAlpha(mMenuPane->getAlpha());
		return;
	}
#endif
	switch (mState) {
	case MENU_APPEARING: {
		J2DOrthoGraph graph(gfx->getViewport());
		graph.setup2D();
		mScreen->draw(0, 0, &graph);
		gfx->setScissor(gfx->getScissor());
	} break;
	case MENU_OPEN:
	case UNK2:
	case MENU_SAVING:
	case MENU_DISAPPEARING: {
		J2DOrthoGraph graph(gfx->getViewport());
		graph.setup2D();
		mScreen->draw(0, 0, &graph);
		gfx->setScissor(gfx->getScissor());
	} break;
	default:
		break;
	}
#ifdef TARGET_PC
	PauseStateHintDraw(this, gfx);
	PauseSettingsHintDraw(this, gfx);
	// the Shine and blue coin tracker at the bottom left (src/pause_tracker.cpp),
	// out of the way of the save dialog
	if (port_pause_tracker && mState != MENU_SAVING && mState != MENU_CLOSED) {
		PauseTrackerDraw(gfx->getViewport(), mMenuPane->getAlpha());
		gfx->setScissor(gfx->getScissor());
	}
	// the save state and settings menus fade with the pause menu (they draw last in the frame)
	if (mState == MENU_OPEN) {
		SaveStateMenuSetAlpha(mMenuPane->getAlpha());
		SettingsMenuSetAlpha(mMenuPane->getAlpha());
	} else {
		SaveStateMenuClose();
		SettingsMenuClose();
	}
#endif
}

TPauseMenu2::TPauseMenu2(const char* pName)
    : JDrama::TViewObj(pName)
    , mState(MENU_CLOSED)
    , mScreen(nullptr)
    , mBackground(nullptr)
    , mMenuPane(nullptr)
    , mStageName(nullptr)
    , mStagePane(nullptr)
    , mScenarioName(nullptr)
    , mSelectedItem(0)
    , mBounceAnim(0.0f)
    , mFadeAnim(0.0f)
    , mFirstItemAngle(0)
    , unkFC(6)
    , mEffectKeyFrame(3)
    , mEffectStretch(129)
    , mNumItems(3)
    , mPressedB(false)
    , mSelectionConfirmed(false)
    , mEmitter(nullptr)
    , unk114(0)
{
}

// fabricated: name-and-return binders, each a pool slot in load().
static inline JKRArchive* PauseArchive()
{
	JKRArchive* arch = (JKRArchive*)JKRFileLoader::getVolume("game_6");
	return arch;
}

static inline J2DPicture* PauseSearchPicture(J2DScreen* screen, u32 tag)
{
	J2DPicture* pic = (J2DPicture*)screen->search(tag);
	return pic;
}

static inline u8 PauseCurrentMap(TMarDirector* director)
{
	u8 map = director->getCurrentMap();
	return map;
}

void TPauseMenu2::load(JSUMemoryInputStream& pStream)
{
	JDrama::TViewObj::load(pStream);

	JKRArchive* arch = PauseArchive();
	mScreen          = new J2DSetScreen("pause_1.blo", arch);
	mScreen->setCullBack(GX_CULL_BACK);

#ifdef TARGET_PC
	// Eclipse (assignExitAreaStages at retail 0x80156B70, in place of the
	// load of gpApplication.mCurrArea.unk0; r3 = &gpApplication, and it
	// reads r29 = this and sets mNumItems itself); the word at 0x80156B80
	// (a nop) drops the store below.
	unsigned int sms_mod_w_;
	void* sms_mod_t_ = SMS_MOD_SITE(0x80156B70);
	if (sms_mod_t_) {
		SMS_MOD_GPR(29, this);
		((void (*)(TApplication*))sms_mod_t_)(&gpApplication);
	}
	if (!sms_mod_t_ && gpApplication.mCurrArea.unk0 <= 1
	    && !sms_mod_word(0x80156B80, &sms_mod_w_))
#else
	if (gpApplication.mCurrArea.unk0 <= 1)
#endif
	{
		// Hide "Exit Area" option in Delfino Plaza.
		mNumItems = 2;
	}

	mBackground = mScreen->search('mask');
	mMenuPane   = mScreen->search('t_0');
#ifdef TARGET_PC
	// QUIT GAME, made from EXIT AREA (above)
	sMenuPaneY = mMenuPane->getBounds().y1;
	PauseQuitItemMake(this, (J2DPicture*)mScreen->search('tx_3'));
#endif

	for (s32 i = 0; i < 5; i++) {
		mPauseLetters[i] = PauseSearchPicture(mScreen, 'pa00' + i);
	}

	for (s32 i = 0; i < 3; i++) {
		mMenuItems[i] = (J2DPicture*)mScreen->search('tx_1' + i);

#ifdef TARGET_PC
		// with QUIT GAME in EXIT AREA's place they stay where they are
		if (mNumItems == 2 && !sQuitItem) {
#else
		if (mNumItems == 2) {
#endif
			mMenuItems[i]->add(
			    0, VERSION_SELECT(GMSJ01(14), GMSP01(20), GMSE01(20)));
		}
		mMenuItems[i]->hide();
	}

#ifdef VERSION_GMSP01
	unk20 = mScreen->search('brek');
#endif

	mStageName = (J2DTextBox*)mScreen->search('map');
	mStageName->setFont(gpSystemFont);

	mScenarioName = (J2DTextBox*)mScreen->search('task');
	SMSMakeTextBuffer(mScenarioName, 0x80);
	mScenarioName->setFont(gpSystemFont);

	mStagePane = mScreen->search('brek');

	u32 shineStage = SMS_getShineStage(SMSGetMarDirector()->mMap);
	s32 flag       = TFlagManager::getInstance()->getFlag(0x40003);

#ifdef VERSION_GMSP01
	void* stageBmg = JKRFileLoader::getGlbResource("/cmn2d/stagename.bmg");
	if (gpMarDirector->mMap == 0x14)
		shineStage = 0;
	mStageName->setString(SMSGetMessageData(stageBmg, shineStage));
#else
	mStageName->setString(({ typedef __typeof__(SMSGetMessageData(
	    JKRFileLoader::getGlbResource("/common/2d/stagename.bmg"), shineStage)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80156D2C); sms_mod_t_ ? ((__typeof__(static_cast<sms_mod_r_ (*)(void*, u32)>(&SMSGetMessageData)))sms_mod_t_)(JKRFileLoader::getGlbResource("/common/2d/stagename.bmg"), shineStage) : SMSGetMessageData(
	    JKRFileLoader::getGlbResource("/common/2d/stagename.bmg"), shineStage); }));
#endif

	if (PauseCurrentMap(SMSGetMarDirector()) != 0xF) {
		void* scenarioBmg = JKRFileLoader::getGlbResource(
		    VERSION_SELECT(GMSJ01("/common/2d/scenarioname.bmg"),
		                   GMSP01("/cmn2d/scenarioname.bmg"),
		                   GMSE01("/common/2d/scenarioname.bmg")));
		s16 shineID = SMS_getShineID(shineStage, flag, false);
#ifdef TARGET_PC
		{
			// the Shine the episode stands for, as extensions may have it (port_ext.h)
			int sms_ext_id = shineID;
			port_ext_episode_shine((int)shineStage, (int)flag, &sms_ext_id);
			shineID = (s16)sms_ext_id;
		}
#endif
		const char* scenarioName;
#ifdef TARGET_PC
		// BetterSunshineEngine: the word at 0x80156D5C (`b 0x80156E04`) goes
		// straight to the scenario-name call, past the checks and the pane
		// moves; that call is loadScenarioNameFromBMGAfterStubStub at retail
		// 0x80156E04 (r3 = the bmg; it reads r29 = this).
		void* sms_mod_n_ = SMS_MOD_SITE(0x80156E04);
		if (sms_mod_n_ && sms_mod_word(0x80156D5C, &sms_mod_w_)) {
			SMS_MOD_GPR(29, this);
			scenarioName = ((const char* (*)(void*))sms_mod_n_)(scenarioBmg);
		} else
#endif
		if (scenarioBmg == nullptr || shineID == -1 || shineStage == 0) {
			scenarioName = "";
			mStageName->add(0, 0xF);
			mMenuPane->add(0, 0x1E);
		} else {
			scenarioName =
#ifdef TARGET_PC
			    sms_mod_n_ ? (SMS_MOD_GPR(29, this),
			                  ((const char* (*)(void*))sms_mod_n_)(scenarioBmg)) :
#endif
			    SMSGetMessageData(
			    scenarioBmg, (u16)SMS_getNormalStage(shineID));
		}
#ifdef TARGET_PC
		// MSL's printf prints a null %s as nothing, the host's as "(null)";
		// BetterSunshineEngine's scenario name (above) is null for an area
		// it has no scenarios for.
		if (scenarioName == nullptr)
			scenarioName = "";
#endif
		snprintf(mScenarioName->getStringPtr(), 0x80, "%s", scenarioName);
	}
}

// fabricated: binding levels over the pane arrays, +8 of low region each.
static inline J2DPane* PauseBackgroundFork(const TPauseMenu2* p)
{
	return p->mBackground;
}

static inline J2DPane* PauseBackground(const TPauseMenu2* p)
{
	J2DPane* x = PauseBackgroundFork(p);
	return x;
}

static inline J2DPicture* PauseMenuItem(J2DPicture** items, s32 i)
{
	J2DPicture* x = items[i];
	return x;
}

static inline J2DPicture* PauseLetter(J2DPicture** letters, s32 i)
{
	J2DPicture* x = letters[i];
	return x;
}

void TPauseMenu2::loadAfter()
{
	// "Save data"
	mCardSave = JDrama::TNameRefGen::search<TCardSave>("データセーブ");

	mItemColor = PauseMenuItem(mMenuItems, 0)->getWhite();

	PauseQuitItemLayout(this);
	for (s32 i = 0; i < PauseItemCount(this); i++) {
		PauseItemBounds(this, i) = PauseItem(this, i)->getBounds();
	}

	for (s32 i = 0; i < 5; i++) {
		mOrigLetterBounds[i] = mPauseLetters[i]->getBounds();
		mOrigLetterAngles[i] = mPauseLetters[i]->getRotation();
	}

	mBackgroundAlpha       = PauseBackground(this)->mAlpha;
	mBackgroundFadeInSpeed = mBackgroundAlpha / 45.0f;

	mFirstItemAngle = mMenuItems[0]->mRotation;

	if (mFirstItemAngle > 180) {
		mFirstItemAngle -= 360;
	}

	mGamePad = gpMarDirector->unk18[0];
}

// fabricated: a direct-return fork over a menu item, +4 below and +4 above the
// item rect.
static inline J2DPicture* PauseMenuItemFork(const TPauseMenu2* p, s32 i)
{
	return p->mMenuItems[i];
}

// appearWindow and disappearWindow are weak but out of line in the map:
// `inline` definitions reached from perform() through one more inline level
// (depth 2, budget 9) are refused there and emitted as weak copies.
inline void TPauseMenu2::appearWindow()
{
	if (mFadeAnim <= 45.0f) {
		for (s32 i = 0; i < 5; i++) {
			// Animate each letter with a delay.
			f32 letterAnim = mFadeAnim - 5.0f * i;
			drawAppearPane(mPauseLetters[i], letterAnim, mOrigLetterBounds[i],
			               (180.0f + mOrigLetterAngles[i] - 9.0f * letterAnim));
		}

		// Fade in background.
		s32 bgrAlpha = mBackgroundFadeInSpeed * mFadeAnim * 1.5f;
		bgrAlpha = bgrAlpha > mBackgroundAlpha ? mBackgroundAlpha : bgrAlpha;
		mBackground->setAlpha(bgrAlpha);
	}

	// Fade in stage/shine panel.
	s32 stageAlpha = mFadeAnim * mBackgroundFadeInSpeed * 1.5f;
	if (stageAlpha > mBackgroundAlpha) {
		stageAlpha = 0xFF;
	}
	mStagePane->setAlpha(stageAlpha);

	// Animate in menu items.
	if (mFadeAnim >= 30.0f) {
		for (s32 i = 0; i < PauseItemCount(this); ++i) {
			if (!PauseItem(this, i)->isVisible()) {
				PauseItem(this, i)->show();
				PauseItem(this, i)->setAlpha(0);
			}

			JUTRect rect = PauseItemBounds(this, i);

			if (mFadeAnim <= 40.0f) {
				s32 hx = 3.0f * (mFadeAnim - 35.0f);
				s32 hy = 1.5f * (mFadeAnim - 35.0f);
				rect.reform(-hx, -hy, hx, hy);

				PauseItem(this, i)->setBounds(rect);

				// TODO: This looks a bit fake...
				f32 alphaF = 26.0f * (mFadeAnim - 30.0f);
				s32 alpha  = alphaF;
				if ((s32)alphaF > 0xFF) {
					alpha = 0xFF;
				}
				PauseItem(this, i)->setAlpha(alpha);

				// The first item gets some extra "bounce".
				if (i == 0) {
					s16 angle = mFirstItemAngle * 0.1f * (mFadeAnim - 30.0f);
					PauseMenuItemFork(this, i)->mRotation = angle;
				}
			} else if (mFadeAnim <= 45.0f) {
				s32 hx = 3.0f * (mFadeAnim - 45.0f);
				s32 hy = 1.5f * (mFadeAnim - 45.0f);
				rect.reform(hx, hy, -hx, -hy);

				PauseItem(this, i)->setBounds(rect);
			} else if (mFadeAnim >= 46.0f) {
				// Fade in animation complete; set state to open.
				if (mState != MENU_OPEN) {
					mState = MENU_OPEN;
				}
			}
		}
	}

	mFadeAnim += 0.5f;
}

// fabricated: a direct-return fork over the menu pane, +4 below and +4 above
// the letter rects.
static inline J2DPane* PauseMenuPane(const TPauseMenu2* p)
{
	return p->mMenuPane;
}

inline void TPauseMenu2::disappearWindow()
{
	// Delete emitter and reset selected item back to its original size.
	if (mFadeAnim == 0.0f && mEmitter != 0) {
		gpEmitterManager4D2->forceDeleteEmitter(mEmitter);
		PauseItem(this, mSelectedItem)->setBounds(PauseItemBounds(this, mSelectedItem));
	}

	if (mFadeAnim <= 10.0f) {

		// Fade out menu, background, and shine/stage panel.
		s32 alpha
		    = (mMenuPane->getAlpha() - 12) < 0 ? 0 : mMenuPane->getAlpha() - 12;

		mMenuPane->setAlpha(alpha);

		if (alpha < mBackground->getAlpha()) {
			mBackground->setAlpha(alpha);
		}

		if (alpha < mStagePane->getAlpha()) {
			mStagePane->setAlpha(alpha);
		}

		// Shrink letters...
		for (s32 i = 0; i < 5; i++) {
			JUTRect rect = mPauseLetters[i]->getBounds();

			rect.add(0.025f * -rect.x1 + 0.01f * rect.getWidth(),
			         0.025f * -rect.y1 + 0.01f * rect.getHeight());

			rect.resize(0.98f * rect.getWidth(), 0.98f * rect.getHeight());

			mPauseLetters[i]->setBounds(rect);
		}

		// ... and now shrink the menu items in the same manner.
		for (s32 i = 0; i < PauseItemCount(this); i++) {
			JUTRect rect = PauseItem(this, i)->getBounds();
			rect.add(0.025f * -rect.x1 + 0.01f * rect.getWidth(),
			         0.025f * -rect.y1 + 0.01f * rect.getHeight());
			rect.resize(0.98f * rect.getWidth(), 0.98f * rect.getHeight());
			PauseItem(this, i)->setBounds(rect);
		}

		// Rotate menu clockwise.
		PauseMenuPane(this)->mRotation = -mFadeAnim * 2.0f;
	} else {
		// Fade out animation complete; set state to MENU_CLOSED.
		mState = MENU_CLOSED;
	}

	mFadeAnim += 0.5f;
}

// fabricated: the move half of perform, inlined there. Its stack objects are
// laid out as one callee's (reverse source order), and appearWindow and
// disappearWindow, reached at depth 2, stay out of line as in the map.
inline void TPauseMenu2::move()
{
#ifdef TARGET_PC
	// the save state menu has the pad while it is open
	if (mState == MENU_OPEN && SaveStateMenuIsOpen()) {
		SaveStateMenuMove(mGamePad);
		return;
	}
	// the settings menu has it while it is open, and Y opens it
	if (mState == MENU_OPEN && SettingsMenuIsOpen()) {
		SettingsMenuMove(mGamePad);
		return;
	}
	if (mState == MENU_OPEN && mGamePad->testTrigger(JUTGamePad::Y)) {
		SettingsMenuOpen();
		return;
	}
	// L and R step the tracker through the areas (src/pause_tracker.cpp)
	if (mState == MENU_OPEN && port_pause_tracker)
		PauseTrackerMove(mGamePad);
#endif
	switch (mState) {
	case MENU_APPEARING:
		appearWindow();
		break;
	case MENU_OPEN: {
		s32 curSelectedItem = mSelectedItem;
		if (mGamePad->checkFrameMeaning(0x21)) {
			// Confirm currently selected item.
			if (PauseIsQuitItem(this, curSelectedItem)) {
				// QUIT GAME: the quit prompt, over the menu, which stays open
				SMSGetMSound()->startSoundSystemSE(MSD_SE_SY_DECIDE, 0,
				                                   nullptr, 0);
				PauseQuitRequest();
			} else
			switch (curSelectedItem) {
			case 0:
				mSelectionConfirmed = true;
				SMSRumbleMgr->finishPause();
				gpMSound->pauseOff(0);
				SMSGetMarDirector()->getConsole()->pauseOut();
				mFadeAnim = 0.0f;
				mState    = MENU_DISAPPEARING;
				break;
			case 2:
				mSelectionConfirmed = true;
				setDrawEnd();
				break;
			case 3:
				mSelectionConfirmed = true;
				setDrawEnd();
				break;
			case 1:
				SMSGetMSound()->startSoundSystemSE(
				    MSD_SE_SY_PAUSE_ON, 0, nullptr, 0);

				mSelectionConfirmed = true;
				mCardSave->init(0);
				mState = MENU_SAVING;
			default:
				break;
			}
		} else if (mGamePad->checkFrameMeaning(0x40)) {
			// Close pause menu by pressing B.
			mPressedB = true;
			mFadeAnim = 0.0f;
			setDrawEnd();
		} else if (mGamePad->checkFrameMeaning(0x4)) {
			// Select the next item.
			if (PauseItemCount(this) > 2) {
				mSelectedItem = curSelectedItem < (PauseItemCount(this) - 1)
				                    ? curSelectedItem + 1
				                    : 0;
			} else {
				// don't loop back around with less than three items
				mSelectedItem = PauseItemCount(this) - 1;
			}
			if (mSelectedItem != curSelectedItem) {
				SMSGetMSound()->startSoundSystemSE(MSD_SE_SY_CURSOR,
				                                   0, nullptr, 0);

				JUTRect& bounds = PauseItemBounds(this, curSelectedItem);
				PauseItem(this, mSelectedItem)->setWhite(mItemColor);
				PauseItem(this, curSelectedItem)->setWhite(JUtility::TColor());
				PauseItem(this, curSelectedItem)->setBounds(bounds);

				mBounceAnim = 0.0f; // reset animation

				// Remove spark particles.
				if (mEmitter != nullptr) {
					gpEmitterManager4D2->forceDeleteEmitter(
					    mEmitter);
				}
			}
		} else if (mGamePad->checkFrameMeaning(0x2)) {
			// Select the previous item.
			if (PauseItemCount(this) > 2) {
				mSelectedItem = (curSelectedItem == 0u)
				                    ? PauseItemCount(this) - 1
				                    : curSelectedItem - 1;
			} else {
				mSelectedItem = 0;
			}

			if (mSelectedItem != curSelectedItem) {
				SMSGetMSound()->startSoundSystemSE(MSD_SE_SY_CURSOR,
				                                   0, nullptr, 0);

				JUTRect& bounds = PauseItemBounds(this, curSelectedItem);
				PauseItem(this, mSelectedItem)->setWhite(mItemColor);
				PauseItem(this, curSelectedItem)->setWhite(JUtility::TColor());
				PauseItem(this, curSelectedItem)->setBounds(bounds);

				mBounceAnim = 0.0f;

				if (mEmitter != nullptr) {
					gpEmitterManager4D2->forceDeleteEmitter(
					    mEmitter);
				}
			}
		}

		JUTRect animItemBounds = PauseItemBounds(this, mSelectedItem);
		if (mBounceAnim == mEffectKeyFrame) {
			// Spawn a "spark" effect from the selected item.
			f32 width = PauseItem(this, mSelectedItem)->getWidth();
			f32 emitterWidth = width / mEffectStretch;

			JUTRect itemBounds
			    = PauseItem(this, mSelectedItem)->getGlobalBounds();

			JGeometry::TVec3<f32> pos(
			    itemBounds.x1 + 0.5f * itemBounds.getWidth(),
			    itemBounds.y1 + 0.5f * itemBounds.getHeight(), 0.0f);
			JPAEmitterManager* manager = gpEmitterManager4D2;
			manager->createEmitter(pos, 0x1FA, nullptr, nullptr);

			mEmitter = gpEmitterManager4D2->unkC8[0][0];
			mEmitter->setEmitterScale(
			    JGeometry::TVec3<f32>(4.0f * emitterWidth, 1.0f, 1.0f));
		}

		if (mBounceAnim < 18.0f) {
			s32 hw = mBounceAnim;
			s32 hh = 0.5f * mBounceAnim;
			animItemBounds.reform(-hw, -hh, hw, hh);
			PauseItem(this, mSelectedItem)->setBounds(animItemBounds);

			s32 colorShift = 10.0f * mBounceAnim;
			PauseItem(this, mSelectedItem)->setWhite(mItemColor + (colorShift << 24));
		} else if (mBounceAnim < 35.0f) {
			s32 hw = mBounceAnim - 35.0f;
			s32 hh = 0.5f * (mBounceAnim - 35.0f);
			animItemBounds.reform(hw, hh, -hw, -hh);
			PauseItem(this, mSelectedItem)->setBounds(animItemBounds);

			s32 colorShift = (35.0f - mBounceAnim) * 10.0f;
			PauseItem(this, mSelectedItem)->setWhite(mItemColor + (colorShift << 24));
		} else {
			// Loop animation.
			mBounceAnim = -0.5f;
			unkFC *= -1;
		}

		mBounceAnim += 0.5f;
	} break;
	case MENU_DISAPPEARING:
		disappearWindow();
		break;
	default:
		break;
	}
}

// TODO: frame 0x570 vs retail 0x5f8, instructions exact. The named `pos`
// and emitter manager give retail's conversion schedule and registers.
void TPauseMenu2::perform(u32 cue, JDrama::TGraphics* graphics)
{
	if (SMSGetMarDirector()->mState == TMarDirector::STATE_UNK5) {
		if (mState == MENU_SAVING) {
			if (cue & CUE_MOVE) {
				if (mCardSave->unk2DF != 0) {
					mSelectionConfirmed = false;
					mState              = MENU_OPEN;
				}

				s16 alpha = mMenuPane->getAlpha();

				alpha -= 16;
				if (alpha < 0) {
					alpha = 0;
				}

				mMenuPane->setAlpha(alpha);
			}
			if (cue & CUE_DRAW) {
				draw(graphics);
			}
		} else {
			if (cue & CUE_MOVE)
				move();

			if (cue & CUE_DRAW) {
				draw(graphics);
			}
		}
	}
}

u8 TPauseMenu2::getNextState()
{
	u8 state = 2;
	if (mSelectionConfirmed) {
		switch (mSelectedItem) {
		case 0:
			if (mState == MENU_CLOSED) {
				state = 0;
			}
			break;
		case 1:
			if (mState == MENU_CLOSED) {
				state = mCardSave->getNextState();
			}
			break;
		case 2:
			if (mState == MENU_CLOSED) {
				state = 5;
			}
			break;
		default:
			state = 0;
			break;
		}
	} else {
		if (mPressedB && mState == MENU_CLOSED) {
			state = 0;
		}
	}
	return state;
}

// Binding level over the director's console read.
static inline TGCConsole2* PauseConsole(TMarDirector* director)
{
	TGCConsole2* console = director->getConsole();
	return console;
}

void TPauseMenu2::setDrawStart()
{
	mPressedB           = false;
	mSelectionConfirmed = false;
	mSelectedItem       = 0;
	mFadeAnim           = 0.0f;
	mState              = MENU_APPEARING;
	mBounceAnim         = 0.0f;
	PauseMenuItem(mMenuItems, 0)->mWhite   = mItemColor;
	PauseMenuItem(mMenuItems, 0)->mVisible = false;

	for (s32 i = 1; i < PauseItemCount(this); ++i) {
		PauseItem(this, i)->mWhite   = 0xFFFFFFFF;
		PauseItem(this, i)->mVisible = false;
	}

	mPauseLetters[0]->mRotation = u16(mOrigLetterAngles[0] + 180.0f);
	mPauseLetters[1]->mRotation = u16(mOrigLetterAngles[1] + 180.0f);
	mPauseLetters[2]->mRotation = u16(mOrigLetterAngles[2] + 180.0f);
	mPauseLetters[3]->mRotation = u16(mOrigLetterAngles[3] + 180.0f);
	mPauseLetters[4]->mRotation = u16(mOrigLetterAngles[4] + 180.0f);

	mMenuPane->setAlpha(255);
	mMenuPane->mRotation = 0.0f;
	PauseConsole(SMSGetMarDirector())->pauseIn();
	SMSRumbleMgr->startPause();
	gpMSound->pauseOn(true);
#ifdef TARGET_PC
	// the tracker opens on the area Mario is in, counted afresh
	PauseTrackerReset();
#endif
	// TODO: frame-exact; four stack markers on the TColor assignment temps
	// (0x58/0x50 retail vs 0x60/0x5c) — known-open JUTColor temp stride.
	// Tried (cc50): setWhite()/TColor()/TColor(u32)/set(u32)/(u32) spellings at
	// both sites and binder/raw/fork per item site (81 combos); none moves the
	// two temps without changing the frame.
	// c-h8: raw mMenuItems[i] with setWhite() and hide() gives retail's
	// 8-byte TColor stride at frame 0xa0; a J2DPane::setRotation(f32) on the
	// menu pane is +8 (one word above the TColors); still one word above and
	// three below missing.
}

void TPauseMenu2::setDrawEnd()
{
	SMSRumbleMgr->finishPause();
	gpMSound->pauseOff(0);
	PauseConsole(gpMarDirector)->pauseOut();
	mFadeAnim = 0.0f;
	mState    = MENU_DISAPPEARING;
}

void TPauseMenu2::drawAppearPane(J2DPicture* picture, f32 anim, JUTRect& rect,
                                 f32 rotation)
{
	if (anim < 0.0f) {
		if (picture->isVisible()) {
			picture->hide();
		}
	} else if (!(anim >= 20.0f)) {
		if (!picture->isVisible()) {
			picture->show();
			picture->setAlpha(0);
		}

		if (anim == 2.0f) {
			JUTRect rect = picture->getGlobalBounds();

			// TODO: instructions exact; frame 0x10 short (0x98 vs 0xa8): retail
			// has three more words below the setBounds JUTRect temporary; the
			// word above `rect` is only the 8-byte alignment of the conversion
			// temps (c-r10). `picture->mBounds = JUTRect(...)` gives +8 with
			// the temporary one word too high. The named manager gives retail's x1-in-r5
			// colouring; with an unnamed temporary vec it misschedules (0xa0).
			JGeometry::TVec3<f32> pos(rect.x1 + 0.5f * rect.getWidth(),
			                          rect.y1 + 0.5f * rect.getHeight(), 0.0f);
			JPAEmitterManager* manager = gpEmitterManager4D2;
			manager->createEmitter(pos, 0x1F9, nullptr, nullptr);
		}

		f32 normalisedAngle = 0.05f * anim;
		s32 shrink = 2.0f * normalisedAngle * (1.0f - normalisedAngle) * 80.0f;
		s32 offset = 0.75f * (19.0f - anim);
		picture->mRotation = rotation;
		picture->setBounds(rect.x1 + offset, rect.y1 - shrink + offset,
		                   rect.x2 - offset, rect.y2 - shrink - offset);

		u16 alpha = anim * 12.8f;
		if (alpha > 255) {
			alpha = 255;
		}
		picture->setAlpha(alpha);
	}
}
