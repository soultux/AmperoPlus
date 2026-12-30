/*
 * Champs Lab persistent global settings (Build 007).
 * Stored in a dedicated 4 KB Flash sector inside the unused FLASH_RSER_BANK_DATA tail
 * (see MainMCU/Config/FlashSpaceConfig.h). Shared by MainMCU and host unit tests.
 */
#ifndef __CHAMPS_SETTINGS_H
#define __CHAMPS_SETTINGS_H

#include <stdint.h>
#include <string.h>

#define CHAMPS_SETTINGS_MAGIC      0x5343U /* 'CS' little-endian */
#define CHAMPS_SETTINGS_VERSION    1U
#define CHAMPS_TAP_MODE_PRESET     0U      /* each preset keeps its own tempo (stock) */
#define CHAMPS_TAP_MODE_GLOBAL     1U      /* single global tempo across presets */
#define CHAMPS_TAP_MIN_MS          240U    /* 250 BPM */
#define CHAMPS_TAP_MAX_MS          1500U   /* 40 BPM */
#define CHAMPS_TAP_DEFAULT_MS      500U    /* 120 BPM */

/* 16 bytes, naturally aligned (fits one Flash sector). reserved[] is room for future
 * settings (e.g. LED options) without changing the Flash address/layout. */
typedef struct
{
	uint16_t magic;
	uint8_t  version;
	uint8_t  tap_mode;       /* CHAMPS_TAP_MODE_PRESET / CHAMPS_TAP_MODE_GLOBAL */
	uint16_t global_tap_ms;  /* 240..1500 when tap_mode == GLOBAL */
	uint16_t reserved[4];
	uint16_t crc16;          /* CRC-16-CCITT over all bytes before crc16 */
} ChampsSettings_t;

#define CHAMPS_SETTINGS_STATIC_ASSERT(name, cond) \
	typedef char champs_settings_static_assert_##name[(cond) ? 1 : -1]
CHAMPS_SETTINGS_STATIC_ASSERT(size_16, sizeof(ChampsSettings_t) == 16U);

/* CRC-16-CCITT (0x1021, init 0xFFFF) over sizeof(ChampsSettings_t)-2 bytes */
static inline uint16_t ChampsSettingsComputeCrc16(const ChampsSettings_t *s)
{
	const uint8_t *p = (const uint8_t *)s;
	uint32_t len = (uint32_t)sizeof(ChampsSettings_t) - 2U;
	uint16_t crc = 0xFFFFU;
	uint32_t i;
	uint8_t b;

	for (i = 0U; i < len; i++)
	{
		crc ^= (uint16_t)((uint16_t)p[i] << 8);
		for (b = 0U; b < 8U; b++)
		{
			if (crc & 0x8000U)
			{
				crc = (uint16_t)((crc << 1) ^ 0x1021U);
			}
			else
			{
				crc = (uint16_t)(crc << 1);
			}
		}
	}
	return crc;
}

static inline uint8_t ChampsSettingsTapMsValid(uint16_t ms)
{
	return ((ms >= CHAMPS_TAP_MIN_MS) && (ms <= CHAMPS_TAP_MAX_MS)) ? 1U : 0U;
}

static inline void ChampsSettingsRefreshCrc(ChampsSettings_t *s)
{
	s->magic = CHAMPS_SETTINGS_MAGIC;
	s->version = CHAMPS_SETTINGS_VERSION;
	s->crc16 = ChampsSettingsComputeCrc16(s);
}

static inline void ChampsSettingsSetDefaults(ChampsSettings_t *s)
{
	memset(s, 0, sizeof(*s));
	s->tap_mode = CHAMPS_TAP_MODE_PRESET;
	s->global_tap_ms = CHAMPS_TAP_DEFAULT_MS;
	ChampsSettingsRefreshCrc(s);
}

static inline uint8_t ChampsSettingsIsValid(const ChampsSettings_t *s)
{
	if (s == NULL)
	{
		return 0U;
	}
	if ((s->magic != CHAMPS_SETTINGS_MAGIC) || (s->version != CHAMPS_SETTINGS_VERSION))
	{
		return 0U;
	}
	if ((s->tap_mode != CHAMPS_TAP_MODE_PRESET) && (s->tap_mode != CHAMPS_TAP_MODE_GLOBAL))
	{
		return 0U;
	}
	if (!ChampsSettingsTapMsValid(s->global_tap_ms))
	{
		return 0U;
	}
	return (ChampsSettingsComputeCrc16(s) == s->crc16) ? 1U : 0U;
}

#endif /* __CHAMPS_SETTINGS_H */
