#include <GC2D/SunGlass.hpp>
#include <Camera/SunMgr.hpp>
#include <JSystem/JParticle/JPAEmitterManager.hpp>
#include <Player/MarioAccess.hpp>
#include <System/FlagManager.hpp>
#ifdef TARGET_PC
#include <sms_modhook.h>

// Eclipse (darkness.cpp) replaces the Delfino test of getShineAlpha's
// expansions in loadAfter and startFade; this is its alpha without the test.
// Like getShineAlpha it divides by retail's 120.0 constant, which
// BetterSunshineEngine sets to its own shine count (modhook-03): with 120,
// past 121 of Eclipse's shines the factor went negative and the u8 wrapped
// (-2 is 254), a near-opaque black tint over Delfino Plaza.
extern "C" f32 sms_port_sunGlassShineMax;
static inline u8 SunGlassTintAlpha(const TSunGlass* glass)
{
	return (u8)((f32)(glass->unk1E - glass->unk1F)
	            * (1.0f
	               - (f32)SMSGetFlagManager()->getFlag(0x40000)
	                     / sms_port_sunGlassShineMax));
}
#endif
#include <System/MarDirector.hpp>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <sms_modhook.h>

extern JPAEmitterManager* gpEmitterManager4D2;

// A binding level over the flag-manager fetch, worth +16 of low region and
// landing startFade's frame at 0x68 exactly (batch 131; batch 121's rule that
// one level at one site is occasionally +16 rather than +8).
static inline TFlagManager* SunGlassGetFlagManager()
{
	TFlagManager* m = SMSGetFlagManager();
	return m;
}

void TSunGlass::startFade(int type, bool arg1)
{
	// The shine count is read and thrown away here in retail: the read is the
	// only reason startFade's frame carries a named 4-byte slot at 0x58.
	// TODO: dead in the shipped build; presumably fed a removed debug print.
	s32 shineCount = SunGlassGetFlagManager()->getFlag(0x40000);

#ifdef TARGET_PC
	// Eclipse (darkness.cpp): the words at 0x8017D5C0 and 0x8017D654
	// (nops) drop the Delfino test of the two getShineAlpha expansions.
	unsigned int sms_mod_w_;
#endif
	if (type == 2) {
#ifdef TARGET_PC
		unk1D = sms_mod_word(0x8017D5C0, &sms_mod_w_) ? SunGlassTintAlpha(this)
		                                              : getShineAlpha();
#else
		unk1D = getShineAlpha();
#endif
		unk1C = 100;
	} else {
		unk1D = 100;
#ifdef TARGET_PC
		unk1C = sms_mod_word(0x8017D654, &sms_mod_w_) ? SunGlassTintAlpha(this)
		                                              : getShineAlpha();
#else
		unk1C = getShineAlpha();
#endif
	}

	unk26 = arg1;
	unk24 = 0;
}

void TSunGlass::changeAlpha(u8*) { }

void TSunGlass::draw(const JDrama::TRect& rect, JUtility::TColor color)
{
	if (color.a == 0)
		return;

	GXSetNumChans(1);
	GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX,
	              GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
	GXSetChanCtrl(GX_COLOR1A1, GX_DISABLE, GX_SRC_REG, GX_SRC_REG,
	              GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);

	Mtx m;
	MTXTrans(m, 0.0f, 0.0f, 0.0f);
	GXLoadPosMtxImm(m, GX_PNMTX0);
	GXSetCurrentMtx(GX_PNMTX0);
	GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
	GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY,
	                  GX_FALSE, GX_PTIDENTITY);
	GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
	GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
	GXClearVtxDesc();
	GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
	GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
	GXSetNumChans(1);
	GXSetNumTexGens(0);
	GXSetNumTevStages(1);
	GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);

	if (unk1A & 2)
		GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_NOOP);
	else
		GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA,
		               GX_LO_NOOP);

	u32 col = color;
	GXBegin(GX_QUADS, GX_VTXFMT0, 4);
	GXPosition3s16(rect.x1, rect.y1, 0);
	GXColor1u32(col);
	GXPosition3s16(rect.x2, rect.y1, 0);
	GXColor1u32(col);
	GXPosition3s16(rect.x2, rect.y2, 0);
	GXColor1u32(col);
	GXPosition3s16(rect.x1, rect.y2, 0);
	GXColor1u32(col);
	GXEnd();
}

void TSunGlass::perform(u32 cue, JDrama::TGraphics* graphics)
{
	if ((cue & CUE_MOVE) && unk26 != 0) {
		unk14.a = (u8)((f32)unk1D
		               + (f32)(unk24 * (unk1C - unk1D)) / (f32)(s16)unk22);
		if (unk24 < (s16)unk22)
			unk24++;
		else
			unk26 = 0;
	}

	if (cue & CUE_DRAW)
		draw(graphics->getViewport(), unk14);
}

// Both this and changeAlpha(u8*) are UNUSED at 0xa4 in the map, and this body
// reproduces 0xa4 exactly, so the two really are same-sized siblings.
// TODO: changeAlpha's body is still unknown. `changeAlpha(u8* p) { *p =
// getShineAlpha(); }` is the only shape that explains the equal sizes, but it
// compiles to 0xb4 and buys none of startFade's frame, so it is not written
// here. Writing the computation into `*p` directly is 0xb4 too.
//
// TODO: this expansion is 8 bytes of low region short at every site. A dead
// 8-byte non-trivial local here (a `struct { ~T(); u32 a, b; }` probe) takes
// both TSunGlass::loadAfter and startFade to 100% at unchanged instruction
// counts, and unlike the accessor forks below it does not saturate across the
// two expansions in startFade. Nothing in the body wants an 8-byte object, so
// it is left out; see docs/catalog/frame-gaps.md "The dead low region".
#ifdef TARGET_PC
// Port: the 120.0 shine count at which the sun's glare is gone is a constant
// in retail's .sdata2 (@1863, 0x80412548) that code mods overwrite with their
// own shine count (platform/mods/eclipse/rawdata.cpp): a variable here.
extern "C" f32 sms_port_sunGlassShineMax;
f32 sms_port_sunGlassShineMax = 120.0f;
#define SUNGLASS_SHINE_MAX sms_port_sunGlassShineMax
#else
#define SUNGLASS_SHINE_MAX 120.0f
#endif

u8 TSunGlass::getShineAlpha()
{
	u8 alpha = 0;
	if (SMSGetMarDirector()->getCurrentMap() == 1)
		alpha = (u8)((f32)(unk1E - unk1F)
		             * (1.0f
		                - (f32)SMSGetFlagManager()->getFlag(0x40000)
		                      / SUNGLASS_SHINE_MAX));
	return alpha;
}

#ifdef TARGET_PC
void TSunGlass::loadAfter()
{
	// Eclipse (checkIfValidStateForSunGlassTint at retail 0x8017D1D0, in
	// place of `li r3, 0`; with the words at 0x8017D1D4 (`cmplwi r3, 1`),
	// 0x8017D1D8 (`li r3, 0`), 0x8017D1DC (`bne 0x8017D24C`) and 0x8017D1E0
	// (a nop)): its result replaces getShineAlpha's Delfino test.
	if (void* sms_mod_t_ = SMS_MOD_SITE(0x8017D1D0)) {
		unk14.a = ((bool (*)())sms_mod_t_)() ? SunGlassTintAlpha(this) : 0;
		return;
	}
	unk14.a = getShineAlpha();
}
#else
void TSunGlass::loadAfter() { unk14.a = getShineAlpha(); }
#endif

void TSunGlass::load(JSUMemoryInputStream& stream)
{
	({ typedef __typeof__(JDrama::TViewObj::load(stream)) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x8017D194); if (sms_mod_t_) ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (JDrama::TNameRef::*)(JSUMemoryInputStream&)>(&JDrama::TNameRef::load))))sms_mod_t_)(this, stream); else JDrama::TViewObj::load(stream); });
	TMarioGamePad* gamePad = SMSGetMarDirector()->getGamePad(1);
	unk10 = gamePad;
}

// Binding level over a raw member read: a register lever in
// TSunShine::perform at an unchanged frame (batch 127).
static inline u8 SunGlassUnk28(const TSunShine* p)
{
	u8 v28 = p->unk28;
	return v28;
}

// TODO: frame 0x30 is exact but every temporary sits 4 bytes low: retail's
// `draw` colour copy is at 0x18 and the emitter position at 0x1c-0x24, ours at
// 0x14 and 0x18-0x20. One 4-byte low-region item below the colour copy is
// missing; accessor levels come in 8-byte steps, so it is not an accessor.
void TSunShine::perform(u32 cue, JDrama::TGraphics* graphics)
{
	if (cue & CUE_DRAW)
		draw(graphics->getViewport(), unk14);

	if (cue & CUE_MOVE) {
		unk14.a = gpSunMgr->getAddColor();
		if (SunGlassUnk28(this) != 0) {
			if (!SMS_IsMarioStatusElecDamage())
				unk28 = 0;
		} else if (SMS_IsMarioStatusElecDamage()) {
			unk28 = 1;
			JGeometry::TVec3<f32> pos(300.0f, 224.0f, 0.0f);
			gpEmitterManager4D2->createEmitter(pos, 0x200, nullptr, nullptr);
		}
	}
}

// Binding level worth +8 of low region, landing TSunShine::loadAfter's frame
// at 0x28 (batch 124).
static inline u8 SunGlassGetCurrentMapL0(TMarDirector* p)
{
	u8 currentMap = p->getCurrentMap();
	return currentMap;
}

static inline u8 SunGlassGetCurrentMap(TMarDirector* p)
{
	u8 currentMap = SunGlassGetCurrentMapL0(p);
	return currentMap;
}

// TODO: frame 0x20 vs 0x28. Instructions are exact; 8 bytes of locals are
// missing with no positional evidence (the function references no stack slot).
// An uninitialised 8- or 12-byte local anywhere in the body lands 0x28 at 23
// instructions. `unk14.set(0x48, 0x30, 0, 0xFF)` and an unnamed
// `JUtility::TColor(...)` temporary are both worth 0 (the temporary also costs
// two instructions); a named `u8 map` and SMSGetMarDirector() are worth 0.
void TSunShine::loadAfter()
{
	JDrama::TViewObj::loadAfter();
	if (SunGlassGetCurrentMap(gpMarDirector) == 6) {
		unk14.r = 0x48;
		unk14.g = 0x30;
		unk14.b = 0;
		unk14.a = 0xFF;
	}
}
