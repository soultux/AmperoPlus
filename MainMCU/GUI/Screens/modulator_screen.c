/*
 * Champs Lab Build 013 - Modulators screen.
 * Custom-painted window (no emWin child widgets) to keep code/RAM small.
 * Tabs MOD 1..4, two-column parameter editor, 4 route rows per modulator.
 */

#include "modulator_screen.h"
#include "modulators_ctrl.h"
#include "audio.h"
#include "ui_text_and_theme.h"
#include "app_state_machine.h"
#include "app_message.h"
#include "key.h"
#include "exp_process.h"
#include <string.h>

extern const uint16_t AudioAlgorCun[MAX_ALGOR_NUM];

#define MOD_DLG_ID     (GUI_ID_USER + 0x01)

enum {
	F_TYPE = 0, F_SHAPE, F_RATE, F_SYNC, F_PHASE,
	F_SENS, F_ATK, F_REL, F_DEC, F_SUS, F_HOLD,
	F_STEPS, F_STEPSEL, F_STEPVAL, F_GLIDE, F_TRIG, F_THRESH, F_COUNT
};

#define MOD_TAB_X0    12
#define MOD_TAB_W     132
#define MOD_TAB_GAP   6
#define MOD_TAB_Y     8
#define MOD_TAB_H     48
#define MOD_TRIG_X    566
#define MOD_TRIG_W    108
#define MOD_EXIT_X    680
#define MOD_FIELD_Y0  64
#define MOD_ROW_H     60
#define MOD_COL0_X    8
#define MOD_COL1_X    402
#define MOD_BTN_W     46
#define MOD_ROUTE_Y0  312
#define MOD_ROUTE_H   39

static WM_HWIN s_mod_win = 0;
static uint8_t s_sel_mod = 0U;
static uint8_t s_step_sel = 1U;
static uint8_t s_prev_pressed = 0U;
static uint8_t s_dirty = 0U;

static const char *const s_slot_names[MOD_BLOCK_COUNT] = {
	"FX1", "FX2", "AMP", "NR", "CAB", "EQ", "FX3", "DLY", "RVB"
};

static uint8_t GetFields(uint8_t type, uint8_t *out)
{
	uint8_t n = 0U;
	out[n++] = F_TYPE;
	if (type == MOD_TYPE_LFO)
	{
		out[n++] = F_SHAPE;
		out[n++] = F_RATE;
		out[n++] = F_SYNC;
		out[n++] = F_PHASE;
	}
	else if (type == MOD_TYPE_ENV)
	{
		out[n++] = F_SENS;
		out[n++] = F_ATK;
		out[n++] = F_REL;
	}
	else if (type == MOD_TYPE_SEQ)
	{
		out[n++] = F_STEPS;
		out[n++] = F_STEPSEL;
		out[n++] = F_STEPVAL;
		out[n++] = F_RATE;
		out[n++] = F_SYNC;
		out[n++] = F_GLIDE;
	}
	else if (type == MOD_TYPE_ADSR)
	{
		out[n++] = F_TRIG;
		out[n++] = F_ATK;
		out[n++] = F_DEC;
		out[n++] = F_SUS;
		out[n++] = F_REL;
		out[n++] = F_HOLD;
		out[n++] = F_THRESH;
	}
	return n;
}

static void u16_to_str(uint16_t v, char *out)
{
	char tmp[6];
	uint8_t n = 0U, i;
	if (v == 0U)
	{
		out[0] = '0'; out[1] = '\0';
		return;
	}
	while ((v > 0U) && (n < 5U))
	{
		tmp[n++] = (char)('0' + (v % 10U));
		v = (uint16_t)(v / 10U);
	}
	for (i = 0U; i < n; i++) out[i] = tmp[n - 1U - i];
	out[n] = '\0';
}

static void copy_str(char *dst, const char *src, uint8_t max_len)
{
	uint8_t i = 0U;
	while ((src[i] != '\0') && (i + 1U < max_len))
	{
		dst[i] = src[i];
		i++;
	}
	dst[i] = '\0';
}

static void fmt_field(const PresetModulators_t *pm, uint8_t mod, uint8_t f, char *buf)
{
	const ModulatorCfg_t *m = &pm->mod[mod];
	char num[8];
	switch (f)
	{
	case F_TYPE: copy_str(buf, ModulatorsTypeName(m->type), 24U); break;
	case F_SHAPE: copy_str(buf, ModulatorsShapeName(m->shape), 24U); break;
	case F_SYNC: copy_str(buf, ModulatorsSyncName(m->sync), 24U); break;
	case F_RATE:
	{
		uint16_t r = m->rate;
		u16_to_str((uint16_t)(r / 100U), num);
		copy_str(buf, num, 12U);
		buf += strlen(buf);
		*buf++ = '.';
		*buf++ = (char)('0' + ((r / 10U) % 10U));
		*buf++ = (char)('0' + (r % 10U));
		*buf++ = 'H'; *buf++ = 'z'; *buf = '\0';
		break;
	}
	case F_PHASE:
		u16_to_str(m->phase, buf); strcat(buf, "%"); break;
	case F_SENS:
	{
		int db = (int)m->sens - 20;
		if (db >= 0) { buf[0] = '+'; strcpy(buf + 1, ""); } else { buf[0] = '-'; db = -db; }
		u16_to_str((uint16_t)db, num);
		strcat(buf, num); strcat(buf, "dB");
		break;
	}
	case F_THRESH:
	{
		int db = -(int)(60U - m->thresh);
		if (db < 0) { buf[0] = '-'; db = -db; } else { buf[0] = ' '; }
		u16_to_str((uint16_t)db, num);
		strcpy(buf + 1, num); strcat(buf, "dB");
		break;
	}
	case F_ATK: u16_to_str(m->attack, buf); strcat(buf, "ms"); break;
	case F_DEC: u16_to_str(m->decay, buf); strcat(buf, "ms"); break;
	case F_REL: u16_to_str(m->release, buf); strcat(buf, "ms"); break;
	case F_HOLD: u16_to_str(m->hold, buf); strcat(buf, "ms"); break;
	case F_SUS: u16_to_str(m->sustain, buf); strcat(buf, "%"); break;
	case F_STEPS: u16_to_str(m->steps, buf); break;
	case F_STEPSEL: u16_to_str(s_step_sel, buf); break;
	case F_STEPVAL:
	{
		uint8_t idx = (s_step_sel >= 1U && s_step_sel <= MOD_STEPS_MAX) ? (uint8_t)(s_step_sel - 1U) : 0U;
		u16_to_str(m->step[idx], buf); strcat(buf, "%");
		break;
	}
	case F_GLIDE: u16_to_str(m->glide, buf); strcat(buf, "%"); break;
	case F_TRIG: copy_str(buf, ModulatorsTrigName(m->trig), 24U); break;
	default: buf[0] = '\0'; break;
	}
}

static const char *field_label(uint8_t f)
{
	switch (f)
	{
	case F_TYPE: return "Type";
	case F_SHAPE: return "Shape";
	case F_RATE: return "Rate";
	case F_SYNC: return "Sync";
	case F_PHASE: return "Phase";
	case F_SENS: return "Sens";
	case F_ATK: return "Attack";
	case F_DEC: return "Decay";
	case F_REL: return "Release";
	case F_SUS: return "Sustain";
	case F_HOLD: return "Hold";
	case F_STEPS: return "Steps";
	case F_STEPSEL: return "Step #";
	case F_STEPVAL: return "Step Val";
	case F_GLIDE: return "Glide";
	case F_TRIG: return "Trigger";
	case F_THRESH: return "Pick Lvl";
	default: return "";
	}
}

static void route_target_label(const PresetModulators_t *pm, uint8_t mod, uint8_t r, char *buf)
{
	const ModRouteCfg_t *rt = &pm->route[(uint16_t)mod * MOD_ROUTES_PER_MOD + r];
	char *q = buf;
	uint8_t cat, p;
	uint16_t model, num;
	const uint8_t *pn;
	if (rt->enabled == 0U)
	{
		strcpy(buf, "OFF");
		return;
	}
	if (rt->slot >= MOD_BLOCK_COUNT)
	{
		strcpy(buf, "OFF");
		return;
	}
	cat = GetSlotCategory(rt->slot);
	model = HardwareParamter.PresetPara.LoadAlgorNum[rt->slot];
	if (cat >= EXT_CAT_COUNT)
	{
		strcpy(buf, "OFF");
		return;
	}
	num = (uint16_t)GetPareNum(cat, model);
	if ((rt->param >= num) || (rt->param >= MOD_PARAMS_PER_BLOCK))
	{
		strcpy(buf, "OFF");
		return;
	}
	copy_str(q, s_slot_names[rt->slot], 8U);
	q += strlen(q);
	*q++ = '.';
	pn = GetParaName(cat, model, rt->param);
	if (pn != NULL)
	{
		while ((*pn != 0U) && (q < (buf + 27)))
		{
			*q++ = (char)(*pn++);
		}
	}
	*q = '\0';
}

static void adjust_ms(uint16_t *v, int8_t dir, uint16_t maxv, uint16_t minv)
{
	uint16_t cur = *v;
	uint16_t step;
	if (cur < 20U) step = 1U;
	else if (cur < 100U) step = 5U;
	else if (cur < 500U) step = 20U;
	else if (cur < 2000U) step = 100U;
	else step = 500U;
	if (dir > 0)
	{
		if ((uint32_t)cur + step > maxv) cur = maxv;
		else cur = (uint16_t)(cur + step);
	}
	else
	{
		if (cur <= (uint16_t)(minv + step)) cur = minv;
		else cur = (uint16_t)(cur - step);
	}
	*v = cur;
}

static void cycle_u8(uint8_t *v, int8_t dir, uint8_t count)
{
	if (dir > 0) *v = (uint8_t)((*v + 1U) % count);
	else *v = (uint8_t)((*v == 0U) ? (count - 1U) : (*v - 1U));
}

static void adjust_field(PresetModulators_t *pm, uint8_t mod, uint8_t f, int8_t dir)
{
	ModulatorCfg_t *m = &pm->mod[mod];
	uint8_t restart = 0U;
	switch (f)
	{
	case F_TYPE:
		cycle_u8(&m->type, dir, MOD_TYPE_COUNT);
		ModulatorsSetType(mod, m->type);
		return;
	case F_SHAPE: cycle_u8(&m->shape, dir, MOD_SHAPE_COUNT); break;
	case F_SYNC: cycle_u8(&m->sync, dir, (uint8_t)(MOD_SYNC_MAX + 1U)); break;
	case F_TRIG: cycle_u8(&m->trig, dir, MOD_TRIG_COUNT); break;
	case F_RATE:
		if (dir > 0) { m->rate = (uint16_t)((m->rate + 10U > 2000U) ? 2000U : (m->rate + 10U)); }
		else { m->rate = (uint16_t)((m->rate <= 15U) ? 5U : (m->rate - 10U)); }
		break;
	case F_PHASE:
		if (dir > 0) m->phase = (uint8_t)((m->phase + 5U > 99U) ? 0U : (m->phase + 5U));
		else m->phase = (uint8_t)((m->phase < 5U) ? 95U : (m->phase - 5U));
		restart = 1U;
		break;
	case F_SENS:
		if (dir > 0) m->sens = (uint8_t)((m->sens + 5U > 60U) ? 60U : (m->sens + 5U));
		else m->sens = (uint8_t)((m->sens < 5U) ? 0U : (m->sens - 5U));
		break;
	case F_ATK: adjust_ms(&m->attack, dir, 2000U, 1U); break;
	case F_DEC: adjust_ms(&m->decay, dir, 2000U, 1U); break;
	case F_REL: adjust_ms(&m->release, dir, 4000U, 1U); break;
	case F_HOLD: adjust_ms(&m->hold, dir, MOD_ADSR_MS, 0U); break;
	case F_SUS:
		if (dir > 0) m->sustain = (uint8_t)((m->sustain + 5U > 100U) ? 100U : (m->sustain + 5U));
		else m->sustain = (uint8_t)((m->sustain < 5U) ? 0U : (m->sustain - 5U));
		break;
	case F_THRESH:
		if (dir > 0) m->thresh = (uint8_t)((m->thresh + 3U > 60U) ? 60U : (m->thresh + 3U));
		else m->thresh = (uint8_t)((m->thresh < 3U) ? 0U : (m->thresh - 3U));
		break;
	case F_STEPS:
		if (dir > 0) m->steps = (uint8_t)((m->steps < MOD_STEPS_MAX) ? (m->steps + 1U) : MOD_STEPS_MAX);
		else m->steps = (uint8_t)((m->steps > 1U) ? (m->steps - 1U) : 1U);
		if (s_step_sel > m->steps) s_step_sel = m->steps;
		break;
	case F_STEPSEL:
		if (dir > 0) s_step_sel = (uint8_t)((s_step_sel >= m->steps) ? 1U : (s_step_sel + 1U));
		else s_step_sel = (uint8_t)((s_step_sel <= 1U) ? m->steps : (s_step_sel - 1U));
		return;
	case F_STEPVAL:
	{
		uint8_t idx = (uint8_t)(s_step_sel - 1U);
		if (idx < MOD_STEPS_MAX)
		{
			if (dir > 0) m->step[idx] = (uint8_t)((m->step[idx] + 5U > 100U) ? 100U : (m->step[idx] + 5U));
			else m->step[idx] = (uint8_t)((m->step[idx] < 5U) ? 0U : (m->step[idx] - 5U));
		}
		break;
	}
	case F_GLIDE:
		if (dir > 0) m->glide = (uint8_t)((m->glide + 5U > 100U) ? 100U : (m->glide + 5U));
		else m->glide = (uint8_t)((m->glide < 5U) ? 0U : (m->glide - 5U));
		break;
	default: break;
	}
	ModulatorsRefreshCrc(pm);
	ModulatorsSyncToDsp(restart);
}

static uint8_t build_target_at(uint8_t index, uint8_t *slot, uint8_t *param)
{
	uint8_t s, p, idx = 0U;
	for (s = 0U; s < MOD_BLOCK_COUNT; s++)
	{
		uint8_t cat = GetSlotCategory(s);
		uint16_t model, num;
		if (cat >= EXT_CAT_COUNT) continue;
		model = HardwareParamter.PresetPara.LoadAlgorNum[s];
		if (model >= AudioAlgorCun[cat]) continue;
		num = (uint16_t)GetPareNum(cat, model);
		if (num > MOD_PARAMS_PER_BLOCK) num = MOD_PARAMS_PER_BLOCK;
		for (p = 0U; p < num; p++)
		{
			if ((cat == EXT_CAT_CAB) && (p == 0U)) continue;
			if (idx == index)
			{
				*slot = s; *param = p;
				return 1U;
			}
			idx++;
		}
	}
	return 0U;
}

static void adjust_route_target(PresetModulators_t *pm, uint8_t mod, uint8_t r, int8_t dir)
{
	ModRouteCfg_t *rt = &pm->route[(uint16_t)mod * MOD_ROUTES_PER_MOD + r];
	int cur = -1;
	int next;
	uint8_t s = 0U, p = 0U, slot = 0U, param = 0U;
	for (uint8_t i = 0U; build_target_at(i, &s, &p); i++)
	{
		if ((rt->enabled != 0U) && (rt->slot == s) && (rt->param == p))
		{
			cur = (int)i;
			break;
		}
	}
	next = cur + ((dir > 0) ? 1 : -1);
	if (next < -1) next = -1;
	if (next >= 0)
	{
		if (!build_target_at((uint8_t)next, &slot, &param))
		{
			next = -1;
		}
	}
	if (next < 0)
	{
		/* count targets for wrap around */
		uint8_t count = 0U;
		while (build_target_at(count, &s, &p)) count++;
		if (count == 0U)
		{
			rt->enabled = 0U;
		}
		else if (dir > 0 && cur >= 0)
		{
			rt->enabled = 0U;
		}
		else
		{
			if (build_target_at((dir > 0) ? 0U : (uint8_t)(count - 1U), &slot, &param))
			{
				rt->enabled = 1U;
				rt->slot = slot;
				rt->param = param;
				if (rt->depth == 0U) rt->depth = 50U;
			}
		}
	}
	else
	{
		rt->enabled = 1U;
		rt->slot = slot;
		rt->param = param;
		if (rt->depth == 0U) rt->depth = 50U;
	}
	ModulatorsRefreshCrc(pm);
	ModulatorsSyncToDsp(0U);
}

static void adjust_route_depth(PresetModulators_t *pm, uint8_t mod, uint8_t r, int8_t dir)
{
	ModRouteCfg_t *rt = &pm->route[(uint16_t)mod * MOD_ROUTES_PER_MOD + r];
	if (dir > 0) rt->depth = (uint8_t)((rt->depth + 5U > 100U) ? 100U : (rt->depth + 5U));
	else rt->depth = (uint8_t)((rt->depth < 5U) ? 0U : (rt->depth - 5U));
	ModulatorsRefreshCrc(pm);
	ModulatorsSyncToDsp(0U);
}

static void field_cell_rect(uint8_t col, uint8_t row, int *x, int *y)
{
	*x = (col == 0U) ? MOD_COL0_X : MOD_COL1_X;
	*y = MOD_FIELD_Y0 + (int)row * MOD_ROW_H;
}

static void route_row_rect(uint8_t r, int *y)
{
	*y = MOD_ROUTE_Y0 + (int)r * MOD_ROUTE_H;
}

static void handle_press(int px, int py)
{
	PresetModulators_t *pm = ModulatorsGetCurrent();
	int i;
	for (i = 0; i < 4; i++)
	{
		int x = MOD_TAB_X0 + i * (MOD_TAB_W + MOD_TAB_GAP);
		if ((px >= x) && (px < x + MOD_TAB_W) && (py >= MOD_TAB_Y) && (py < MOD_TAB_Y + MOD_TAB_H))
		{
			s_sel_mod = (uint8_t)i;
			s_step_sel = 1U;
			s_dirty = 1U;
			return;
		}
	}
	if ((px >= MOD_TRIG_X) && (px < MOD_TRIG_X + MOD_TRIG_W) && (py >= MOD_TAB_Y) && (py < MOD_TAB_Y + MOD_TAB_H))
	{
		ModulatorsTrigger(s_sel_mod, MOD_ACTION_TAP);
		return;
	}
	if ((px >= MOD_EXIT_X) && (px < MOD_EXIT_X + 108) && (py >= MOD_TAB_Y) && (py < MOD_TAB_Y + MOD_TAB_H))
	{
		StateSele(NORMAL_WORKING_STATE);
		return;
	}
	{
		uint8_t fields[10];
		uint8_t n = GetFields(pm->mod[s_sel_mod].type, fields);
		uint8_t idx;
		for (idx = 0U; idx < n; idx++)
		{
			int x, y;
			uint8_t col = (uint8_t)(idx & 1U);
			uint8_t row = (uint8_t)(idx >> 1);
			if (row >= 4U) break;
			field_cell_rect(col, row, &x, &y);
			if ((py >= y + 6) && (py < y + 50))
			{
				if ((px >= x + 142) && (px < x + 142 + MOD_BTN_W))
				{
					adjust_field(pm, s_sel_mod, fields[idx], -1);
					s_dirty = 1U;
					return;
				}
				if ((px >= x + 328) && (px < x + 328 + MOD_BTN_W))
				{
					adjust_field(pm, s_sel_mod, fields[idx], +1);
					s_dirty = 1U;
					return;
				}
			}
		}
	}
	for (i = 0; i < (int)MOD_ROUTES_PER_MOD; i++)
	{
		int y;
		route_row_rect((uint8_t)i, &y);
		if ((py >= y) && (py < y + MOD_ROUTE_H))
		{
			if ((px >= 50) && (px < 88)) { adjust_route_target(pm, s_sel_mod, (uint8_t)i, -1); s_dirty = 1U; return; }
			if ((px >= 332) && (px < 370)) { adjust_route_target(pm, s_sel_mod, (uint8_t)i, +1); s_dirty = 1U; return; }
			if ((px >= 378) && (px < 416)) { adjust_route_depth(pm, s_sel_mod, (uint8_t)i, -1); s_dirty = 1U; return; }
			if ((px >= 542) && (px < 580)) { adjust_route_depth(pm, s_sel_mod, (uint8_t)i, +1); s_dirty = 1U; return; }
		}
	}
}

static void draw_box(int x0, int y0, int x1, int y1, uint16_t fill, uint16_t line)
{
	GUI_SetColor(SetUserColor(fill));
	GUI_FillRoundedRect(x0, y0, x1, y1, 4);
	GUI_SetPenSize(2);
	GUI_SetColor(SetUserColor(line));
	GUI_DrawRoundedRect(x0, y0, x1, y1, 4);
}

static void draw_text(const char *s, int x0, int y0, int x1, int y1, uint16_t color)
{
	GUI_RECT r;
	r.x0 = x0; r.y0 = y0; r.x1 = x1; r.y1 = y1;
	GUI_SetColor(SetUserColor(color));
	GUI_DispStringInRect(s, &r, GUI_TA_HCENTER | GUI_TA_VCENTER);
}

static void draw_mod_screen(WM_HWIN hWin)
{
	PresetModulators_t *pm = ModulatorsGetCurrent();
	const ModulatorCfg_t *m = &pm->mod[s_sel_mod];
	char buf[32];
	uint8_t fields[10];
	uint8_t n, i, col, row;
	int x, y;
	(void)hWin;

	GUI_SetBkColor(SetUserColor(COLOR_BK));
	GUI_Clear();
	GUI_SetFont(&GUI_Fontmp100ENCNRegular30);

	for (i = 0U; i < MOD_COUNT; i++)
	{
		int tx = MOD_TAB_X0 + (int)i * (MOD_TAB_W + MOD_TAB_GAP);
		uint8_t active = (i == s_sel_mod) ? 1U : 0U;
		draw_box(tx, MOD_TAB_Y, tx + MOD_TAB_W, MOD_TAB_Y + MOD_TAB_H,
		         active ? COLOR_BTN2_PRESSED : COLOR_PRSET_SLIDER_BKCOLOR,
		         active ? COLOR_SEL_LINE : COLOR_MAIN_LINE);
		buf[0] = 'M'; buf[1] = 'O'; buf[2] = 'D'; buf[3] = ' ';
		buf[4] = (char)('1' + i); buf[5] = '\0';
		draw_text(buf, tx, MOD_TAB_Y, tx + MOD_TAB_W, MOD_TAB_Y + MOD_TAB_H,
		          active ? COLOR_TEXT_LIGHT : COLOR_TEXT_LIGHT);
	}
	draw_box(MOD_TRIG_X, MOD_TAB_Y, MOD_TRIG_X + MOD_TRIG_W, MOD_TAB_Y + MOD_TAB_H,
	         COLOR_PRSET_SLIDER_BKCOLOR, COLOR_MAIN_LINE);
	draw_text("TRIG", MOD_TRIG_X, MOD_TAB_Y, MOD_TRIG_X + MOD_TRIG_W, MOD_TAB_Y + MOD_TAB_H, COLOR_TEXT_LIGHT);
	draw_box(MOD_EXIT_X, MOD_TAB_Y, MOD_EXIT_X + 108, MOD_TAB_Y + MOD_TAB_H,
	         COLOR_PRSET_SLIDER_BKCOLOR, COLOR_MAIN_LINE);
	draw_text("EXIT", MOD_EXIT_X, MOD_TAB_Y, MOD_EXIT_X + 108, MOD_TAB_Y + MOD_TAB_H, COLOR_TEXT_LIGHT);

	n = GetFields(m->type, fields);
	for (i = 0U; i < n; i++)
	{
		uint8_t f = fields[i];
		col = (uint8_t)(i & 1U);
		row = (uint8_t)(i >> 1);
		if (row >= 4U) break;
		field_cell_rect(col, row, &x, &y);
		draw_text(field_label(f), x, y + 6, x + 140, y + 50, COLOR_TEXT_LIGHT);
		draw_box(x + 142, y + 8, x + 142 + MOD_BTN_W, y + 48, COLOR_PRSET_SLIDER_BKCOLOR, COLOR_MAIN_LINE);
		draw_text("-", x + 142, y + 8, x + 142 + MOD_BTN_W, y + 48, COLOR_TEXT_LIGHT);
		fmt_field(pm, s_sel_mod, f, buf);
		draw_text(buf, x + 190, y + 6, x + 326, y + 50, COLOR_TEXT_LIGHT);
		draw_box(x + 328, y + 8, x + 328 + MOD_BTN_W, y + 48, COLOR_PRSET_SLIDER_BKCOLOR, COLOR_MAIN_LINE);
		draw_text("+", x + 328, y + 8, x + 328 + MOD_BTN_W, y + 48, COLOR_TEXT_LIGHT);
	}

	for (i = 0U; i < MOD_ROUTES_PER_MOD; i++)
	{
		const ModRouteCfg_t *rt = &pm->route[(uint16_t)s_sel_mod * MOD_ROUTES_PER_MOD + i];
		route_row_rect(i, &y);
		draw_box(6, y, 794, y + MOD_ROUTE_H - 2, COLOR_PRSET_SLIDER_BKCOLOR, COLOR_MAIN_LINE);
		buf[0] = 'R'; buf[1] = (char)('1' + i); buf[2] = '\0';
		draw_text(buf, 10, y, 48, y + MOD_ROUTE_H - 2, COLOR_TEXT_LIGHT);
		/* target */
		draw_text("<", 50, y, 88, y + MOD_ROUTE_H - 2, COLOR_TEXT_LIGHT);
		route_target_label(pm, s_sel_mod, i, buf);
		draw_text(buf, 90, y, 330, y + MOD_ROUTE_H - 2, COLOR_TEXT_LIGHT);
		draw_text(">", 332, y, 370, y + MOD_ROUTE_H - 2, COLOR_TEXT_LIGHT);
		/* depth */
		draw_text("<", 378, y, 416, y + MOD_ROUTE_H - 2, COLOR_TEXT_LIGHT);
		u16_to_str(rt->depth, buf); strcat(buf, "%");
		draw_text(buf, 418, y, 540, y + MOD_ROUTE_H - 2,
		          (rt->enabled != 0U) ? COLOR_TEXT_LIGHT : COLOR_TEXT_DARK);
		draw_text(">", 542, y, 580, y + MOD_ROUTE_H - 2, COLOR_TEXT_LIGHT);
		u16_to_str((uint16_t)(rt->enabled != 0U ? rt->slot + 1 : 0), buf);
		if ((rt->enabled != 0U) && (rt->slot < MOD_BLOCK_COUNT))
		{
			draw_text(s_slot_names[rt->slot], 590, y, 660, y + MOD_ROUTE_H - 2, COLOR_TEXT_LIGHT);
		}
		else
		{
			draw_text("-", 590, y, 660, y + MOD_ROUTE_H - 2, COLOR_TEXT_DARK);
		}
	}
}

static void cb_mod(WM_MESSAGE *pMsg)
{
	switch (pMsg->MsgId)
	{
	case WM_INIT_DIALOG:
		WINDOW_SetBkColor(pMsg->hWin, SetUserColor(COLOR_BK));
		break;
	case WM_PAINT:
		draw_mod_screen(pMsg->hWin);
		break;
	default:
		WM_DefaultProc(pMsg);
		break;
	}
}

static const GUI_WIDGET_CREATE_INFO s_mod_dialog[] = {
	{ WINDOW_CreateIndirect, "Modulators", MOD_DLG_ID, 0, 0, 800, 480, 0, 0x0, 0 },
};

void ModulatorWorkInit(void)
{
	s_sel_mod = 0U;
	s_step_sel = 1U;
	s_prev_pressed = 0U;
	s_dirty = 1U;
	(void)ModulatorsGetCurrent();
	s_mod_win = GUI_CreateDialogBox(s_mod_dialog, GUI_COUNTOF(s_mod_dialog), cb_mod, WM_HBKWIN, 0, 0);
	GUI_Exec();
}

void ModulatorWorkDeInit(void)
{
	if (s_mod_win != 0)
	{
		GUI_EndDialog(s_mod_win, 0);
		s_mod_win = 0;
	}
}

void ModulatorWork1ms(void)
{
	if (s_dirty != 0U)
	{
		s_dirty = 0U;
		if (s_mod_win != 0)
		{
			WM_InvalidateWindow(s_mod_win);
		}
	}
	GUI_Exec1();
}

uint32_t ModulatorWorkProcess(void *Message, uint8_t flag)
{
	t_msg *msg = (t_msg *)Message;
	(void)flag;
	if (msg->u64.type == TOUCH_TYPE)
	{
		int x = (int)(msg->u64.time & 0x0000ffffu);
		int y = 480 - (int)(msg->u64.time >> 16);
		uint8_t pressed = (msg->u64.val != 0U) ? 1U : 0U;
		if ((pressed != 0U) && (s_prev_pressed == 0U))
		{
			handle_press(x, y);
		}
		s_prev_pressed = pressed;
	}
	else if (msg->u64.type == KEY_TYPE)
	{
		if (msg->u64.val == key_pressed_released)
		{
			StateSele(NORMAL_WORKING_STATE);
		}
	}
	else if (msg->u64.type == ADC_TYPE)
	{
		if (msg->u64.id == VOL_ADC0_3)
		{
			SetGlobalVol(msg->u64.spec);
			return 1U;
		}
	}
	EXP_Process(msg);
	return 0U;
}
