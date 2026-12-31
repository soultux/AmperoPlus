/*
 * 定义 MCU 使用的外部 Flash 存储区域地址和大小。
 * Defines addresses and sizes for the external flash regions used by the MCU.
 */

#ifndef __FLASH_SPACE_CONFIG_H
#define __FLASH_SPACE_CONFIG_H

#define FLASH_BOOTLOAD_START_ADDER	0x00000000
#define FLASH_BOOTLOAD_SIZE			(128*1024)

#define FLASH_FIRMWARE_UPDATE_START_ADDER	(FLASH_BOOTLOAD_START_ADDER+FLASH_BOOTLOAD_SIZE)
#define FLASH_FIRMWARE_UPDATE_SIZE			(384*1024)

#define FLASH_APP_START_ADDER	(FLASH_FIRMWARE_UPDATE_START_ADDER+FLASH_FIRMWARE_UPDATE_SIZE)
#define FLASH_APP_SIZE			((128*1024)+(512*1024)+(5*1024*1024))

#define FLASH_USER_NAM_A2_DATA_START_ADDER	(FLASH_APP_START_ADDER+FLASH_APP_SIZE)
#define FLASH_USER_NAM_A2_DATA_SIZE			(256*1024)

	#if (FLASH_USER_NAM_A2_DATA_START_ADDER&(4LU * 1024LU - 1LU))
		#error "NAM A2 data address must be 4K aligned"
	#endif

#define FLASH_RSER_CLONE_NAM_DATA_START_ADDER	(FLASH_USER_NAM_A2_DATA_START_ADDER+FLASH_USER_NAM_A2_DATA_SIZE)
#define FLASH_RSER_CLONE_NAM_DATA_SIZE			(128*1024)

	#if (FLASH_RSER_CLONE_NAM_DATA_START_ADDER&(4LU * 1024LU - 1LU))
		#error "Clone数据保存地址没有4K对齐"
	#endif

#define FLASH_SYS_IR_WAV_DATA_START_ADDER	(FLASH_RSER_CLONE_NAM_DATA_START_ADDER + FLASH_RSER_CLONE_NAM_DATA_SIZE)
#define FLASH_SYS_IR_WAV_DATA_SIZE			(384*1024)

#define FLASH_RSER_IR_WAV_DATA_START_ADDER	(FLASH_SYS_IR_WAV_DATA_START_ADDER+FLASH_SYS_IR_WAV_DATA_SIZE)
#define FLASH_RSER_IR_WAV_DATA_SIZE			(128*1024)

	#if (FLASH_RSER_IR_WAV_DATA_START_ADDER&(4LU * 1024LU - 1LU))
		#error "用户IR数据保存地址没有4K对齐"
	#endif

#define FLASH_SYS_BANK_DATA_START_ADDER	(FLASH_RSER_IR_WAV_DATA_START_ADDER+FLASH_RSER_IR_WAV_DATA_SIZE)
#define FLASH_SYS_BANK_DATA_SIZE			(480*1024)

	#if (FLASH_SYS_BANK_DATA_START_ADDER&(4LU * 1024LU - 1LU))
		#error "系统Bank预设数据保存地址没有4K对齐"
	#endif

/* Build 022 WORSHIP Pack: factory presets P01..P99 (first 55,044 B) keep their stock
 * format. The unused tail of the same flashed SysBank.bin segment carries per-preset
 * factory Scenes (Snapshots), Ext-Slot maps and Modulators, so one USB firmware
 * update installs full presets with scenes/modulations:
 *   0x10000 .. 0x2C53B : 99 x PresetSnapshots_t  (1,172 B = 116,028 B)
 *   0x30000 .. 0x318BF : 99 x PresetExtSlots_t   (64 B = 6,336 B)
 *   0x34000 .. 0x3B8A7 : 99 x PresetModulators_t (312 B = 30,888 B)
 * All inside the 480 KiB SysBank partition. */
#define FLASH_SYS_BANK_SNAPSHOT_OFFSET		(64*1024)
#define FLASH_SYS_BANK_EXT_SLOTS_OFFSET		(192*1024)
#define FLASH_SYS_BANK_MODULATORS_OFFSET	(208*1024)

	#if ((FLASH_SYS_BANK_SNAPSHOT_OFFSET + 99*1172) > FLASH_SYS_BANK_DATA_SIZE)
		#error "SysBank factory snapshots do not fit"
	#endif
	#if ((FLASH_SYS_BANK_EXT_SLOTS_OFFSET + 99*64) > FLASH_SYS_BANK_DATA_SIZE)
		#error "SysBank factory ext slots do not fit"
	#endif
	#if ((FLASH_SYS_BANK_MODULATORS_OFFSET + 99*312) > FLASH_SYS_BANK_DATA_SIZE)
		#error "SysBank factory modulators do not fit"
	#endif

#define FLASH_RSER_BANK_DATA_START_ADDER	(FLASH_SYS_BANK_DATA_START_ADDER+FLASH_SYS_BANK_DATA_SIZE)
#define FLASH_RSER_BANK_DATA_SIZE			(480*1024)

/* User Snapshots (99 presets * 1,172 B = 116,028 B) stored inside the unused upper tail of
 * FLASH_RSER_BANK_DATA (user presets occupy only the first 55,044 B; 0x00798000..0x007B453C). */
#define FLASH_USER_SNAPSHOT_START_ADDER		(FLASH_RSER_BANK_DATA_START_ADDER+(128*1024))
#define FLASH_USER_SNAPSHOT_SIZE			(128*1024)

/* Extended Slot Maps (99 presets * 64 B = 6,336 B) for "Any Effect in Any Block"
 * stored at 0x007B8000..0x007BFFFF (32 KB reserved inside FLASH_RSER_BANK_DATA tail). */
#define FLASH_USER_EXT_SLOTS_START_ADDER	(FLASH_USER_SNAPSHOT_START_ADDER+FLASH_USER_SNAPSHOT_SIZE)
#define FLASH_USER_EXT_SLOTS_SIZE			(32*1024)

	#if (FLASH_USER_EXT_SLOTS_START_ADDER&(4LU * 1024LU - 1LU))
		#error "Extended slot map address must be 4K aligned"
	#endif

/* Champs Lab persistent global settings (Build 007): tap tempo mode / global tempo.
 * Dedicated 4 KB sector at 0x007C0000 inside the free FLASH_RSER_BANK_DATA tail
 * (0x007C0000..0x007EFFFF is unused; HSM scene layout 0x00786000+ is NOT used). */
#define FLASH_CHAMPS_SETTINGS_START_ADDER	(FLASH_USER_EXT_SLOTS_START_ADDER+FLASH_USER_EXT_SLOTS_SIZE)
#define FLASH_CHAMPS_SETTINGS_SIZE			(4*1024)

	#if (FLASH_CHAMPS_SETTINGS_START_ADDER&(4LU * 1024LU - 1LU))
		#error "Champs settings address must be 4K aligned"
	#endif
	#if ((FLASH_CHAMPS_SETTINGS_START_ADDER+FLASH_CHAMPS_SETTINGS_SIZE) > (FLASH_RSER_BANK_DATA_START_ADDER+FLASH_RSER_BANK_DATA_SIZE))
		#error "Champs settings sector must stay inside FLASH_RSER_BANK_DATA"
	#endif

/* Champs Lab Build 013: per-preset Modulators (198 presets * 312 B = 61,776 B) stored in
 * a dedicated 64 KB region right after Champs settings (0x7C1000..0x7D0FFF). */
#define FLASH_USER_MODULATORS_START_ADDER	(FLASH_CHAMPS_SETTINGS_START_ADDER+FLASH_CHAMPS_SETTINGS_SIZE)
#define FLASH_USER_MODULATORS_SIZE			(64*1024)

	#if (FLASH_USER_MODULATORS_START_ADDER&(4LU * 1024LU - 1LU))
		#error "Modulators address must be 4K aligned"
	#endif
	#if ((FLASH_USER_MODULATORS_START_ADDER+FLASH_USER_MODULATORS_SIZE) > (FLASH_RSER_BANK_DATA_START_ADDER+FLASH_RSER_BANK_DATA_SIZE))
		#error "Modulators region must stay inside FLASH_RSER_BANK_DATA"
	#endif

	#if (FLASH_RSER_BANK_DATA_START_ADDER&(4LU * 1024LU - 1LU))
		#error "用户Bank预设数据保存地址没有4K对齐"
	#endif

#define FLASH_GLOAB_DATA_START_ADDER	(FLASH_RSER_BANK_DATA_START_ADDER+FLASH_RSER_BANK_DATA_SIZE)
#define FLASH_GLOAB_DATA_SIZE			((60*1024)-(4*1024))

	#if (FLASH_GLOAB_DATA_START_ADDER&(4LU * 1024LU - 1LU))
		#error "用户全局参数保存地址没有4K对齐"
	#endif

#define FLASH_EXP_CALIBRATION_DATA_START_ADDER	(FLASH_GLOAB_DATA_START_ADDER+FLASH_GLOAB_DATA_SIZE)
#define FLASH_EXP_CALIBRATION_DATA_SIZE			(4*1024)

#if (FLASH_EXP_CALIBRATION_DATA_START_ADDER&(4LU * 1024LU - 1LU))
#error "踏板校准数据保存地址没有4K对齐"
#endif

#define FLASH_UPDATA_FLAG_START_ADDER	(FLASH_EXP_CALIBRATION_DATA_START_ADDER+FLASH_EXP_CALIBRATION_DATA_SIZE)
#define FLASH_UPDATA_FLAG_SIZE			(4*1024)

	#if (FLASH_UPDATA_FLAG_START_ADDER&(4LU * 1024LU - 1LU))
		#error "固件更新标志信息起始地址没有4K对齐"
	#endif

#endif
