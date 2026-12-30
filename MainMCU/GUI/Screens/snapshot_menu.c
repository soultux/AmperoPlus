/*
 * Snapshots 2.0 overlay menu (Build 013).
 * Long-press a snapshot pill on the Home screen to open this dialog:
 *   - Copy source snapshot into another snapshot S1..S4
 *   - Revert the ACTIVE snapshot to its last saved flash state
 *   - Toggle EDIT ALL: when ON, parameter/bypass/volume/tempo edits are applied
 *     to all four snapshots of the preset.
 */

#include "snapshot_menu.h"
#include "audio.h"
#include "ui_text_and_theme.h"
#include <string.h>

#define ID_WINDOW_0   (GUI_ID_USER + 0x00)
#define ID_TITLE      (GUI_ID_USER + 0x01)
#define ID_STATUS     (GUI_ID_USER + 0x02)
#define ID_COPY_BASE  (GUI_ID_USER + 0x10) /* +0..+3 */
#define ID_REVERT     (GUI_ID_USER + 0x20)
#define ID_EDITALL    (GUI_ID_USER + 0x21)
#define ID_CLOSE      (GUI_ID_USER + 0x22)

static WM_HWIN s_snap_menu_win = 0;
static uint8_t s_snap_src = 0U;

static const GUI_WIDGET_CREATE_INFO _aSnapDialog[] = {
	{ WINDOW_CreateIndirect, "SnapMenu", ID_WINDOW_0, 0, 0, 800, 480, 0, 0x0, 0 },
	{ TEXT_CreateIndirect, "", ID_TITLE, 40, 26, 720, 54, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "S1", ID_COPY_BASE + 0, 50, 170, 160, 76, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "S2", ID_COPY_BASE + 1, 230, 170, 160, 76, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "S3", ID_COPY_BASE + 2, 410, 170, 160, 76, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "S4", ID_COPY_BASE + 3, 590, 170, 160, 76, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "", ID_REVERT, 50, 276, 330, 72, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "", ID_EDITALL, 420, 276, 330, 72, 0, 0x0, 0 },
	{ TEXT_CreateIndirect, "", ID_STATUS, 50, 360, 700, 34, 0, 0x0, 0 },
	{ BUTTON_CreateIndirect, "CLOSE", ID_CLOSE, 250, 400, 300, 64, 0, 0x0, 0 },
};

static void SnapMenuRefresh(WM_HWIN hWin)
{
	WM_HWIN hItem;
	char buf[48];
	uint8_t i;
	static const uint8_t label_ch[4] = {'1', '2', '3', '4'};
	uint8_t active = GetActiveSnapshot();

	WM_GetDialogItem(hWin, ID_TITLE);
	(void)hItem;
	/* title */
	hItem = WM_GetDialogItem(hWin, ID_TITLE);
	buf[0] = 'S'; buf[1] = 'N'; buf[2] = 'A'; buf[3] = 'P'; buf[4] = 'S'; buf[5] = 'H'; buf[6] = 'O'; buf[7] = 'T';
	buf[8] = ' '; buf[9] = 'S'; buf[10] = (char)('1' + (s_snap_src & 3U)); buf[11] = '\0';
	TEXT_SetText(hItem, buf);

	for (i = 0U; i < 4U; i++)
	{
		hItem = WM_GetDialogItem(hWin, ID_COPY_BASE + i);
		if (i == (s_snap_src & 3U))
		{
			buf[0] = 'S'; buf[1] = (char)('1' + i); buf[2] = ' '; buf[3] = 'S'; buf[4] = 'R'; buf[5] = 'C'; buf[6] = '\0';
			BUTTON_SetText(hItem, buf);
			BUTTON_SetBkColor(hItem, BUTTON_CI_UNPRESSED, SetUserColor(COLOR_BTN2_PRESSED));
			BUTTON_SetBkColor(hItem, BUTTON_CI_PRESSED, SetUserColor(COLOR_BTN2_PRESSED));
		}
		else
		{
			buf[0] = 'S'; buf[1] = (char)('1' + i);
			if (i == active)
			{
				buf[2] = '*'; buf[3] = '\0';
			}
			else
			{
				buf[2] = '\0';
			}
			BUTTON_SetText(hItem, buf);
			BUTTON_SetBkColor(hItem, BUTTON_CI_UNPRESSED, SetUserColor(COLOR_PRSET_SLIDER_BKCOLOR));
			BUTTON_SetBkColor(hItem, BUTTON_CI_PRESSED, SetUserColor(COLOR_BTN2_PRESSED));
		}
		WM_InvalidateWindow(hItem);
	}

	hItem = WM_GetDialogItem(hWin, ID_REVERT);
	buf[0] = 'R'; buf[1] = 'E'; buf[2] = 'V'; buf[3] = 'E'; buf[4] = 'R'; buf[5] = 'T'; buf[6] = ' ';
	buf[7] = 'A'; buf[8] = 'C'; buf[9] = 'T'; buf[10] = 'I'; buf[11] = 'V'; buf[12] = 'E'; buf[13] = ' ';
	buf[14] = 'S'; buf[15] = (char)('1' + active); buf[16] = '\0';
	BUTTON_SetText(hItem, buf);

	hItem = WM_GetDialogItem(hWin, ID_EDITALL);
	if (SnapshotGetEditAll() != 0U)
	{
		strcpy(buf, "EDIT ALL: ON");
		BUTTON_SetBkColor(hItem, BUTTON_CI_UNPRESSED, SetUserColor(COLOR_BTN2_PRESSED));
	}
	else
	{
		strcpy(buf, "EDIT ALL: OFF");
		BUTTON_SetBkColor(hItem, BUTTON_CI_UNPRESSED, SetUserColor(COLOR_PRSET_SLIDER_BKCOLOR));
	}
	BUTTON_SetText(hItem, buf);
	(void)label_ch;
	WM_InvalidateWindow(hItem);
}

static void SnapMenuSetStatus(WM_HWIN hWin, const char *s)
{
	TEXT_SetText(WM_GetDialogItem(hWin, ID_STATUS), s);
}

static void _cbSnapMenu(WM_MESSAGE *pMsg)
{
	WM_HWIN hItem;
	int NCode;
	int Id;

	switch (pMsg->MsgId)
	{
	case WM_INIT_DIALOG:
	{
		uint8_t i;
		hItem = pMsg->hWin;
		WINDOW_SetBkColor(hItem, SetUserColor(COLOR_BK));

		hItem = WM_GetDialogItem(pMsg->hWin, ID_TITLE);
		TEXT_SetFont(hItem, &GUI_Fontmp100ENCNRegular34);
		TEXT_SetTextColor(hItem, SetUserColor(COLOR_TEXT_LIGHT));
		TEXT_SetTextAlign(hItem, GUI_TA_HCENTER | GUI_TA_VCENTER);

		hItem = WM_GetDialogItem(pMsg->hWin, ID_STATUS);
		TEXT_SetFont(hItem, &GUI_Fontmp100ENCNRegular30);
		TEXT_SetTextColor(hItem, SetUserColor(COLOR_TEXT_LIGHT));
		TEXT_SetTextAlign(hItem, GUI_TA_HCENTER | GUI_TA_VCENTER);
		TEXT_SetText(hItem, "Hold a snapshot pill to reopen this menu");

		for (i = 0U; i < 4U; i++)
		{
			hItem = WM_GetDialogItem(pMsg->hWin, ID_COPY_BASE + i);
			BUTTON_SetFont(hItem, &GUI_FontExo2Bold42);
			BUTTON_SetTextColor(hItem, BUTTON_CI_UNPRESSED, SetUserColor(COLOR_TEXT_LIGHT));
			BUTTON_SetTextColor(hItem, BUTTON_CI_PRESSED, GUI_WHITE);
		}
		hItem = WM_GetDialogItem(pMsg->hWin, ID_REVERT);
		BUTTON_SetFont(hItem, &GUI_Fontmp100ENCNRegular30);
		BUTTON_SetTextColor(hItem, BUTTON_CI_UNPRESSED, SetUserColor(COLOR_TEXT_LIGHT));
		BUTTON_SetTextColor(hItem, BUTTON_CI_PRESSED, GUI_WHITE);
		hItem = WM_GetDialogItem(pMsg->hWin, ID_EDITALL);
		BUTTON_SetFont(hItem, &GUI_Fontmp100ENCNRegular30);
		BUTTON_SetTextColor(hItem, BUTTON_CI_UNPRESSED, SetUserColor(COLOR_TEXT_LIGHT));
		BUTTON_SetTextColor(hItem, BUTTON_CI_PRESSED, GUI_WHITE);
		hItem = WM_GetDialogItem(pMsg->hWin, ID_CLOSE);
		BUTTON_SetFont(hItem, &GUI_Fontmp100ENCNRegular30);
		BUTTON_SetTextColor(hItem, BUTTON_CI_UNPRESSED, SetUserColor(COLOR_TEXT_LIGHT));
		BUTTON_SetTextColor(hItem, BUTTON_CI_PRESSED, GUI_WHITE);
		BUTTON_SetBkColor(hItem, BUTTON_CI_UNPRESSED, SetUserColor(COLOR_PRSET_SLIDER_BKCOLOR));
		BUTTON_SetBkColor(hItem, BUTTON_CI_PRESSED, SetUserColor(COLOR_BTN2_PRESSED));

		SnapMenuRefresh(pMsg->hWin);
		break;
	}
	case WM_PAINT:
	{
		GUI_SetPenSize(2);
		GUI_SetColor(SetUserColor(COLOR_MAIN_LINE));
		GUI_DrawRoundedRect(24, 16, 776, 474, 6);
		GUI_SetColor(SetUserColor(COLOR_SEL_LINE));
		GUI_DrawRoundedRect(40, 132, 760, 260, 5);
		break;
	}
	case WM_NOTIFY_PARENT:
		Id = WM_GetId(pMsg->hWinSrc);
		NCode = pMsg->Data.v;
		if (Id >= ID_COPY_BASE && Id <= (ID_COPY_BASE + 3))
		{
			if (NCode == WM_NOTIFICATION_RELEASED)
			{
				uint8_t dst = (uint8_t)(Id - ID_COPY_BASE);
				char msg[32];
				if (dst != (s_snap_src & 3U))
				{
					if (SnapshotCopy(s_snap_src & 3U, dst) != 0U)
					{
						msg[0] = 'S'; msg[1] = (char)('1' + (s_snap_src & 3U));
						msg[2] = ' '; msg[3] = '-'; msg[4] = '>'; msg[5] = ' ';
						msg[6] = 'S'; msg[7] = (char)('1' + dst); msg[8] = '\0';
						SnapMenuSetStatus(pMsg->hWin, msg);
					}
					else
					{
						SnapMenuSetStatus(pMsg->hWin, "COPY FAILED");
					}
					SnapMenuRefresh(pMsg->hWin);
				}
			}
		}
		else if (Id == ID_REVERT)
		{
			if (NCode == WM_NOTIFICATION_RELEASED)
			{
				char msg[32];
				uint8_t active = GetActiveSnapshot();
				if (SnapshotRevertActiveToSaved() != 0U)
				{
					msg[0] = 'R'; msg[1] = 'E'; msg[2] = 'V'; msg[3] = 'E'; msg[4] = 'R'; msg[5] = 'T';
					msg[6] = 'E'; msg[7] = 'D'; msg[8] = ' '; msg[9] = 'S'; msg[10] = (char)('1' + active);
					msg[11] = '\0';
					SnapMenuSetStatus(pMsg->hWin, msg);
				}
				else
				{
					SnapMenuSetStatus(pMsg->hWin, "NO SAVED SNAPSHOT");
				}
				SnapMenuRefresh(pMsg->hWin);
			}
		}
		else if (Id == ID_EDITALL)
		{
			if (NCode == WM_NOTIFICATION_RELEASED)
			{
				SnapshotSetEditAll((SnapshotGetEditAll() != 0U) ? 0U : 1U);
				SnapMenuSetStatus(pMsg->hWin,
					(SnapshotGetEditAll() != 0U) ? "Edits apply to ALL snapshots" : "Edits apply to active snapshot only");
				SnapMenuRefresh(pMsg->hWin);
			}
		}
		else if (Id == ID_CLOSE)
		{
			if (NCode == WM_NOTIFICATION_RELEASED)
			{
				WM_HWIN h = pMsg->hWin;
				s_snap_menu_win = 0;
				GUI_EndDialog(h, 0);
			}
		}
		break;
	default:
		WM_DefaultProc(pMsg);
		break;
	}
}

uint8_t SnapshotMenuOpen(uint8_t source_snap)
{
	if (s_snap_menu_win != 0)
	{
		return 0U;
	}
	s_snap_src = (uint8_t)(source_snap & 3U);
	s_snap_menu_win = GUI_CreateDialogBox(_aSnapDialog, GUI_COUNTOF(_aSnapDialog),
	                                      _cbSnapMenu, WM_HBKWIN, 0, 0);
	return (s_snap_menu_win != 0) ? 1U : 0U;
}

uint8_t SnapshotMenuIsOpen(void)
{
	return (s_snap_menu_win != 0) ? 1U : 0U;
}

void SnapshotMenuClose(void)
{
	if (s_snap_menu_win != 0)
	{
		WM_HWIN h = s_snap_menu_win;
		s_snap_menu_win = 0;
		GUI_EndDialog(h, 0);
	}
}
