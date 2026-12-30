# Champs Lab Build 021 — Enxugamento Fase A (Tier A)

Branch: `champs-lab-build013-rc` (base do B020, commit `9579163`). `main` intocada.

## O que foi removido (Tier A)
Dois drives nativos portados do waveod, redundantes com efeitos stock e sem uso nos 99 presets de fábrica:

- **Round Fuzz** (`Fuzz Ckt`, modelo Fuzz Face) — ~7,8 KB de `.text`
- **Dark Muff Lite** (`Muff Lite`, modelo Big Muff) — ~6,2 KB de `.text`

Removidos do build DSP (`MainDSP.uvprojx`, `Makefile`), do registry nativo (FX1/FX2/FX3), das tabelas de parâmetros/defaults/SyncTab/MIDI, dos menus e dos testes/benchmark. Arquivos-fonte e circuitos exclusivos foram apagados do repositório (histórico fica no Git).

Mantidos: **Morning Glory**, **RAT (Rodent Dist)**, **Treble Boost** e **TS808 (Green Drive)** em FX1/FX2/FX3, além de Poly Whammy, Native OD, Stone/Barber Pha, Zoom nativos, NAM A2 e todos os efeitos stock.

## Compatibilidade e migração
- **Presets de fábrica e efeitos stock**: inalterados (layout ITCM legado stock preservado, regiões `FX1_ROM`..`REVB_ROM` nos endereços originais).
- **Presets de usuário com os modelos restantes do waveod**: PC encodes preservados (TS808 `0x0300`/`0x0310`, Treble `0x0302`/`0x0312`, RAT `0x0303`/`0x0313`, Morning `0x0305`/`0x0315`; FX3 equivalentes com gaps nos códigos removidos).
- **Tabela estendida de slots (`PresetExtSlots_t`)**: versão sobe de 1 para 2. Tabelas v1 lidas do flash são migradas automaticamente em RAM:
  - IDs compactados: FX1/FX2 `69→68` (Treble), `70→69` (RAT), `72→70` (Morning); FX3 `37→36`, `38→37`, `40→38`.
  - Modelos removidos caem em fallback da mesma família: **Muff Lite → TS808** (`68/36 → 67/35`) e **Round Fuzz → RAT** (`71/39 → 69/37`).
- Presets antigos com PC encode dos modelos removidos também caem no fallback adjacente (Muff Lite → TS808; Round Fuzz → RAT).

## Orçamento após o corte
- DSP `FIRMWARE_ROM`: **129.520 / 144.384 B (89,71%)** — **14.864 B livres** (antes 800 B; ~14,1 KB liberados).
- DSP `FIRMWARE_RAM`: 85.304 / 89.088 B (95,75%).
- DSP SDRAM: 2.627.440 / 3.997.696 B (65,72%).
- MCU `FIRMWARE_ROM`: 322.588 / 325.888 B (98,99%) — 3.300 B livres.
- MCU `FIRMWARE_RAM`: 104.308 / 110.592 B (94,32%).
- Contagens de efeitos: FX1/FX2 **71** (eram 73); FX3 **39** (eram 41).
- Mínimo de free RAM/ROM legado preservado; sobra abre caminho para **Build 022 (NAM A2-Lite/SlimmableContainer + TONE3000)** e para as otimizações do **Poly Whammy**.

## Versão
- **`V2.2 Ampero+ ChampsLab B021`**
- Testes host: **56/56 OK** (inclui guarda de remoção Tier A e teste de migração v1→v2 dos ext slots).
- Build limpo: **0 warnings / 0 erros**.

## Firmware para gravar
- Arquivo: `Tools/Output/Ampero_Plus_ChampsLab_Build021.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Plus_ChampsLab_Build021.bin`
- Tamanho: **7.865.936 bytes**
- SHA-256: **`2e3e7db2b385eeaf91b9d192fe932ef9b8927c7a7db5363c99fcde2411715fd8`**
- Build: `make clean && make -j4 pack PACK_ARGS="--output Tools/Output/Ampero_Plus_ChampsLab_Build021.bin"`

## Checklist rápido
1. Gravar o B021 e confirmar boot normal na Home, splash e rodapé `V2.2 Ampero+ ChampsLab B021`.
2. Em FX1/FX2/FX3, conferir que a lista termina em `TS808 Ckt / Treble Ckt / RAT Ckt / Morning Glory` (sem `Muff Lite`/`Fuzz Ckt`).
3. Testar um preset de fábrica com drive stock (ex.: Green Drive/Big Pie) e um preset de usuário antigo (se houver) para validar o fallback.
4. Conferir Morning Glory, RAT, TS808, Treble, Poly Whammy, Polytune e LEDs (azul padrão / ciano no tap).
