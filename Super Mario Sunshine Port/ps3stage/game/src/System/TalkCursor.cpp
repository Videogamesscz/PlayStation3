#include <System/TalkCursor.hpp>
#include <JSystem/J3D/J3DGraphLoader/J3DModelLoader.hpp>
#include <M3DUtil/MActorData.hpp>
#include <M3DUtil/MActor.hpp>
#include <NPC/NpcBase.hpp>

// rogue
#include <M3DUtil/InfectiousStrings.hpp>

#ifdef TARGET_PC
#include <JSystem/J3D/J3DGraphBase/J3DShape.hpp>
#include <JSystem/J3D/J3DGraphBase/J3DSys.hpp>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <math.h>

// Button prompts (platform gx_prompts.cpp): an RGBA8 64x64 image of the B
// button in the style of the controller in use, or null for the game's own.
extern "C" const void* port_button_glyph(int chr);

// The cursor's model (/common/cursor_b) is a B button face, shape 0 on joint
// 2, over a spinning gem. The face's material adds a white B over a red disc,
// so a picture swapped into either texture cannot show another button's
// colours. With a prompt style, the face is hidden and the prompt is drawn in
// its place instead: a square the face's size (80 units) turned to the
// camera, over everything like the face (Z compare always, no update).
static const f32 cTalkCursorFaceHalf = 40.13569f;

static void TalkCursorDrawPrompt(J3DModel* model, const void* image)
{
	MtxPtr world = model->getAnmMtx(2);
	Vec pos      = { world[0][3], world[1][3], world[2][3] };
	Vec view;
	MTXMultVec(j3dSys.getViewMtx(), &pos, &view);
	f32 scale = sqrtf(world[0][0] * world[0][0] + world[1][0] * world[1][0]
	                  + world[2][0] * world[2][0]);
	Mtx mtx;
	MTXScale(mtx, scale, scale, scale);
	mtx[0][3] = view.x;
	mtx[1][3] = view.y;
	mtx[2][3] = view.z;
	GXLoadPosMtxImm(mtx, GX_PNMTX0);
	GXSetCurrentMtx(GX_PNMTX0);

	GXTexObj tex;
	GXInitTexObj(&tex, (void*)image, 64, 64, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP,
	             GX_FALSE);
	GXInitTexObjLOD(&tex, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE,
	                GX_FALSE, GX_ANISO_1);
	GXLoadTexObj(&tex, GX_TEXMAP0);

	GXSetNumChans(1);
	GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_REG, 0, GX_DF_NONE,
	              GX_AF_NONE);
	GXSetChanMatColor(GX_COLOR0A0, (GXColor) { 255, 255, 255, 255 });
	GXSetNumTexGens(1);
	GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
	GXSetNumIndStages(0);
	GXSetNumTevStages(1);
	GXSetTevDirect(GX_TEVSTAGE0);
	GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
	GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
	GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
	GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE,
	                      GX_CH_ALPHA);
	GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f,
	         (GXColor) { 0, 0, 0, 0 });
	GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA,
	               GX_LO_CLEAR);
	GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GXSetZCompLoc(GX_TRUE);
	GXSetZMode(GX_TRUE, GX_ALWAYS, GX_FALSE);
	GXSetCullMode(GX_CULL_NONE);

	GXClearVtxDesc();
	GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
	GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
	GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
	const f32 r = cTalkCursorFaceHalf;
	GXBegin(GX_QUADS, GX_VTXFMT0, 4);
	GXPosition3f32(-r, r, 0.0f);
	GXTexCoord2f32(0.0f, 0.0f);
	GXPosition3f32(r, r, 0.0f);
	GXTexCoord2f32(1.0f, 0.0f);
	GXPosition3f32(r, -r, 0.0f);
	GXTexCoord2f32(1.0f, 1.0f);
	GXPosition3f32(-r, -r, 0.0f);
	GXTexCoord2f32(0.0f, 1.0f);
	GXEnd();
}
#endif

// The 8 bytes of low region retail has here are one inline expansion: reading
// `unk10` through a level that binds its result. Header round 20 promoted that
// level to `TTalkCursor::getMActor()` in the header (codegen-identical to the
// parked `static inline` it replaced, whole-tree, with this TU still linked).
// Also +8 and interchangeable with it (any one of them closes the function, and
// they do not stack usefully): a binding level on `new MActorAnmData`, on
// `new MActor(anmData)`, or on `JKRGetResource`. Worth zero: the same levels
// without the binding (a plain forwarder above `MActorAnmData::init`,
// `MActor::setModel/setBck/setBrk` or `unkC.on`, all of which sit above real
// `bl`s). Worse: a binding level on `J3DModelLoaderDataBase::load` (frame
// unmoved, 5 diffs).
// Superseded by the above (closure batch 103's 24-combination sweep): a
// non-binding `getMActor()`, naming the `new J3DModel` or loader results,
// `unkC.setBit()`, `MActor* actor = new MActor(anmData); unk10 = actor;`, a
// `setMActor()` setter, a named path string or loader-flag word.
void TTalkCursor::loadAfter()
{
	MActorAnmData* anmData = new MActorAnmData;
	anmData->init("/common/cursor_b", nullptr);
	unk10 = new MActor(anmData);

	MActor* actor = getMActor();
	void* bmd     = JKRGetResource("/common/cursor_b/default.bmd");
	actor->setModel(new J3DModel(J3DModelLoaderDataBase::load(
	                                 bmd, J3DMLF_MaterialPEFull
	                                          | (2 << J3DMLF_TevStageNumShift)),
	                             0, 1),
	                0);
	actor->setBck("icon_rot");
	actor->setBrk("icon_flash");
	unkC.on(CUE_CALC_VIEW | CUE_ENTRY);
}

void TTalkCursor::perform(u32 cue, JDrama::TGraphics* graphics)
{
	if (cue & CUE_DRAW) {
		GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
	} else {
#ifdef TARGET_PC
		// the prompt in place of the B face (TalkCursorDrawPrompt); the face's
		// visibility bit is set to hide it (J3DJoint::entryIn skips such shapes)
		const void* prompt = nullptr;
		if (cue & CUE_ENTRY) {
			prompt = port_button_glyph('#');
			J3DShape* face
			    = unk10->getModel()->getModelData()->getShapeNodePointer(0);
			if (prompt)
				face->onFlag(J3DShpFlag_Visible);
			else
				face->offFlag(J3DShpFlag_Visible);
		}
#endif
		unk10->perform(cue, graphics);
#ifdef TARGET_PC
		if (prompt)
			TalkCursorDrawPrompt(unk10->getModel(), prompt);
#endif
	}
}

// The 24 bytes of low region are two inline expansions: the model fetch
// through one level that binds its result (+0x10) and the NPC receiver through
// one more (+8). Both are placeholders for levels this unit cannot spell --
// `MActor::getModel()` and `TTalkCursor::getMActor()` written to bind, and
// whatever the caller side really hands `getCursorPos()` -- and their headers
// are shared, so they are parked here and reported. `TalkCursorTargetNPC` in
// particular is an identity forwarder: only its binding is load-bearing, and
// its real shape is not recovered.
// Measured over the 0x60 no-level base (retail 0x78, every slot 20 bytes low):
// a binding level on `unk10->getModel()` or on `unk10` alone +0x10 (slot 0x28,
// 8 short), two stacked binding levels on either +0x18 (slot 0x34, 4 long),
// and one binding level on the NPC pointer the missing +8 (slot 0x30 exactly).
// Worth zero, alone and in every pair: binding levels above `unkC.off`/`on`,
// `mtx.translation(...)`, `J3DModel::setBaseTRMtx`, a named or const-qualified
// `TBaseNPC*` local, a `(const TBaseNPC*)` cast at the call site, a helper
// returning the cursor position by value, and 4-, 8- or 12-byte named locals
// declared before `mtx` (they land above it and only move the frame).
// Rejected (instruction changes): `TPosition3f mtx(getCursorPos())`, a named
// `TVec3` for the cursor position, `identity33()` + `setTrans()` spelled out.
static inline J3DModel* TalkCursorModel(TTalkCursor* cursor)
{
	J3DModel* model = cursor->unk10->getModel();
	return model;
}

static inline TBaseNPC* TalkCursorTargetNPC(TBaseNPC* npc)
{
	TBaseNPC* target = npc;
	return target;
}

void TTalkCursor::associateNPC(TBaseNPC* param_1)
{
	if (param_1) {
		TPosition3f mtx;
		mtx.translation(TalkCursorTargetNPC(param_1)->getCursorPos());
		TalkCursorModel(this)->setBaseTRMtx(mtx);
		unkC.off(CUE_CALC_VIEW | CUE_ENTRY);
	} else {
		unkC.on(CUE_CALC_VIEW | CUE_ENTRY);
	}
}
