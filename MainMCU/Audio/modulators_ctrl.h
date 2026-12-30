/*
 * Champs Lab Build 013 - MCU side of per-preset Modulators.
 * Persists the current preset's ModulatorSet in flash, compiles routes to DSP
 * parameter units and streams the config to MainDSP.
 */

#ifndef __MODULATORS_CTRL_H
#define __MODULATORS_CTRL_H

#include <stdint.h>
#include "modulators.h"

void ModulatorsLoadForPreset(uint8_t PresetNum);
void ModulatorsStoreForPreset(uint8_t PresetNum);
void ModulatorsSyncToDsp(uint8_t restart);
uint8_t ModulatorsAnyActive(void);
PresetModulators_t *ModulatorsGetCurrent(void);
void ModulatorsTrigger(uint8_t mod, uint8_t action);
void ModulatorsSetType(uint8_t mod, uint8_t type);

const char *ModulatorsTypeName(uint8_t type);
const char *ModulatorsShapeName(uint8_t shape);
const char *ModulatorsTrigName(uint8_t trig);
const char *ModulatorsSyncName(uint8_t sync);

#endif
