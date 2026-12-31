/*
 * 管理 MCU 的预设、全局音频设置与效果参数，并将变更同步给 DSP。
 * Manages presets, global audio settings and effect parameters on the MCU and sends changes to the DSP.
 */

#define APP_ASSERT_FILE "..\\..\\Drivers\\audio\\audio.c"
#include "audio.h"
#include "AudioToMidi.h"
#include "effect_parameter_defaults.h"
#include "st7701_panel.h"
#include "looper_screen.h"
#include "FlashDataProcess.h"
#include "champs_settings.h"
#include "modulators_ctrl.h"

StructAudio_t StructAudio;

/* ------------------------------------------------------------------------- */
/* Champs Lab 007: persistent Champs settings (tap tempo mode / global tempo) */
/* ------------------------------------------------------------------------- */
static ChampsSettings_t s_champs_settings;
static uint8_t s_champs_settings_loaded = 0U;

static void ChampsSettingsLoad(void)
{
	if (s_champs_settings_loaded != 0U)
	{
		return;
	}
	if (ReadFlashChampsSettings(&s_champs_settings) != 0U)
	{
		ChampsSettingsSetDefaults(&s_champs_settings);
	}
	s_champs_settings_loaded = 1U;
}

static void ChampsSettingsStore(void)
{
	ChampsSettingsRefreshCrc(&s_champs_settings);
	(void)WriteFlashChampsSettings(&s_champs_settings);
}

uint8_t GetGlobalTapTempoMode(void)
{
	ChampsSettingsLoad();
	return (s_champs_settings.tap_mode == CHAMPS_TAP_MODE_GLOBAL) ? 1U : 0U;
}

void SetGlobalTapTempoMode(uint8_t global_mode)
{
	uint8_t new_mode;
	ChampsSettingsLoad();
	new_mode = (global_mode != 0U) ? CHAMPS_TAP_MODE_GLOBAL : CHAMPS_TAP_MODE_PRESET;
	if (s_champs_settings.tap_mode == new_mode)
	{
		return;
	}
	if (new_mode == CHAMPS_TAP_MODE_GLOBAL)
	{
		/* Start the global tempo from the tempo currently in use. */
		uint16_t cur = HardwareParamter.PresetPara.TepTempoTime;
		s_champs_settings.global_tap_ms = ChampsSettingsTapMsValid(cur) ? cur : CHAMPS_TAP_DEFAULT_MS;
	}
	s_champs_settings.tap_mode = new_mode;
	ChampsSettingsStore();
}

uint16_t GetGlobalTapTempoMs(void)
{
	uint16_t ms;
	ChampsSettingsLoad();
	ms = s_champs_settings.global_tap_ms;
	return ChampsSettingsTapMsValid(ms) ? ms : CHAMPS_TAP_DEFAULT_MS;
}

/* Apply the effective tempo from the active mode to the live preset + DSP. */
static void ApplyCurrentTapTempo(void)
{
	if (GetGlobalTapTempoMode() != 0U)
	{
		SetTapTemmpoVal(GetGlobalTapTempoMs());
	}
	else
	{
		SetTapTemmpoVal(HardwareParamter.PresetPara.TepTempoTime);
	}
}

extern void NOP(void);

static void GlobalSave(void)
{
	StructAudio.GlobalSavetime = 10;
}

const uint16_t AudioAlgorCun[MAX_ALGOR_NUM] ={
	FX1_ALGOR_AMOUNT,FX2_DRV_ALGOR_AMOUNT,AMP_ALGOR_AMOUNT,
	NR_ALGOR_AMOUNT,IR_CAB_ALGOR_AMOUNT	,EQ_ALGOR_AMOUNT,
	FX3_MOD_ALGOR_AMOUNT,DLY_ALGOR_AMOUNT,	REVB_ALGOR_AMOUNT,
	DRUM_ALGOR_AMOUNT,	LOOP_ALGOR_AMOUNT,	Tuner_ALGOR_AMOUNT,
};

/* Build 010: optional metadata context (ext-slot map + preset params) used while
 * validating/loading a preset that is not yet the live HardwareParamter.PresetPara.
 * Sync-dependent parameter ranges (Custom Trem Rate vs Sync, Chorus Rate vs Sync,
 * Delay Time vs Sync, ...) must be evaluated against the preset being checked,
 * not against the previously loaded preset. */
static const volatile PresetPara_t *s_meta_preset_ctx = NULL;
static const PresetExtSlots_t *s_meta_ext_ctx = NULL;

/* Build 028: WORSHIP reverted. If the pedal still holds the exact old WORSHIP
 * Global EQ contour, restore the stock flat/OFF default once. Custom user EQ
 * settings are left untouched. */
static uint8_t RevertWorshipGlobalEQ(GlobalPara_t *GlobalPara)
{
	static const uint16_t worship_contour[EQ_PARA_SIZE] = {
		210U, 108U, 420U, 111U, 109U, 1135U, 114U, 150U
	};
	uint8_t i;
	uint8_t matches_worship = 1U;

	for (i = 0U; i < EQ_PARA_SIZE; i++)
	{
		if (GlobalPara->Reserve[EQ_PARA + i] != worship_contour[i])
		{
			matches_worship = 0U;
			break;
		}
	}
	if (matches_worship == 0U)
	{
		return 0U;
	}
	GlobalPara->Reserve[EQ_ONOFF] = 0U;
	for (i = 0U; i < EQ_PARA_SIZE; i++)
	{
		GlobalPara->Reserve[EQ_PARA + i] = GetParaDefaultValGlobalEQ(i);
	}
	return 1U;
}

static void DefaultGlobalPara(GlobalPara_t * GlobalPara)
{
	for(int i=0;i<(sizeof(HardwareParamter.GlobalPara));i++)
		((uint8_t *)(&HardwareParamter.GlobalPara))[i] = 0;

	GlobalPara->BankNum = 0;

	GlobalPara->InputGain = 20;

	GlobalPara->UnbalOutputGain = 1;
	GlobalPara->BalOutputGain = 0;
	GlobalPara->UnbalOutputCABState = 0;
	GlobalPara->LCDBacklight = 50;
	GlobalPara->LCDContrast = 50;
	GlobalPara->USBMIDI_CH = 0;

	GlobalPara->USBAudioRec = 0x0101;

	GlobalPara->IRWavNum = 0;
	GlobalPara->DrumStyle = 0;
	GlobalPara->DrumBpm = 120;
	GlobalPara->DrumVol = 52;
	GlobalPara->LoopPRE_POST = 0;
	GlobalPara->LoopSpeed = 0;
	GlobalPara->LoopRev = 0;
	GlobalPara->LoopRecLevel = 255;
	GlobalPara->LoopLevel = 255;
	GlobalPara->TunerPitchVal = 440;
	GlobalPara->TunerMode = 0;

	GlobalPara->FS_Click[0] = FS_PATCH_DEC;
	GlobalPara->FS_Click[1] = FS_PATCH_INC;
	GlobalPara->FS_Click[2] = FS_None;
	GlobalPara->FS_Click[3] = FS_None;

	GlobalPara->FS_Hold[0] = FS_CTRL_TAP;
	GlobalPara->FS_Hold[1] = FS_CTRL_TAP;
	GlobalPara->FS_Hold[2] = FS_None;
	GlobalPara->FS_Hold[3] = FS_None;

	GlobalPara->FS1AndFS2_Click = FS_Tuner_OFFON;
	GlobalPara->FS2AndFS3_Click = FS_None;
	GlobalPara->FS3AndFS4_Click = FS_None;

	GlobalPara->Reserve[GLOBAL_LOOPERFS1_FUNC] = LOOPER_FS_RECPLAY;
	GlobalPara->Reserve[GLOBAL_LOOPERFS2_FUNC] = LOOPER_FS_STOPCLEAR;
	GlobalPara->Reserve[GLOBAL_LOOPERFS3_FUNC] = FS_None;
	GlobalPara->Reserve[GLOBAL_LOOPERFS4_FUNC] = FS_None;
	GlobalPara->Reserve[DISPLAY_SLEEP_TIME] = 5;

	/* Stock default: Global EQ disabled (WORSHIP contour reverted in Build 028). */
	GlobalPara->Reserve[EQ_ONOFF] = 0;
	for(uint8_t i=0;i<EQ_PARA_SIZE;i++)
	{
		GlobalPara->Reserve[EQ_PARA+i] = GetParaDefaultValGlobalEQ(i);
	}

	GlobalPara->NoCAB_Isolate = 0x0000;

	GlobalPara->BankPreSeleFlag = 0;

	GlobalPara->EXP2ConnectType = 0;

	GlobalPara->ExternalFS_L_Click = FS_L_R_CTRL1;
	GlobalPara->ExternalFS_L_Hold = FS_None;
	GlobalPara->ExternalFS_R_Click = FS_L_R_TAP_TEMPO;
	GlobalPara->ExternalFS_R_Hold = FS_None;
	GlobalPara->ExternalFS_L_AndFS_R_Click = FS_None;

	GlobalPara->USB_IN_Gain = 20;

	GlobalPara->USB_OUT_Gain = 20;

	GlobalPara->NameNumSel = 0;

	GlobalPara->DreamLoopSync = 1;

	GlobalPara->Reserve[GLOBAL_SKINTYPE] = 0;
	GlobalPara->Reserve[GLOBAL_LANGUAGETYPE] = 0;
	GlobalPara->Reserve[GLOBAL_BPM_SYNC] = 0;
	GlobalPara->Reserve[GLOBAL_CTRL2_FS] = 0;
	GlobalPara->Reserve[GLOBAL_CTRL3_FS] = 0;

	GlobalPara->Reserve[DISPLAY_SLEEP_TIME] = 5;

	for(int i=GLOBAL_MAX;i<(sizeof(GlobalPara->Reserve)/sizeof(GlobalPara->Reserve[0]));i++)
		GlobalPara->Reserve[i] = 0;

	GlobalPara->gamedata.curLevel = 1;
	GlobalPara->gamedata.curScore = 0;
	GlobalPara->gamedata.curBgmVol = 6;
	GlobalPara->gamedata.curKeySoundVol = 8;
	GlobalPara->gamedata.CRC = 0;
	memset((void *)GlobalPara->gamedata.userInfo, 
			0, 
		sizeof(GlobalPara->gamedata.userInfo));
}

static void DefaultEXPCalibrationData(EXPCalibration_t * EXPCalibration)
{
	EXPCalibration->EXPCalibrationMin[0] = 10;
	EXPCalibration->EXPCalibrationMax[0] = 150;
	EXPCalibration->EXPTrigger[0] = 160;

	EXPCalibration->EXPCalibrationMin[1] = 10;
	EXPCalibration->EXPCalibrationMax[1] = 150;
	EXPCalibration->EXPTrigger[1] = 255;
}

static void DefaultPresetPara(PresetPara_t * PresetPara)
{
	StrCopy(PresetPara->PresetName, (uint8_t *)"DefaultPresetPara");

	PresetPara->PatchVol = 255;
	PresetPara->volPosition = 0;

	for(int i = 0; i<ALGOR_TYPE_NUM; i++)
	{
		PresetPara->AlgorProcessSequence[i] = i;
	}

	uint16_t algorEncode;
	for(int i=FX1_ALGOR_NUM;i<=(REVB_ALGOR_NUM);i++)
	{
		AlgorNumberToEncode(i, 0, &algorEncode);
		PresetPara->LoadAlgorNum[i] = algorEncode;	
	}

	PresetPara->LoadAlgorNum[DRUM_ALGOR_NUM] = 0;
	PresetPara->LoadAlgorNum[LOOP_ALGOR_NUM] = 0;
	PresetPara->LoadAlgorNum[Tuner_ALGOR_NUM] = 0;

	for(int i = 0; i<9; i++)
	{
		for(int j=0;j<GetPareNum(i, PresetPara->LoadAlgorNum[i]);j++)
		{
			PresetPara->AlgorPresetPara[i][j] = \
				GetParaDefaultValue(i, PresetPara->LoadAlgorNum[i], j);
		}

		PresetPara->AlgorOFFON[i] = ALGOR_OFF;
	}

	PresetPara->EXPTarget[0] = EXP_CONTROL_TYPE_ALGOR_PARA;
	PresetPara->EXPTarget[1] = EXP_CONTROL_TYPE_ALGOR_PARA;

	for(int i=0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
	{
		PresetPara->EXPTargetAlgorMode[0][i] = 0x00FF;
		PresetPara->EXPTargetAlgorEffect[0][i] = 0;
		PresetPara->EXPTargetAlgorEffectParaNum[0][i] = 0;
	}
	for(int i=0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
	{
		PresetPara->EXPTargetAlgorMode[1][i] = 0x00FF;
		PresetPara->EXPTargetAlgorEffect[1][i] = 0;
		PresetPara->EXPTargetAlgorEffectParaNum[1][i] = 0;
	}

	for(int i=0;i<EXP_NUM;i++)
	{
		PresetPara->EXPTargetVolMin[i] = 0;
		PresetPara->EXPTargetVolMax[i] = 100;
		PresetPara->EXPTargetVolCurve[i] = EXP_CURVE_LINE;
	}

	for(int i=0;i<EXP_NUM;i++)
	{
		for(int j=0;j<EXP_CONTROL_ALGOR_PARA_NUM;j++)
		{
			PresetPara->EXPTargetAlgorMin[i][j] = 0;
			PresetPara->EXPTargetAlgorMax[i][j] = 100;
			PresetPara->EXPTargetAlgorCurve[i][j] = EXP_CURVE_LINE;
		}
	}

	PresetPara->CTRL_TAP_Flag = 0;

	PresetPara->CTRL_Fun = 0;

	PresetPara->CTRL_LED = 0;

	PresetPara->TepTempoTime = (60000/120);

	PresetPara->CTRLFunModel[FX1_ALGOR_NUM] = 1;
	PresetPara->CTRLFunModel[FX2_DRV_ALGOR_NUM] = 1;
	PresetPara->CTRLFunModel[AMP_ALGOR_NUM] = 1;
	PresetPara->CTRLFunModel[NR_ALGOR_NUM] = 1;
	PresetPara->CTRLFunModel[IR_CAB_ALGOR_NUM] = 1;
	PresetPara->CTRLFunModel[EQ_ALGOR_NUM] = 1;
	PresetPara->CTRLFunModel[FX3_MOD_ALGOR_NUM] = 1;
	PresetPara->CTRLFunModel[DLY_ALGOR_NUM] = 1;
	PresetPara->CTRLFunModel[REVB_ALGOR_NUM] = 1;
	PresetPara->CTRLFunModel[DRUM_ALGOR_NUM] = 0;
	PresetPara->CTRLFunModel[LOOP_ALGOR_NUM] = 0;
	PresetPara->CTRLFunModel[Tuner_ALGOR_NUM] = 0;

	PresetPara->QuickAccessKnobTargetMode[0] = 0x00FF;
	PresetPara->QuickAccessKnobTargetEffect[0] = 0;
	PresetPara->QuickAccessKnobTargetAlgorParaNum[0] = 0;
	PresetPara->QuickAccessKnobTargetMode[1] = 0x00FF;
	PresetPara->QuickAccessKnobTargetEffect[1] = 0;
	PresetPara->QuickAccessKnobTargetAlgorParaNum[1] = 0;
	PresetPara->QuickAccessKnobTargetMode[2] = 0x00FF;
	PresetPara->QuickAccessKnobTargetEffect[2] = 0;
	PresetPara->QuickAccessKnobTargetAlgorParaNum[2] = 0;

	PresetPara->FileNum = 0;
}

/* Category of a slot according to the candidate ext-slot map being loaded
 * (s_cur_ext_slots is only updated after PresetParaCheck). */
static uint8_t PresetCheckCategory(const PresetExtSlots_t *extSlots, uint16_t slot)
{
	if ((slot < EXT_SLOTS_COUNT) && extSlots && (extSlots->slot[slot].category < EXT_CAT_COUNT))
	{
		return extSlots->slot[slot].category;
	}
	return (uint8_t)slot;
}

static void PresetParaCheck(PresetPara_t * PresetPara, const PresetExtSlots_t *extSlots)
{
	uint32_t flag = 0;
	uint32_t para;

	s_meta_preset_ctx = PresetPara;
	s_meta_ext_ctx = extSlots;

	for(flag=0;flag<NAME_SIZE;flag++)
	{
		if(PresetPara->PresetName[flag]!='\0')
		{
			if(PresetPara->PresetName[flag]>127)
			{
				flag = NAME_SIZE;
				break;
			}
		}
		else
		{
			break;
		}
	}
	if(flag>0 && flag<NAME_SIZE)
	{
		__NOP();
	}
	else
	{
		StrCopy(PresetPara->PresetName, (uint8_t *)"DefaultPresetPara");
	}

	int Flag = 0;
	for(int i=0;i<(DRUM_ALGOR_NUM);i++)
	{
		Flag=0;
		for(int j=0;j<(DRUM_ALGOR_NUM);j++)
		{
			if(PresetPara->AlgorProcessSequence[j] == i)
			{
				Flag++;
			}
		}
		if(Flag != 1)
		{
			for(int i = 0; i<ALGOR_TYPE_NUM; i++)
			{
				PresetPara->AlgorProcessSequence[i] = i;
			}
		}
	}

	if(PresetPara->PatchVol>255)
		PresetPara->PatchVol=255;

	for(int i=FX1_ALGOR_NUM;i<=(REVB_ALGOR_NUM);i++)
	{
		uint8_t cat = (extSlots && (extSlots->slot[i].category < EXT_CAT_COUNT))
		              ? extSlots->slot[i].category : (uint8_t)i;
		if(PresetPara->LoadAlgorNum[i]>=AudioAlgorCun[cat])
			PresetPara->LoadAlgorNum[i]= 0;
	}

	if(PresetPara->LoadAlgorNum[DRUM_ALGOR_NUM]!=0)
		PresetPara->LoadAlgorNum[DRUM_ALGOR_NUM]= 0;
	if(PresetPara->LoadAlgorNum[LOOP_ALGOR_NUM]!=0)
		PresetPara->LoadAlgorNum[LOOP_ALGOR_NUM]= 0;
	if(PresetPara->LoadAlgorNum[Tuner_ALGOR_NUM]!=0)
		PresetPara->LoadAlgorNum[Tuner_ALGOR_NUM]= 0;

	for(int i = 0; i<9; i++)
	{
		uint8_t cat = (extSlots && (extSlots->slot[i].category < EXT_CAT_COUNT))
		              ? extSlots->slot[i].category : (uint8_t)i;
		for(int j=0;j<GetPareNum(cat, PresetPara->LoadAlgorNum[i]);j++)
		{
			para = GetParaMaxVal(cat, PresetPara->LoadAlgorNum[i], j);

			if(PresetPara->AlgorPresetPara[i][j] > para)
			{
				PresetPara->AlgorPresetPara[i][j] = \
					GetParaDefaultValue(cat, PresetPara->LoadAlgorNum[i], j);
			}
		}

		if(PresetPara->AlgorOFFON[i]>1)
			PresetPara->AlgorOFFON[i]= ALGOR_OFF;
	}

	if(PresetPara->EXPTarget[0]!=EXP_CONTROL_TYPE_ALGOR_PARA)
		PresetPara->EXPTarget[0]= EXP_CONTROL_TYPE_ALGOR_PARA;
	if(PresetPara->EXPTarget[1]>EXP_CONTROL_TYPE_ALGOR_PARA)
		PresetPara->EXPTarget[1]= EXP_CONTROL_TYPE_ALGOR_PARA;

	for(int i=0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
	{
		if(PresetPara->EXPTargetAlgorMode[0][i]>8)
			if(PresetPara->EXPTargetAlgorMode[0][i]!=0xff)
				PresetPara->EXPTargetAlgorMode[0][i] = 0x00FF;
		if(PresetPara->EXPTargetAlgorMode[0][i]<=8)
		{
			if(PresetPara->EXPTargetAlgorEffect[0][i]!=\
			   PresetPara->LoadAlgorNum[PresetPara->EXPTargetAlgorMode[0][i]])
				PresetPara->EXPTargetAlgorEffect[0][i] = \
					PresetPara->LoadAlgorNum[PresetPara->EXPTargetAlgorMode[0][i]];

			if(PresetPara->EXPTargetAlgorEffectParaNum[0][i]>=\
			   GetPareNum(PresetCheckCategory(extSlots, PresetPara->EXPTargetAlgorMode[0][i]),\
						   PresetPara->EXPTargetAlgorEffect[0][i]))
				PresetPara->EXPTargetAlgorEffectParaNum[0][i] = 0;
		}
	}
	for(int i=0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
	{
		if(PresetPara->EXPTargetAlgorMode[1][i]>8)
			if(PresetPara->EXPTargetAlgorMode[1][i]!=0xff)
			PresetPara->EXPTargetAlgorMode[1][i] = 0x00FF;

		if(PresetPara->EXPTargetAlgorMode[1][i]<=8)
		{
			if(PresetPara->EXPTargetAlgorEffect[1][i]!=\
			   PresetPara->LoadAlgorNum[PresetPara->EXPTargetAlgorMode[1][i]])
				PresetPara->EXPTargetAlgorEffect[1][i] = \
					PresetPara->LoadAlgorNum[PresetPara->EXPTargetAlgorMode[1][i]];

			if(PresetPara->EXPTargetAlgorEffectParaNum[1][i]>=\
			   GetPareNum(PresetCheckCategory(extSlots, PresetPara->EXPTargetAlgorMode[1][i]),\
						   PresetPara->EXPTargetAlgorEffect[1][i]))
				PresetPara->EXPTargetAlgorEffectParaNum[1][i] = 0;
		}
	}

	for(int i=0;i<EXP_NUM;i++)
	{
		if(PresetPara->EXPTargetVolMin[i]>100)
			PresetPara->EXPTargetVolMin[i]= 0;
		if(PresetPara->EXPTargetVolMax[i]>100)
			PresetPara->EXPTargetVolMax[i]= 100;
		if(PresetPara->EXPTargetVolCurve[i]>EXP_CURVE_LOG)
			PresetPara->EXPTargetVolCurve[i]= EXP_CURVE_LINE;
	}

	for(int i=0;i<EXP_NUM;i++)
	{
		for(int j=0;j<EXP_CONTROL_ALGOR_PARA_NUM;j++)
		{
			if(PresetPara->EXPTargetAlgorMin[i][j]>100)
				PresetPara->EXPTargetAlgorMin[i][j]= 0;
			if(PresetPara->EXPTargetAlgorMax[i][j]>100)
				PresetPara->EXPTargetAlgorMax[i][j]= 100;
			if(PresetPara->EXPTargetAlgorCurve[i][j]>EXP_CURVE_LOG)
				PresetPara->EXPTargetAlgorCurve[i][j]= EXP_CURVE_LINE;
		}
	}

	if(PresetPara->CTRL_TAP_Flag>1)
		PresetPara->CTRL_TAP_Flag = 0;

	if(PresetPara->CTRL_Fun>2)
		PresetPara->CTRL_Fun = 0;

	if(PresetPara->CTRL_LED>1)
		PresetPara->CTRL_LED = 0;

	if(PresetPara->TepTempoTime>(60000/40) || PresetPara->TepTempoTime<(60000/250))
		PresetPara->TepTempoTime = (60000/120);

	if(PresetPara->CTRLFunModel[FX1_ALGOR_NUM]>7)
		PresetPara->CTRLFunModel[FX1_ALGOR_NUM]= 0;
	if(PresetPara->CTRLFunModel[FX2_DRV_ALGOR_NUM]>7)
		 PresetPara->CTRLFunModel[FX2_DRV_ALGOR_NUM]= 0;
	if(PresetPara->CTRLFunModel[AMP_ALGOR_NUM]>7)
		PresetPara->CTRLFunModel[AMP_ALGOR_NUM] = 0;
	if(PresetPara->CTRLFunModel[NR_ALGOR_NUM]>7)
		PresetPara->CTRLFunModel[NR_ALGOR_NUM] = 0;
	if(PresetPara->CTRLFunModel[IR_CAB_ALGOR_NUM]>7)
		PresetPara->CTRLFunModel[IR_CAB_ALGOR_NUM] = 0;
	if(PresetPara->CTRLFunModel[EQ_ALGOR_NUM]>7)
		 PresetPara->CTRLFunModel[EQ_ALGOR_NUM]= 0;
	if(PresetPara->CTRLFunModel[FX3_MOD_ALGOR_NUM]>7)
		 PresetPara->CTRLFunModel[FX3_MOD_ALGOR_NUM]= 0;
	if(PresetPara->CTRLFunModel[DLY_ALGOR_NUM]>7)
		 PresetPara->CTRLFunModel[DLY_ALGOR_NUM]= 0;
	if(PresetPara->CTRLFunModel[REVB_ALGOR_NUM]>7)
		 PresetPara->CTRLFunModel[REVB_ALGOR_NUM]= 0;
	if(PresetPara->CTRLFunModel[DRUM_ALGOR_NUM]>1)
		PresetPara->CTRLFunModel[DRUM_ALGOR_NUM] = 0;
	if(PresetPara->CTRLFunModel[LOOP_ALGOR_NUM]>1)
		PresetPara->CTRLFunModel[LOOP_ALGOR_NUM] = 0;
	if(PresetPara->CTRLFunModel[Tuner_ALGOR_NUM]>1)
		 PresetPara->CTRLFunModel[Tuner_ALGOR_NUM]= 0;

	if(PresetPara->QuickAccessKnobTargetMode[0]>13)
		if(PresetPara->QuickAccessKnobTargetMode[0]!=0xff)
		PresetPara->QuickAccessKnobTargetMode[0]= 0x00FF;
	if(PresetPara->QuickAccessKnobTargetMode[0]<EXT_SLOTS_COUNT)
	{
		uint8_t qcat0 = PresetCheckCategory(extSlots, PresetPara->QuickAccessKnobTargetMode[0]);
		if(PresetPara->QuickAccessKnobTargetEffect[0]!=\
		   PresetPara->LoadAlgorNum[PresetPara->QuickAccessKnobTargetMode[0]])
			PresetPara->QuickAccessKnobTargetEffect[0]= \
				PresetPara->LoadAlgorNum[PresetPara->QuickAccessKnobTargetMode[0]];

		if(PresetPara->QuickAccessKnobTargetAlgorParaNum[0]>=\
		   GetPareNum(qcat0, PresetPara->QuickAccessKnobTargetEffect[0]))
			PresetPara->QuickAccessKnobTargetAlgorParaNum[0]= 0;
	}

	if(PresetPara->QuickAccessKnobTargetMode[1]>13)
		if(PresetPara->QuickAccessKnobTargetMode[1]!=0xff)
		PresetPara->QuickAccessKnobTargetMode[1]= 0x00FF;
	if(PresetPara->QuickAccessKnobTargetMode[1]<EXT_SLOTS_COUNT)
	{
		uint8_t qcat1 = PresetCheckCategory(extSlots, PresetPara->QuickAccessKnobTargetMode[1]);
		if(PresetPara->QuickAccessKnobTargetEffect[1]!=\
		   PresetPara->LoadAlgorNum[PresetPara->QuickAccessKnobTargetMode[1]])
			PresetPara->QuickAccessKnobTargetEffect[1]= \
				PresetPara->LoadAlgorNum[PresetPara->QuickAccessKnobTargetMode[1]];

		if(PresetPara->QuickAccessKnobTargetAlgorParaNum[1]>=\
		   GetPareNum(qcat1, PresetPara->QuickAccessKnobTargetEffect[1]))
			 PresetPara->QuickAccessKnobTargetAlgorParaNum[1]= 0;
	}

	if(PresetPara->QuickAccessKnobTargetMode[2]>13)
		if(PresetPara->QuickAccessKnobTargetMode[2]!=0xff)
		PresetPara->QuickAccessKnobTargetMode[2]= 0x00FF;
	if(PresetPara->QuickAccessKnobTargetMode[2]<EXT_SLOTS_COUNT)
	{
		uint8_t qcat2 = PresetCheckCategory(extSlots, PresetPara->QuickAccessKnobTargetMode[2]);
		if(PresetPara->QuickAccessKnobTargetEffect[2]!=\
		   PresetPara->LoadAlgorNum[PresetPara->QuickAccessKnobTargetMode[2]])
			PresetPara->QuickAccessKnobTargetEffect[2]= 
				PresetPara->LoadAlgorNum[PresetPara->QuickAccessKnobTargetMode[2]];

		if(PresetPara->QuickAccessKnobTargetAlgorParaNum[2]>=\
		   GetPareNum(qcat2, PresetPara->QuickAccessKnobTargetEffect[2]))
			 PresetPara->QuickAccessKnobTargetAlgorParaNum[2]= 0;
	}

	if(PresetPara->FileNum>=IR_WAV_MAX_NUM)
		PresetPara->FileNum = 0;

	s_meta_preset_ctx = NULL;
	s_meta_ext_ctx = NULL;
}

static void GlobalParaCheck(GlobalPara_t * GlobalPara)
{
	if(GlobalPara->BankNum >= TOTAL_BANK_NUM)
		GlobalPara->BankNum = USER_BANK_NUM_MIN;

	if(GlobalPara->InputGain > 40)
		GlobalPara->InputGain = 20;

	if(GlobalPara->UnbalOutputGain>1)
		GlobalPara->UnbalOutputGain= 0;
	if(GlobalPara->BalOutputGain>1)
		GlobalPara->BalOutputGain= 0;
	if(GlobalPara->UnbalOutputCABState)
		GlobalPara->UnbalOutputCABState= 0;
	if(GlobalPara->LCDBacklight>100)
		GlobalPara->LCDBacklight= 50;
	if(GlobalPara->LCDContrast>100)
		GlobalPara->LCDContrast= 50;
	if(GlobalPara->USBMIDI_CH>16)
		GlobalPara->USBMIDI_CH= 0;

	if((GlobalPara->USBAudioRec&0x00ff)>1)
		GlobalPara->USBAudioRec = (GlobalPara->USBAudioRec&0xff00) | 1;
	if(((GlobalPara->USBAudioRec>>8)&0x00ff)>1)
		GlobalPara->USBAudioRec= ((GlobalPara->USBAudioRec&0x00ff) | (1<<8));

	if(GlobalPara->IRWavNum>=IR_WAV_MAX_NUM)
		GlobalPara->IRWavNum= 0;
	if(GlobalPara->DrumStyle>=DRUM_MAX_NUM)
		GlobalPara->DrumStyle= 0;
	if(GlobalPara->DrumBpm>250 || GlobalPara->DrumBpm<40)
		GlobalPara->DrumBpm= 120;
	if(GlobalPara->DrumVol>255)
		GlobalPara->DrumVol= 255;
	if(GlobalPara->LoopPRE_POST>1)
		GlobalPara->LoopPRE_POST= 0;
	if(GlobalPara->LoopSpeed>1)
		GlobalPara->LoopSpeed= 0;
	if(GlobalPara->LoopRev>1)
		GlobalPara->LoopRev= 0;
	if(GlobalPara->LoopRecLevel>255)
		GlobalPara->LoopRecLevel= 255;
	if(GlobalPara->LoopLevel>255)
		GlobalPara->LoopLevel= 255;
	if((GlobalPara->TunerPitchVal>475) || (GlobalPara->TunerPitchVal<415))
		GlobalPara->TunerPitchVal= 441;
	if(GlobalPara->TunerMode>2)
		GlobalPara->TunerMode= 0;

	if(GlobalPara->FS_Click[0]>=FS_MAX_FUN)
		GlobalPara->FS_Click[0]= FS_PATCH_DEC;
	if(GlobalPara->FS_Click[1]>=FS_MAX_FUN)
		GlobalPara->FS_Click[1]= FS_PATCH_INC;
	if(GlobalPara->FS_Click[2]>=FS_MAX_FUN)
		GlobalPara->FS_Click[2]= FS_None;
	if(GlobalPara->FS_Click[3]>=FS_MAX_FUN)
		GlobalPara->FS_Click[3]= FS_None;

	if(GlobalPara->FS_Hold[0]>=FS_MAX_FUN)
		GlobalPara->FS_Hold[0]= FS_CTRL_TAP;
	if(GlobalPara->FS_Hold[1]>=FS_MAX_FUN)
		GlobalPara->FS_Hold[1]= FS_CTRL_TAP;
	if(GlobalPara->FS_Hold[2]>=FS_MAX_FUN)
		GlobalPara->FS_Hold[2]= FS_None;
	if(GlobalPara->FS_Hold[3]>=FS_MAX_FUN)
		GlobalPara->FS_Hold[3]= FS_None;

	if(GlobalPara->FS1AndFS2_Click>=FS_MAX_FUN)
		GlobalPara->FS1AndFS2_Click= FS_Tuner_OFFON;
	if(GlobalPara->FS2AndFS3_Click>=FS_MAX_FUN)
		GlobalPara->FS2AndFS3_Click= FS_None;
	if(GlobalPara->FS3AndFS4_Click>=FS_MAX_FUN)
		GlobalPara->FS3AndFS4_Click= FS_None;

	if(GlobalPara->Reserve[GLOBAL_LOOPERFS1_FUNC] > LOOPER_FS_MAX_FUN)
		GlobalPara->Reserve[GLOBAL_LOOPERFS1_FUNC] = LOOPER_FS_RECPLAY;
	if(GlobalPara->Reserve[GLOBAL_LOOPERFS2_FUNC] > LOOPER_FS_MAX_FUN)
		GlobalPara->Reserve[GLOBAL_LOOPERFS2_FUNC] = LOOPER_FS_STOPCLEAR;
	if(GlobalPara->Reserve[GLOBAL_LOOPERFS3_FUNC] > LOOPER_FS_MAX_FUN)
		GlobalPara->Reserve[GLOBAL_LOOPERFS3_FUNC] = FS_None;	
	if(GlobalPara->Reserve[GLOBAL_LOOPERFS4_FUNC] > LOOPER_FS_MAX_FUN)
		GlobalPara->Reserve[GLOBAL_LOOPERFS4_FUNC] = FS_None;	
	if(GlobalPara->Reserve[DISPLAY_SLEEP_TIME] > 8)
		GlobalPara->Reserve[DISPLAY_SLEEP_TIME] = 5;
	if(GlobalPara->Reserve[EQ_ONOFF] > 1)
		GlobalPara->Reserve[EQ_ONOFF] = 0;	

	for(uint8_t i=0;i<EQ_PARA_SIZE;i++)
	{
		if(GlobalPara->Reserve[EQ_PARA+i] > GetParaMaxValGlobalEQ(i)||\
			GlobalPara->Reserve[EQ_PARA+i] < GetParaMinValGlobalEQ(i))
		{
			GlobalPara->Reserve[EQ_PARA+i] = GetParaDefaultValGlobalEQ(i);
		}
	}

	if (GlobalPara->Reserve[GLOBAL_CTRL2_FS] > 1)
		GlobalPara->Reserve[GLOBAL_CTRL2_FS] = 0;
	if (GlobalPara->Reserve[GLOBAL_CTRL3_FS] > 1)
		GlobalPara->Reserve[GLOBAL_CTRL3_FS] = 0;

	if((GlobalPara->NoCAB_Isolate&0x00ff)>1)
		GlobalPara->NoCAB_Isolate &= 0xff00;
	if(((GlobalPara->NoCAB_Isolate>>8)&0x00ff)>1)
		GlobalPara->NoCAB_Isolate &= 0x00ff;

	if(GlobalPara->BankPreSeleFlag>1)
		GlobalPara->BankPreSeleFlag = 0;

	if(GlobalPara->EXP2ConnectType>2)
		GlobalPara->EXP2ConnectType = 0;

	if(GlobalPara->ExternalFS_L_Click >= FS_L_R_MAX)
		GlobalPara->ExternalFS_L_Click = FS_L_R_CTRL1;
	if(GlobalPara->ExternalFS_L_Hold >= FS_L_R_MAX)
		GlobalPara->ExternalFS_L_Hold = FS_None;
	if(GlobalPara->ExternalFS_R_Click >= FS_L_R_MAX)
		GlobalPara->ExternalFS_R_Click = FS_L_R_TAP_TEMPO;
	if(GlobalPara->ExternalFS_R_Hold >= FS_L_R_MAX)
		GlobalPara->ExternalFS_R_Hold = FS_None;
	if(GlobalPara->ExternalFS_L_AndFS_R_Click >= FS_L_R_MAX)
		GlobalPara->ExternalFS_L_AndFS_R_Click = FS_None;

	if(GlobalPara->USB_IN_Gain > 40)
		GlobalPara->USB_IN_Gain = 20;

	if(GlobalPara->USB_OUT_Gain > 26)
		GlobalPara->USB_OUT_Gain = 20;

	if(GlobalPara->NameNumSel > 1)
		GlobalPara->NameNumSel = 0;

	if(GlobalPara->DreamLoopSync > 1)
		GlobalPara->DreamLoopSync = 1;
	if(GlobalPara->Reserve[GLOBAL_SKINTYPE] >= SKINCOLOR_NUM)
	{
		GlobalPara->Reserve[GLOBAL_SKINTYPE] = 0;
	}
	if(GlobalPara->Reserve[GLOBAL_LANGUAGETYPE] > 8)
	{
		GlobalPara->Reserve[GLOBAL_LANGUAGETYPE] = 0;
	}
	if(GlobalPara->Reserve[GLOBAL_BPM_SYNC] > 1)
	{
		GlobalPara->Reserve[GLOBAL_BPM_SYNC] = 0;
	}
	for(int i=GLOBAL_MAX;i<(sizeof(GlobalPara->Reserve)/sizeof(GlobalPara->Reserve[0]));i++)
		GlobalPara->Reserve[i] = 0;

	if(GlobalPara->gamedata.curLevel > 9)
		GlobalPara->gamedata.curLevel = 1;
	if(GlobalPara->gamedata.curScore > 1073741824)
		GlobalPara->gamedata.curScore = 0;
	if(GlobalPara->gamedata.curBgmVol > 9)
		 GlobalPara->gamedata.curBgmVol = 6;
	if(GlobalPara->gamedata.curKeySoundVol > 9)
		GlobalPara->gamedata.curKeySoundVol = 8;
}

static void EXPCalibrationDataCheck(EXPCalibration_t * EXPCalibration)
{
	if(EXPCalibration->EXPCalibrationMin[0]<70)
		 EXPCalibration->EXPCalibrationMin[0]= 70;
	if(EXPCalibration->EXPCalibrationMax[0]<150)
		EXPCalibration->EXPCalibrationMax[0]= 700;
	if(EXPCalibration->EXPTrigger[0]<200)
		 EXPCalibration->EXPTrigger[0]= 750;

	if(EXPCalibration->EXPCalibrationMin[1] > 50)
		 EXPCalibration->EXPCalibrationMin[1]= 10;
	if(EXPCalibration->EXPCalibrationMax[1] < 100)
		EXPCalibration->EXPCalibrationMax[1] = 150;
	if(EXPCalibration->EXPTrigger[1] > 255)
		 EXPCalibration->EXPTrigger[1]= 255;
}

uint32_t timeout;
int boot_i;
int boot_flag;

void AudioInit(HardwareParamter_t *HardwareParamter, Fun_t Fun)
{
	ControlSPI_Init(TRANSFER_BAUDRATE);

	if (Fun)
		Fun();

	ADSP_BootSelect(1);

	for (int i = 0; i < 20; i++)
	{
		if (Fun)
			Fun();
		else
			NOP();
	}

	timeout = GetSysTime();
	while(1)
	{
		if((GetSysTime() - timeout) > 1000)
			break;

		boot_i++;
		if(ADSP_CheckRun())
		{
			boot_flag = 1;
			break;
		}
	}

	if(!boot_flag)
	{
#line 866
		_assert_(0);
#line 684
	}

	SetSendToPC();
	if(ReadGlobalData(&HardwareParamter->GlobalPara) == 1)
	{
		DefaultGlobalPara(&HardwareParamter->GlobalPara);
	}
	if (Fun)
		Fun();

	GlobalParaCheck(&HardwareParamter->GlobalPara);
	uint8_t worship_eq_reverted = RevertWorshipGlobalEQ(&HardwareParamter->GlobalPara);
	if (Fun)
		Fun();

	EXPCalibration_t EXPCalibration;
	if(ReadEXPCalibrationData(&EXPCalibration) == 1)
		DefaultEXPCalibrationData(&EXPCalibration);
	else
		EXPCalibrationDataCheck(&EXPCalibration);

	HardwareParamter->EXPCalibration = EXPCalibration;
	SetPDLADThreshold(EXPCalibration.EXPCalibrationMin[0], EXPCalibration.EXPCalibrationMax[0], EXPCalibration.EXPTrigger[0]);
	if (Fun)
		Fun();

	SetUnbalOutputGain(HardwareParamter->GlobalPara.UnbalOutputGain);
	SetBalOutputGain(HardwareParamter->GlobalPara.BalOutputGain);
	if (Fun)
		Fun();

	drum_init();

	if (Fun)
		Fun();

	SetTouchUnLock();
	if (Fun)
		Fun();

	StructAudio.GlobalSavetime = 0;
	if (worship_eq_reverted != 0U)
	{
		GlobalSave();
	}
	if (Fun)
		Fun();

	WorkState(0);
	if (Fun)
		Fun();

    SetDrumBpmVal(HardwareParamter->GlobalPara.DrumBpm);

	SetUSBAudioRecSelect(0, (HardwareParamter->GlobalPara.USBAudioRec&0x00ff));
	SetUSBAudioRecSelect(1, ((HardwareParamter->GlobalPara.USBAudioRec>>8)&0x00ff));

	SetUnbalOutputCABState(HardwareParamter->GlobalPara.UnbalOutputCABState);
	if (Fun)
		Fun();

	SetInputGain(HardwareParamter->GlobalPara.InputGain);
	if (Fun)
		Fun();

	uint16_t LoopState;
	GetLoopState(&LoopState, 1);
	SetDreamLoopSync(HardwareParamter->GlobalPara.DreamLoopSync);
	DrumONOFF(HardwareParamter->DrumState);
	SetDrumType(HardwareParamter->GlobalPara.DrumStyle);
	if(HardwareParamter->GlobalPara.DrumBpm>250)
		HardwareParamter->GlobalPara.DrumBpm=250;

	SetDrumVol(HardwareParamter->GlobalPara.DrumVol);
	SetLoopPlayVol(HardwareParamter->GlobalPara.LoopLevel);
	SetLoopRecVol(HardwareParamter->GlobalPara.LoopRecLevel);
	SetLoopPRE_POST(HardwareParamter->GlobalPara.LoopPRE_POST);
	SetLoopPlaySpeed(HardwareParamter->GlobalPara.LoopSpeed);
	SetLoopPlayOrder(HardwareParamter->GlobalPara.LoopRev);
	SetBpmSync(HardwareParamter->GlobalPara.Reserve[GLOBAL_BPM_SYNC]);
	if (Fun)
		Fun();

	SetGlobalVol(0);
	if (Fun)
		Fun();

	ReadParaSet(HardwareParamter->GlobalPara.BankNum, 1, &HardwareParamter->PresetPara);
	if (Fun)
		Fun();

	SetGlobalEQPara(0,HardwareParamter->GlobalPara.Reserve[EQ_PARA]);
	if (Fun)
		Fun();

	SetPatchVol(HardwareParamter->PresetPara.PatchVol);
	if (Fun)
		Fun();

	SetNoCAB_Isolate(HardwareParamter->GlobalPara.NoCAB_Isolate);

	WorkState(1);
	if (Fun)
		Fun();

	ClearSendToPC();
	if (Fun)
		Fun();
}

void Reset_ADSP(HardwareParamter_t *HardwareParamter, Fun_t Fun)
{
	InvalidateNamA2Cache();
	hintProcess(NULL);

	uint32_t timeout;

	ControlSPI_Init(TRANSFER_BAUDRATE);
	Fun();

    SPI_FlagPinInit();    
	Fun();

    ADSP_RstPinInit(); 
    ADSP_Disable();
	Fun();

	Fun();Fun();Fun();Fun();Fun();Fun();
    ADSP_Enable();
    H_Delay(10);

	timeout=GetSysTime();
    while(!ADSP_BootSelect(1))
    {
		Fun();
		if((GetSysTime() - timeout)>8000)
#line 1080
			_assert_(0);
#line 817
    }

	timeout = GetSysTime();
    while(!ADSP_CheckRun())
    {
		Fun();
		if((GetSysTime() - timeout)>16000)
#line 1091
			_assert_(0);
#line 827
    }
	SetSendToPC();
	WorkState(0);
	Fun();

	SetUSBAudioRecSelect(0, (HardwareParamter->GlobalPara.USBAudioRec&0x00ff));
	SetUSBAudioRecSelect(1, ((HardwareParamter->GlobalPara.USBAudioRec>>8)&0x00ff));

	SetUnbalOutputCABState(HardwareParamter->GlobalPara.UnbalOutputCABState);
	Fun();

	SetInputGain(HardwareParamter->GlobalPara.InputGain);
	Fun();

	uint16_t LoopState;
	GetLoopState(&LoopState, 1);
	SetDreamLoopSync(HardwareParamter->GlobalPara.DreamLoopSync);
	SetLoopPlayVol(HardwareParamter->GlobalPara.LoopLevel);
	SetLoopRecVol(HardwareParamter->GlobalPara.LoopRecLevel);
	SetLoopPRE_POST(HardwareParamter->GlobalPara.LoopPRE_POST);
	SetLoopPlaySpeed(HardwareParamter->GlobalPara.LoopSpeed);
	SetLoopPlayOrder(HardwareParamter->GlobalPara.LoopRev);
	SetBpmSync(HardwareParamter->GlobalPara.Reserve[GLOBAL_BPM_SYNC]);
	Fun();

	SetGlobalVol(GetADVal(ADC0_3));
	Fun();

	ReadParaSet(HardwareParamter->GlobalPara.BankNum, 1, &HardwareParamter->PresetPara);
	Fun();

	SetPatchVol(HardwareParamter->PresetPara.PatchVol);
	Fun();

	ApplyCurrentTapTempo();
	Fun();

	SetNoCAB_Isolate(HardwareParamter->GlobalPara.NoCAB_Isolate);

	WorkState(1);
	Fun();

	ClearSendToPC();
	Fun();
}

static const uint32_t FS_LED_FunOFF[FS_NUM]={
	FS1_OFF,
	FS2_OFF,
};
static const uint32_t FS_LED_Blue[FS_NUM]={
	FS1_BLUE,
	FS2_BLUE,
};
static const uint32_t FS_LED_Cyan[FS_NUM]={
	FS1_CYAN,
	FS2_CYAN,
};
static const uint32_t FS_LED_Green[FS_NUM]={
	FS1_GREEN,
	FS2_GREEN,
};
static const uint32_t FS_LED_Red[FS_NUM]={
	FS1_RED,
	FS2_RED,
};
static const uint32_t LOOPER_FS_LED_RED[FS_NUM]={
	FS1_RED,
	FS2_RED,
};
static const uint32_t LOOPER_FS_LED_GREEN[FS_NUM]={
	FS1_GREEN,
	FS2_GREEN,
};
static const uint32_t LOOPER_FS_LED_BLUE[FS_NUM]={
	FS1_BLUE,
	FS2_BLUE,
};
static const uint32_t LOOPER_FS_LED_WHITE[FS_NUM]={
	FS1_WHITE,
	FS2_WHITE,
};
static const uint32_t LOOPER_FS_LED_YELLOW[FS_NUM]={
	FS1_YELLOW,
	FS2_YELLOW,
};
static const uint32_t LOOPER_FS_LED_PURPLE[FS_NUM]={
	FS1_PURPLE,
	FS2_PURPLE,
};
static const uint32_t LOOPER_FS_LED_Cyan[FS_NUM]={
	FS1_CYAN,
	FS2_CYAN,
};

uint32_t testtime;

static void LEDProc(void)
{
	static uint32_t TepTempoTimeOld[FS_NUM] = { 0,0,};;
	static uint16_t CTRL_ModeLEDOld[FS_NUM] = { 0xffff,0xffff,};
    static uint16_t OldFsMODE[FS_NUM] = { 0xff,0xff,};
	uint16_t State;
	static uint16_t StateOld=0xffff;

	if (GetState() == MP100_TEST_STATE)
	{
		if (HardwareParamter.PageUpFunState == EXP_CALIBRATION_STATE)
		{
			for (int i=0; i<FS_NUM; i++)
			{
				OldFsMODE[i] = 0xff;
			}			
		}
	}
	else if(GetState() != LOOP_WORK_STATE)
	{
		State = 1;
		if(State != StateOld)
		{
			for(int i=0;i<FS_NUM;i++)
			{
				OldFsMODE[i] = 0xff;
				CTRL_ModeLEDOld[i] = 0xffff;
			}

			StateOld = State;
		}
        if(OldFsMODE[0]!=HardwareParamter.FsMode[0])
        {
            if(HardwareParamter.FsMode[0] == 0)
            {
                SetLEDState(FS_LED_FunOFF[0], LED_STATE_OFF, 0);
                SetLEDState(FS_LED_Blue[0], LED_STATE_ON, 0);
            }
            OldFsMODE[0]=HardwareParamter.FsMode[0];
            CTRL_ModeLEDOld[0] = 0XFF;
        } 
        else
        {
            if(HardwareParamter.FsMode[0] == 1)
            {
                uint16_t CTRL_ModeLED;
                GetCTRL_ModeLED(&CTRL_ModeLED);
                if(CTRL_ModeLEDOld[0] != CTRL_ModeLED)
                {
                    if(CTRL_ModeLED == 0)
                    {
                        SetLEDState(FS_LED_FunOFF[0], LED_STATE_OFF, 0);
                        SetLEDState(FS_LED_Green[0], LED_STATE_ON, 0);
                    }
                    else
                    {
                        SetLEDState(FS_LED_FunOFF[0], LED_STATE_OFF, 0);
                        SetLEDState(FS_LED_Red[0], LED_STATE_ON, 0);
                    }
                    CTRL_ModeLEDOld[0] = CTRL_ModeLED;
                }  
            }
        }
        if(OldFsMODE[1]!=HardwareParamter.FsMode[1])
        {
            if(HardwareParamter.FsMode[1] == 0)
            {
                SetLEDState(FS_LED_FunOFF[1], LED_STATE_OFF, 0);
                SetLEDState(FS_LED_Blue[1], LED_STATE_ON, 0);
            }
            OldFsMODE[1]=HardwareParamter.FsMode[1];
            TepTempoTimeOld[1] = 0xff;
        } 
        else
        {
            if(HardwareParamter.FsMode[1] == 1)
            {
                uint16_t TepTempoTime;
                GetTapTemmpoVal(&TepTempoTime);

                if(TepTempoTimeOld[1] != TepTempoTime)
                {
                    SetLEDState(FS_LED_FunOFF[1], LED_STATE_OFF, 0);

                    SetLEDState(FS_LED_Cyan[1], 
                                LED_STATE_FLASH, 
                                TepTempoTime/2);

                    TepTempoTimeOld[1] = TepTempoTime;
                }
            }
        }
	}
	else
	{
		static uint16_t SpeedOld=0xff;
		static uint8_t DrumonoffOld=0xff;
		static uint16_t OrderOld=0xff;
		static uint16_t LoopStateOld=0xff;
		static uint16_t FS_FUN_PRE[FS_NUM] = {0xff,0xff,};
		uint16_t FS_FUN;
		uint16_t LoopState;
		uint16_t Speed = SpeedOld;
		uint16_t Progress;
		uint16_t Time;
		uint16_t Order = OrderOld;
		uint8_t Drumonoff = DrumonoffOld;
		static uint8_t redraw_flag = 0;
		State = 0;

		if(State != StateOld)
		{
			for(int i=0;i<FS_NUM;i++)
				SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);

			LoopStateOld=0xff;
			OrderOld=0xff;
			SpeedOld=0xff;
			DrumonoffOld =0xff;
			FS_FUN_PRE[0] = 0xff;
			FS_FUN_PRE[1] = 0xff;
			StateOld = State;
			redraw_flag = 1;
		}

		GetLoopState(&LoopState, 0);
		GetLoopPlayProgress(&Progress, 0);
		if(LoopState == LOOPSTATE_PLAY)
		{
			GetLoopRecTime(&Time);
			if(Progress >= Time)
			{
				LoopStateOld =0xff;
			}
		}

		for(int i=0;i<FS_NUM;i++)
		{
			GetLooperFS_Fun(i,&FS_FUN);
			if(FS_FUN_PRE[i] != FS_FUN)
			{
				FS_FUN_PRE[i] = FS_FUN;
				SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
				redraw_flag = 1;
			}
		}

		for(int i=0;i<FS_NUM;i++)
		{			
			switch(FS_FUN_PRE[i])
			{
				case LOOPER_FS_RECPLAY:
				case LOOPER_FS_DRUMLOOPER_PLAY:	

					if(LoopStateOld != LoopState || LoopState == 0||(redraw_flag == 1))
					{
						switch(LoopState)
						{
							case 1:
								SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								SetLEDState(LOOPER_FS_LED_RED[i], LED_STATE_ON, 0);
								break;
							case 2:
								SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								SetLEDState(LOOPER_FS_LED_GREEN[i], LED_STATE_ON, 0);
								break;
							case 3:
								SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								SetLEDState(LOOPER_FS_LED_BLUE[i], LED_STATE_ON, 0);
								break;
							case 4:
								SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								SetLEDState(LOOPER_FS_LED_GREEN[i], LED_STATE_FLASH, 200);
								break;
							default:
								if(LoopClearFlag == 1)
								{
									SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
									SetLEDState(LOOPER_FS_LED_GREEN[i], LED_STATE_FLASH, 50);
								}
								else
								{
									SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								}
								break;
						}
						if(LoopStateOld == 0xff)
						{
							SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
						}
					}
					break;
				case LOOPER_FS_STOPCLEAR:	
				case LOOPER_FS_DRUMLOOPER_STOP:						
					if(LoopStateOld != LoopState || LoopState == 0||(redraw_flag == 1))
					{						
						switch(LoopState)
						{
							case 1:
								SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								break;
							case 2:
								SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								SetLEDState(LOOPER_FS_LED_GREEN[i], LED_STATE_ON, 0);
								break;
							case 3:
								SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								SetLEDState(LOOPER_FS_LED_GREEN[i], LED_STATE_ON, 0);
								break;
							case 4:
								SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								SetLEDState(LOOPER_FS_LED_GREEN[i], LED_STATE_FLASH, 200);
								break;					
							default:
								if(LoopClearFlag == 1)
								{
									SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
									SetLEDState(LOOPER_FS_LED_GREEN[i], LED_STATE_FLASH, 50);
								}
								else
								{
									SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
								}
								break;
						}
						if(LoopStateOld == 0xff)
						{
							SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
						}
					}

					break;
				case LOOPER_FS_12SPD:
					GetLoopPlaySpeed(&Speed);
					if(SpeedOld != Speed||(redraw_flag == 1))
					{
						if(Speed == 0)
						{
							SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
						}	
						else if(Speed == 1)
						{
							SetLEDState(LOOPER_FS_LED_YELLOW[i], LED_STATE_ON, 0);
						}
					}
					break;
				case LOOPER_FS_REV:
					GetLoopPlayOrder(&Order);
					if(OrderOld != Order||(redraw_flag == 1))
					{
						if(Order == 0)
						{
							SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
						}	
						else if(Order == 1)
						{
							SetLEDState(LOOPER_FS_LED_WHITE[i], LED_STATE_ON, 0);
						}
					}
				break;
				case LOOPER_FS_FX:	
					if(redraw_flag == 1)
					{
						SetLEDState(LOOPER_FS_LED_PURPLE[i], LED_STATE_ON, 0);	
					}
				break;
				case LOOPER_FS_DURM_ONOFF:
					GetDrumONOFF(&Drumonoff);
					if(DrumonoffOld != Drumonoff||(redraw_flag == 1))
					{
						if(Drumonoff == 0)
						{
							SetLEDState(FS_LED_FunOFF[i], LED_STATE_OFF, 0);
						}	
						else if(Drumonoff == 1)
						{
							SetLEDState(LOOPER_FS_LED_Cyan[i], LED_STATE_ON, 0);
						}
					}
				break;			
			}
		}	
		redraw_flag = 0;
		if((LoopStateOld != 0xf)&&(LoopStateOld != LoopState))
		{
			if(LoopStateOld == 0xff)
			{
				H_Delay(10);
			}
			LoopStateOld = 0xf;
		}
		else
		{
			LoopStateOld = LoopState;
		}
		SpeedOld = Speed;
		OrderOld = Order;
		DrumonoffOld = Drumonoff;
	}
}

void AlogParaPro_1ms(void)
{
	if(StructAudio.GlobalSavetime != 0)
	{
		StructAudio.GlobalSavetime--;
		if(StructAudio.GlobalSavetime == 0)
		{
			WriteGlobalData((GlobalPara_t *)(&HardwareParamter.GlobalPara));
		}
	}

	LEDProc();
}

uint8_t GetWorkState(void)
{	
	return (uint8_t)HardwareParamter.WorkState;
}

void WorkState(uint8_t State)
{
#line 1706
	_assert_(State<=5);
#line 1250

	if(ADSP_SetWorkState(State)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetWorkState(State)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
	if(State == 0)
	{
		__NOP();
	}
	else if(State == 1)
	{
		__NOP();
	}
	else if(State == 2)
	{
		__NOP();
	}
	HardwareParamter.WorkState = State;
}

__attribute__((section("LOOP_MEMORY_SDRAM"), aligned(4)))
static PresetExtSlots_t s_cur_ext_slots;
static uint8_t s_ext_slots_initialized = 0U;

static PresetSnapshots_t s_cur_snapshots __attribute__((aligned(4)));
static uint8_t s_active_snap = 0U;
static uint8_t s_snapshots_initialized = 0U;

static void snapshot_resync_slot_params(uint8_t slot_idx);
static void snapshot_capture_live(SnapshotSlot_t *dst, uint8_t idx);
static void snapshot_broadcast_bypass(uint8_t slot_idx, uint8_t off_on);

void SetAlgor(uint16_t AlgorType, uint16_t Algor, uint16_t OFFON)
{
	uint16_t cat = (AlgorType < EXT_SLOTS_COUNT) ? (uint16_t)GetSlotCategory((uint8_t)AlgorType) : AlgorType;
#line 1752
	_assert_(AlgorType < MAX_ALGOR_NUM);
	_assert_(Algor < AudioAlgorCun[cat]);
	_assert_(OFFON <= 1);
#line 1285
	if ((AlgorType < EXT_SLOTS_COUNT) && SlotHasLegacyConflict((uint8_t)AlgorType, (uint8_t)cat, Algor))
	{
		return;
	}

	uint16_t OldLoadAlgor = HardwareParamter.PresetPara.LoadAlgorNum[AlgorType];

    /* Champs Lab - Safe Sound Clone to NAM transition */
    if ((cat == AMP_ALGOR_NUM) &&
        (OldLoadAlgor != Algor) &&
        (HardwareParamter.PresetPara.AlgorOFFON[AlgorType] == 1) &&
        (OFFON == 1) &&
        ExtEffectIsLegacyClone((uint8_t)cat, OldLoadAlgor) &&
        (Algor >= AMP_NAM_A2_BASE) &&
        ((Algor - AMP_NAM_A2_BASE) < NAM_A2_MAX_SLOTS))
    {
        SetAlgor(AlgorType, OldLoadAlgor, 0);
        H_Delay(100);

        SetAlgor(AlgorType, Algor, 0);
        H_Delay(100);

        SetAlgor(AlgorType, Algor, 1);
        return;
    }

	if(OldLoadAlgor != Algor)
	{
		/* Snapshots 2.0: keep the live tweaks of the active snapshot before the model
		 * change resets the live parameter values. The model change itself is preset-wide;
		 * each snapshot keeps its own (clamped) values for the new model below. */
		if (s_snapshots_initialized)
		{
			snapshot_capture_live(&s_cur_snapshots.snap[s_active_snap], s_active_snap);
		}
		for(int j=0;j<GetPareNum(cat, Algor);j++)
		{
			HardwareParamter.PresetPara.AlgorPresetPara[AlgorType][j] = \
				GetParaDefaultValue(cat, Algor, j);
		}
	}
	else if((cat != IR_CAB_ALGOR_NUM))
	{
		if(!ExtEffectIsLegacyClone((uint8_t)cat, OldLoadAlgor))
		{
			if(HardwareParamter.PresetPara.AlgorOFFON[AlgorType] == OFFON)
			{
				return;
			}
		}
	}

	HardwareParamter.PresetPara.LoadAlgorNum[AlgorType] = Algor;
	HardwareParamter.PresetPara.AlgorOFFON[AlgorType] = OFFON;
	if (OldLoadAlgor != Algor)
	{
		/* Model changed on this slot: preserve each snapshot's own values for the
		 * new model by clamping them to its parameter count/range (Snapshots 2.0),
		 * and copy the active snapshot's preserved values back to the live preset
		 * so the DSP receives them instead of the bare defaults. */
		snapshot_resync_slot_params((uint8_t)AlgorType);
	}
	snapshot_broadcast_bypass((uint8_t)AlgorType, (uint8_t)OFFON);
	if (AlgorType < EXT_SLOTS_COUNT)
	{
		s_cur_ext_slots.slot[AlgorType].effect_id = Algor;
		ExtSlotsRefreshFlagsAndCrc(&s_cur_ext_slots);
	}
	if(OFFON == 1)
	{
		if((cat == IR_CAB_ALGOR_NUM) )
		{
			SetIRWavNum(Algor,OFFON);
		}
	}
	if((cat == AMP_ALGOR_NUM) && (Algor >= AMP_NAM_A2_BASE))
	{
		SetNamA2Slot(Algor, OFFON);
	}
	else if(((cat == FX1_ALGOR_NUM) || ((cat == FX2_DRV_ALGOR_NUM)) || (cat == AMP_ALGOR_NUM)) )
	{
		if(cat == AMP_ALGOR_NUM)
		{
			InvalidateNamA2Cache();
		}
		if(ExtEffectIsLegacyClone((uint8_t)cat, Algor))
		{
			SetCloneNamNum(cat,Algor,OFFON);
		}
	}
	uint16_t AlgorPresetPara_Temp[ALGOR_PARA_NUM];
	for(int i=0;i<(GetPareNum(cat, Algor));i++)
	{
		AlgorPresetPara_Temp[i] = \
		MCUParaValToADSPParaVal(cat, Algor,  i, \
		HardwareParamter.PresetPara.AlgorPresetPara[AlgorType][i]);
	}

	if(ADSP_SetAlgorParam(AlgorType, Algor, OFFON, AlgorPresetPara_Temp)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetAlgorParam(AlgorType, Algor, OFFON, AlgorPresetPara_Temp)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
	SetWarningFlag();
	if (OldLoadAlgor != Algor)
	{
		ModulatorsSyncToDsp(0U);
	}

	if(!GetSendToPC() && (cat == AlgorType))
	{
		ReturnAlgor( AlgorType,  Algor,  OFFON);

		uint16_t i,temp,paraVaule[1];
		temp = GetPareNum( cat, Algor);
		for(i = 0;i < temp;i++)
		{
			GetPara( AlgorType,  Algor, i, paraVaule);
			ReturnPara( AlgorType,  Algor,  i,  paraVaule[0]);
		}
	}

	uint16_t Paratype;
	uint16_t Effect;
	uint16_t ParaNum;
	for(int i=0; i<(QAKnob_NUM);i++)
	{
		GetKnobControl(i, &Paratype, &Effect, &ParaNum);
		if(Paratype < 9)
		{
			if(Paratype == AlgorType)
			{
				if(Algor != Effect)
				{
					SetKnobControl(i, Paratype, Algor, 0);
				}
			}
		}
	}
	static uint16_t EXP_Paratype1[4] = { 0xff,0xff,0xff,0xff };
	static uint16_t EXP_Effect1[4] = { 0,0,0,0 };
	static uint16_t EXP_ParaNum1[4] = { 0,0,0,0 };
	for(int i=0; i<(EXP_NUM);i++)
	{
		for(int j=0; j<(4);j++)
		{
			GetEXPControlAlgorTarget(i, EXP_Paratype1, EXP_Effect1, EXP_ParaNum1);
			if(EXP_Paratype1[j] < 9)
			{
				if((EXP_Paratype1[j] == AlgorType))
				{
					if((Algor != EXP_Effect1[j]))
					{
						EXP_Effect1[j] = Algor;
						EXP_ParaNum1[j] = 0;
						set_pedal_algo_target(i, j, EXP_Paratype1[j], EXP_Effect1[j], EXP_ParaNum1[j]);
					}
				}
			}
		}
	}
}

void GetAlgor(uint16_t AlgorType, uint16_t *algor, uint16_t *OFFON)
{
#line 1933
	_assert_(AlgorType < MAX_ALGOR_NUM);
#line 1402

	*algor = HardwareParamter.PresetPara.LoadAlgorNum[AlgorType];
	*OFFON = HardwareParamter.PresetPara.AlgorOFFON[AlgorType];
}

void GetIRWavNum(uint16_t *IRWavNum)
{
	*IRWavNum = HardwareParamter.GlobalPara.IRWavNum;
}

void SetIRWavNum(uint16_t IRWavNum, uint16_t OFFON)
{
#line 1966
	_assert_(IRWavNum < IR_WAV_MAX_NUM);
#line 1417

	if(IRWavNum >= IR_WAV_MAX_NUM)
		IRWavNum = (IR_WAV_MAX_NUM - 1);

	ReadFlashIRData(IRWavNum, &IRWav);

	if(OFFON)
	{
		if(ADSP_LoadIRData((uint8_t *)IRWav.IR_WavData, sizeof(IRWav.IR_WavData))==0)
		{
			int i;
			for(i=0;i<10;i++)
			{
				H_Delay(5);
				if(ADSP_LoadIRData((uint8_t *)IRWav.IR_WavData, sizeof(IRWav.IR_WavData))==1)
					break;
			}
			if(i>=10)
				Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
		}
	}
	HardwareParamter.GlobalPara.IRWavNum = IRWavNum;
	GlobalSave();
}

void SetCloneNamNum(uint16_t AlgorType,uint16_t CloneNamNum, uint16_t OFFON)
{
	uint32_t cloneAlgoIdx = 0;
	uint32_t DataFlag = 0;

	switch (AlgorType)
	{
	case FX1_ALGOR_NUM:
		cloneAlgoIdx = CloneNamNum - AMP_LEGACY_CLONE_BASE;
		break;
	case FX2_DRV_ALGOR_NUM:
		cloneAlgoIdx = CloneNamNum - AMP_LEGACY_CLONE_BASE;
		break;
	case AMP_ALGOR_NUM:
		cloneAlgoIdx = (CloneNamNum + AMP_CLONE_NUM_MIN) - AMP_CLONE_BASE;
		break;	
	default:
		return;
	} 

	if(!CheckUserCloneNam(cloneAlgoIdx))
	{
		ReadFlashCloneData(cloneAlgoIdx, &CloneNam);
	}
	else
	{
		memset(CloneNam.Clone_NamData, 0, sizeof(CloneNam.Clone_NamData));
	}

	if(OFFON)
	{
		for(int i = 0; i < 2048; i++) 
		{
			if(CloneNam.Clone_NamData[i] != 0x00000000 && CloneNam.Clone_NamData[i] != 0xFFFFFFFF) 
			{
				DataFlag = 1;
				break;
			}
		}

		if(DataFlag == 0) 
		{
			memset(CloneNam.Clone_NamData, 0, sizeof(CloneNam.Clone_NamData));
		}

		if(ADSP_LoadCloneData((uint8_t *)CloneNam.Clone_NamData, sizeof(CloneNam.Clone_NamData))==0)
		{
			int i;
			for(i=0;i<10;i++)
			{
				H_Delay(5);
				if(ADSP_LoadCloneData((uint8_t *)CloneNam.Clone_NamData, sizeof(CloneNam.Clone_NamData))==1)
					break;
			}
			if(i>=10)
			{
				Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
			}
		}
	}

	GlobalSave();
}

__attribute__((section("LOOP_MEMORY_SDRAM"), aligned(4)))
static uint8_t s_nam_a2_scratch[NAM_A2_SLOT_BYTES];
static uint8_t s_nam_a2_loaded_slot = 0xFFU;

uint8_t GetSlotCategory(uint8_t slot_idx)
{
	if (slot_idx >= EXT_SLOTS_COUNT)
	{
		return slot_idx;
	}
	if (!s_ext_slots_initialized)
	{
		return slot_idx;
	}
	if (s_cur_ext_slots.slot[slot_idx].category >= EXT_CAT_COUNT)
	{
		return slot_idx;
	}
	return s_cur_ext_slots.slot[slot_idx].category;
}

uint8_t GetAlgorCategory(uint16_t slot_or_category)
{
	if (slot_or_category < EXT_SLOTS_COUNT)
	{
		return GetSlotCategory((uint8_t)slot_or_category);
	}
	return (uint8_t)slot_or_category;
}

const PresetExtSlots_t *GetCurrentExtSlots(void)
{
	return &s_cur_ext_slots;
}

/* Build 028: stock Hotone PC Editor only knows the original V2.2 model tables.
 * New native effects / NAM models / remapped Any-Effect slots have encode IDs
 * the stock editor cannot parse, so exports to the PC Editor substitute a
 * safe stock model (model 0 of the slot's stock category). The pedal keeps
 * its real preset untouched. */
uint16_t PcEditorCompatibleModel(uint8_t slot, uint8_t category, uint16_t model)
{
	static const uint16_t stock_counts[EXT_SLOTS_COUNT] = {
		60U, /* FX1  (7+13+13+14+3+4+1+5) */
		60U, /* FX2  (13+7+13+14+3+4+1+5) */
		60U, /* AMP  (8+19+18+5+2+2+1+5, incl. 5 Sound Clones) */
		2U,  /* NR   (2) */
		70U, /* CAB  (50+10+10) */
		7U,  /* EQ   (7) */
		30U, /* FX3  (17+12+1) */
		17U, /* DLY  (16+1) */
		11U, /* REVB (10+1) */
	};
	if ((slot >= EXT_SLOTS_COUNT) || (category >= EXT_CAT_COUNT))
	{
		return 0U;
	}
	if ((category == slot) && (model < stock_counts[slot]) && (model < AudioAlgorCun[category]))
	{
		return model;
	}
	return 0U;
}

uint8_t SlotHasLegacyConflict(uint8_t slot_idx, uint8_t category, uint16_t effect_id)
{
	if (!s_ext_slots_initialized)
	{
		return 0U;
	}
	return ExtSlotsHasLegacyConflict(&s_cur_ext_slots, slot_idx, category, effect_id);
}

uint16_t GetEstimatedDspCpuPct(void)
{
	uint8_t off_on[EXT_SLOTS_COUNT];
	uint8_t i;
	if (!s_ext_slots_initialized)
	{
		return 0U;
	}
	for (i = 0U; i < EXT_SLOTS_COUNT; i++)
	{
		off_on[i] = (HardwareParamter.PresetPara.AlgorOFFON[i] != 0U) ? 1U : 0U;
	}
	return ExtSlotsEstimateTotalCpuPct(&s_cur_ext_slots, off_on);
}

uint8_t SetSlotCategory(uint8_t slot_idx, uint8_t new_category, uint16_t preferred_effect_id)
{
	uint16_t chosen_id = preferred_effect_id;
	uint16_t offon;
	uint8_t prev_cat;
	uint16_t prev_id;

	if ((slot_idx >= EXT_SLOTS_COUNT) || (new_category >= EXT_CAT_COUNT))
	{
		return 0U;
	}
	if (!s_ext_slots_initialized)
	{
		uint16_t ids[EXT_SLOTS_COUNT];
		for (uint8_t k = 0U; k < EXT_SLOTS_COUNT; k++)
		{
			ids[k] = HardwareParamter.PresetPara.LoadAlgorNum[k];
		}
		ExtSlotsInitDefault(&s_cur_ext_slots, ids);
		s_ext_slots_initialized = 1U;
	}

	prev_cat = s_cur_ext_slots.slot[slot_idx].category;
	prev_id = HardwareParamter.PresetPara.LoadAlgorNum[slot_idx];
	offon = HardwareParamter.PresetPara.AlgorOFFON[slot_idx];

	if (chosen_id >= AudioAlgorCun[new_category])
	{
		chosen_id = 0U;
	}

	/* If the requested model is a legacy blob whose category is already occupied by another slot,
	 * automatically select this category's multi-instance native effect instead! */
	if (ExtSlotsHasLegacyConflict(&s_cur_ext_slots, slot_idx, new_category, chosen_id))
	{
		uint16_t native_id = ExtSlotsDefaultNativeForCategory(new_category);
		if ((native_id == 0xFFFFU) || (native_id >= AudioAlgorCun[new_category]) ||
		    ExtSlotsHasLegacyConflict(&s_cur_ext_slots, slot_idx, new_category, native_id))
		{
			return 0U;
		}
		chosen_id = native_id;
	}

	/* Apply new category locally + push to MainDSP */
	s_cur_ext_slots.slot[slot_idx].category = new_category;
	s_cur_ext_slots.slot[slot_idx].effect_id = chosen_id;
	ExtSlotsRefreshFlagsAndCrc(&s_cur_ext_slots);

	/* CPU budget check if slot is enabled */
	if (offon && (GetEstimatedDspCpuPct() > EXT_SLOTS_MAX_CPU_PCT))
	{
		s_cur_ext_slots.slot[slot_idx].category = prev_cat;
		s_cur_ext_slots.slot[slot_idx].effect_id = prev_id;
		ExtSlotsRefreshFlagsAndCrc(&s_cur_ext_slots);
		return 0U;
	}

	if (!ADSP_SetSlotCategory(slot_idx, new_category))
	{
		for (int r = 0; r < 5; r++)
		{
			H_Delay(5);
			if (ADSP_SetSlotCategory(slot_idx, new_category))
				break;
		}
	}

	/* Reset default parameters for the new category+effect and push to MainDSP */
	for (int j = 0; j < GetPareNum(new_category, chosen_id); j++)
	{
		HardwareParamter.PresetPara.AlgorPresetPara[slot_idx][j] =
			GetParaDefaultValue(new_category, chosen_id, j);
	}
	/* Force SetAlgor to run even if numeric effect_id happens to equal prev_id */
	HardwareParamter.PresetPara.LoadAlgorNum[slot_idx] = 0xFFFFU;
	SetAlgor(slot_idx, chosen_id, offon);
	if (HardwareParamter.PresetPara.LoadAlgorNum[slot_idx] == 0xFFFFU)
	{
		/* Build 024: SetAlgor refused the model (legacy conflict guard). Restore a
		 * valid live model and slot map instead of leaving the 0xFFFF sentinel
		 * behind, which later trips AlgorNumberToEncode() on Save. */
		HardwareParamter.PresetPara.LoadAlgorNum[slot_idx] = prev_id;
		s_cur_ext_slots.slot[slot_idx].category = prev_cat;
		s_cur_ext_slots.slot[slot_idx].effect_id = prev_id;
		ExtSlotsRefreshFlagsAndCrc(&s_cur_ext_slots);
		(void)ADSP_SetSlotCategory(slot_idx, prev_cat);
		return 0U;
	}
	return 1U;
}

/* Snapshots 2.0 (Build 013): shared helpers for snapshot editing, copy/revert and
 * "edit affects all snapshots". */
static uint8_t s_edit_all_snaps = 0U;

static void snapshot_broadcast_param(uint8_t slot_idx, uint8_t param_idx, uint16_t value)
{
	uint8_t i;
	if (!s_edit_all_snaps || !s_snapshots_initialized ||
	    (slot_idx >= SNAPSHOT_BLOCKS) || (param_idx >= SNAPSHOT_PARAMS_PER_BLOCK))
	{
		return;
	}
	for (i = 0U; i < SNAPSHOT_COUNT; i++)
	{
		SnapshotSlot_t *sl = &s_cur_snapshots.snap[i];
		if (sl->param_val[slot_idx][param_idx] != value)
		{
			sl->param_val[slot_idx][param_idx] = value;
			sl->crc16 = SnapshotComputeCrc16(sl);
		}
	}
}

static void snapshot_broadcast_bypass(uint8_t slot_idx, uint8_t off_on)
{
	uint8_t i;
	if (!s_edit_all_snaps || !s_snapshots_initialized || (slot_idx >= SNAPSHOT_BLOCKS))
	{
		return;
	}
	for (i = 0U; i < SNAPSHOT_COUNT; i++)
	{
		SnapshotSlot_t *sl = &s_cur_snapshots.snap[i];
		uint16_t mask = sl->bypass_mask;
		if (off_on != 0U)
		{
			mask |= (uint16_t)(1U << slot_idx);
		}
		else
		{
			mask &= (uint16_t)~(1U << slot_idx);
		}
		if (mask != sl->bypass_mask)
		{
			sl->bypass_mask = mask;
			sl->crc16 = SnapshotComputeCrc16(sl);
		}
	}
}

static void snapshot_broadcast_patch_vol(uint16_t vol)
{
	uint8_t i;
	if (!s_edit_all_snaps || !s_snapshots_initialized)
	{
		return;
	}
	for (i = 0U; i < SNAPSHOT_COUNT; i++)
	{
		SnapshotSlot_t *sl = &s_cur_snapshots.snap[i];
		if (sl->patch_vol != vol)
		{
			sl->patch_vol = vol;
			sl->crc16 = SnapshotComputeCrc16(sl);
		}
	}
}

static void snapshot_broadcast_tempo(uint16_t ms)
{
	uint8_t i;
	if (!s_edit_all_snaps || !s_snapshots_initialized || (ms < 240U) || (ms > 1500U))
	{
		return;
	}
	for (i = 0U; i < SNAPSHOT_COUNT; i++)
	{
		SnapshotSlot_t *sl = &s_cur_snapshots.snap[i];
		if (sl->tap_tempo_ms != ms)
		{
			sl->tap_tempo_ms = ms;
			sl->crc16 = SnapshotComputeCrc16(sl);
		}
	}
}

/* Model changed on this slot: each snapshot keeps its own values for the new model,
 * clamped to the new model's parameter count and maximum values (Snapshots 2.0). The
 * active snapshot's preserved values are copied into the live preset so the DSP gets
 * them instead of the bare model defaults. */
static void snapshot_resync_slot_params(uint8_t slot_idx)
{
	uint8_t i, p;
	uint8_t cat;
	uint16_t model, count;
	if (!s_snapshots_initialized || (slot_idx >= SNAPSHOT_BLOCKS))
	{
		return;
	}
	cat = GetSlotCategory(slot_idx);
	model = HardwareParamter.PresetPara.LoadAlgorNum[slot_idx];
	if ((cat >= EXT_CAT_COUNT) || (model >= AudioAlgorCun[cat]))
	{
		count = 0U;
	}
	else
	{
		count = GetPareNum(cat, model);
	}
	if (count > SNAPSHOT_PARAMS_PER_BLOCK)
	{
		count = SNAPSHOT_PARAMS_PER_BLOCK;
	}
	for (i = 0U; i < SNAPSHOT_COUNT; i++)
	{
		SnapshotSlot_t *sl = &s_cur_snapshots.snap[i];
		/* Evaluate sync-dependent maxima in this snapshot's own context. */
		for (p = 0U; p < SNAPSHOT_PARAMS_PER_BLOCK; p++)
		{
			HardwareParamter.PresetPara.AlgorPresetPara[slot_idx][p] = sl->param_val[slot_idx][p];
		}
		for (p = 0U; p < SNAPSHOT_PARAMS_PER_BLOCK; p++)
		{
			uint16_t v = sl->param_val[slot_idx][p];
			if (p < count)
			{
				uint16_t mx = (uint16_t)GetParaMaxVal(cat, model, p);
				if (v > mx)
				{
					v = mx;
				}
			}
			else
			{
				v = 0U;
			}
			sl->param_val[slot_idx][p] = v;
		}
		sl->crc16 = SnapshotComputeCrc16(sl);
	}
	for (p = 0U; p < SNAPSHOT_PARAMS_PER_BLOCK; p++)
	{
		HardwareParamter.PresetPara.AlgorPresetPara[slot_idx][p] =
			s_cur_snapshots.snap[s_active_snap].param_val[slot_idx][p];
	}
}

static void snapshot_capture_live(SnapshotSlot_t *dst, uint8_t idx)
{
	uint8_t off_on[SNAPSHOT_BLOCKS];
	uint16_t params[SNAPSHOT_BLOCKS][SNAPSHOT_PARAMS_PER_BLOCK];
	uint8_t b, p;
	char saved_name[SNAPSHOT_NAME_LEN];
	uint8_t keep_name = 0U;
	uint8_t saved_color = (uint8_t)(idx & 3U);

	if ((dst->magic == SNAPSHOT_MAGIC) && (dst->version == SNAPSHOT_VERSION))
	{
		memcpy(saved_name, dst->name, SNAPSHOT_NAME_LEN);
		saved_color = dst->color_id;
		keep_name = 1U;
	}
	for (b = 0U; b < SNAPSHOT_BLOCKS; b++)
	{
		off_on[b] = (HardwareParamter.PresetPara.AlgorOFFON[b] != 0U) ? 1U : 0U;
		for (p = 0U; p < SNAPSHOT_PARAMS_PER_BLOCK; p++)
		{
			params[b][p] = HardwareParamter.PresetPara.AlgorPresetPara[b][p];
		}
	}
	SnapshotInitSlot(dst, idx, off_on, params,
	                 HardwareParamter.PresetPara.PatchVol,
	                 HardwareParamter.PresetPara.TepTempoTime);
	if (keep_name != 0U)
	{
		memcpy(dst->name, saved_name, SNAPSHOT_NAME_LEN);
		dst->color_id = saved_color;
		dst->crc16 = SnapshotComputeCrc16(dst);
	}
}

static void snapshot_apply_to_live_preset(const SnapshotSlot_t *src)
{
	uint8_t b, p;
	for (b = 0U; b < SNAPSHOT_BLOCKS; b++)
	{
		uint8_t cat = GetSlotCategory(b);
		HardwareParamter.PresetPara.AlgorOFFON[b] = (uint8_t)((src->bypass_mask >> b) & 1U);
		for (p = 0U; p < SNAPSHOT_PARAMS_PER_BLOCK; p++)
		{
			if ((cat == EXT_CAT_CAB) && (p == 0U))
			{
				continue; /* CAB IR slot stays preset-level */
			}
			HardwareParamter.PresetPara.AlgorPresetPara[b][p] = src->param_val[b][p];
		}
	}
	HardwareParamter.PresetPara.PatchVol = src->patch_vol;
	if ((GetGlobalTapTempoMode() == 0U) &&
	    (src->tap_tempo_ms >= 240U && src->tap_tempo_ms <= 1500U))
	{
		HardwareParamter.PresetPara.TepTempoTime = src->tap_tempo_ms;
	}
}

static void snapshot_load_for_preset(uint8_t PresetNum)
{
	s_edit_all_snaps = 0U;
	/* Generic feature: factory presets may also carry scenes in the SysBank tail
	 * (stock SysBank tail is empty, so stock presets fall back to 4 cloned snapshots). */
	if (ReadFlashPresetSnapshots(PresetNum, &s_cur_snapshots) == 0U)
	{
		s_active_snap = s_cur_snapshots.default_snap & 3U;
		snapshot_apply_to_live_preset(&s_cur_snapshots.snap[s_active_snap]);
	}
	else
	{
		uint8_t off_on[SNAPSHOT_BLOCKS];
		uint16_t params[SNAPSHOT_BLOCKS][SNAPSHOT_PARAMS_PER_BLOCK];
		uint8_t b, p;
		for (b = 0U; b < SNAPSHOT_BLOCKS; b++)
		{
			off_on[b] = (HardwareParamter.PresetPara.AlgorOFFON[b] != 0U) ? 1U : 0U;
			for (p = 0U; p < SNAPSHOT_PARAMS_PER_BLOCK; p++)
			{
				params[b][p] = HardwareParamter.PresetPara.AlgorPresetPara[b][p];
			}
		}
		PresetSnapshotsInitFromBase(&s_cur_snapshots, off_on, params,
		                            HardwareParamter.PresetPara.PatchVol,
		                            HardwareParamter.PresetPara.TepTempoTime);
		s_active_snap = 0U;
	}
	s_snapshots_initialized = 1U;
}

uint8_t GetActiveSnapshot(void)
{
	return s_active_snap;
}

void SnapshotSyncLiveToActive(void)
{
	if (s_snapshots_initialized)
	{
		snapshot_capture_live(&s_cur_snapshots.snap[s_active_snap], s_active_snap);
	}
}

void SnapshotSetEditAll(uint8_t on)
{
	s_edit_all_snaps = (on != 0U) ? 1U : 0U;
}

uint8_t SnapshotGetEditAll(void)
{
	return s_edit_all_snaps;
}

/* Core of snapshot recall / copy-to-active / revert: convert the given slot into
 * minimal DSP deltas evaluated with the TARGET slot's context, commit atomically on
 * the DSP, then apply the sanitized slot to the live MCU preset. */
static uint8_t snapshot_apply_slot_to_live(uint8_t snap_idx, const SnapshotSlot_t *tgt_slot_in,
                                           uint8_t capture_outgoing)
{
	SnapshotDelta_t dsp_deltas[SNAPSHOT_MAX_DELTAS];
	uint16_t tgt_dsp[SNAPSHOT_BLOCKS][SNAPSHOT_PARAMS_PER_BLOCK];
	uint8_t param_counts[SNAPSHOT_BLOCKS];
	uint16_t delta_count;
	uint8_t b;
	uint8_t p;
	SnapshotSlot_t tgt_safe;
	SnapshotSlot_t cur_local;
	const SnapshotSlot_t *cur_slot;

	if (!s_snapshots_initialized || (snap_idx >= SNAPSHOT_COUNT) || (tgt_slot_in == NULL))
	{
		return 0U;
	}

	/* 1. Capture any unsaved live tweaks into a working copy of the outgoing slot */
	cur_local = s_cur_snapshots.snap[s_active_snap];
	snapshot_capture_live(&cur_local, s_active_snap);
	if (capture_outgoing != 0U)
	{
		s_cur_snapshots.snap[s_active_snap] = cur_local;
	}
	cur_slot = &cur_local;

	/* 2. Build minimal parameter delta list (skipping CAB param 0) and convert to DSP units.
	 * Defensive sanitize: clamp target values to the current model's valid range/count
	 * (in case a stored snapshot predates a model change).
	 *
	 * Build 010: some parameters are sync-dependent (e.g. Custom Trem Rate max=100 when
	 * Sync=OFF, max=10 when Sync=ON; delay Time scales only when Sync=OFF). Their max,
	 * conversion and DSP value depend on the Sync parameter, which GetPara* reads from
	 * the live preset. Evaluate everything with the TARGET snapshot's parameters loaded
	 * into the live working copy; otherwise switching between snapshots with different
	 * Sync states mis-converted / mis-clamped Rate (the effect "misconfigured"). */
	tgt_safe = *tgt_slot_in;
	for (b = 0U; b < SNAPSHOT_BLOCKS; b++)
	{
		for (p = 0U; p < SNAPSHOT_PARAMS_PER_BLOCK; p++)
		{
			HardwareParamter.PresetPara.AlgorPresetPara[b][p] = tgt_safe.param_val[b][p];
		}
	}
	for (b = 0U; b < SNAPSHOT_BLOCKS; b++)
	{
		uint8_t cat = GetSlotCategory(b);
		uint16_t model = HardwareParamter.PresetPara.LoadAlgorNum[b];
		uint16_t cnt = ((cat < EXT_CAT_COUNT) && (model < AudioAlgorCun[cat]))
		                   ? GetPareNum(cat, model) : 0U;
		param_counts[b] = (cnt > SNAPSHOT_PARAMS_PER_BLOCK) ? SNAPSHOT_PARAMS_PER_BLOCK : (uint8_t)cnt;
		for (p = 0U; p < SNAPSHOT_PARAMS_PER_BLOCK; p++)
		{
			if (p >= param_counts[b])
			{
				tgt_safe.param_val[b][p] = 0U;
				tgt_dsp[b][p] = 0U;
			}
			else
			{
				uint16_t mx = (uint16_t)GetParaMaxVal(cat, model, p);
				if (tgt_safe.param_val[b][p] > mx)
				{
					tgt_safe.param_val[b][p] = mx;
				}
				if ((cat == EXT_CAT_CAB) && (p == 0U))
				{
					tgt_dsp[b][p] = 0U; /* CAB IR slot is preset-level */
				}
				else
				{
					tgt_dsp[b][p] = MCUParaValToADSPParaVal(cat, model, p, tgt_safe.param_val[b][p]);
				}
			}
			/* Keep the temporary working context equal to the sanitized target values. */
			HardwareParamter.PresetPara.AlgorPresetPara[b][p] = tgt_safe.param_val[b][p];
		}
	}

	/* 2b. Convert the outgoing snapshot values with the outgoing sync context and emit
	 * deltas whenever the resulting DSP value differs (raw MCU equality is not enough:
	 * e.g. Rate=4 with Sync OFF converts to 10, with Sync ON converts to 4). */
	for (b = 0U; b < SNAPSHOT_BLOCKS; b++)
	{
		for (p = 0U; p < SNAPSHOT_PARAMS_PER_BLOCK; p++)
		{
			HardwareParamter.PresetPara.AlgorPresetPara[b][p] = cur_slot->param_val[b][p];
		}
	}
	delta_count = 0U;
	for (b = 0U; b < SNAPSHOT_BLOCKS; b++)
	{
		uint8_t cat = GetSlotCategory(b);
		uint16_t model = HardwareParamter.PresetPara.LoadAlgorNum[b];
		for (p = 0U; p < param_counts[b]; p++)
		{
			uint16_t cur_dsp;
			if ((cat == EXT_CAT_CAB) && (p == 0U))
			{
				continue;
			}
			cur_dsp = MCUParaValToADSPParaVal(cat, model, p, cur_slot->param_val[b][p]);
			if ((cur_dsp != tgt_dsp[b][p]) && (delta_count < SNAPSHOT_MAX_DELTAS))
			{
				dsp_deltas[delta_count].slot = b;
				dsp_deltas[delta_count].param_idx = p;
				dsp_deltas[delta_count].value = tgt_dsp[b][p];
				delta_count++;
			}
		}
	}

	/* 3. Atomic zero-dropout commit on MainDSP (no AlgorBinCopy / no gradual_check mute!) */
	if (ADSP_ApplySnapshot(snap_idx,
	                       tgt_safe.bypass_mask,
	                       tgt_safe.patch_vol,
	                       (GetGlobalTapTempoMode() != 0U) ? 0U : tgt_safe.tap_tempo_ms,
	                       dsp_deltas,
	                       delta_count))
	{
		snapshot_apply_to_live_preset(&tgt_safe);
		s_active_snap = snap_idx;
		SetWarningFlag();
		return 1U;
	}
	/* On failure the live working params already hold cur_slot values again
	 * (restored in step 2b) and OFFON/volume/tempo were never touched. */
	return 0U;
}

void RecallSnapshot(uint8_t snap_idx)
{
	if (!s_snapshots_initialized || (snap_idx >= SNAPSHOT_COUNT))
	{
		return;
	}
	if (snap_idx == s_active_snap)
	{
		return;
	}
	(void)snapshot_apply_slot_to_live(snap_idx, &s_cur_snapshots.snap[snap_idx], 1U);
}

/* Snapshots 2.0: copy the full state (bypass, volume, tempo, parameters) of snapshot
 * `src` into snapshot `dst`, keeping `dst`'s identity/name. If `dst` is the active
 * snapshot, apply it to the live preset and DSP immediately. */
uint8_t SnapshotCopy(uint8_t src, uint8_t dst)
{
	SnapshotSlot_t tmp;
	if (!s_snapshots_initialized || (src >= SNAPSHOT_COUNT) || (dst >= SNAPSHOT_COUNT) || (src == dst))
	{
		return 0U;
	}
	if (src == s_active_snap)
	{
		snapshot_capture_live(&s_cur_snapshots.snap[src], src);
	}
	tmp = s_cur_snapshots.snap[src];
	tmp.magic = SNAPSHOT_MAGIC;
	tmp.version = SNAPSHOT_VERSION;
	tmp.color_id = (uint8_t)(dst & 3U);
	tmp.name[0] = 'S';
	tmp.name[1] = 'N';
	tmp.name[2] = 'A';
	tmp.name[3] = 'P';
	tmp.name[4] = ' ';
	tmp.name[5] = (char)('1' + dst);
	tmp.name[6] = '\0';
	tmp.name[7] = '\0';
	tmp.crc16 = SnapshotComputeCrc16(&tmp);
	if (dst == s_active_snap)
	{
		if (snapshot_apply_slot_to_live(dst, &tmp, 0U))
		{
			s_cur_snapshots.snap[dst] = tmp;
			return 1U;
		}
		return 0U;
	}
	s_cur_snapshots.snap[dst] = tmp;
	return 1U;
}

/* Snapshots 2.0: discard unsaved edits on the ACTIVE snapshot, restoring it from the
 * last saved preset snapshots in flash (and re-sending the differences to the DSP). */
uint8_t SnapshotRevertActiveToSaved(void)
{
	PresetSnapshots_t stored;
	SnapshotSlot_t tgt;
	uint8_t active;
	if (!s_snapshots_initialized)
	{
		return 0U;
	}
	active = s_active_snap;
	if (ReadFlashPresetSnapshots(GetBankNum(), &stored) != 0U)
	{
		return 0U;
	}
	tgt = stored.snap[active];
	if (!SnapshotSlotIsValid(&tgt))
	{
		return 0U;
	}
	if (snapshot_apply_slot_to_live(active, &tgt, 0U))
	{
		s_cur_snapshots.snap[active] = tgt;
		return 1U;
	}
	return 0U;
}

void RecallSnapshotNext(void)
{
	RecallSnapshot((uint8_t)((s_active_snap + 1U) & 3U));
}

void RecallSnapshotPrev(void)
{
	RecallSnapshot((uint8_t)((s_active_snap + 3U) & 3U));
}

uint8_t *GetNamA2ScratchBuf(void)
{
	return s_nam_a2_scratch;
}

void InvalidateNamA2Cache(void)
{
	s_nam_a2_loaded_slot = 0xFFU;
}

uint8_t SetNamA2Slot(uint16_t Algor, uint16_t OFFON)
{
	uint32_t slot;
	uint32_t blob_len = 0;

	if (Algor < AMP_NAM_A2_BASE)
	{
		return 1U;
	}
	slot = (uint32_t)(Algor - AMP_NAM_A2_BASE);
	if (slot >= NAM_A2_MAX_SLOTS)
	{
		return 0U;
	}
	if (!OFFON)
	{
		return 1U;
	}
	if (s_nam_a2_loaded_slot == (uint8_t)slot)
	{
		return 1U;
	}

	if (ReadFlashNamA2Data(slot, s_nam_a2_scratch, NAM_A2_SLOT_BYTES, &blob_len) == 0)
	{
		if (ADSP_LoadNamA2Data((uint8_t)slot, s_nam_a2_scratch, blob_len))
		{
			s_nam_a2_loaded_slot = (uint8_t)slot;
			return 1U;
		}
		return 0U;
	}
	else
	{
		if (s_nam_a2_loaded_slot != 0xFFU)
		{
			ADSP_ClearNamA2Data();
		}
		s_nam_a2_loaded_slot = 0xFFU;
		return 0U;
	}
}

void AlgorOFFON(uint16_t AlgorType, uint16_t Algor, uint16_t OFFON)
{
	uint16_t cat = (AlgorType < EXT_SLOTS_COUNT) ? (uint16_t)GetSlotCategory((uint8_t)AlgorType) : AlgorType;
#line 2099
	_assert_(AlgorType < MAX_ALGOR_NUM);
	_assert_(Algor < AudioAlgorCun[cat]);
	_assert_(OFFON <= 1);
#line 1513
	if ((AlgorType < EXT_SLOTS_COUNT) && SlotHasLegacyConflict((uint8_t)AlgorType, (uint8_t)cat, Algor))
	{
		return;
	}

	uint16_t OldLoadAlgor = HardwareParamter.PresetPara.LoadAlgorNum[AlgorType];

	if(OldLoadAlgor != Algor)
	{
		if (s_snapshots_initialized)
		{
			snapshot_capture_live(&s_cur_snapshots.snap[s_active_snap], s_active_snap);
		}
		for(int j=0;j<GetPareNum(cat, Algor);j++)
		{
			HardwareParamter.PresetPara.AlgorPresetPara[AlgorType][j] = \
				GetParaDefaultValue(cat, Algor, j);
		}
	}

	HardwareParamter.PresetPara.LoadAlgorNum[AlgorType] = Algor;
	HardwareParamter.PresetPara.AlgorOFFON[AlgorType] = OFFON;
	if (OldLoadAlgor != Algor)
	{
		/* Snapshots 2.0: preserve per-snapshot values clamped to the new model. */
		snapshot_resync_slot_params((uint8_t)AlgorType);
	}
	snapshot_broadcast_bypass((uint8_t)AlgorType, (uint8_t)OFFON);
	if (AlgorType < EXT_SLOTS_COUNT)
	{
		s_cur_ext_slots.slot[AlgorType].effect_id = Algor;
		ExtSlotsRefreshFlagsAndCrc(&s_cur_ext_slots);
	}
	if(OFFON == 1)
	{
		if((cat == IR_CAB_ALGOR_NUM) )
		{
			SetIRWavNum(Algor,OFFON);
		}
	}
	if((cat == AMP_ALGOR_NUM) && (Algor >= AMP_NAM_A2_BASE))
	{
		SetNamA2Slot(Algor, OFFON);
	}
	else if(((cat == FX1_ALGOR_NUM) || ((cat == FX2_DRV_ALGOR_NUM)) || (cat == AMP_ALGOR_NUM)) )
	{
		if(cat == AMP_ALGOR_NUM)
		{
			InvalidateNamA2Cache();
		}
		if(ExtEffectIsLegacyClone((uint8_t)cat, Algor))
		{
			SetCloneNamNum(cat,Algor,OFFON);
		}
	}

	uint16_t AlgorPresetPara_Temp[ALGOR_PARA_NUM];
	for(int i=0;i<(GetPareNum(cat, Algor));i++)
	{
		AlgorPresetPara_Temp[i] = \
			MCUParaValToADSPParaVal(cat, Algor,  i, \
				HardwareParamter.PresetPara.AlgorPresetPara[AlgorType][i]);
	}

	if(ADSP_SetAlgorParam(AlgorType, Algor, OFFON, AlgorPresetPara_Temp)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetAlgorParam(AlgorType, Algor, OFFON, AlgorPresetPara_Temp)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
	SetWarningFlag();
	if (OldLoadAlgor != Algor)
	{
		ModulatorsSyncToDsp(0U);
	}

	if(!GetSendToPC() && (cat == AlgorType))
	{
		 ReturnAlgorOFFON( AlgorType,  Algor,  OFFON);
	}
}

void GetAlgorOFFON(uint16_t *ModelOFFON)
{
	for(int i=FX1_ALGOR_NUM;i <= (REVB_ALGOR_NUM);i++)
	{
		ModelOFFON[i] = HardwareParamter.PresetPara.AlgorOFFON[i];
	}
}

void SetPara(uint16_t Paratype, uint16_t Effect, uint16_t ParaNum, uint16_t para)
{
	uint16_t SyncFlag[6];
	uint16_t cat = (Paratype < EXT_SLOTS_COUNT) ? (uint16_t)GetSlotCategory((uint8_t)Paratype) : Paratype;
#line 2266
	_assert_(Paratype < MAX_ALGOR_NUM);
	_assert_(Effect < AudioAlgorCun[cat]);
	_assert_(ParaNum <= GetPareNum(cat, Effect));
#line 1585

#line 2270
	_assert_(para <= GetParaMaxVal(cat, Effect, ParaNum));
#line 1589

	if(HardwareParamter.PresetPara.LoadAlgorNum[Paratype] == Effect)
	{
		do {
			uint16_t para_pre;
			GetPara(Paratype, Effect, ParaNum, &para_pre);
			if (para_pre == para)
			{
				break;
			}

			if (!GetSendToPC() && (cat == Paratype))
			{
				ReturnPara(Paratype, Effect, ParaNum, para);
			}

			HardwareParamter.PresetPara.AlgorPresetPara[Paratype][ParaNum] = para;
			snapshot_broadcast_param((uint8_t)Paratype, (uint8_t)ParaNum, para);

			para = MCUParaValToADSPParaVal(cat, Effect, ParaNum, para);

			if (ADSP_SetPara(Paratype, Effect, ParaNum, para) == 0)
			{
				int i;
				for (i = 0; i < 5; i++)
				{
					H_Delay(5);
					if (ADSP_SetPara(Paratype, Effect, ParaNum, para) == 1)
						break;
				}
				if (i >= 5)
					Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
			}

			uint8_t ReturnVal = JudgeSyncProc(cat, Effect, SyncFlag);
			for (int i = 0; i < ReturnVal; i++)
			{
				if (ParaNum == SyncFlag[i * 3 + 0])
				{
					uint16_t linkedPara = SyncFlag[i * 3 + 1];
					uint16_t linkedVal;
					if (para == 0)
					{
						linkedVal = GetParaDefaultValue(cat, Effect, (uint8_t)linkedPara);
					}
					else if (para == 1)
					{
						linkedVal = 4;
					}
					else
					{
						continue;
					}
					HardwareParamter.PresetPara.AlgorPresetPara[Paratype][linkedPara] = linkedVal;
					snapshot_broadcast_param((uint8_t)Paratype, (uint8_t)linkedPara, linkedVal);

					if (!GetSendToPC() && (cat == Paratype))
					{
						ReturnPara(Paratype, Effect, linkedPara, linkedVal);
					}

					/* Build 010: the sync toggle changes the linked parameter's range/scale
					 * (e.g. Custom Trem Rate, Delay Time). Push the linked param to the DSP
					 * immediately so it matches the new sync state without waiting for a
					 * manual edit of that parameter. */
					uint16_t linkedDsp = MCUParaValToADSPParaVal(cat, Effect, (uint8_t)linkedPara, linkedVal);
					if (ADSP_SetPara(Paratype, Effect, linkedPara, linkedDsp) == 0)
					{
						int r;
						for (r = 0; r < 5; r++)
						{
							H_Delay(5);
							if (ADSP_SetPara(Paratype, Effect, linkedPara, linkedDsp) == 1)
								break;
						}
						if (r >= 5)
							Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
					}
				}
			}
			SetWarningFlag();

			uint16_t TepTempoTime;
			GetTapTemmpoVal(&TepTempoTime);
			SetTapTemmpoVal(TepTempoTime);
		} while (0);
	}
	else
	{
		__NOP();
	}	
}

void FillPara(uint16_t Paratype, uint16_t Effect, uint16_t ParaNum, uint16_t para, uint16_t *ADSPSharePara)
{
	ADSPSharePara_t *ADSPPara = (ADSPSharePara_t *)ADSPSharePara;
	uint16_t cat = (Paratype < EXT_SLOTS_COUNT) ? (uint16_t)GetSlotCategory((uint8_t)Paratype) : Paratype;
#line 2357
	_assert_(Paratype < MAX_ALGOR_NUM);
	_assert_(Effect < AudioAlgorCun[cat]);
	_assert_(ParaNum <= GetPareNum(cat, Effect));
	_assert_(para <= GetParaMaxVal(cat, Effect, ParaNum));
#line 1666

	if(HardwareParamter.PresetPara.LoadAlgorNum[Paratype] == Effect)
	{
		if(!GetSendToPC() && (cat == Paratype))
		{
			 ReturnPara( Paratype,  Effect,  ParaNum,  para);
		}

		HardwareParamter.PresetPara.AlgorPresetPara[Paratype][ParaNum] = para;

		para = MCUParaValToADSPParaVal(cat, Effect, ParaNum, para);

		ADSPPara->AlgorPara[Paratype][ParaNum] = para;
	}
}

void GetPara(uint16_t Paratype, uint16_t Effect, uint16_t ParaNum, uint16_t *para)
{
	uint16_t cat = (Paratype < EXT_SLOTS_COUNT) ? (uint16_t)GetSlotCategory((uint8_t)Paratype) : Paratype;
#line 2391
	_assert_(Paratype < MAX_ALGOR_NUM);
	_assert_(Effect < AudioAlgorCun[cat]);
	_assert_(ParaNum <= GetPareNum(cat, Effect));
#line 1689

	if(HardwareParamter.PresetPara.LoadAlgorNum[Paratype] == Effect)
	{
		*para = HardwareParamter.PresetPara.AlgorPresetPara[Paratype][ParaNum];
	}
	else
	{
		*para = 0;
	}
}

/* Build 010: parameter metadata helpers receive a CATEGORY, not a slot index.
 * With "Any Effect in Any Block" the slot holding that category may be remapped
 * (e.g. FX3 in slot 0), so resolve the live slot by (category, model) instead of
 * treating the category number as a slot index. Used for sync-dependent lookups
 * (Custom Trem Rate vs Sync, Chorus Rate vs Sync, Delay Time vs Sync, ...). */
uint8_t GetParaOfCategory(uint16_t category, uint16_t Effect, uint16_t ParaNum, uint16_t *para)
{
	uint8_t slot;
	const volatile PresetPara_t *preset = (s_meta_preset_ctx != NULL) ? s_meta_preset_ctx : &HardwareParamter.PresetPara;

	if (para == NULL)
	{
		return 0U;
	}
	*para = 0U;
	if (category >= EXT_SLOTS_COUNT)
	{
		return 0U;
	}
	for (slot = 0U; slot < EXT_SLOTS_COUNT; slot++)
	{
		uint8_t slot_cat;
		if (s_meta_preset_ctx != NULL)
		{
			slot_cat = (s_meta_ext_ctx && (s_meta_ext_ctx->slot[slot].category < EXT_CAT_COUNT))
			           ? s_meta_ext_ctx->slot[slot].category : slot;
		}
		else
		{
			slot_cat = GetSlotCategory(slot);
		}
		if ((slot_cat == (uint8_t)category) && (preset->LoadAlgorNum[slot] == Effect))
		{
			*para = preset->AlgorPresetPara[slot][ParaNum];
			return 1U;
		}
	}
	return 0U;
}

void GetPalVol(uint16_t *Vol)
{
	*Vol = HardwareParamter.PalVol;
}

void SetPalVol(uint16_t Vol)
{
	if (Vol > 255)
		Vol = 255;

	HardwareParamter.PalVol = Vol;

	if(ADSP_SetPalVol(Vol)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetPalVol(Vol)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
}

void GetPatchVol(uint16_t *Vol)
{
	*Vol = HardwareParamter.PresetPara.PatchVol;
}

void SetPatchVol(uint16_t Vol)
{
#line 2487
	_assert_(Vol <= 255);
#line 1736

	HardwareParamter.PresetPara.PatchVol = Vol;
	snapshot_broadcast_patch_vol(Vol);

	GlobalSave();

	if(ADSP_SetPatchVol(Vol)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetPatchVol(Vol)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	if(!GetSendToPC())
	{
		ReturnPatchVol( Vol);
	}
}

void GetVolEXPPositon(uint16_t *palPosition)
{
	*palPosition = HardwareParamter.PresetPara.volPosition;
}

void SetVolEXPPositon(uint16_t palPosition)
{
	HardwareParamter.PresetPara.volPosition = palPosition;
	GlobalSave();

	if(ADSP_SetPalPosition(palPosition) == 0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetPalPosition(palPosition)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	if(!GetSendToPC())
	{
		ReturnVolEXPPositon(palPosition);
	}
}

void GetGlobalVol(uint16_t *Vol)
{
	*Vol = HardwareParamter.GlobalVol;
}

void SetGlobalVol(uint16_t Vol)
{
#line 2617
	_assert_(Vol <= 255);
#line 1799

	HardwareParamter.GlobalVol = Vol;

	if(ADSP_SetGlobalVol(Vol)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetGlobalVol(Vol)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
}

void GetKnobControl(uint8_t Knob, 
					uint16_t *Paratype, 
					uint16_t *Effect, 
					uint16_t *ParaNum)
{
#line 2665
	_assert_(Knob <= 2);
#line 1824

	*Paratype = HardwareParamter.PresetPara.QuickAccessKnobTargetMode[Knob];
	*Effect = HardwareParamter.PresetPara.QuickAccessKnobTargetEffect[Knob];
	*ParaNum = HardwareParamter.PresetPara.QuickAccessKnobTargetAlgorParaNum[Knob];
}
void SetKnobControl(uint8_t Knob, 
					uint8_t Paratype, 
					uint16_t Effect, 
					uint16_t ParaNum)
{
#line 2696
	_assert_(Knob <= 2);
#line 1837
	if((Paratype>=0) && (Paratype <= 11))
	{
		uint16_t cat = (Paratype < EXT_SLOTS_COUNT) ? (uint16_t)GetSlotCategory((uint8_t)Paratype) : Paratype;
#line 2700
		_assert_(Effect < AudioAlgorCun[cat]);
		_assert_(ParaNum <= GetPareNum(cat, Effect));
#line 1843
	}
	else
	{
#line 2705
		_assert_(((Paratype == 12) || 
				  (Paratype == 13) || 
				  (Paratype == 0x00FF)));
#line 1851
	}

	HardwareParamter.PresetPara.QuickAccessKnobTargetMode[Knob] = Paratype;
	HardwareParamter.PresetPara.QuickAccessKnobTargetEffect[Knob] = Effect;
	HardwareParamter.PresetPara.QuickAccessKnobTargetAlgorParaNum[Knob] = ParaNum;

	if(!GetSendToPC())
	{
		ReturnKnobControl( Knob, 
							 Paratype, 
							 Effect, 
							 ParaNum);
	}
}

uint32_t GetBankNum(void)
{
	return HardwareParamter.GlobalPara.BankNum;
}

static void SetBankNum(uint32_t BankNum)
{
#line 2748
	_assert_(BankNum < TOTAL_BANK_NUM);
#line 1876

	HardwareParamter.GlobalPara.BankNum = BankNum;

	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnBankNum(BankNum);
	}
}

PresetPara_t PresetParaTemp;

uint8_t *GetBankName(uint32_t bankNum)
{
#line 2776
	_assert_(bankNum < TOTAL_BANK_NUM);
#line 1894

	if(bankNum == GetBankNum())
	{
		return (uint8_t *)&HardwareParamter.PresetPara.PresetName[0];
	}
	else
	{
		if(ReadFlashBankData(bankNum, &PresetParaTemp) == 1)
		{
			if(ReadFlashBankData(bankNum + SYS_BANK_NUM_MIN, &PresetParaTemp) == 1)
			{
				StrCopy((uint8_t *)PresetParaTemp.PresetName, 
					(uint8_t *)"DefaultPresetPara");
			}
		}

		return (uint8_t *)&PresetParaTemp.PresetName[0];
	}
}

void SetBankName(uint8_t *Name)
{
	uint32_t i = 0;

	while(Name[i])
	{
		HardwareParamter.PresetPara.PresetName[i] = Name[i];
		i++;
		if(i>=(NAME_SIZE-1))
			break;
	}
	HardwareParamter.PresetPara.PresetName[i] = Name[i];

	if(!GetSendToPC())
	{
		ReturnBankName(Name);
	}
}

ADSPSharePara_t ADSPSharePara;

uint8_t PresetParaChange(PresetPara_t *PresetData)
{
	uint16_t ParaNum;
	uint16_t algor;
	uint16_t para;
	uint8_t slot_cats[EXT_SLOTS_COUNT];
	uint8_t nam_a2_used = 0U;

	ADSPSharePara.ALgorVol = HardwareParamter.PresetPara.PatchVol;
	for(uint16_t j=0;j<(ALGOR_TYPE_NUM);j++)
	{
		uint16_t cat = (j < EXT_SLOTS_COUNT) ? (uint16_t)GetSlotCategory((uint8_t)j) : j;
		if (j < EXT_SLOTS_COUNT)
		{
			slot_cats[j] = (uint8_t)cat;
		}
		ADSPSharePara.AlgorProcessSequence[j] = PresetData->AlgorProcessSequence[j];

		ADSPSharePara.AlgorFunction[j] = PresetData->LoadAlgorNum[j];
		ADSPSharePara.AlgorOFFON[j] = PresetData->AlgorOFFON[j];

		algor = PresetData->LoadAlgorNum[j];
		ParaNum = GetPareNum(cat, algor);
		for(uint16_t i=0;i<(ParaNum);i++)
		{
			para = PresetData->AlgorPresetPara[j][i];
			para = MCUParaValToADSPParaVal(cat, algor, i, para);
			ADSPSharePara.AlgorPara[j][i] = para;
		}
	}

	/* Push all 9 slot categories to MainDSP BEFORE ADSP_SetPresetPara triggers algorithm_list_load */
	if (ADSP_SetAllSlotCategories(slot_cats) == 0U)
	{
		for (int i = 0; i < 5; i++)
		{
			H_Delay(5);
			if (ADSP_SetAllSlotCategories(slot_cats) == 1U)
				break;
		}
	}

	/* Load external Flash payloads (IR WAV, Tone Clone, NAM A2) for whichever slot holds them */
	for (uint8_t s = 0U; s < EXT_SLOTS_COUNT; s++)
	{
		uint8_t cat = slot_cats[s];
		uint16_t s_alg = PresetData->LoadAlgorNum[s];
		uint16_t s_on  = PresetData->AlgorOFFON[s];

		if (cat == IR_CAB_ALGOR_NUM)
		{
			PresetData->FileNum = s_alg;
			SetIRWavNum(s_alg, s_on);
		}
		else if ((cat == AMP_ALGOR_NUM) && (s_alg >= AMP_NAM_A2_BASE))
		{
			nam_a2_used = 1U;
			SetNamA2Slot(s_alg, s_on);
		}
		else if (ExtEffectIsLegacyClone(cat, s_alg))
		{
			PresetData->FileNum = s_alg;
			SetCloneNamNum(cat, s_alg, s_on);
		}
	}
	if (!nam_a2_used)
	{
		InvalidateNamA2Cache();
	}

	if(ADSP_SetPresetPara(ADSPSharePara)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetPresetPara(ADSPSharePara)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	if(!GetSendToPC())
	{
		ReturnPresetParaChange(PresetData);
	}

	return 0;
}

/* Champs Lab 006: stage the AMP while the DSP still uses the old slot map.
 * No SetAlgor() here: that would edit the live preset, QA knobs and UI.
 * The final preset (including the default snapshot) owns the enable bit. */
static uint8_t cl006_send_off(uint8_t slot, uint16_t model,
                              const volatile PresetPara_t *preset, uint8_t row)
{
    uint16_t params[ALGOR_PARA_NUM] = {0};
    uint8_t count = GetPareNum(AMP_ALGOR_NUM, model);
    if (count > ALGOR_PARA_NUM)
        return 0U;
    for (uint8_t i = 0; i < count; ++i)
        params[i] = MCUParaValToADSPParaVal(AMP_ALGOR_NUM, model, i, preset->AlgorPresetPara[row][i]);
    for (uint8_t attempt = 0; attempt < 6U; ++attempt)
    {
        if (attempt)
            H_Delay(5);
        if (ADSP_SetAlgorParam(slot, model, 0U, params))
        {
            H_Delay(100);
            return 1U;
        }
    }
    return 0U;
}

static uint8_t cl006_stage_amp(const PresetPara_t *next, const PresetExtSlots_t *map)
{
    uint8_t src = EXT_SLOTS_COUNT, dst = EXT_SLOTS_COUNT;
    const volatile PresetPara_t *live = &HardwareParamter.PresetPara;
    if (!s_ext_slots_initialized)
        return 1U;
    for (uint8_t i = 0; i < EXT_SLOTS_COUNT; ++i)
    {
        if (GetSlotCategory(i) == AMP_ALGOR_NUM)
        {
            if (src != EXT_SLOTS_COUNT)
                return 1U; /* ambiguous multi-AMP layout: leave unchanged */
            src = i;
        }
        if (map->slot[i].category == AMP_ALGOR_NUM)
        {
            if (dst != EXT_SLOTS_COUNT)
                return 1U;
            dst = i;
        }
    }
    if (src == EXT_SLOTS_COUNT || dst == EXT_SLOTS_COUNT)
        return 1U;
    uint16_t a = live->LoadAlgorNum[src], b = next->LoadAlgorNum[dst];
    uint8_t a_nam = (a >= AMP_NATIVE_NAM_A2_BASE && a < AMP_NATIVE_NAM_A2_END);
    uint8_t b_nam = (b >= AMP_NATIVE_NAM_A2_BASE && b < AMP_NATIVE_NAM_A2_END);
    if (!((ExtEffectIsLegacyClone(AMP_ALGOR_NUM, a) && b_nam) ||
          (a_nam && ExtEffectIsLegacyClone(AMP_ALGOR_NUM, b))))
        return 1U;

    /* Even an OFF model can own AMP memory. Never rely on cached weights. */
    InvalidateNamA2Cache();
    if (!cl006_send_off(src, a, live, src))
        return 0U;
    return cl006_send_off(src, b, next, dst);
}

uint8_t ReadParaSet(uint8_t PresetNum, 
					uint8_t flag, 
					PresetPara_t *PresetPara)
{
#line 3008
	_assert_(PresetNum < TOTAL_BANK_NUM);
	_assert_(flag <= 1);
#line 2024
	uint16_t algorNum;
	PresetExtSlots_t ext_tmp;
	uint8_t has_ext = 0U;

	if(ReadFlashBankData(PresetNum, &PresetParaTemp) == 1)
	{
		if(PresetNum>=USER_BANK_NUM_MIN && PresetNum<=USER_BANK_NUM_MAX)
		{
			if(ReadFlashBankData(PresetNum + SYS_BANK_NUM_MIN, &PresetParaTemp) == 1)
			{
				DefaultPresetPara(&PresetParaTemp);
			}
		}
		else
		{
			DefaultPresetPara(&PresetParaTemp);
		}
	}

	for(int i=0;i<(MAX_ALGOR_NUM-3);i++)
	{
		uint16_t tries = 0U;
		while ((AlgorEncodeToNumber(i, &algorNum, PresetParaTemp.LoadAlgorNum[i]) == 1) &&
		       (PresetParaTemp.LoadAlgorNum[i] > 0U) && (tries < 16U))
		{
			PresetParaTemp.LoadAlgorNum[i]--;
			tries++;
		}
		if (AlgorEncodeToNumber(i, &algorNum, PresetParaTemp.LoadAlgorNum[i]) == 1)
		{
			algorNum = 0U;
		}
		PresetParaTemp.LoadAlgorNum[i] = algorNum;
	}

	/* Generic feature: extended slot map may live in user tail or factory SysBank tail
	 * (stock SysBank tail is empty -> falls back to default slot categories). */
	if (ReadFlashPresetExtSlots(PresetNum, &ext_tmp) == 0U)
	{
		has_ext = 1U;
		for (uint8_t i = 0U; i < EXT_SLOTS_COUNT; i++)
		{
			uint8_t cat = ext_tmp.slot[i].category;
			if ((cat < EXT_CAT_COUNT) && (ext_tmp.slot[i].effect_id < AudioAlgorCun[cat]))
			{
				PresetParaTemp.LoadAlgorNum[i] = ext_tmp.slot[i].effect_id;
			}
		}
	}
	else
	{
		uint16_t ids[EXT_SLOTS_COUNT];
		for (uint8_t i = 0U; i < EXT_SLOTS_COUNT; i++)
		{
			ids[i] = PresetParaTemp.LoadAlgorNum[i];
		}
		ExtSlotsInitDefault(&ext_tmp, ids);
	}

	PresetParaCheck(&PresetParaTemp, has_ext ? &ext_tmp : NULL);

	if(flag == 1)
	{
		if(PresetPara == (&HardwareParamter.PresetPara))
		{
			if (!cl006_stage_amp(&PresetParaTemp, &ext_tmp))
				return 1U;
			for(int i=0;i<(sizeof(PresetPara_t));i++)
				((uint8_t *)(&HardwareParamter.PresetPara))[i] = ((uint8_t *)(&PresetParaTemp))[i];

			memcpy(&s_cur_ext_slots, &ext_tmp, sizeof(PresetExtSlots_t));
			for (uint8_t i = 0U; i < EXT_SLOTS_COUNT; i++)
			{
				s_cur_ext_slots.slot[i].effect_id = HardwareParamter.PresetPara.LoadAlgorNum[i];
			}
			ExtSlotsRefreshFlagsAndCrc(&s_cur_ext_slots);
			s_ext_slots_initialized = 1U;

			/* CTRL 2/3 toggle states are per-session: always off on preset load. */
			HardwareParamter.GlobalPara.Reserve[GLOBAL_CTRL2_FS] = 0;
			HardwareParamter.GlobalPara.Reserve[GLOBAL_CTRL3_FS] = 0;

			snapshot_load_for_preset(PresetNum);

			ApplyCurrentTapTempo();

			SetVolEXPPositon(HardwareParamter.PresetPara.volPosition);

			PresetParaChange(PresetPara);

			ModulatorsLoadForPreset(PresetNum);

			pedal_volume_init();

			SetWarningFlag();

			SetBankNum(PresetNum);
			SetPreBankVal(PresetNum);
			return 0;
		}
		else
			return 1;
	}
	else
	{
		for(int i=0;i<(sizeof(PresetPara_t));i++)
			((uint8_t *)(PresetPara))[i] = ((uint8_t *)(&PresetParaTemp))[i];
		return 0;
	}
}

uint8_t SavePara(uint8_t PresetNum)
{
#line 3103
	_assert_((PresetNum <= USER_BANK_NUM_MAX));
#line 2088

	HardwareParamter.PresetPara.FileNum = HardwareParamter.GlobalPara.IRWavNum;

	int ParaNum;
	for(int i=0;i<(MAX_ALGOR_NUM-3);i++)
	{
		uint8_t cat = GetSlotCategory((uint8_t)i);
		ParaNum = GetPareNum(cat, HardwareParamter.PresetPara.LoadAlgorNum[i]);
		for(uint16_t j=0;j<(ParaNum);j++)
		{
			if(HardwareParamter.PresetPara.AlgorPresetPara[i][j] > 
				GetParaMaxVal(cat, HardwareParamter.PresetPara.LoadAlgorNum[i], j))
			{
				HardwareParamter.PresetPara.AlgorPresetPara[i][j] = \
				GetParaMaxVal(cat, HardwareParamter.PresetPara.LoadAlgorNum[i], j);
			}
		}
	}

	for(int i=0;i<(sizeof(PresetPara_t));i++)
		((uint8_t *)(&PresetParaTemp))[i] = ((uint8_t *)(&HardwareParamter.PresetPara))[i];

	for(int i=0;i<(MAX_ALGOR_NUM);i++)
	{
		uint16_t safe_id = PresetParaTemp.LoadAlgorNum[i];
		uint16_t encoded_algor = 0U;
		if (i < EXT_SLOTS_COUNT)
		{
			uint8_t cat = GetSlotCategory((uint8_t)i);
			if ((cat != (uint8_t)i) || (safe_id >= AudioAlgorCun[cat]))
			{
				/* Keep PresetPara_t valid for stock Hotone PC Editor; the true
				 * remapped category/id lives in PresetExtSlots_t. Also guards
				 * stale/out-of-range live IDs so Save no longer asserts. */
				safe_id = 0U;
			}
		}
		else
		{
			/* DRUM / LOOP / TUNER models are always index 0 in PresetPara_t. */
			safe_id = 0U;
		}
		AlgorNumberToEncode(i, safe_id, &encoded_algor);
		PresetParaTemp.LoadAlgorNum[i] = encoded_algor;
	}

	if(!GetSendToPC())
	{
		ReturnSetSavePara(PresetNum);
	}

	WriteUserBankData(PresetNum, (PresetPara_t *)(&PresetParaTemp));

	if (s_ext_slots_initialized)
	{
		for (uint8_t i = 0U; i < EXT_SLOTS_COUNT; i++)
		{
			s_cur_ext_slots.slot[i].effect_id = HardwareParamter.PresetPara.LoadAlgorNum[i];
		}
		WriteFlashPresetExtSlots(PresetNum, &s_cur_ext_slots);
	}

	if (s_snapshots_initialized)
	{
		snapshot_capture_live(&s_cur_snapshots.snap[s_active_snap], s_active_snap);
		s_cur_snapshots.default_snap = s_active_snap;
		WriteFlashPresetSnapshots(PresetNum, &s_cur_snapshots);
	}
	ModulatorsStoreForPreset(PresetNum);

	ReadParaSet(PresetNum, 1, (PresetPara_t *)(&HardwareParamter.PresetPara));

	return 0;
}

void SetAlgorProcessSequence(uint8_t *Sequence)
{
#line 3175
	_assert_(Sequence);
#line 2131
	uint8_t Flag;

	for(int i=0;i<(DRUM_ALGOR_NUM);i++)
	{
		Flag=0;
		for(int j=0;j<(DRUM_ALGOR_NUM);j++)
		{
			if(((uint16_t *)Sequence)[j] == i)
			{
				Flag++;
			}
		}
		if(Flag != 1)
#line 3191
			_assert_(NULL);
#line 2147
	}

	for(int i=0;i<(DRUM_ALGOR_NUM);i++)
	{
		HardwareParamter.PresetPara.AlgorProcessSequence[i] = ((uint16_t *)Sequence)[i];
	}

	if(ADSP_SetAlgorProcessSequence(((uint16_t *)Sequence))==0)
	{
		int i;
		for(i=0;i<10;i++)
		{
			H_Delay(5);
			if(ADSP_SetAlgorProcessSequence(((uint16_t *)Sequence))==1)
				break;
		}
		if(i>=10)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	if(!GetSendToPC())
	{
		ReturnAlgorProcessSequence((uint16_t *)Sequence);
	}
}

void GetAlgorProcessSequence(uint8_t *Sequence)
{
#line 3232
	_assert_(Sequence);
#line 2178

	for(int i=0;i<(DRUM_ALGOR_NUM);i++)
	{
		((uint16_t *)Sequence)[i] = HardwareParamter.PresetPara.AlgorProcessSequence[i];
	}
}

void SetNoCAB_Isolate(uint16_t NoCAB_Isolate)
{
#line 3256
	_assert_((NoCAB_Isolate&0x00ff)<=1);
	_assert_(((NoCAB_Isolate>>8)&0x00ff)<=1);
#line 2191

	HardwareParamter.GlobalPara.NoCAB_Isolate = NoCAB_Isolate;

	GlobalSave();

	if(ADSP_SetCABIsolate(NoCAB_Isolate)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetCABIsolate(NoCAB_Isolate)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	if(!GetSendToPC())
	{
		ReturnCABIsolate(HardwareParamter.GlobalPara.NoCAB_Isolate);
	}
}

void GetNoCAB_Isolate(uint16_t *NoCAB_Isolate)
{
	*NoCAB_Isolate = HardwareParamter.GlobalPara.NoCAB_Isolate;
}

void SetBankPreSeleFlag(uint16_t BankPreSeleFlag)
{
#line 3312
	_assert_(BankPreSeleFlag<=1);
#line 2225

	HardwareParamter.GlobalPara.BankPreSeleFlag = BankPreSeleFlag;	

	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnBankPreSeleFlag(HardwareParamter.GlobalPara.BankPreSeleFlag);
	}
}

void GetBankPreSeleFlag(uint16_t *BankPreSeleFlag)
{
	*BankPreSeleFlag = HardwareParamter.GlobalPara.BankPreSeleFlag;
}

void SetPreBankVal(uint16_t PreBankVal)
{
#line 3353
	_assert_(PreBankVal<TOTAL_BANK_NUM);
#line 2246

	HardwareParamter.PreBankVal = PreBankVal;	
}

void GetPreBankVal(uint16_t *PreBankVal)
{
	*PreBankVal = HardwareParamter.PreBankVal;
}

void SetEXP2ConnectType(uint16_t EXP2ConnectType)
{
#line 3386
	_assert_(EXP2ConnectType<=2);
#line 2260

	HardwareParamter.GlobalPara.EXP2ConnectType = EXP2ConnectType;

	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnEXP2ConnectType(HardwareParamter.GlobalPara.EXP2ConnectType);
	}
}

void GetEXP2ConnectType(uint16_t *EXP2ConnectType)
{
	*EXP2ConnectType = HardwareParamter.GlobalPara.EXP2ConnectType;
}

void SetUSB_INGain(uint16_t USB_IN_Gain)
{
#line 3423
	_assert_(USB_IN_Gain<=40);
#line 2281

	HardwareParamter.GlobalPara.USB_IN_Gain = USB_IN_Gain;

	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnSetUSB_INGain(USB_IN_Gain);
	}
}

void GetUSB_INGain(uint16_t *USB_IN_Gain)
{
	*USB_IN_Gain = HardwareParamter.GlobalPara.USB_IN_Gain;
}

void DeleteUserPatch(uint8_t PresetNum)
{
#line 3465
	_assert_((PresetNum >= USER_BANK_NUM_MIN) && (PresetNum <= USER_BANK_NUM_MAX));
#line 2302

	DeleUserBankData(PresetNum);
}

PresetPara_t Data;

uint16_t CheckUserPatch(uint8_t PresetNum)
{
#line 3490
	_assert_((PresetNum >= USER_BANK_NUM_MIN) && (PresetNum <= USER_BANK_NUM_MAX));
#line 2313

	if(ReadFlashBankData(PresetNum, &Data) == 1)
	{
		return 1;
	}

	return 0;
}

void DeleteUserIRWav(uint8_t IRNum)
{
#line 3515
	_assert_((IRNum >= USER_IR_NUM_MIN) && (IRNum <= USER_IR_NUM_MAX));
#line 2327

	DeleUserFlashIRData(IRNum);
}

uint16_t CheckUserIRWav(uint8_t IRNum)
{
#line 3539
	_assert_((IRNum >= USER_IR_NUM_MIN) && (IRNum <= USER_IR_NUM_MAX));
#line 2336

	uint32_t IRName[IR_NAME_MAX_NUM>>2];

	ReadIRName(IRNum, IRName);

	for(int i=0;i<sizeof(IRName);i++)
	{
		if(*(((uint8_t *)IRName)+i) == 0xff)
			return 1;
	}

	return 0;
}

uint16_t CheckUserCloneNam(uint32_t CloneNum)
{
#line 3570
	_assert_((CloneNum >= FX_CLONE_NUM_MIN) && (CloneNum <= AMP_CLONE_NUM_MAX));
#line 2355

	uint32_t CloneName[CLONE_NAME_MAX_NUM>>2];

	ReadCloneName(CloneNum, CloneName);

	for(int i=0;i<sizeof(CloneName) /2;i++)
	{
		if(*(((uint8_t *)CloneName)+i) == 0xff)
		{
			return 1;
		}
	}
	return 0;
}

void DeleteUserCloneNam(uint8_t CloneNum)
{
#line 3601
	_assert_((CloneNum >= FX_CLONE_NUM_MIN) && (CloneNum <= AMP_CLONE_NUM_MAX));
#line 2375

	DeleUserFlashCloneData(CloneNum);
}

void GetCTRLMode(uint16_t *CTRLMode)
{	
	for(int i=0;i<(MAX_ALGOR_NUM);i++)
	{
		CTRLMode[i] = HardwareParamter.PresetPara.CTRLFunModel[i];
	}
}

void SetCTRLMode(uint16_t *CTRLMode)
{
	for(int i=0;i<(MAX_ALGOR_NUM);i++)
	{
		HardwareParamter.PresetPara.CTRLFunModel[i] = CTRLMode[i];
	}

	if(!GetSendToPC())
	{
		ReturnSetCTRLMode(CTRLMode);
	}
}

void GetCTRLModeBit(uint8_t CTRMModeNum, uint16_t *CTRLMode)
{
#line 3659
	_assert_(CTRLMode);
	_assert_(CTRMModeNum<=6);
#line 2406

	for(int i=0;i<(MAX_ALGOR_NUM);i++)
	{
		CTRLMode[i] = (uint16_t)((HardwareParamter.PresetPara.CTRLFunModel[i]>>CTRMModeNum)&0x01);
	}
}

void SetCTRLModeBit(uint8_t CTRMModeNum, uint16_t *CTRLMode)
{
#line 3679
	_assert_(CTRLMode);
	_assert_(CTRMModeNum<=6);
#line 2419

	uint16_t CTRLMode_midi_buf[MAX_ALGOR_NUM] = {0};

	for(int i=0;i<(MAX_ALGOR_NUM);i++)
	{
		if(((CTRLMode[i])&0x01) == 1)
			HardwareParamter.PresetPara.CTRLFunModel[i] |= 
				((uint16_t)0x0001)<<CTRMModeNum;
		else if(((CTRLMode[i])&0x01) == 0)
			HardwareParamter.PresetPara.CTRLFunModel[i] &= 
				(~(((uint16_t)0x01)<<CTRMModeNum));

		CTRLMode_midi_buf[i] = HardwareParamter.PresetPara.CTRLFunModel[i];
	}

	if(!GetSendToPC())
	{
		ReturnSetCTRLMode(CTRLMode_midi_buf);
	}
}

void GetCTRL_Fun(uint16_t *CTRL_Fun)
{
	*CTRL_Fun = HardwareParamter.PresetPara.CTRL_Fun;

	if(*CTRL_Fun > 1)
		*CTRL_Fun = 0;
}

void SetCTRL_Fun(uint16_t CTRL_Fun)
{
	if(CTRL_Fun > 1)
		CTRL_Fun = 0;

	HardwareParamter.PresetPara.CTRL_Fun = CTRL_Fun;

	if(!GetSendToPC())
	{
		ReturnSetCTRL_Fun(CTRL_Fun);
	}
}

void GetCTRL_ModeLED(uint16_t *CTRL_ModeLED)
{
	*CTRL_ModeLED = HardwareParamter.PresetPara.CTRL_LED;
}

void SetCTRL_ModeLED(uint16_t CTRL_ModeLED)
{
#line 3767
	_assert_(CTRL_ModeLED<=1);
#line 2471

	HardwareParamter.PresetPara.CTRL_LED = CTRL_ModeLED;

	if(!GetSendToPC())
	{
		ReturnSetCTRL_ModeLED(CTRL_ModeLED);
	}
}

void GetCTRL2_FS(uint16_t *CTRL2_FS)
{
	*CTRL2_FS = HardwareParamter.GlobalPara.Reserve[GLOBAL_CTRL2_FS];
}

void SetCTRL2_FS(uint16_t CTRL2_FS)
{
#line 3785
	_assert_(CTRL2_FS <= 1);
#line 2490

	HardwareParamter.GlobalPara.Reserve[GLOBAL_CTRL2_FS] = CTRL2_FS;

	if(!GetSendToPC())
	{
		ReturnSetCTRL_ModeLED(CTRL2_FS);
	}
}

void GetCTRL3_FS(uint16_t *CTRL3_FS)
{
	*CTRL3_FS = HardwareParamter.GlobalPara.Reserve[GLOBAL_CTRL3_FS];
}

void SetCTRL3_FS(uint16_t CTRL3_FS)
{
#line 3803
	_assert_(CTRL3_FS <= 1);
#line 2509

	HardwareParamter.GlobalPara.Reserve[GLOBAL_CTRL3_FS] = CTRL3_FS;

	if(!GetSendToPC())
	{
		ReturnSetCTRL_ModeLED(CTRL3_FS);
	}
}

uint32_t ClearUserParaInit(void)
{
	if(!GetSendToPC())
	{
		FactoryState = 1;
		ReturnClearUserPara(0);
	}

	return ClearUserDataInit();
}

uint32_t ClearUserPara(void)
{
	return ClearAllUserData();
}

void ClearComplete(HardwareParamter_t *HardwareParamter)
{
	{
		DefaultGlobalPara(&HardwareParamter->GlobalPara);
	}

	GlobalParaCheck(&HardwareParamter->GlobalPara);

	SetUnbalOutputGain(HardwareParamter->GlobalPara.UnbalOutputGain);
	SetBalOutputGain(HardwareParamter->GlobalPara.BalOutputGain);

	DrumONOFF(HardwareParamter->DrumState);
	SetDrumType(HardwareParamter->GlobalPara.DrumStyle);
	if(HardwareParamter->GlobalPara.DrumBpm>250)
		HardwareParamter->GlobalPara.DrumBpm=250;
	SetDrumBpmVal(HardwareParamter->GlobalPara.DrumBpm);
	SetDrumVol(HardwareParamter->GlobalPara.DrumVol);

	SetUSBAudioRecSelect(0, (HardwareParamter->GlobalPara.USBAudioRec&0x00ff));
	SetUSBAudioRecSelect(1, ((HardwareParamter->GlobalPara.USBAudioRec>>8)&0x00ff));

	SetUnbalOutputCABState(HardwareParamter->GlobalPara.UnbalOutputCABState);

	SetInputGain(HardwareParamter->GlobalPara.InputGain);

	SetLoopPlayVol(HardwareParamter->GlobalPara.LoopLevel);
	SetLoopRecVol(HardwareParamter->GlobalPara.LoopRecLevel);
	SetLoopPRE_POST(HardwareParamter->GlobalPara.LoopPRE_POST);
	SetLoopPlaySpeed(HardwareParamter->GlobalPara.LoopSpeed);
	SetLoopPlayOrder(HardwareParamter->GlobalPara.LoopRev);

	SetGlobalVol(GetADVal(ADC0_3));

	ReadParaSet(HardwareParamter->GlobalPara.BankNum, 1, &HardwareParamter->PresetPara);

	SetPatchVol(HardwareParamter->PresetPara.PatchVol);

	ApplyCurrentTapTempo();
	SetVolEXPPositon(HardwareParamter->PresetPara.volPosition);

	SetSleepTime(HardwareParamter->GlobalPara.Reserve[DISPLAY_SLEEP_TIME]);
	HardwareParamter->sleep_time_cnt = 0;

	SetGlobalEQPara(0,HardwareParamter->GlobalPara.Reserve[EQ_PARA]);

	SetNoCAB_Isolate(HardwareParamter->GlobalPara.NoCAB_Isolate);

	if(!GetSendToPC())
	{
		FactoryState = 0;
		ReturnClearUserPara(100);
	}
}

void GetTunerONOFF(uint8_t *TunerONOFF)
{
	*TunerONOFF = HardwareParamter.TunerState;
}

void TunerONOFF(uint8_t TunerONOFF)
{
#line 3962
	_assert_(TunerONOFF <= 1);
#line 2598

	HardwareParamter.TunerState = TunerONOFF;
}

void GetTunerRefFre(uint16_t *Freq)
{
	*Freq = HardwareParamter.GlobalPara.TunerPitchVal;
}

void SetTunerRefFre(uint16_t Freq)
{
#line 3993
	_assert_((Freq>=432) && (Freq<=447));
#line 2612

	HardwareParamter.GlobalPara.TunerPitchVal = Freq;

	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnTunerRefFre(Freq);
	}
}

void GetTunerMode(uint16_t *TunerMode)
{
	*TunerMode = HardwareParamter.GlobalPara.TunerMode;

	if(*TunerMode>2)
		*TunerMode = 0;
}

void SetTunerMode(uint16_t TunerMode)
{
#line 4034
	_assert_(TunerMode<=2);
#line 2636

	HardwareParamter.GlobalPara.TunerMode = TunerMode;

	GlobalSave();
}

void GetTunerNote(uint16_t *Note)
{
	*Note = HardwareParamter.Tuner.PitchName;
}

void GetTunerSharp(uint16_t *Sharp)
{
	*Sharp = HardwareParamter.Tuner.Sharp;
}

void GetTunerNoteOffset(float *NoteOffset)
{
	*NoteOffset = HardwareParamter.Tuner.OffsetTarget;
}

void GetDrumONOFF(uint8_t *DrumONOFF)
{
	*DrumONOFF = HardwareParamter.DrumState;
}

void DrumONOFF(uint8_t DrumONOFF)
{
#line 4113
	_assert_(DrumONOFF <= 1);
#line 2667

	HardwareParamter.DrumState = DrumONOFF;
	if((DrumONOFF == 0)&&(HardwareParamter.GlobalPara.DreamLoopSync ==1))
	{
		SetDreamLoopSync(0);
	}

	if(!GetSendToPC())
	{
		ReturnDrumONOFF(HardwareParamter.DrumState);
	}
}

void DrumPause(uint8_t DrumPause)
{
#line 4139
	_assert_(DrumPause <= 1);
#line 2685

	HardwareParamter.DrumState = DrumPause;
}

void GetDrumType(uint16_t *DrumType)
{
	*DrumType = HardwareParamter.GlobalPara.DrumStyle;
}

void SetDrumType(uint16_t DrumType)
{
#line 4169
	_assert_(DrumType < 100);
#line 2699

	HardwareParamter.GlobalPara.DrumStyle = DrumType;

	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnDrumType(DrumType);
	}
}

void GetDrumBpmVal(uint16_t *BpmVal)
{
	*BpmVal = HardwareParamter.GlobalPara.DrumBpm;
}

void SetDrumBpmVal(uint16_t BpmVal)
{
#line 4205
	_assert_((BpmVal <= 250) && (BpmVal >= 40));
#line 2720

	HardwareParamter.GlobalPara.DrumBpm = BpmVal;

	GlobalSave();

    ADSP_SetDrumBPM(BpmVal);

	if(!GetSendToPC())
	{
		ReturnDrumBpmVal(BpmVal);
	}
}

void GetTapTemmpoVal(uint16_t *TepTempoTime)
{
	*TepTempoTime = HardwareParamter.PresetPara.TepTempoTime;
}

void SetTapTemmpoVal(uint16_t TepTempoTime)
{
	uint16_t BpmVal;
#line 4244
	_assert_(TepTempoTime<=(60000/40) && TepTempoTime>=(60000/250));
#line 2744

	HardwareParamter.PresetPara.TepTempoTime = TepTempoTime;
	snapshot_broadcast_tempo(TepTempoTime);

	if(ADSP_SetTapTempo(HardwareParamter.PresetPara.TepTempoTime)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetTapTempo(HardwareParamter.PresetPara.TepTempoTime)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	if(!GetSendToPC())
	{
		ReturnSetTapTemmpoVal(TepTempoTime);
	}
	if((HardwareParamter.GlobalPara.Reserve[GLOBAL_BPM_SYNC] == 1))
	{
		BpmVal = (uint16_t)((float)(60000.f/HardwareParamter.PresetPara.TepTempoTime)+0.5f);
		if(BpmVal>250)
		{
			BpmVal = 250;
		}
		else if(BpmVal<40)
		{
			BpmVal = 40;
		}
		SetDrumBpmVal(BpmVal);
	}

	/* Global tap tempo mode: every tempo change (tap, MIDI clock, knob, screen) is
	 * persisted as the single global tempo. */
	if (GetGlobalTapTempoMode() != 0U)
	{
		ChampsSettingsLoad();
		if (s_champs_settings.global_tap_ms != HardwareParamter.PresetPara.TepTempoTime)
		{
			s_champs_settings.global_tap_ms = HardwareParamter.PresetPara.TepTempoTime;
			ChampsSettingsStore();
		}
	}
}

void GetDrumVol(uint16_t *DrumVol)
{
	*DrumVol = HardwareParamter.GlobalPara.DrumVol;
}

void SetDrumVol(uint16_t DrumVol)
{
#line 4309
	_assert_(DrumVol <= 255);
#line 2789

	HardwareParamter.GlobalPara.DrumVol = DrumVol;

	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnDrumVol(DrumVol);
	}
}

void GetDrumPlayProgress(uint16_t *Progress)
{
}

void GetLoopPlayVol(uint16_t *LoopVol)
{
	*LoopVol = HardwareParamter.GlobalPara.LoopLevel;
}

void SetLoopPlayVol(uint16_t LoopVol)
{
#line 4371
	_assert_(LoopVol <= 255);
#line 2814

	HardwareParamter.GlobalPara.LoopLevel = LoopVol;

	GlobalSave();

	if(ADSP_SetLoopPlayVol(LoopVol)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetLoopPlayVol(LoopVol)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
}

void GetLoopRecVol(uint16_t *LoopRecVol)
{
	*LoopRecVol = HardwareParamter.GlobalPara.LoopRecLevel;
}

void SetLoopRecVol(uint16_t LoopRecVol)
{
#line 4418
	_assert_(LoopRecVol <= 255);
#line 2843

	HardwareParamter.GlobalPara.LoopRecLevel = LoopRecVol;

	GlobalSave();

	if(ADSP_SetLoopRecVol(LoopRecVol)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetLoopRecVol(LoopRecVol)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
}

void UndoRedo(int flag)
{
	if(flag>0)
	{
	}
	else if(flag<0)
	{
	}
}

void GetLoopPRE_POST(uint16_t *PRE_POST)
{
	*PRE_POST = HardwareParamter.GlobalPara.LoopPRE_POST;
}

void SetLoopPRE_POST(uint16_t PRE_POST)
{
#line 4543
	_assert_(PRE_POST <= 1);
#line 2882

	if(ADSP_SetLoopPRE_POST(PRE_POST)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetLoopPRE_POST(PRE_POST)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	HardwareParamter.GlobalPara.LoopPRE_POST = PRE_POST;

	GlobalSave();
}

void GetLoopState(uint16_t *State, uint8_t is_from_dsp)
{
	if (is_from_dsp)
	{
		if (ADSP_GetLoopState(State) == 0)
		{
			int i;
			for (i = 0; i < 5; i++)
			{
				H_Delay(5);
				if (ADSP_GetLoopState(State) == 1)
					break;
			}
			if (i >= 5)
				Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
		}

		HardwareParamter.LoopState= *State;	
	}
	else
	{
		*State = HardwareParamter.LoopState;
	}
}

void SetLoopState(uint16_t State)
{
#line 4614
	_assert_(State <= 5);
#line 2931

	HardwareParamter.LoopState = State;

	if(ADSP_SetLoopState(State)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetLoopState(State)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
}

void GetLoopPlaySpeed(uint16_t *Speed)
{
	*Speed = HardwareParamter.GlobalPara.LoopSpeed;
}

void SetLoopPlaySpeed(uint16_t Speed)
{
#line 4676
	_assert_(Speed <= 1);
#line 2958

	if(ADSP_SetLoopPlaySpeed(Speed)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetLoopPlaySpeed(Speed)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	HardwareParamter.GlobalPara.LoopSpeed = Speed;

	GlobalSave();
}

void GetLoopPlayOrder(uint16_t *Order)
{
	*Order = HardwareParamter.GlobalPara.LoopRev;
}

void SetLoopPlayOrder(uint16_t Order)
{
#line 4741
	_assert_(Order <= 1);
#line 2987

	if(ADSP_SetLoopPlayOrder(Order)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetLoopPlayOrder(Order)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	HardwareParamter.GlobalPara.LoopRev = Order;

	GlobalSave();
}

void GetLoopRecTime(uint16_t *Time)
{
	if(ADSP_GetLoopRecTime(Time)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_GetLoopRecTime(Time)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
}

uint16_t Dsp_LoopPlayProgress;

void GetLoopPlayProgress(uint16_t *Progress, uint8_t is_from_dsp)
{
	if (is_from_dsp)
	{
		if (ADSP_GetLoopPlayProgress(Progress) == 0)
		{
			int i;
			for (i = 0; i < 5; i++)
			{
				H_Delay(5);
				if (ADSP_GetLoopPlayProgress(Progress) == 1)
					break;
			}
			if (i >= 5)
				Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
		}
		Dsp_LoopPlayProgress = *Progress;
	}
	else
	{
		*Progress = Dsp_LoopPlayProgress;
	}
}

void ClearLoopData(void)
{
	if(ADSP_SetLoopState(5)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetLoopState(5)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
}

void GetCTRL_TAP_Fun(uint16_t *CTRL_TAP_Fun)
{
	*CTRL_TAP_Fun = HardwareParamter.PresetPara.CTRL_TAP_Flag;
}

void SetCTRL_TAP_Fun(uint16_t CTRL_TAP_Fun)
{
#line 4886
	_assert_(CTRL_TAP_Fun <= 1);
#line 3074

	HardwareParamter.PresetPara.CTRL_TAP_Flag = CTRL_TAP_Fun;

	if(HardwareParamter.PresetPara.CTRL_TAP_Flag == 0)
	{
	}

	if(!GetSendToPC())
	{
		ReturnCTRL_TAP_Fun(CTRL_TAP_Fun);
	}
}

void GetEXPAlgorMode(uint16_t EXP_Num, uint16_t ModeNum, uint16_t *EXPTargetAlgorMode)
{
#line 4915
	_assert_(EXP_Num < EXP_NUM);
#line 3092
	*EXPTargetAlgorMode = HardwareParamter.PresetPara.EXPTargetAlgorMode[EXP_Num][ModeNum];
}

void GetEXPControlTarget(uint16_t EXP_Num, uint16_t *EXPTarget)
{
#line 4931
	_assert_(EXP_Num < EXP_NUM);
#line 3100
	*EXPTarget = HardwareParamter.PresetPara.EXPTarget[EXP_Num];
}

void SetEXPControlTarget(uint16_t EXP_Num, uint16_t EXPTarget)
{
#line 4946
	_assert_(EXP_Num < EXP_NUM);
	_assert_(EXPTarget<=1);
#line 3109

	HardwareParamter.PresetPara.EXPTarget[EXP_Num] = EXPTarget;
	ReturnEXPControlTarget(EXP_Num,EXPTarget);

	pedal_volume_init();
}

void GetEXPControlAlgorTarget(uint16_t EXP_Num, 
							uint16_t *Paratype, 
							uint16_t *Effect, 
							uint16_t *ParaNum)
{
#line 4974
	_assert_(EXP_Num < EXP_NUM);
#line 3124

	for(uint32_t i = 0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
	{
		Paratype[i] = HardwareParamter.PresetPara.EXPTargetAlgorMode[EXP_Num][i];
		Effect[i] = HardwareParamter.PresetPara.EXPTargetAlgorEffect[EXP_Num][i];
		ParaNum[i] = HardwareParamter.PresetPara.EXPTargetAlgorEffectParaNum[EXP_Num][i];
	}
}

void SetEXPControlAlgorTarget(uint16_t EXP_Num, 
							uint16_t *Paratype, 
							uint16_t *Effect, 
							uint16_t *ParaNum)
{
#line 5004
	_assert_(EXP_Num < EXP_NUM);
#line 3141

	for(int i=0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
	{
		if(Paratype[i] == 0xFF)
		{
			__NOP();
		}
		else
		{
			uint16_t cat = (Paratype[i] < EXT_SLOTS_COUNT) ? (uint16_t)GetSlotCategory((uint8_t)Paratype[i]) : Paratype[i];
#line 5014
			_assert_(Paratype[i] < MAX_ALGOR_NUM);
			_assert_(Effect[i] < AudioAlgorCun[cat]);
			_assert_(ParaNum[i] <= GetPareNum(cat, Effect[i]));
#line 3155
		}
	}

	for(uint32_t i = 0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
	{
		HardwareParamter.PresetPara.EXPTargetAlgorMode[EXP_Num][i] = Paratype[i];
		HardwareParamter.PresetPara.EXPTargetAlgorEffect[EXP_Num][i] = Effect[i];
		HardwareParamter.PresetPara.EXPTargetAlgorEffectParaNum[EXP_Num][i] = ParaNum[i];
	}

	if(!GetSendToPC())
	{
		ReturnEXPControlAlgorTarget(EXP_Num,Paratype,Effect,ParaNum);
	}
}

void set_pedal_algo_target(uint16_t which_pedal,
						   uint8_t target_index,
						   uint16_t algo_type_index,
						   uint16_t algo_index,
						   uint16_t para_index)
{
#line 5039
	_assert_(which_pedal < EXP_NUM);
#line 3180

	if(algo_type_index != 0xFF)
	{
		uint16_t cat = (algo_type_index < EXT_SLOTS_COUNT) ? (uint16_t)GetSlotCategory((uint8_t)algo_type_index) : algo_type_index;
#line 5043
		_assert_(algo_type_index < MAX_ALGOR_NUM);
		_assert_(algo_index < AudioAlgorCun[cat]);
		_assert_(para_index <= GetPareNum(cat, algo_index));
#line 3188
	}

	HardwareParamter.PresetPara.EXPTargetAlgorMode[which_pedal][target_index] = algo_type_index;
	HardwareParamter.PresetPara.EXPTargetAlgorEffect[which_pedal][target_index] = algo_index;
	HardwareParamter.PresetPara.EXPTargetAlgorEffectParaNum[which_pedal][target_index] = para_index;

	if(!GetSendToPC())
	{
		send_pedal_algo_target_to_pc(which_pedal, target_index, algo_type_index, algo_index, para_index);
	}
}

void GetEXPAlgorControlPara(uint16_t EXP_Num, 
							uint16_t EXPControlType,
							uint16_t *Min, 
							uint16_t *Max, 
							uint16_t *Curve)
{
#line 5076
	_assert_(EXP_Num < EXP_NUM);
	_assert_(EXPControlType <= EXP_CONTROL_TYPE_ALGOR_PARA);
#line 3210

	if(EXPControlType == EXP_CONTROL_TYPE_VOL)
	{
		Min[0] = HardwareParamter.PresetPara.EXPTargetVolMin[EXP_Num];
		Max[0] = HardwareParamter.PresetPara.EXPTargetVolMax[EXP_Num];
		Curve[0] = HardwareParamter.PresetPara.EXPTargetVolCurve[EXP_Num];
	}
	else if(EXPControlType == EXP_CONTROL_TYPE_ALGOR_PARA)
	{
		for(uint32_t i = 0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
		{
			Min[i] = HardwareParamter.PresetPara.EXPTargetAlgorMin[EXP_Num][i];
			Max[i] = HardwareParamter.PresetPara.EXPTargetAlgorMax[EXP_Num][i];
			Curve[i] = HardwareParamter.PresetPara.EXPTargetAlgorCurve[EXP_Num][i];
		}
	}
}

void SetEXPAlgorControlPara(uint16_t EXP_Num, 
							uint16_t EXPControlType, 
							uint16_t *Min, 
							uint16_t *Max, 
							uint16_t *Curve)
{
#line 5116
	_assert_(EXP_Num < EXP_NUM);
	_assert_(EXPControlType <= EXP_CONTROL_TYPE_ALGOR_PARA);
#line 3238

	for(int i=0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
	{
#line 5124
		_assert_(Min[i] <= 100);
		_assert_(Max[i] <= 100);
		_assert_(Curve[i] <= EXP_CURVE_LOG);
#line 3246
	}

	if(EXPControlType == EXP_CONTROL_TYPE_VOL)
	{
		HardwareParamter.PresetPara.EXPTargetVolMin[EXP_Num] = Min[0];
		HardwareParamter.PresetPara.EXPTargetVolMax[EXP_Num] = Max[0];
		HardwareParamter.PresetPara.EXPTargetVolCurve[EXP_Num] = Curve[0];
	}
	else if(EXPControlType == EXP_CONTROL_TYPE_ALGOR_PARA)
	{
		for(uint32_t i = 0;i<EXP_CONTROL_ALGOR_PARA_NUM;i++)
		{
			HardwareParamter.PresetPara.EXPTargetAlgorMin[EXP_Num][i] = Min[i];
			HardwareParamter.PresetPara.EXPTargetAlgorMax[EXP_Num][i] = Max[i];
			HardwareParamter.PresetPara.EXPTargetAlgorCurve[EXP_Num][i] = Curve[i];
		}
	}

	if(!GetSendToPC())
	{
		ReturnEXPAlgorControlPara(EXP_Num,EXPControlType,Min,Max,Curve);
	}
}

void GetEXPCalibrationMinMax(uint16_t EXP_Num, 
							uint16_t *Min, 
							uint16_t *Max, 
							uint16_t *Trigger)
{
#line 5168
	_assert_(EXP_Num < EXP_NUM);
#line 3278

	Min[0] = HardwareParamter.EXPCalibration.EXPCalibrationMin[EXP_Num];
	Max[0] = HardwareParamter.EXPCalibration.EXPCalibrationMax[EXP_Num];
	Trigger[0] = HardwareParamter.EXPCalibration.EXPTrigger[EXP_Num];
}

void SetEXPCalibrationMinMax(uint16_t EXP_Num, 
							uint16_t Min, 
							uint16_t Max, 
							uint16_t Trigger)
{
	HardwareParamter.EXPCalibration.EXPCalibrationMin[EXP_Num] = Min + 3;
	HardwareParamter.EXPCalibration.EXPCalibrationMax[EXP_Num] = Max;
	HardwareParamter.EXPCalibration.EXPTrigger[EXP_Num] = Trigger;
}

void SaveEXPCalibrationData(void)
{
	WriteEXPCalibrationData((EXPCalibration_t *)&HardwareParamter.EXPCalibration);
}

void GetInputGain(uint16_t *Gain)
{
	*Gain = HardwareParamter.GlobalPara.InputGain;
}

void SetInputGain(uint16_t Gain)
{
#line 5239
	_assert_(Gain <= 40);
#line 3309

	HardwareParamter.GlobalPara.InputGain = Gain;

	if(ADSP_SetInputGain(Gain)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetInputGain(Gain)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	if(!GetSendToPC())
	{
		ReturnInputGain(HardwareParamter.GlobalPara.InputGain);
	}

	GlobalSave();
}

void GetUnbalOutputGain(uint16_t *Gain)
{
	*Gain = HardwareParamter.GlobalPara.UnbalOutputGain;
}

void SetUnbalOutputGain(uint16_t Gain)
{
#line 5290
	_assert_(Gain <= 1);
#line 3343

	HardwareParamter.GlobalPara.UnbalOutputGain = Gain;

	GlobalSave();
}

void GetBalOutputGain(uint16_t *Gain)
{
	*Gain = HardwareParamter.GlobalPara.BalOutputGain;
}

void SetBalOutputGain(uint16_t Gain)
{
#line 5323
	_assert_(Gain <= 1);
#line 3359

	HardwareParamter.GlobalPara.BalOutputGain = Gain;

	GlobalSave();
}

void GetUnbalOutputCABState(uint16_t *CABState)
{
	*CABState = HardwareParamter.GlobalPara.UnbalOutputCABState;
}

void SetUnbalOutputCABState(uint16_t CABState)
{
#line 5359
	_assert_(CABState <= 1);
#line 3375

	HardwareParamter.GlobalPara.UnbalOutputCABState = CABState;

	GlobalSave();

	ADSP_SetUnbalOutputCABState(CABState);
}

void GetFS_Fun(uint16_t FS_Num, uint16_t *FS_Fun)
{
#line 5396
	_assert_(FS_Num <= 15);
#line 3388
	switch(FS_Num)
	{
		case 0:
			*FS_Fun = HardwareParamter.GlobalPara.FS_Click[0];break;
		case 1:
			*FS_Fun = HardwareParamter.GlobalPara.FS_Hold[0];break;
		case 2:
			*FS_Fun = HardwareParamter.GlobalPara.FS_Click[1];break;
		case 3:
			*FS_Fun = HardwareParamter.GlobalPara.FS_Hold[1];break;
		case 4:
			*FS_Fun = 0; break;
		case 5:
			*FS_Fun = 0; break;
		case 6:
			*FS_Fun = 0; break;
		case 7:
			*FS_Fun = 0; break;
		case 8:
			*FS_Fun = HardwareParamter.GlobalPara.FS1AndFS2_Click;break;
		case 9:
			*FS_Fun = 0; break;
		case 10:
			*FS_Fun = 0; break;
		case 11:
			*FS_Fun = HardwareParamter.GlobalPara.ExternalFS_L_Click;break;
		case 12:
			*FS_Fun = 0; break;
		case 13:
			*FS_Fun = HardwareParamter.GlobalPara.ExternalFS_R_Click;break;
		case 14:
			*FS_Fun = 0; break;
		case 15:
			*FS_Fun = 0; break;
		default:
			break;
	}
}

void SetFS_Fun(uint16_t FS_Num, uint16_t FS_Fun)
{
#line 5465
	_assert_(FS_Num <= 15);
	_assert_(FS_Fun < FS_MAX_FUN);
#line 3433

	switch(FS_Num)
	{
		case 0:
			HardwareParamter.GlobalPara.FS_Click[0] = FS_Fun;break;
		case 1:
			HardwareParamter.GlobalPara.FS_Hold[0] = FS_Fun;break;
		case 2:
			HardwareParamter.GlobalPara.FS_Click[1] = FS_Fun;break;
		case 3:
			HardwareParamter.GlobalPara.FS_Hold[1] = FS_Fun;break;
		case 4:
			break;
		case 5:
			break;
		case 6:
			break;
		case 7:
			break;
		case 8:
			HardwareParamter.GlobalPara.FS1AndFS2_Click = FS_Fun;break;
		case 9:
			break;
		case 10:
			break;
		case 11:
			HardwareParamter.GlobalPara.ExternalFS_L_Click = FS_Fun;break;
		case 12:
			break;
		case 13:
			HardwareParamter.GlobalPara.ExternalFS_R_Click = FS_Fun;break;
		case 14:
			break;
		case 15:
			break;
		default:
			break;
	}
	if(FS_Num>=0 && FS_Num<=15)
		GlobalSave();

	if(!GetSendToPC())
	{
		ReturnFS_Fun(FS_Num,FS_Fun);
	}
}

void GetLooperFS_Fun(uint16_t FS_Num, uint16_t *FS_Fun)
{
#line 5517
	_assert_(FS_Num < 4);	
#line 3485
	*FS_Fun = HardwareParamter.GlobalPara.Reserve[GLOBAL_LOOPERFS1_FUNC+FS_Num];
}

void SetLooperFS_Fun(uint16_t FS_Num, uint16_t FS_Fun)
{
#line 5523
	_assert_(FS_Num < 4);
#line 3493

	HardwareParamter.GlobalPara.Reserve[GLOBAL_LOOPERFS1_FUNC+FS_Num] = FS_Fun;
	if(FS_Num>=0 && FS_Num<=3)
		GlobalSave();
}

void GetLCDBacklight(uint16_t *Backlight)
{
#line 5544
	_assert_(Backlight);
#line 3504

	*Backlight = HardwareParamter.LCD_Backlight;
}

void SetLCDBacklight(uint16_t Backlight)
{
#line 5559
	_assert_(Backlight <= 1);
#line 3513

	HardwareParamter.LCD_Backlight = Backlight;

	if(Backlight == 0)
	{
		LCD_Backlight_OFF();
	}
	else
	{
		 LCD_Backlight_ON();
	}
}

void GetLCDContrast(uint16_t *Contrast)
{
	*Contrast = HardwareParamter.GlobalPara.LCDContrast;
}

void SetLCDContrast(uint16_t Contrast)
{
#line 5599
	_assert_(Contrast <= 100);
#line 3536

	HardwareParamter.GlobalPara.LCDContrast = Contrast;

	GlobalSave();
}

void SetTouchLock(void)
{
	HardwareParamter.TouchLock = 1;
}

void SetTouchUnLock(void)
{
	HardwareParamter.TouchLock = 0;
}

uint32_t GetTouchLockState(void)
{
	return HardwareParamter.TouchLock;
}

void GetUSBMIDI_CH(uint16_t *CH)
{
	*CH = HardwareParamter.GlobalPara.USBMIDI_CH;
}

void SetUSBMIDI_CH(uint16_t CH)
{
#line 5669
	_assert_(CH <= 16);
#line 3567

	HardwareParamter.GlobalPara.USBMIDI_CH = CH;

	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnUSBMIDI_CH(HardwareParamter.GlobalPara.USBMIDI_CH);
	}
}

void GetUSBAudioRecSelect(uint16_t USBAudioCh, uint16_t *RecSelect)
{
	if(USBAudioCh==0)
	{
		*RecSelect = (HardwareParamter.GlobalPara.USBAudioRec & 0x00ff);
	}
	else if(USBAudioCh==1)
	{
		*RecSelect = ((HardwareParamter.GlobalPara.USBAudioRec >> 8)&0x00ff);
	}
}

void SetUSBAudioRecSelect(uint16_t USBAudioCh, uint16_t RecSelect)
{
#line 5724
	_assert_(USBAudioCh <= 1);
	_assert_(RecSelect <= 1);
#line 3596

	uint16_t ADSP_RecSelect[2];

	if(USBAudioCh==0)
	{
		HardwareParamter.GlobalPara.USBAudioRec = ((HardwareParamter.GlobalPara.USBAudioRec & 0xff00) | RecSelect);
	}
	else if(USBAudioCh==1)
	{
		HardwareParamter.GlobalPara.USBAudioRec = (HardwareParamter.GlobalPara.USBAudioRec & 0x00ff) | (RecSelect<<8);
	}

	ADSP_RecSelect[1] = (HardwareParamter.GlobalPara.USBAudioRec>>0)&0x00ff;
	ADSP_RecSelect[0] = (HardwareParamter.GlobalPara.USBAudioRec>>8)&0x00ff;
	if(ADSP_SetUSBAudioRecSelect(ADSP_RecSelect)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetUSBAudioRecSelect(ADSP_RecSelect)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnUSBAudioRecSelect( USBAudioCh,  RecSelect);
	}
}

void GetCAB_OFF(uint16_t *CAB_OFF)
{
	*CAB_OFF = 0;
}

void SetCAB_OFF(uint16_t CAB_OFF)
{
}

void SetUSBOut_Gain(uint16_t USB_OutGain)
{
#line 5815
	_assert_(USB_OutGain <= 26);
#line 3645

	HardwareParamter.GlobalPara.USB_OUT_Gain = USB_OutGain;

	if(!GetSendToPC())
	{
		ReturnSetUSB_Gain( USB_OutGain);
	}
}

void GetUSBOut_Gain(uint16_t *USB_OutGain)
{
	*USB_OutGain = HardwareParamter.GlobalPara.USB_OUT_Gain;
}

void SetNameNumSel(uint16_t NameNumSel)
{
#line 5847
	_assert_(NameNumSel <= 1);
#line 3664

	HardwareParamter.GlobalPara.NameNumSel = NameNumSel;

	if(!GetSendToPC())
	{
		ReturnSetNameNumSel( NameNumSel);
	}
}

void GetNameNumSel(uint16_t *NameNumSel)
{
	*NameNumSel = HardwareParamter.GlobalPara.NameNumSel;
}

void SetDreamLoopSync(uint16_t DreamLoopSync)
{
#line 5880
	_assert_(DreamLoopSync <= 1);
#line 3683

	HardwareParamter.GlobalPara.DreamLoopSync = DreamLoopSync;

	if(!GetSendToPC())
	{
		ReturnSetDreamLoopSync( DreamLoopSync);
	}

	if(ADSP_SetDrumLoopSync(DreamLoopSync)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetDrumLoopSync(DreamLoopSync)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}
}

void GetDreamLoopSync(uint16_t *DreamLoopSync)
{
	*DreamLoopSync = HardwareParamter.GlobalPara.DreamLoopSync;
}

static dsp_monitor_t dsp_monitor;

void GetAudioProcessTime(uint32_t *ProcessTime)
{
	ADSP_GetAudioProcessTime(&dsp_monitor);
    *ProcessTime = dsp_monitor.process_time;
}

void GetGainDetector(uint8_t *gain)
{
    gain[0] = dsp_monitor.gain[0];
    gain[1] = dsp_monitor.gain[1];
    gain[2] = dsp_monitor.gain[2];
}

uint8_t * GetVersions(void)
{
	return (uint8_t *)VERSIONS;
}

uint8_t * GetVersions1(void)
{
	return (uint8_t *)DISPLAY_VERSIONS;
}

void SetSendToPC(void)
{
	StructAudio.SendToPC_Flag = 1;
}

void ClearSendToPC(void)
{
	StructAudio.SendToPC_Flag = 0;
}

uint32_t GetSendToPC(void)
{
	return StructAudio.SendToPC_Flag;
}

void  Setlanguagetype(uint16_t languagetype)
{
	HardwareParamter.GlobalPara.Reserve[GLOBAL_LANGUAGETYPE] = languagetype;
	GlobalSave();
}

void Getlanguagetype(uint16_t *languagetype)
{
	*languagetype = HardwareParamter.GlobalPara.Reserve[GLOBAL_LANGUAGETYPE];
}

void  SetSkin(uint16_t Skintype)
{
	if (Skintype >= SKINCOLOR_NUM)
	{
		Skintype = 0;
	}
	HardwareParamter.GlobalPara.Reserve[GLOBAL_SKINTYPE] = Skintype;
	GlobalSave();
}

void GetSkin(uint16_t *Skintype)
{
	*Skintype = HardwareParamter.GlobalPara.Reserve[GLOBAL_SKINTYPE];
}

void  SetSleepTime(uint16_t SleepTime)
{
	uint8_t time[9] = {0,1,5,10,20,30,40,50,60};
	HardwareParamter.GlobalPara.Reserve[DISPLAY_SLEEP_TIME] = SleepTime;
	HardwareParamter.SleepTime = time[SleepTime]*60*1000;
	GlobalSave();
}

uint16_t GetSleepTime(void)
{
	return HardwareParamter.GlobalPara.Reserve[DISPLAY_SLEEP_TIME];
}

void SetBpmSync(uint16_t BpmSync)
{
	uint16_t BpmVal;
	HardwareParamter.GlobalPara.Reserve[GLOBAL_BPM_SYNC] = BpmSync;
	if(HardwareParamter.GlobalPara.Reserve[GLOBAL_BPM_SYNC]== 1)
	{
		BpmVal = (uint16_t)((float)(60000.f/HardwareParamter.PresetPara.TepTempoTime)+0.5f);
		if(BpmVal>250)
		{
			BpmVal = 250;
		}
		else if(BpmVal<40)
		{
			BpmVal = 40;
		}
		SetDrumBpmVal(BpmVal);
	}
	GlobalSave();

	if(!GetSendToPC())
	{
		ReturnSetBpmSync( BpmSync);
	}
}

void GetBpmSync(uint16_t *BpmSync)
{
	*BpmSync = HardwareParamter.GlobalPara.Reserve[GLOBAL_BPM_SYNC];
}

void SetMidiClockSync(uint16_t onoff)
{
	HardwareParamter.GlobalPara.Reserve[GLOBAL_MIDI_CLOCK_SYNC_OFF] = (onoff != 0U) ? 0U : 1U;
	GlobalSave();
}

void GetMidiClockSync(uint16_t *onoff)
{
	*onoff = (HardwareParamter.GlobalPara.Reserve[GLOBAL_MIDI_CLOCK_SYNC_OFF] == 0U) ? 1U : 0U;
}

PresetPara_t PresetParaTemp_FSrestore;

uint8_t PresetParaBK(void)
{
	for(int i=0;i<(sizeof(PresetPara_t));i++)
			((uint8_t *)(&PresetParaTemp_FSrestore))[i] = ((uint8_t *)(&HardwareParamter.PresetPara))[i];
	return GetBankNum();
}

void PresetParaReStore(uint8_t PresetNum)
{
	for(int i=0;i<(sizeof(PresetPara_t));i++)
			((uint8_t *)(&HardwareParamter.PresetPara))[i] = ((uint8_t *)(&PresetParaTemp_FSrestore))[i];

			PresetParaChange((PresetPara_t *)&HardwareParamter.PresetPara);

			SetPatchVol(HardwareParamter.PresetPara.PatchVol);

			ApplyCurrentTapTempo();

			SetVolEXPPositon(HardwareParamter.PresetPara.volPosition);

			SetWarningFlag();

			SetBankNum(PresetNum);
			SetPreBankVal(PresetNum);
}

uint16_t EQ_Para_Cache[ALGOR_PARA_NUM];

static void GlobalEQ_MCU_DSP(uint16_t para,uint16_t *val)
{
  *val = *val - 100;
	uint16_t eq_val;
	switch(para)
	{
		case 0:
		case 2:
		case 5:
			eq_val = val[0];
			if(eq_val > 1000)
			{
				eq_val = 1000+(eq_val-1000)*100;
				val[0] = eq_val;
			}
			break;
		case 3:
			val[0] = val[0] + 1;
			break;
		default:;break;
	}
}

/* Champs Lab 007: replace any out-of-range Global EQ value with its default.
 * Must run before the EQ is enabled/sent to the DSP (invalid values can
 * underflow in the DSP EQ path and produce extreme/broken audio). */
static void GlobalEQClingToDefaults(void)
{
	uint8_t i;
	for (i = 0U; i < EQ_PARA_SIZE; i++)
	{
		uint16_t v = HardwareParamter.GlobalPara.Reserve[EQ_PARA + i];
		if ((v < GetParaMinValGlobalEQ(i)) || (v > GetParaMaxValGlobalEQ(i)))
		{
			HardwareParamter.GlobalPara.Reserve[EQ_PARA + i] = GetParaDefaultValGlobalEQ(i);
		}
	}
}

uint16_t GetGlobalEQPara(uint16_t ParaNum)
{
	if (ParaNum >= EQ_PARA_SIZE)
	{
		return 0U;
	}
	return HardwareParamter.GlobalPara.Reserve[EQ_PARA+ParaNum];
}

void SetGlobalEQPara(uint16_t ParaNum,uint16_t val)
{
	uint16_t min_val;
	uint16_t max_val;
	if (ParaNum >= EQ_PARA_SIZE)
	{
		return;
	}
	min_val = GetParaMinValGlobalEQ(ParaNum);
	max_val = GetParaMaxValGlobalEQ(ParaNum);
	if (val < min_val)
	{
		val = min_val;
	}
	else if (val > max_val)
	{
		val = max_val;
	}
	HardwareParamter.GlobalPara.Reserve[EQ_PARA+ParaNum] = val;
	GlobalSave();

	for(uint8_t i=0;i<EQ_PARA_SIZE;i++)
	{
		EQ_Para_Cache[i] = HardwareParamter.GlobalPara.Reserve[EQ_PARA+i];
		GlobalEQ_MCU_DSP(i,&EQ_Para_Cache[i]);
	}

	if(ADSP_SetGlobalEQ(HardwareParamter.GlobalPara.Reserve[EQ_ONOFF],EQ_Para_Cache)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetGlobalEQ(HardwareParamter.GlobalPara.Reserve[EQ_ONOFF],EQ_Para_Cache)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	if(!GetSendToPC())
	{
		ReturnSetGlobalEQPara( ParaNum,val);
	}
}

uint16_t GetEQOnOff(void)
{
	return HardwareParamter.GlobalPara.Reserve[EQ_ONOFF];
}

void SetEQOnOff(uint16_t EQOnOff)
{
#line 6218
	_assert_(EQOnOff<=1);
#line 3913
	HardwareParamter.GlobalPara.Reserve[EQ_ONOFF] = EQOnOff;	

	if (EQOnOff != 0U)
	{
		/* Never enable the Global EQ with invalid stored values. */
		GlobalEQClingToDefaults();
	}

	for(uint8_t i=0;i<EQ_PARA_SIZE;i++)
	{
		EQ_Para_Cache[i] = HardwareParamter.GlobalPara.Reserve[EQ_PARA+i];
		GlobalEQ_MCU_DSP(i,&EQ_Para_Cache[i]);
	}

	if(ADSP_SetGlobalEQ(HardwareParamter.GlobalPara.Reserve[EQ_ONOFF],EQ_Para_Cache)==0)
	{
		int i;
		for(i=0;i<5;i++)
		{
			H_Delay(5);
			if(ADSP_SetGlobalEQ(HardwareParamter.GlobalPara.Reserve[EQ_ONOFF],EQ_Para_Cache)==1)
				break;
		}
		if(i>=5)
			Reset_ADSP((HardwareParamter_t *)&HardwareParamter, NOP);
	}

	if(!GetSendToPC())
	{
		ReturnSetEQOnOff( EQOnOff);
	}

	GlobalSave();
}

uint16_t GetGlobalEQ(uint16_t *OFFON, uint16_t *Param)
{
	ADSP_GetGlobalEQ(OFFON, Param);

	*OFFON = GetEQOnOff();
	for(uint16_t i=0;i<EQ_PARA_SIZE;i++)
	{
		Param[i] = GetGlobalEQPara(i);
	}

	return 0;
}

uint16_t SetGlobalEQ(uint16_t OFFON, uint16_t *Param)
{
	SetEQOnOff(OFFON);
	for(uint16_t i=0;i<EQ_PARA_SIZE;i++)
	{
		SetGlobalEQPara(i,Param[i]);
	}

	GlobalSave();
	return 0;
}

uint16_t GetImportIR(uint16_t *flag)
{
	*flag = HardwareParamter.ImportIR;
	return 0;
}

uint16_t SetImportIR(uint16_t flag)
{
	HardwareParamter.ImportIR = flag;
	return 0;
}

uint16_t GetImportToneClone(uint16_t *flag)
{
	*flag = HardwareParamter.ImportToneClone;
	return 0;
}

uint16_t SetImportToneClone(uint16_t flag)
{
	HardwareParamter.ImportToneClone = flag;
	return 0;
}

void pedal_volume_init(void)
{
	uint16_t EXPTarget;

	GetEXPControlTarget(1, &EXPTarget);

	if (EXPTarget == EXP_CONTROL_TYPE_VOL)
		EXPProcess(GetADVal(EXPADC2), 1);
	else
		SetPalVol(0xff);
}
