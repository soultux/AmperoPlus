# Champs Lab Build 018 — correção real do boot (layout ITCM legado)

Branch: `champs-lab-build013-rc` (base do B017, commit `785ecb0`). `main` intocada.

## Por que o B016/B017 não bootava

O `MainDSP` não chegava ao loop de comunicação (`MIDI_parse`) e o MCU caía no assert do `AudioInit` após 1 s sem resposta ao `ADSP_CheckRun()`.

A causa real não era o Timer2 (esse clock gate também foi corrigido no B017, mas não era o que travava o boot): o **Build 014 ampliou o `FIRMWARE_ROM` de 141 KB para 191 KB**, o que deslocou todas as regiões de ITCM dos plugins legados (`FX1_ROM`, `FX2_DRV_ROM`, `AMP_ROM`, ...). Os blobs pré-compilados em `_acADSP_Algor` **usam endereços absolutos de ITCM** (ex.: o blob FX1[0] tem `AlgorFunInit = 0x000243B9`, dentro da antiga janela `0x23800..0x29C00`). Com as regiões deslocadas, o `algorithm_list_load()` do boot copiava o blob para o novo endereço, mas chamava o ponteiro antigo — que agora caía no meio do nosso código em `FIRMWARE_ROM` — derrubando o DSP.

Isso também quebraria qualquer efeito legado (AMP/CAB/DLY/REVB/FX stock) quando selecionado. O B014 nunca chegou a ser gravado antes do B016/B017.

## Correção do B018

1. **Layout de ITCM restaurado ao stock** (`MainDSP/Project/Memory/memory_layout.h`):
   - `FIRMWARE_ROM` volta a **141 KB** (`144.384 B`);
   - `FX1_ROM` 25 KB, `FX2_DRV_ROM` 25 KB, `AMP_ROM` 32 KB, `NR_ROM` 13 KB, `IR_CAB_ROM` 1 KB, `EQ_ROM` 19 KB, `FX3_MOD_ROM` 20 KB, `DLY_ROM` 15 KB, `REVB_ROM` 25 KB — todos os endereços-base voltam a bater com os ponteiros absolutos dos blobs legados.
   - Guarda de regressão em `Tools/tests/test_config_guards.py` trava essas medidas.
2. **Código nativo recompactado para caber nos 141 KB** (`Makefile`), mantendo os núcleos críticos rápidos:
   - Mantidos em `-O3`: `poly_whammy.c`, `nam_a2_engine.c`, `pitch.c` (YIN).
   - `-O2`: `cabinet_ir.c`, `zoom_pitch_shft.c`.
   - `-Os`: `barber_pha.c`, `stone_pha.c`, `zoom_lofi_delay.c`, `zoom_vibrato.c`, `zoom_rack_comp.c`, `native_fx_engines.c`, `modulators_engine.c`, `tuner_engine.c`, `polytune.c`, `rfft.c` (demais efeitos já estavam em `-Os`).
   - Resultado: `FIRMWARE_ROM` **143.584 / 144.384 B (99,45%)**, folga de **800 B** — dentro do limite stock, com o Timer2 do Polytune devidamente habilitado (`CLOCK_EnableClock(kCLOCK_Timer2)` do B017 mantido).
3. Versão: **`V2.2 Ampero+ ChampsLab B018`**.

Splash, tema padrão Ampero+, USB `Ampero+`, Polytune e Morning Glory seguem iguais.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Plus_ChampsLab_Build018.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Plus_ChampsLab_Build018.bin`
- Tamanho: **7.881.828 bytes**
- SHA-256: **`76c2f5be6c1b0c27c4223da5cb92e76d103e1316b0316cb3ed6cdd353bf61493`**
- Identificação na pedal: **V2.2 Ampero+ ChampsLab B018**
- Build limpo: **0 warnings / 0 erros**; testes host: **55/55 OK**.

## Checklist rápido
1. Sair da tela de erro (desligar/religar) e gravar o B018.
2. Boot deve entrar normal na Home, com splash `AMPERO+ / MAX POWER. MINI SIZE.`, tema navy/ciano/âmbar e rodapé `V2.2 Ampero+ ChampsLab B018`.
3. Testar um efeito legado stock em cada bloco (ex.: Comprosso em FX1, Tweed Lux em AMP, um DLY e um REVB stock) para validar que os ponteiros dos blobs voltaram ao lugar.
4. Testar Polytune (nota única + 6 cordas), Morning Glory e presets/snapshots.

## Nota sobre CPU
A compactação `-Os` de alguns efeitos nativos não críticos (phasers, lofi delay, moduladores, utilidades) pode aumentar levemente o custo de CPU desses efeitos específicos; Poly Whammy, NAM e o YIN do afinador continuam em `-O3`. O medidor de carga DSP na pedal é a referência; se algum efeito ficar pesado demais, podemos otimizar pontualmente liberando espaço em outro ponto.
