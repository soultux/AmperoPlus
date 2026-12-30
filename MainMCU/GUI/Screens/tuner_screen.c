/*
 * 显示检测到的音名和音高偏差并处理调音设置。
 * Displays the detected note and tuning offset and handles tuner settings.
 */

#include "tuner_screen.h"
#include "key.h"
#include "tuner_dsp.h"

static uint8_t is_para_slide = 0;
static GUI_RECT para_rect;

#define ID_WINDOW_0 (GUI_ID_USER + 0x00)
#define ID_BUTTON_0 (GUI_ID_USER + 0x01)
#define ID_BUTTON_1 (GUI_ID_USER + 0x07)
#define ID_BUTTON_2 (GUI_ID_USER + 0x08)
#define ID_TEXT_0 (GUI_ID_USER + 0x02)
#define ID_TEXT_1 (GUI_ID_USER + 0x03)
#define ID_TEXT_2 (GUI_ID_USER + 0x04)
#define ID_TEXT_3 (GUI_ID_USER + 0x05)
#define ID_TEXT_4 (GUI_ID_USER + 0x06)
#define ID_TEXT_5 (GUI_ID_USER + 0x0A)
#define ID_TEXT_6 (GUI_ID_USER + 0x0B)
#define ID_PROGBAR_0 (GUI_ID_USER + 0x21)
#define ID_PROGBAR_1 (GUI_ID_USER + 0x22)

#define MY_MESSAGE_1 (WM_USER + 0)
#define MY_MESSAGE_2 (WM_USER + 1)
#define MY_MESSAGE_3 (WM_USER + 2)
#define MY_MESSAGE_4 (WM_USER + 3)
#define MY_MESSAGE_5 (WM_USER + 4)
#define MY_MESSAGE_6 (WM_USER + 5)
#define MY_MESSAGE_7 (WM_USER + 6)
#define MY_MESSAGE_8 (WM_USER + 7)

char *Hz[16] = { "432Hz","433Hz","434Hz","435Hz","436Hz","437Hz","438Hz","439Hz","440Hz","441Hz","442Hz","443Hz","444Hz","445Hz","446Hz","447Hz" };
char *note[] = { "A","B","C","D","E","F","G"};

extern GUI_CONST_STORAGE GUI_BITMAP bmTuner_bg;
extern GUI_CONST_STORAGE GUI_BITMAP bmTunerOK;

uint16_t y0 =105;
uint16_t y1 =155;
WM_HWIN hWin_Tuner;
uint8_t StateSave;
uint32_t TUNER_BackState = TUNER_WORK_STATE;

TouchClickMessage 	Tuner_touchClickMsg;
GUI_PID_STATE Tuner_State;

static int _DrawSkinFlex_BTNtuner(const WIDGET_ITEM_DRAW_INFO * pDrawItemInfo)
{
	switch (pDrawItemInfo->Cmd)
	{
	case WIDGET_ITEM_DRAW_BACKGROUND:

		GUI_SetColor(SetUserColor(COLOR_BK));
		GUI_FillRect(pDrawItemInfo->x0, pDrawItemInfo->y0, pDrawItemInfo->x1, pDrawItemInfo->y1);
		GUI_DrawBitmap(&bmTunerOK, pDrawItemInfo->x0, pDrawItemInfo->y0);

		break;
	default:
		return BUTTON_DrawSkinFlex(pDrawItemInfo);
	}
	return 0;
}
uint32_t Timetest = 0;
uint32_t usertime = 0;

float StepDataFunc(float newdata,float olddata)
{
	float step;
	if(abs(newdata-olddata)>50)
	{
		step=(abs(newdata-olddata)/5.0f)*1.5f;
	}
	else
	{
		step=(abs(newdata-olddata)/5.0f)*1.0f;
	}

	return step;
}
static const uint16_t TunerFocusRectXY[2][4] =
{
	{20,420-50,20+246,420+50},
	{532,420-50,532+246,420+50}
};
static const uint16_t TunerFocusRectXY_mappeed[2][4] =
{
	{66,420-50,20+246,420+50},
	{532,420-50,722,420+50}
};
static uint16_t x0_tuner[] =
{
	174,196,218,240,262,284,306,328,350,372
	,394,
	416,438,460,482,504,526,548,570,592,614,
};
static uint16_t y0_tuner[] =
{
	171,170,169,168,167,166,165,164,163,162
	,158,
	162,163,164,165,166,167,168,169,170,171,
};

static uint16_t x1_tuner[] =
{
	174,196,218,240,262,284,306,328,350,372
	,394,
	416,438,460,482,504,526,548,570,592,614,
};
static uint16_t y1_tuner[] =
{
	201,202,203,204,205,206,207,208,209,210,
	214,
	210,209,208,207,206,205,204,203,202,201,
};

void TunerDispalyFunc(float NoteOffset)
{
	WM_HWIN hItem;
	uint8_t i;

	uint32_t PINCOLOR[3][5] = {
		{0x3bc329, 0x329f23, 0x297b1e, 0x205618, 0x173213},
		{0x28d7e1, 0x23afb7, 0x1e878c, 0x185e62, 0x133637},
		{0x1c1cce, 0x1919a7, 0x161681, 0x14145a, 0x111134},
	};
	GUI_SetPenSize(12);
	uint8_t color_type;
	uint8_t color_index;
	uint8_t color_type2;
	uint8_t color_index2;
	float display_center = 25;
	float display_2 = 25;
	if (HardwareParamter.Tuner.Flag == 1)
	{
		if (((NoteOffset < -10) && (NoteOffset >= -100)) || ((NoteOffset > 10) && (NoteOffset <= 100)))
		{
			display_center = (int)(NoteOffset / 10) + 10;

			if (abs((display_center - 10) * 10 - NoteOffset) >= 4)
			{
				if ((display_center < 20) && display_center > 10)
				{
					display_2 = display_center + 1;
				}
				else if ((display_center < 10) && (display_center > 0))
				{
					display_2 = display_center - 1;
				}
				else if (display_center == 20)
				{
					display_2 = 0;
				}
				else if (display_center == 0)
				{
					display_2 = 20;
				}

				color_index = abs((int)((display_center - 10) * 10 - NoteOffset)) / 4;
				color_index2 = 4 - abs((int)((display_center - 10) * 10 - NoteOffset)) / 4;
				if (display_center <= 11 && display_center >= 9)
				{
					color_type = 0;
				}
				else if (display_center > 11 && display_center <= 16)
				{
					color_type = 1;
				}
				else if (display_center < 9 && display_center >= 4)
				{
					color_type = 1;
				}
				else
				{
					color_type = 2;
				}

				if (display_2 <= 11 && display_2 >= 9)
				{
					color_type2 = 0;
				}
				else if (display_2 > 11 && display_2 <= 16)
				{
					color_type2 = 1;
				}
				else if (display_2 < 9 && display_2 >= 4)
				{
					color_type2 = 1;
				}
				else
				{
					color_type2 = 2;
				}
				for (i = 0; i < 21; i++)
				{
					if (i == display_center)
					{
						GUI_SetColor(PINCOLOR[color_type][color_index]);
					}
					else if (i == display_2)
					{
						GUI_SetColor(PINCOLOR[color_type2][color_index2]);
					}
					else
					{
						GUI_SetColor(GUI_BLACK);
					}
					GUI_DrawLine(x0_tuner[i] + 6, y0_tuner[i], x1_tuner[i] + 6, y1_tuner[i]);
				}
			}
			else
			{
				if (display_center <= 11 && display_center >= 9)
				{
					color_type = 0;
				}
				else if (display_center > 11 && display_center <= 16)
				{
					color_type = 1;
				}
				else if (display_center < 9 && display_center >= 4)
				{
					color_type = 1;
				}
				else
				{
					color_type = 2;
				}
				for (i = 0; i < 21; i++)
				{
					if (i == display_center)
					{
						GUI_SetColor(PINCOLOR[color_type][0]);
					}
					else
					{
						GUI_SetColor(GUI_BLACK);
					}

					GUI_DrawLine(x0_tuner[i] + 6, y0_tuner[i], x1_tuner[i] + 6, y1_tuner[i]);
				}
			}
		}
		else if (NoteOffset >= -10 && NoteOffset <= 10)
		{
			for (i = 0; i < 21; i++)
			{
				if (i == 10)
				{
					GUI_SetColor(PINCOLOR[0][0]);
				}
				else
				{
					GUI_SetColor(GUI_BLACK);
				}
				GUI_DrawLine(x0_tuner[i] + 6, y0_tuner[i], x1_tuner[i] + 6, y1_tuner[i]);
			}
		}
		else
		{
			for (i = 0; i < 21; i++)
			{
				GUI_SetColor(GUI_BLACK);
				GUI_DrawLine(x0_tuner[i] + 6, y0_tuner[i], x1_tuner[i] + 6, y1_tuner[i]);
			}
		}

		if ((NoteOffset >= -10 && NoteOffset <= 10))
		{
			hItem = WM_GetDialogItem(hWin_Tuner, ID_BUTTON_2);
			WM_ShowWindow(hItem);
		}
		else
		{
			hItem = WM_GetDialogItem(hWin_Tuner, ID_BUTTON_2);
			WM_HideWindow(hItem);
		}
	}
	else
	{
		for (i = 0; i < 21; i++)
		{
			GUI_SetColor(GUI_BLACK);
			GUI_DrawLine(x0_tuner[i] + 6, y0_tuner[i], x1_tuner[i] + 6, y1_tuner[i]);
		}
		hItem = WM_GetDialogItem(hWin_Tuner, ID_BUTTON_2);
		WM_HideWindow(hItem);
	}
}
uint32_t Tunerfirst_pressed_time;
uint32_t Tunerfirst_unpressed_time;

uint8_t  TunerTouchUserFunc(const GUI_PID_STATE * pState)
{
	uint8_t i;
	uint32_t Time = GetSysTime();
	static WM_MESSAGE TouchUserMsg;
	static uint8_t konb_id = 0xff;
	static uint8_t konb_id_pre = 0xff;
	static uint8_t konb_state = 0; 
	static int x_temp;
	uint8_t send_msg = 0xff;

	if(konb_state != 4)
	{
		for(i = 0; i<2 ; i++)
		{
			if((pState->x>=TunerFocusRectXY[i][0])
				&&(pState->x<=TunerFocusRectXY[i][2])
				&&(pState->y>=TunerFocusRectXY[i][1])
				&&(pState->y<=TunerFocusRectXY[i][3]))
			{
				konb_id = i;
				break;
			}
			else
			{
				konb_id = 0xff;
			}
		}
	}
	if(konb_id!=0xff)
	{
		if(konb_id_pre == konb_id)
		{
			if(konb_state == 0)
			{
				if(pState->Pressed == 1)
				{
					konb_state = 1;
					x_temp = pState->x;
					Tunerfirst_pressed_time = GetSysTime();
				}
			}
			else if(konb_state == 1)
			{
				if(pState->Pressed == 1)
				{	
					#if(TOUCH_MOVE_FUNC == 1)					
					if((x_temp+Filter_data) < pState->x)
					{
						x_temp = pState->x;
						konb_state = 4;
						send_msg = MSG_ADD;
					}
					else if((x_temp-Filter_data) > (pState->x))
					{
						x_temp = pState->x;
						konb_state = 4;
						send_msg = MSG_SUB;
					}
					else
					#endif						
					if((Time - Tunerfirst_pressed_time) == LONGTAPTIME)
					{
						send_msg = MSG_LONGTAP;
						konb_state = 1;
					}
					else
					{
						konb_state = 1;
					}				
				}
				else if(pState->Pressed == 0)
				{
					if((Time - Tunerfirst_pressed_time)< SHORTTAPTIME)
					{
						Tunerfirst_unpressed_time = Time;
						konb_state = 0;
						send_msg = MSG_TAP;
					}
					else if((Time - Tunerfirst_pressed_time) > LONGTAPTIME)
					{
						konb_state = 0;
					}
				}
			}
			#if(TOUCH_MOVE_FUNC == 1)
			else if(konb_state == 4)
			{
				if(pState->Pressed == 1)
				{
					if(x_temp < ( pState->x))
					{
						x_temp = pState->x;
					    send_msg = MSG_ADD;
					}
					else if(x_temp > ( pState->x))
					{
						x_temp =  pState->x;
						send_msg = MSG_SUB;
					}
					is_para_slide = 1;
				}
				else if(pState->Pressed == 0)
				{
					konb_state = 0;
					is_para_slide = 0;
				}
			}
			#endif
		}
		else
		{
			if(pState->Pressed == 1)
			{
				konb_state = 1;
				x_temp = pState->x;
				Tunerfirst_pressed_time = GetSysTime();
			}
			else
			{
				konb_state = 0;
			}
		}
		if(send_msg!=0xff)
		{
			if((pState->x>=TunerFocusRectXY[konb_id][0])
				&&(pState->x<=TunerFocusRectXY[konb_id][2]))
			{
				TouchUserMsg.Data.v = (pState->x-TunerFocusRectXY_mappeed[konb_id][0])*100/(TunerFocusRectXY_mappeed[konb_id][2]-TunerFocusRectXY_mappeed[konb_id][0]);
				if((TouchUserMsg.Data.v) < 0)
				{
					TouchUserMsg.Data.v = 0;
				}
				else if((TouchUserMsg.Data.v) > 100)
				{
					TouchUserMsg.Data.v = 100;
				}
			}
			else if((pState->x < TunerFocusRectXY[konb_id][0]))
			{
				TouchUserMsg.Data.v = 0;
			}
			else if((pState->x > TunerFocusRectXY[konb_id][2]))
			{
				TouchUserMsg.Data.v = 100;
			}
			TouchUserMsg.MsgId = MY_MESSAGE_1+send_msg+konb_id*4;
			if(WM_GetActiveWindow()==hWin_Tuner)
			{
				WM_SendMessage(hWin_Tuner, &TouchUserMsg);
			}
		}
	}
	konb_id_pre = konb_id;

	return 0;
}

static const GUI_WIDGET_CREATE_INFO _aDialogCreate[] =
{
	{ WINDOW_CreateIndirect, "Window", ID_WINDOW_0, 0, 0, 800, 480, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "< BACK", ID_BUTTON_0,20, 0, 146,80, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "", ID_BUTTON_1, 213, 10, 180, 70, 0, 0x0, 0 },
	{ TEXT_CreateIndirect, "Text", ID_TEXT_0,300, 12,200,60, 0, 0x0, 0 },

	{ TEXT_CreateIndirect, "", ID_TEXT_3, 33, 368, 220, 44, 0, 0x0, 0  },
	{ TEXT_CreateIndirect, "", ID_TEXT_4, 545, 368, 220, 44, 0, 0x0, 0  },
	{ PROGBAR_CreateIndirect, "", ID_PROGBAR_0, 33, 415, 220, 50, 0, 0x0, 0 },
	{ PROGBAR_CreateIndirect, "", ID_PROGBAR_1, 545, 415, 220, 50, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "", ID_BUTTON_2, 373, 106, 54, 52, 0, 0x0, 0 },
	{ TEXT_CreateIndirect, "Text", ID_TEXT_1, 355, 260, 100,136, 0, 0x0, 0 },
	{ TEXT_CreateIndirect, "Text", ID_TEXT_2, 445, 265,50,50, 0, 0x0, 0 },
};

static uint8_t GetIdx(uint8_t ascii_val)
{
	uint8_t temp;
	switch(ascii_val)
	{
		case 'A':
			temp = 0;
			break;
		case 'B':
			temp = 1;
			break;
		case 'C':
			temp = 2;
			break;
		case 'D':
			temp = 3;
			break;
		case 'E':
			temp = 4;
			break;
		case 'F':
			temp = 5;
			break;
		case 'G':
			temp = 6;
			break;
		default:
			temp = 0;
			break;
	}
	return temp;
}

void TunerDataChangeFunc(uint8_t DataIndex, uint8_t Flag)
{
	uint16_t Freq = 440;
	uint16_t TunerMode;

	switch (DataIndex)
	{
	case 0:
		GetTunerRefFre(&Freq);
		if (Flag == 1)
		{
			if (Freq > 432)
			{
				Freq--;
			}
		}
		else if (Flag == 2)
		{
			if (Freq < 447)
			{
				Freq++;
			}
		}
		SetTunerRefFre(Freq);
		break;
	case 2:
		GetTunerMode(&TunerMode);
		if (Flag == 1)
		{
			if (TunerMode > 0)
			{
				TunerMode--;
			}
		}
		else if (Flag == 2)
		{
			if (TunerMode < 2)
			{
				TunerMode++;
			}
		}
		SetTunerMode(TunerMode);
		WorkState(TunerMode);
		break;
	default:
		break;
	}
}

/* ------------------------------------------------------------------------- */
/* Polytune six-string view (drawn over the tuner background panel).          */
/* ------------------------------------------------------------------------- */
#define STR_PANEL_LEFT    150
#define STR_PANEL_TOP     110
#define STR_PANEL_RIGHT   650
#define STR_PANEL_BOTTOM  292
#define STR_PANEL_BG      0x394D52U
#define STR_PANEL_LINE    0x2A3C42U
#define STR_PANEL_TICK    0x5A6E74U
#define STR_LABEL_X       164
#define STR_LINE_X0       242
#define STR_LINE_X1       590
#define STR_CENTER_X      419
#define STR_TEXT_X        598
#define STR_Y0            128
#define STR_Y_STEP        29
#define STR_IN_TUNE_CENTS 3
#define STR_OUT_TUNE_CENTS 6

static uint8_t s_strum_mode = 0U;
static uint8_t s_res_valid = 0U;
static TunerDspResult_t s_res_cache;
static uint8_t s_row_shown_valid[TUNER_DSP_STRINGS];
static int8_t s_row_shown_cents[TUNER_DSP_STRINGS];
static int16_t s_row_shown_x[TUNER_DSP_STRINGS];
static uint8_t s_row_tuned[TUNER_DSP_STRINGS];

static uint8_t TunerRowTuned(uint8_t prev, int cents)
{
	int a = (cents < 0) ? -cents : cents;
	if (a < STR_IN_TUNE_CENTS)
	{
		return 1U;
	}
	if (a >= STR_OUT_TUNE_CENTS)
	{
		return 0U;
	}
	return prev;
}

static void TunerStringRowDraw(uint8_t idx, int cents, uint8_t valid, uint8_t clear_prev)
{
	int y = STR_Y0 + (int)idx * STR_Y_STEP;
	char buf[8];
	int p = 0;
	int a;
	int x;
	uint8_t tuned;
	uint8_t color_type;

	if (clear_prev != 0U)
	{
		if (s_row_shown_valid[idx] != 0U)
		{
			GUI_SetColor(STR_PANEL_BG);
			GUI_FillRect((int)s_row_shown_x[idx] - 7, y - 11,
						 (int)s_row_shown_x[idx] + 7, y + 11);
			GUI_SetPenSize(2);
			GUI_SetColor(STR_PANEL_LINE);
			GUI_DrawLine((int)s_row_shown_x[idx] - 7, y,
						 (int)s_row_shown_x[idx] + 7, y);
			if (((int)s_row_shown_x[idx] >= (STR_CENTER_X - 8)) &&
				((int)s_row_shown_x[idx] <= (STR_CENTER_X + 8)))
			{
				GUI_SetColor(STR_PANEL_TICK);
				GUI_DrawLine(STR_CENTER_X, y - 7, STR_CENTER_X, y + 7);
			}
		}
		GUI_SetColor(STR_PANEL_BG);
		GUI_FillRect(594, y - 13, 648, y + 13);
	}

	GUI_SetFont(&GUI_Font24_ASCII);
	GUI_SetPenSize(1);
	s_row_shown_valid[idx] = valid;
	s_row_shown_cents[idx] = (int8_t)cents;

	if (valid != 0U)
	{
		if (cents < -65) cents = -65;
		if (cents > 65) cents = 65;
		tuned = TunerRowTuned(s_row_tuned[idx], cents);
		s_row_tuned[idx] = tuned;
		a = (cents < 0) ? -cents : cents;
		x = STR_CENTER_X + (cents * 169) / 65;
		s_row_shown_x[idx] = (int16_t)x;
		if (tuned != 0U)
		{
			color_type = 0U;
		}
		else if (a <= 20)
		{
			color_type = 1U;
		}
		else
		{
			color_type = 2U;
		}
		GUI_SetColor((color_type == 0U) ? 0x3bc329U :
					 ((color_type == 1U) ? 0x28d7e1U : 0x1c1cceU));
		GUI_SetPenSize(9);
		GUI_DrawLine(x, y - 10, x, y + 10);

		if (cents < 0)
		{
			buf[p++] = '-';
			cents = -cents;
		}
		else if (cents > 0)
		{
			buf[p++] = '+';
		}
		if (cents >= 10)
		{
			buf[p++] = (char)('0' + (cents / 10));
		}
		buf[p++] = (char)('0' + (cents % 10));
		buf[p] = '\0';
	}
	else
	{
		s_row_tuned[idx] = 0U;
		s_row_shown_x[idx] = STR_CENTER_X;
		buf[0] = '-';
		buf[1] = '-';
		buf[2] = '\0';
	}
	GUI_SetPenSize(1);
	GUI_SetColor(SetUserColor(COLOR_TEXT_LIGHT));
	GUI_DispStringAt(buf, STR_TEXT_X, y - 12);
}

static void TunerStringsFullDraw(const TunerDspResult_t *r)
{
	static const char *const names[TUNER_DSP_STRINGS] = { "E2", "A2", "D3", "G3", "B3", "E4" };
	uint8_t i;

	GUI_SetColor(STR_PANEL_BG);
	GUI_FillRect(STR_PANEL_LEFT, STR_PANEL_TOP, STR_PANEL_RIGHT, STR_PANEL_BOTTOM);
	GUI_SetFont(&GUI_Font24_ASCII);
	for (i = 0U; i < TUNER_DSP_STRINGS; i++)
	{
		int y = STR_Y0 + (int)i * STR_Y_STEP;
		s_row_shown_valid[i] = 0U;
		s_row_tuned[i] = 0U;
		s_row_shown_x[i] = STR_CENTER_X;

		GUI_SetPenSize(1);
		GUI_SetColor(SetUserColor(COLOR_TEXT_LIGHT));
		GUI_DispStringAt((char *)names[i], STR_LABEL_X, y - 12);

		GUI_SetPenSize(2);
		GUI_SetColor(STR_PANEL_LINE);
		GUI_DrawLine(STR_LINE_X0, y, STR_LINE_X1, y);
		GUI_SetColor(STR_PANEL_TICK);
		GUI_DrawLine(STR_CENTER_X, y - 7, STR_CENTER_X, y + 7);

		TunerStringRowDraw(i, (int)r->str_cents[i], r->str_valid[i], 0U);
	}
	GUI_SetPenSize(1);
}

static void TunerStringsUpdate(const TunerDspResult_t *r)
{
	uint8_t i;

	if (s_strum_mode == 0U)
	{
		return;
	}
	for (i = 0U; i < TUNER_DSP_STRINGS; i++)
	{
		if ((r->str_valid[i] != s_row_shown_valid[i]) ||
			(r->str_cents[i] != s_row_shown_cents[i]))
		{
			TunerStringRowDraw(i, (int)r->str_cents[i], r->str_valid[i], 1U);
		}
	}
}

static void TunerApplyResultToHardware(const TunerDspResult_t *r)
{
	static const uint8_t base_letter[12] = { 'C', 'C', 'D', 'D', 'E', 'F', 'F', 'G', 'G', 'A', 'A', 'B' };
	static const uint8_t is_sharp[12] = { 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0 };

	if ((r->valid != 0U) && (r->note < 12U))
	{
		HardwareParamter.Tuner.PitchName = (uint32_t)base_letter[r->note];
		HardwareParamter.Tuner.Sharp = (uint32_t)is_sharp[r->note];
		HardwareParamter.Tuner.OffsetTarget = (float)r->cents;
		HardwareParamter.Tuner.Flag = 1U;
	}
	else
	{
		HardwareParamter.Tuner.PitchName = 0xffU;
		HardwareParamter.Tuner.Sharp = 0U;
		HardwareParamter.Tuner.OffsetTarget = 0.0f;
		HardwareParamter.Tuner.Flag = 0U;
	}
}

static void _cbDialog(WM_MESSAGE * pMsg)
{
	WM_HWIN hItem;
	int NCode;
	int Id;
	uint16_t Freq = 440;
	char i = 0;
	uint16_t TunerMode;
	uint8_t FocusIndex;

	switch (pMsg->MsgId)
	{
	case WM_INIT_DIALOG:
		hItem = pMsg->hWin;
		WINDOW_SetBkColor(hItem, SetUserColor(COLOR_BK));

		hItem = WM_GetDialogItem(pMsg->hWin, ID_BUTTON_0);
		BUTTON_SetFont(hItem, &GUI_Fontmp100ENCNRegular34);
		BUTTON_SetTextColor(hItem, 0, SetUserColor(COLOR_TEXT_LIGHT));
		BUTTON_SetText(hItem, LoadString(STATIC_STR_BACK));
		BUTTON_SetSkin(hItem, _DrawSkinFlex_TitleBTN);
		hItem = WM_GetDialogItem(pMsg->hWin, ID_BUTTON_1);
		WM_HideWindow(hItem);

		hItem = WM_GetDialogItem(pMsg->hWin, ID_TEXT_0);
		TEXT_SetTextAlign(hItem, GUI_TA_HCENTER | GUI_TA_VCENTER);
		TEXT_SetTextColor(hItem, SetUserColor(COLOR_TEXT_LIGHT));
		TEXT_SetFont(hItem, &GUI_Fontmp100ENCNRegular34);
		TEXT_SetText(hItem, LoadString(STATIC_STR_TUNER));

		hItem = WM_GetDialogItem(pMsg->hWin, ID_TEXT_1);
		TEXT_SetTextAlign(hItem, GUI_TA_HCENTER | GUI_TA_VCENTER);
		TEXT_SetTextColor(hItem, SetUserColor(COLOR_TEXT_LIGHT));
		TEXT_SetFont(hItem, &GUI_FontExo_2_197);
		TEXT_SetText(hItem, "");

		hItem = WM_GetDialogItem(pMsg->hWin, ID_TEXT_2);
		TEXT_SetTextAlign(hItem, GUI_TA_HCENTER | GUI_TA_VCENTER);
		TEXT_SetTextColor(hItem, SetUserColor(COLOR_TEXT_LIGHT));
		TEXT_SetFont(hItem, &GUI_Fontmp100ENCNRegular60);
		TEXT_SetText(hItem, "");
		hItem = WM_GetDialogItem(pMsg->hWin, ID_TEXT_3);
		TEXT_SetTextAlign(hItem, GUI_TA_HCENTER | GUI_TA_VCENTER);
		TEXT_SetTextColor(hItem, SetUserColor(COLOR_TEXT_LIGHT));
		TEXT_SetFont(hItem, &GUI_Fontmp100ENCNRegular34);
		TEXT_SetText(hItem, LoadString(STATIC_STR_REFPITCH));

		hItem = WM_GetDialogItem(pMsg->hWin, ID_TEXT_4);
		TEXT_SetTextAlign(hItem, GUI_TA_HCENTER | GUI_TA_VCENTER);
		TEXT_SetTextColor(hItem, SetUserColor(COLOR_TEXT_LIGHT));
		TEXT_SetFont(hItem, &GUI_Fontmp100ENCNRegular34);
		TEXT_SetText(hItem, LoadString(STATIC_STR_TUNERMODE));

		hItem = WM_GetDialogItem(pMsg->hWin, ID_PROGBAR_0);
		PROGBAR_SetFont(hItem, &GUI_Fontmp100ENCNRegular34);
		PROGBAR_SetMinMax(hItem, 432, 447);
		GetTunerRefFre(&Freq);
		PROGBAR_SetValue(hItem, Freq);
		PROGBAR_SetText(hItem, Hz[Freq - 432]);

		hItem = WM_GetDialogItem(pMsg->hWin, ID_PROGBAR_1);
		PROGBAR_SetFont(hItem, &GUI_Fontmp100ENCNRegular34);
		PROGBAR_SetMinMax(hItem, 0, 2);
		GetTunerMode(&TunerMode);
		PROGBAR_SetValue(hItem, TunerMode);
		if (TunerMode == 0)
		{
			PROGBAR_SetText(hItem, LoadString(STATIC_STR_TUNERMODE_MUTE));
		}
		else if (TunerMode == 1)
		{
			PROGBAR_SetText(hItem, LoadString(STATIC_STR_TUNERMODE_THRU));
		}
		else if (TunerMode == 2)
		{
			PROGBAR_SetText(hItem, LoadString(STATIC_STR_TUNERMODE_BYPASS));
		}
		WorkState(TunerMode);

		hItem = WM_GetDialogItem(pMsg->hWin, ID_BUTTON_2);
		BUTTON_SetSkin(hItem, _DrawSkinFlex_BTNtuner);
		WM_HideWindow(hItem);

		break;
	case WM_PAINT:
		GUI_DrawBitmap(&bmTuner_bg, 136, 103);
		for (i = 0; i < 2; i++)
		{
			GUI_SetColor(SetUserColor(COLOR_MAIN_LINE));
			GUI_DrawRoundedRect(TunerFocusRectXY[i][0], TunerFocusRectXY[i][1], TunerFocusRectXY[i][2], TunerFocusRectXY[i][3], 3);
		}
		if ((s_strum_mode != 0U) && (s_res_valid != 0U))
		{
			TunerStringsFullDraw(&s_res_cache);
		}
		break;
	case WM_NOTIFY_PARENT:
		Id = WM_GetId(pMsg->hWinSrc);
		NCode = pMsg->Data.v;
		switch (Id)
		{
		case ID_BUTTON_0:
			switch (NCode)
			{
			case WM_NOTIFICATION_CLICKED:
				break;
			case WM_NOTIFICATION_RELEASED:
				StateSele(NORMAL_WORKING_STATE);
				break;
			}
			break;
		}
		break;

	case MY_MESSAGE_1:
	case MY_MESSAGE_5:
			if (pMsg->MsgId == MY_MESSAGE_1)
			{
				FocusIndex = 0;
				Tuner_touchClickMsg.leftPointX = 33;
			}
			if (pMsg->MsgId == MY_MESSAGE_5)
			{
				FocusIndex = 2;
				Tuner_touchClickMsg.leftPointX = 545;
			}

			Tuner_touchClickMsg.curPlaceX = Tuner_State.x;
			Tuner_touchClickMsg.touchLength = 220;
			uint8_t touchClickChangeSta;
			if ((Tuner_touchClickMsg.curPlaceX - Tuner_touchClickMsg.leftPointX) > (Tuner_touchClickMsg.touchLength / 2)){
				touchClickChangeSta = 2;
			} else {
				touchClickChangeSta = 1;
			}
			TunerDataChangeFunc(FocusIndex, touchClickChangeSta);
		break;
	case MY_MESSAGE_2:
	case MY_MESSAGE_6:
		break;
#if (TOUCH_MOVE_FUNC == 1)
	case MY_MESSAGE_3:
	case MY_MESSAGE_4:
	case MY_MESSAGE_7:
	case MY_MESSAGE_8:
		if ((pMsg->MsgId == MY_MESSAGE_3) || (pMsg->MsgId == MY_MESSAGE_4))
		{
			FocusIndex = 0;
		}
		if ((pMsg->MsgId == MY_MESSAGE_7) || (pMsg->MsgId == MY_MESSAGE_8))
		{
			FocusIndex = 1;
		}
		switch (FocusIndex)
		{
		case 0:
			Freq = (447 - 432) * pMsg->Data.v / 100 + 432;
			SetTunerRefFre(Freq);
			break;
		case 1:
			uint16_t TunerMode_pre;
			if (pMsg->Data.v < 25)
			{
				TunerMode = 0;
			}
			else if (pMsg->Data.v < 75)
			{
				TunerMode = 1;
			}
			else
			{
				TunerMode = 2;
			}

			GetTunerMode(&TunerMode_pre);
			if (TunerMode_pre != TunerMode)
			{
				SetTunerMode(TunerMode);
				WorkState(TunerMode);
			}
			break;
		}
		break;
#endif

	default:
		WM_DefaultProc(pMsg);
		break;
	}
}

uint16_t Sharp_pre = 0xff;
uint16_t Note_pre = 0xff;
float NoteOffset_pre = 0;
uint8_t tuner_flag_pre = 0xff;
uint8_t Display_cnt =0;
uint16_t Freq_pre = 0;
uint16_t TunerMode_pre = 0;

void TunerWork1ms(void)
{
	WM_HWIN hItem;
	uint16_t Note;
	uint16_t Sharp;
	float NoteOffset;
	uint16_t Freq;
	uint16_t TunerMode;
	uint32_t Previous_State;
	TunerDspResult_t res;

	Previous_State = GetPageUpState();
	if (Previous_State != TUNER_WORK_STATE)
	{
		Sharp_pre = 0xff;
		Note_pre = 0xff;
	}

	WM_SelectWindow(hWin_Tuner);
	TunerTouchUserFunc(&Tuner_State);

	/* Poll the MainDSP Polytune/YIN engine (every ~50 ms while this screen is open). */
	TunerClientTick();
	GetTunerRefFre(&Freq);
	if (TunerClientIsActive())
	{
		TunerClientSetA4(Freq);
	}
	if (TunerClientTakeResult(&res))
	{
		s_res_cache = res;
		s_res_valid = 1U;
		TunerApplyResultToHardware(&res);
		if (res.strummed != 0U)
		{
			if (s_strum_mode == 0U)
			{
				s_strum_mode = 1U;
				hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_1);
				WM_HideWindow(hItem);
				hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_2);
				WM_HideWindow(hItem);
				hItem = WM_GetDialogItem(hWin_Tuner, ID_BUTTON_2);
				WM_HideWindow(hItem);
				Sharp_pre = 0xff;
				Note_pre = 0xff;
				TunerStringsFullDraw(&res);
			}
			else
			{
				TunerStringsUpdate(&res);
			}
		}
		else if (s_strum_mode != 0U)
		{
			s_strum_mode = 0U;
			hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_1);
			WM_ShowWindow(hItem);
			hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_2);
			WM_ShowWindow(hItem);
			Sharp_pre = 0xff;
			Note_pre = 0xff;
			GUI_SetColor(STR_PANEL_BG);
			GUI_FillRect(STR_PANEL_LEFT, STR_PANEL_TOP, STR_PANEL_RIGHT, STR_PANEL_BOTTOM);
		}
	}

	if (s_strum_mode != 0U)
	{
		tuner_flag_pre = 2;
	}
	else if (HardwareParamter.Tuner.Flag == 1)
	{
		GetTunerNote(&Note);
		GetTunerSharp(&Sharp);
		if (Sharp_pre != Sharp || Note_pre != Note)
		{
			if (Note == 0xff)
			{
				hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_1);
				TEXT_SetText(hItem, "");

				hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_2);
				TEXT_SetText(hItem, "");
			}
			else
			{
				hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_1);
				TEXT_SetText(hItem, note[GetIdx(Note)]);
				hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_2);
				if (Sharp == 1)
				{
					TEXT_SetText(hItem, "#");
				}
				else
				{
					TEXT_SetText(hItem, "");
				}
			}

			Sharp_pre = Sharp;
			Note_pre = Note;
		}

		GetTunerNoteOffset(&NoteOffset);

		NoteOffset_pre = NoteOffset;
		TunerDispalyFunc(NoteOffset_pre);
		tuner_flag_pre = 1;
	}
	else
	{
		hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_1);
		TEXT_SetText(hItem, "");

		hItem = WM_GetDialogItem(hWin_Tuner, ID_TEXT_2);
		TEXT_SetText(hItem, "");

		TunerDispalyFunc(0xff);
		tuner_flag_pre = HardwareParamter.Tuner.Flag;
		GetTunerNoteOffset(&NoteOffset_pre);
		Sharp_pre = 0xff;
		Note_pre = 0xff;
	}
	GetTunerRefFre(&Freq);
	GetTunerMode(&TunerMode);
	if (Freq_pre != Freq)
	{
		hItem = WM_GetDialogItem(hWin_Tuner, ID_PROGBAR_0);
		PROGBAR_SetValue(hItem, Freq);
		PROGBAR_SetText(hItem, Hz[Freq - 432]);
		Freq_pre = Freq;
	}
	if (TunerMode_pre != TunerMode)
	{
		hItem = WM_GetDialogItem(hWin_Tuner, ID_PROGBAR_1);
		PROGBAR_SetValue(hItem, TunerMode);
		if (TunerMode == 0)
		{
			PROGBAR_SetText(hItem, LoadString(STATIC_STR_TUNERMODE_MUTE));
		}
		else if (TunerMode == 1)
		{
			PROGBAR_SetText(hItem, LoadString(STATIC_STR_TUNERMODE_THRU));
		}
		else if (TunerMode == 2)
		{
			PROGBAR_SetText(hItem, LoadString(STATIC_STR_TUNERMODE_BYPASS));
		}
		TunerMode_pre = TunerMode;
	}
	usertime = GetSysTime() - Timetest;
	Timetest = GetSysTime();
	GUI_Exec1();
}

void TunerWorkInit(void)
{
	uint16_t Freq = 440;

	para_rect.x0 = TunerFocusRectXY[0][0];
	para_rect.y0 = TunerFocusRectXY[0][1];
	para_rect.x1 = TunerFocusRectXY[1][2];
	para_rect.y1 = TunerFocusRectXY[1][3];

	s_strum_mode = 0U;
	s_res_valid = 0U;
	Sharp_pre = 0xff;
	Note_pre = 0xff;
	NoteOffset_pre = 0.0f;
	Freq_pre = 0;
	TunerMode_pre = 0;
	HardwareParamter.Tuner.Flag = 0U;
	HardwareParamter.Tuner.PitchName = 0xffU;
	HardwareParamter.Tuner.Sharp = 0U;
	HardwareParamter.Tuner.OffsetTarget = 0.0f;

	StateSave = GetWorkState();
	TunerONOFF(1);
	hWin_Tuner = GUI_CreateDialogBox(_aDialogCreate, GUI_COUNTOF(_aDialogCreate), _cbDialog, WM_HBKWIN, 0, 0);
	GUI_Exec();
	GetTunerRefFre(&Freq);
	TunerClientStart(Freq);
}

void TunerWorkDeInit(void)
{
	TunerClientStop();
	s_strum_mode = 0U;
	s_res_valid = 0U;
	HardwareParamter.Tuner.Flag = 0U;
	HardwareParamter.Tuner.PitchName = 0xffU;
	HardwareParamter.Tuner.Sharp = 0U;
	HardwareParamter.Tuner.OffsetTarget = 0.0f;
	WorkState(StateSave);
	GUI_EndDialog(hWin_Tuner, 0);
}

uint32_t TunerWorkProcess(void * Message, uint8_t flag)
{
	t_msg *msg = ((t_msg *)Message);
	if (msg->u64.type == TOUCH_TYPE)
	{
		Tuner_State.x = ((int)(msg->u64.time & 0x0000ffff));
		Tuner_State.y = 480 - (int)(msg->u64.time >> 16);
		Tuner_State.Pressed = msg->u64.val;
		Tuner_State.Layer = msg->u64.spec;

		if (is_para_slide)
		{
			force_point_locate_in_rect((uint32_t *)&(Tuner_State.x), (uint32_t *)&(Tuner_State.y), para_rect.x0, para_rect.y0, para_rect.x1, para_rect.y1);
		}

		GUI_TOUCH_StoreStateEx(&Tuner_State);
	}
	else if (msg->u64.type == ADC_TYPE && flag == 0)
	{
		if (msg->u64.id == EXPADC2_4)
		{
		}
		else if (msg->u64.id == VOL_ADC0_3)
		{
			SetGlobalVol(msg->u64.spec);
		}
		else
		{
			return 0;
		}
		return 1;
	}
	else if (msg->u64.type == KEY_TYPE)
	{
		if (msg->u64.id == KEY_EXP_ID_L || msg->u64.id == KEY_EXP_ID_R)
		{
			if (msg->u64.val == key_pressed)
			{
				StateSele(NORMAL_WORKING_STATE);
			}
		}
		else
		{
			if (msg->u64.val == key_pressed_released)
			{
				StateSele(NORMAL_WORKING_STATE);
			}
		}
	}
	else if (msg->u64.type == DOUBLE_KEY_TYPE)
	{
		FS_Process(Message);
	}

	EXP_Process(msg);
	return 0;
}
