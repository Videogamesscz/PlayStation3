#include <System/MarDirector.hpp>
#ifdef TARGET_PC
#include "port_ext.h"
#endif
#include <System/TalkCursor.hpp>
#include <System/MarioGamePad.hpp>
#include <System/FlagManager.hpp>
#include <System/Application.hpp>
#include <MSound/MSound.hpp>
#include <MSound/MSoundSE.hpp>
#include <MoveBG/Item.hpp>
#include <NPC/NpcBase.hpp>
#include <Player/MarioAccess.hpp>
#include <Player/Mario.hpp>
#ifdef TARGET_PC
#include <sms_modhook.h>
#endif

// rogue includes needed for matching sinit & bss
#include <MSound/MSSetSound.hpp>
#include <MSound/MSoundBGM.hpp>

// Defined in cameragc.cpp, which owns them in the map.
extern const char* cCameraBckNameShineGetInside;
extern const char* cCameraBckNameShineGetOutside;

#ifdef BT_DEBUG
extern "C" void port_log(const char*, ...);
#endif
void TMarDirector::entryNPC(TBaseNPC* npc) {
#ifdef BT_DEBUG
	port_log("[bt] entryNPC %p (size %d)\n", (void*)npc, (int)unk88.size());
#endif
	unk88.push_back(npc); }

void isNearMapObj(const JDrama::TActor&, const char*, f32) { }

void is3BarrelNear(const TBaseNPC&) { }

void TMarDirector::getTalkMsgID(TBaseNPC*) { }

void TMarDirector::updateFlag(TBaseNPC*, u32, u32) { }

// The named Mario status is the 8 bytes retail has above `marioPos`.
TBaseNPC* TMarDirector::findNearestTalkNPC()
{
	TBaseNPC* result = nullptr;
	u32 status = gpMarioOriginal->getStatus();
	if (status == MARIO_STATUS_WAIT) {
		f32 bestDist                   = 5000000.0f;
		JGeometry::TVec3<f32> marioPos = *gpMarioPos;
		JGadget::TVector_pointer<TBaseNPC*>::iterator it;

		for (it = unk88.begin(); it != unk88.end(); ++it) {
			TBaseNPC* npc = *it;
			if (npc->checkLiveFlag(LIVE_FLAG_UNK100000)
			    || !npc->checkLiveFlag(LIVE_FLAG_UNK20000))
				continue;

			f32 dist = (npc->getPosition().x - marioPos.x)
			               * (npc->getPosition().x - marioPos.x)
			           + (npc->getPosition().y - marioPos.y)
			                 * (npc->getPosition().y - marioPos.y)
			           + (npc->getPosition().z - marioPos.z)
			                 * (npc->getPosition().z - marioPos.z);
			if (dist < bestDist) {
				bestDist = dist;
				result   = npc;
			}
		}
	}
	return result;
}

TBaseNPC* TMarDirector::findNearestTakeNPC()
{
	TBaseNPC* result = nullptr;
	JGadget::TVector_pointer<TBaseNPC*>::iterator it;

	for (it = unk88.begin(); it != unk88.end(); ++it) {
		TBaseNPC* npc = *it;
#ifdef BT_DEBUG
		if ((uintptr_t)npc < 0x10000) { port_log("[bt] findNearestTakeNPC: bad npc %p at %d of %d\n", (void*)npc, (int)(it - unk88.begin()), (int)unk88.size()); continue; }
#endif

#ifdef TARGET_PC
		// BetterSunshineEngine (carryOrTalkNPC, retail 0x8029A87C; retail
		// expands this function into movement_game): the mod gets the NPC
		// in place of isNowCanTaken.
		bool sms_mod_can_;
		if (void* sms_mod_t_ = SMS_MOD_SITE(0x8029A87C))
			sms_mod_can_ = (u8)((u32(*)(TBaseNPC*))sms_mod_t_)(npc) != 0;
		else
			sms_mod_can_ = npc->isNowCanTaken();
		if (sms_mod_can_ && gpMarioOriginal->isTakeSituation(npc))
			result = npc;
#else
		if (npc->isNowCanTaken() && gpMarioOriginal->isTakeSituation(npc))
			result = npc;
#endif
	}
	return result;
}

// Binders over the player (SMSGetMarioBound), the pad and the talk cursor: with SMSGetCamera()
// at the L-button test they are retail's 0x30 of pool in movement_game (one
// of fourteen equally sized lever combinations; weakly evidenced).
static inline TMarioGamePad* MDEPad(TMarDirector* d) { TMarioGamePad* p = d->unk18[0]; return p; }
static inline TTalkCursor* MDECursor(TMarDirector* d) { TTalkCursor* c = d->unk84; return c; }

#ifdef TARGET_PC
// Split-screen co-op (ext/coop): the person player 2 can talk to (as
// findNearestTalkNPC finds Mario's, with player 2 as Mario), or null.
TBaseNPC* port_coop_find_talk_npc(TMarDirector* director);
#endif

void TMarDirector::movement_game()
{
	MDECursor(this)->associateNPC(nullptr);

	switch (unk124) {
	case 0:
		unk18[0]->offFlag(0x4);
#ifdef TARGET_PC
		if (unk18[1])
			unk18[1]->offFlag(0x4);
#endif
		if (SMSGetMarioBound()->isHolding())
			return;
		if (SMSGetCamera()->isLButtonCamera())
			return;

		if (!gpCamera->isDemoCamera()) {
			if (TBaseNPC* takeNpc = findNearestTakeNPC()) {
				MDECursor(this)->associateNPC(takeNpc);
			} else {
				TBaseNPC* talkNpc = findNearestTalkNPC();
				if (talkNpc != nullptr) {
					unkA0 = talkNpc;
					unk84->associateNPC(talkNpc);
					MDEPad(this)->onFlag(4);
					unk128 |= 0x1;
					if ((unk128 & 2)
					    && (unk18[0]->mEnabledFrameMeaning & 0x800))
						unk126 = 1;
				}
#ifdef TARGET_PC
				// split-screen co-op: player 2 talks to the people beside
				// them, found as Mario's are (port_coop_find_talk_npc);
				// controller 2's B talks while they have someone to
				if (TBaseNPC* p2Npc = port_coop_find_talk_npc(this)) {
					if (talkNpc == nullptr) {
						unkA0 = p2Npc;
						unk84->associateNPC(p2Npc);
					}
					unk18[1]->onFlag(4);
					unk128 |= 0x1;
					if ((unk128 & 2)
					    && (unk18[1]->mEnabledFrameMeaning & 0x800)) {
						unkA0  = p2Npc;
						unk126 = 1;
					}
				}
#endif
			}
		}
		break;
	}
}

// Binding level over the sound singleton, worth +8 of low region per site.
static inline MSound* MarDirectorEventGetMSound()
{
	MSound* sound = SMSGetMSound();
	return sound;
}

void TMarDirector::fireGetBlueCoin(TCoin* coin)
{
	if (!coin)
		return;

	TFlagManager::smInstance->setBlueCoinFlag(gpApplication.mCurrArea.unk0,
	                                          coin->getEventId());
	unk4C |= 0x200;
	unk261 = 1;
	MarDirectorEventGetMSound()->startSoundActor(
	    MSD_SE_SY_BLUE_COIN_GET, &coin->mPosition, 0, nullptr, 0, 4);
}

void TMarDirector::fireGetNozzle(TItemNozzle* nozzle)
{
	if (!nozzle)
		return;

	u8 area = gpApplication.mCurrArea.getStage();
	if (nozzle->isActorType(0x20000022)
	    && !TFlagManager::smInstance->getNozzleRight(area, 0)) {
		TFlagManager::smInstance->setNozzleRight(area, 0);
		unk4C |= 0x200;
		unk261 = 3;
	} else if (nozzle->isActorType(0x2000002A)
	           && !TFlagManager::smInstance->getNozzleRight(area, 1)) {
		TFlagManager::smInstance->setNozzleRight(area, 1);
		unk4C |= 0x200;
		unk261 = 4;
	}
}

void TMarDirector::fireGetStar(TShine* shine)
{
#ifdef TARGET_PC
	// extensions hear of the Shine taken (port_ext.h)
	port_ext_shine((THitActor*)shine, PORT_SHINE_GET);
#endif
	unk25C = shine;
	unk4C |= 1;
	JGeometry::TVec3<f32>& v = shine->mInitialRotation;
	// The polarity is read off the branch: retail's `bne` leaves the Outside
	// name in the fallthrough arm, so the test is spelled `!unk190` and a
	// non-zero unk190 still selects Inside.
	// The default-constructed flag (its ctor's defaulted argument is one more
	// inline level) puts the temporary at the top of the frame as retail's.
#ifdef TARGET_PC
	// BetterSunshineEngine (thinkCloseCamera, retail 0x8029A590, over the
	// unk190 load; its word at 0x8029A594 is the same `cmplwi r0, 0`): the
	// mod's function is PowerPC assembly (empty on the port) that loads
	// unk190 from the shine (r4) and zeroes it unless the shine's type
	// (0x154) has bit 0x10, the no-boot shines.
	if (SMS_MOD_SITE(0x8029A590)) {
		unsigned int sms_mod_w_;
		u32 sms_mod_r0_ = (shine->unk154 & 0x10) ? shine->unk190 : 0;
		if (sms_mod_word(0x8029A594, &sms_mod_w_) && (sms_mod_w_ >> 16) == 0x2800)
			sms_mod_r0_ = sms_mod_r0_ != (sms_mod_w_ & 0xFFFF);
		fireStartDemoCamera(!sms_mod_r0_ ? cCameraBckNameShineGetOutside
		                                 : cCameraBckNameShineGetInside,
		                    &gpMarioOriginal->mPosition, -1, v.y, false, nullptr, 0,
		                    nullptr, JDrama::TFlagT<u16>());
		return;
	}
#endif
	fireStartDemoCamera(!shine->unk190 ? cCameraBckNameShineGetOutside
	                                   : cCameraBckNameShineGetInside,
	                    &gpMarioOriginal->mPosition, -1, v.y, false, nullptr, 0,
	                    nullptr, JDrama::TFlagT<u16>());
}

// TODO: 99.8%, instruction-exact; the only residue is a 16-byte frame gap
// (0x28 vs 0x18), so retail has two 4-byte temporaries we are missing.
void TMarDirector::fireRideYoshi(TYoshi* yoshi)
{
	if (!yoshi)
		return;

	if (gpApplication.mCurrArea.unk0 != 1)
		return;

	if (SMSGetFlagManagerBound()->getBool(0x1038F))
		return;

	SMSGetFlagManagerBound()->setBool(true, 0x1038F);
	unk4C |= 0x200;
	unk261 = 5;
}

void TMarDirector::fireDefeatEnemy(TSpineEnemy*) { }

void TMarDirector::fireDemoMovie(u32, TLiveActor*) { }

void TMarDirector::movement()
{
	switch (mState) {
	case STATE_UNK4:
		movement_game();
		break;
	}
}

#ifdef TARGET_PC
#include <System/ScenarioArchiveName.hpp>

// port: the episode a stage change asks for, if `area` has it in the stage
// table (stageArc.bin, TApplication::unk30); else the episode the player chose
// for the world (0x40003, which the episode select and the port's warps
// record), or the first. For an episode past the end of the area's list,
// mountStageArchive finds no scene and TMarDirector::loadResource returns
// before it creates the guide's archive, so the stage's TGuide::load faults
// on the first pane of an empty screen. Retail never asks for one. Super
// Mario Eclipse can: leaving Lighthouse Island's interior (area 79, episode 1)
// it goes back to Lighthouse Island in the episode of mPrevArea, the stage
// Mario came from. Reached through the lighthouse, that is Lighthouse Island
// itself; after the warp menu or a save state from another build it is the
// stage the warp left, such as Delfino Plaza's episode 8, and Lighthouse
// Island has episodes 0 to 7.
static u8 MarDirectorEventEpisode(u8 area, u8 episode)
{
	TNameRefPtrAryT<TNameRefAryT<TScenarioArchiveName> >* stages
	    = SMSGetApplication()->unk30;
	if (episode == 0xFF || !stages || area >= stages->getChildren().size())
		return episode;
	TNameRefAryT<TScenarioArchiveName>* episodes = stages->getChildren()[area];
	if (!episodes || episodes->size() == 0 || episode < episodes->size())
		return episode;
	const s32 chosen = TFlagManager::getInstance()->getFlag(0x40003);
	const u8 instead
	    = chosen >= 0 && (u32)chosen < episodes->size() ? (u8)chosen : 0;
	OSReport("[stage] area %d has no episode %d: episode %d instead\n", area,
	         episode, instead);
	return instead;
}
#endif

// Every application access goes through SMSGetApplication(): the two
// pointer temporaries it leaves (the current area and setMovie) fill
// retail's frame to 0x50.
void TMarDirector::setNextStage(u16 param_1, JDrama::TActor* param_2)
{
	if (checkUnk4CFlag(0x2))
		return;
#ifdef TARGET_PC
	// an extension may keep the game where it is (port_ext.h)
	if (!port_ext_allow_next_stage(param_1, param_2))
		return;
#endif

	TGameSequence next;
	if (param_1 >= 0x100) {
		next.unk0 = (param_1 >> 8) - 1;
		next.unk1 = param_1 & 0xff;
#ifdef TARGET_PC
		next.unk1 = MarDirectorEventEpisode(next.unk0, next.unk1);
#endif
	} else {
		next.unk0 = param_1;
		next.unk1 = 0xFF;
	}

	SMSGetApplication()->setNextArea(next);

	const TGameSequence& curr = SMSGetApplication()->mCurrArea;
	if (param_2 != nullptr) {
		onUnk4CFlag(0x4);
		unk250 = param_2;
	} else {
		if ((curr.getStage() == 1 && next.getStage() == 5)
		    || (curr.getStage() == 1 && next.getStage() == 6)
		    || (curr.getStage() == 1 && next.getStage() == 8)) {
			onUnk4CFlag(0x8);
		} else {
			onUnk4CFlag(0x2);
		}
	}

	switch (next.getStage()) {
	case 0x37:
		onUnk4CFlag(0x100);
		SMSGetApplication()->setMovie(6);
		break;
	}
}

void TMarDirector::fireStageEvent(TMapObjBase*) { }

void TMarDirector::fireStartDemoCamera(const char* param_1,
                                       const JGeometry::TVec3<f32>* param_2,
                                       s32 param_3, f32 param_4, bool param_5,
                                       s32 (*param_6)(uintptr_t, u32),
                                       uintptr_t param_7,
                                       JDrama::TActor* param_8,
                                       JDrama::TFlagT<u16> param_9)
{
	// port: extensions hear of every camera cutscene as it is asked for
	// (ext/multiplayer plays it in the other players' games too), and may
	// leave it out (one that played here already, from another game)
	if (port_ext_demo_camera(param_1, param_2 ? &param_2->x : nullptr, param_3, param_4, param_5, param_6 != nullptr,
	                         param_8, param_9.mValue))
		return;
	// The named difference is the 15th statement: retail calls this body
	// out of line from fireGetStar where 14 statements would expand it.
	u8 diff = unk24C - unk24D;
	if ((diff & 7) >= 7)
		return;

	unk4C |= 0x40;
	unk12C[unk24C].unk0  = param_1;
	unk12C[unk24C].unk4  = param_2;
	unk12C[unk24C].unk8  = param_3;
	unk12C[unk24C].unkC  = param_4;
	unk12C[unk24C].unk10 = param_5;
	unk12C[unk24C].unk14 = param_6;
	unk12C[unk24C].unk18 = param_7;
	unk12C[unk24C].unk1C = param_8;
	unk12C[unk24C].unk20 = param_9;

	unk24C += 1;
	unk24C &= 7;
}

void TMarDirector::fireEndDemoCamera() { unk4C |= 0x80; }

// The 0x28 of pool is the setter level through SMSGetApplication() at the
// seven movie stores plus the flag-manager binder at the first setBool.
void TMarDirector::fireStreamingMovie(u8 param_1)
{
	switch (param_1) {
	case 0:
		if (!checkUnk4CFlag(0x100)) {
			onUnk4CFlag(0x100);
			setNextStage(0x1, nullptr);
			SMSGetFlagManagerBound()->setBool(true, 0x10389);
			TFlagManager::smInstance->setBool(true, 0x30004);
			SMSGetApplication()->setMovie(param_1);
		}
		break;

	case 10:
		if (!checkUnk4CFlag(0x100)) {
			onUnk4CFlag(0x100);
			setNextStage(0x3B, nullptr);
			SMSGetApplication()->setMovie(param_1);
		}
		break;

	case 7:
		if (!checkUnk4CFlag(0x100)) {
			onUnk4CFlag(0x100);
			setNextStage(0xE06, nullptr);
			SMSGetApplication()->setMovie(param_1);
		}
		break;

	case 8:
		if (!checkUnk4CFlag(0x100)) {
			onUnk4CFlag(0x100);
			setNextStage(0xE07, nullptr);
			SMSGetApplication()->setMovie(param_1);
		}
		break;

	case 11:
		if (!checkUnk4CFlag(0x100)) {
			onUnk4CFlag(0x100);
			setNextStage(0x3C, nullptr);
			SMSGetApplication()->setMovie(param_1);
		}
		break;

	case 2:
		if (!checkUnk4CFlag(0x100)) {
			onUnk4CFlag(0x100);
			setNextStage(0x101, nullptr);
			SMSGetApplication()->setMovie(param_1);
		}
		break;

	// The jump table spans 0..12, so 12 is a real case label sharing the
	// default handling; without it MWCC emits a 12-entry table.
	case 12:
	default:
		if (!checkUnk4CFlag(0x100)) {
			onUnk4CFlag(0x100);
			setNextStage(0xF, nullptr);
			SMSGetApplication()->setMovie(param_1);
		}
		break;
	}
}
