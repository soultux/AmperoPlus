/*
 * Champs Lab Build 013 - Modulators screen (MOD 1..4, 4 routes each).
 * Opened by long-pressing the CTRL/EXP top-left button on the Home screen.
 */

#ifndef __MODULATOR_SCREEN_H
#define __MODULATOR_SCREEN_H

#include "GUI.h"
#include "DIALOG.h"
#include <stdint.h>

void ModulatorWork1ms(void);
void ModulatorWorkInit(void);
void ModulatorWorkDeInit(void);
uint32_t ModulatorWorkProcess(void *Message, uint8_t flag);

#endif
