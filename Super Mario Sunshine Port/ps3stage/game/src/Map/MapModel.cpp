#include <Map/MapModel.hpp>
#include <Map/MapCollisionEntry.hpp>
#include <M3DUtil/MActor.hpp>
#include <Player/MarioAccess.hpp>
#include <Camera/Camera.hpp>
#include <JSystem/J3D/J3DGraphAnimator/J3DModel.hpp>
#include <JSystem/JUtility/JUTNameTab.hpp>
#include <JSystem/J3D/J3DGraphAnimator/J3DJoint.hpp>
#include <JSystem/J3D/J3DGraphBase/J3DMaterial.hpp>
#include <JSystem/J3D/J3DGraphBase/Blocks/J3DPEBlocks.hpp>

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>

void TMapModel::perform(u32 cue, JDrama::TGraphics* graphics)
{
	if (checkFlag(FLAG_DEAD))
		return;

	if ((cue & CUE_CALC_ANIM) != 0 && mUnderpass != nullptr) {
		// NOTE: this seems to be the logic for entering delphino plaza
		// underpasses: if inside, draw them on top of everything and move the
		// camera to top view
		if (SMS_CheckMarioFlag(MARIO_FLAG_VISIBLE)
		    && SMS_GetMarioPos().y < SMS_GetMarioGrLevel() + 200.0f) {
			mUnderpass->awake();

			Mtx view;
			Mtx proj;
			Mtx viewProj;

			Vec up;
			Vec pos;

			gpCamera->JSGGetViewPosition(&pos);
			gpCamera->JSGGetViewUpVector(&up);

			C_MTXLightOrtho(proj, unk38 * 1000.0f, unk38 * -1000.0f,
			                unk38 * -1000.0f, unk38 * 1000.0f, 0.5f, 0.5f, 0.5f,
			                0.5f);
			C_MTXLookAt(view, &pos, &up, gpMarioPos);
			MTXConcat(proj, view, viewProj);

			mUnderpassMaterial->getTexMtx(0)->setEffectMtx(viewProj);
		} else {
			mUnderpass->sleep();
		}
	}

	if ((cue & CUE_CALC_ANIM) != 0) {
		MActor* actor = mActor;
		cue &= ~CUE_CALC_ANIM;
		actor->frameUpdate();
	}

	mActor->perform(cue, graphics);
}

void TMapModel::initUnderpass()
{
	s32 nameIdx = getModelData()->getJointName()->getIndex("underpass");
	if (nameIdx < 0)
		return;

	J3DJoint* underpass = getModelData()->getJointNodePointer(nameIdx);

	int i = 0;
	while (i < getChildrenNum() && getChild(i)->getJoint() != underpass)
		++i;

	mUnderpass         = getChild(i);
	mUnderpassMaterial = underpass->getMesh();
	getUnderpassMaterial()->change();
	getUnderpassMaterial()->setSomeFlag();

	J3DTexCoord* texCoord
	    = getUnderpassMaterial()->getTexCoord(0);
	texCoord->setTexGenType(GX_TG_MTX2x4);
	texCoord->setTexGenSrc(GX_TG_POS);
	texCoord->setTexGenMtx(GX_TEXMTX0);

	J3DTexMtx* texMtxInfo = new J3DTexMtx;
	texMtxInfo->mInfo     = 2;
	mUnderpassMaterial->setTexMtx(0, texMtxInfo);

	J3DZMode* zmode = mUnderpassMaterial->getZMode();
	zmode->setCompareFunc(GX_ALWAYS);
	zmode->setUpdateEnable(GX_FALSE);
}

#ifdef TARGET_PC
// port: coro_ex0's map (the blue and red rail boards in the void) has a shape
// of small grey cubes scattered through the course, material "_o17" over
// B_CoronaEX0_1, translucent from its vertex alphas: leftover placeholder
// geometry, not scenery. J3DJoint::entryIn skips a shape with flag 1 set.
// Matched by its names, which no other map has, so a mod's copy of the course
// loses them too.
static void MapModelHidePlaceholderCubes(J3DModelData* data)
{
	JUTNameTab* materials = data->getMaterialName();
	JUTNameTab* textures  = data->getTextureName();
	if (!materials || !textures || textures->getIndex("B_CoronaEX0_1") < 0)
		return;
	s32 i = materials->getIndex("_o17");
	if (i >= 0 && i < data->getMaterialNum())
		data->getMaterialNodePointer(i)->getShape()->onFlag(J3DShpFlag_Visible);
}
#endif

void TMapModel::initJointModel(TJointModelManager* param_1, const char* param_2,
                               MActorAnmData* param_3)
{
	TJointModel::initJointModel(param_1, param_2, param_3);
#ifdef TARGET_PC
	MapModelHidePlaceholderCubes(getModelData());
#endif
	if (mActor->checkAnmFileExist(param_2, ANM_TYPE_BTK))
		mActor->setBtk(param_2);
	if (mActor->checkAnmFileExist(param_2, ANM_TYPE_BRK))
		mActor->setBrk(param_2);

	mActor->calc();
	initUnderpass();
}

TMapModel::TMapModel()
    : mUnderpass(nullptr)
    , mUnderpassMaterial(nullptr)
    , unk38(0.5f)
    , unk3C(1.0f)
{
}

void TMapModelManager::init()
{
	static const char* name_table[] = {
		"map", "map_obj", "station", "inside", nullptr,
	};

	mJointModelNum = 1;
	initJointModel("scene/map/map", name_table);
	mCollision = new TMapCollisionStatic;
	mCollision->init("/scene/map/map.col", 2, nullptr);
}

TMapModelManager::TMapModelManager(const char* name)
    : TJointModelManager(name)
    , mCollision(nullptr)
{
}
