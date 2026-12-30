# Estudo do waveod (github.com/zxmarcos/waveod) — melhorias para o Ampero Mini Champs Lab

Data: 2026-12-30. Repositório analisado: `zxmarcos/waveod` v0.6.0 (MIT, © 2026 Marcos Medeiros).
Hardware dele: Sonicake Matribox II Pro (QME-200, i.MX RT1062 @600 MHz, 480×272, LVGL, firmware escrita do zero).
O nosso: Hotone Ampero Mini (i.MX RT1052 @600 MHz no MainDSP + MCU, 800×480 emWin, blobs de efeito Hotone + nosso framework de efeitos nativos C, NAM A2, snapshots, Any-Effect).

## 1. O que o waveod tem que ainda não temos (ou temos mais simples)

| Área | No waveod | Situação no nosso firmware | Potencial |
|---|---|---|---|
| **Moduladores** | 4 por preset: LFO (7 formas, sync/Hz), Envelope (segue guitarra), Sequence (1–16 passos), ADSR (HOLD/LATCH/ONE SHOT/PICK) movendo qualquer parâmetro; gatilho por footswitch/MIDI | Não temos | Muito alto |
| **Scenes (snapshots) avançados** | Knobs "scene" (32 por preset), bypass por cena, copiar cena, renomear, voltar ao salvo, preencher valor em todas as cenas, modulação de parâmetros, transição suave ~30 ms | Temos S1–S4 completos e sem clique, mas sem copiar/renomear/voltar, e troca de modelo reseta o slot em todos os S | Alto (e resolve atrito já relatado) |
| **Drives de circuito** | Green Drive (TS808), Rodent Dist (RAT), Round Fuzz (Fuzz Face), Treble Boost (Rangemaster), Dark Muff / Lite — modelagem por componentes (método DK, oversampling 2x/4x) | Só drives do estoque Hotone + OD nativo simples | Alto (timbre novo) |
| **Pitch polifônico** | Poly Shift, Poly Octave, Poly Harmony, Scale Harmony, Poly Organ, Poly Synth (vocoder multi-resolução `mrv.h` + `splice.h`) | Poly Whammy + Zoom Pitch Shift (single/phase-locked) | Alto, mas pesado |
| **Cab/IR mic virtual** | Mic A/B com posição/distância/ângulo/tipo, 5 microfones medidos, 2 IRs misturados num só, atraso/fase entre eles | CAB stock nativo já tem Mic Type, Position X/Y/Z, Low/Hi Cut; 1 IR por vez (global `IR_wav_data`) | Médio-alto (duplicar mic B exige 2º IR e re-cálculo no MCU/DSP) |
| **Analisador de espectro** | FFT ao vivo no edit (antes/depois do bloco ou preset), cursor/freeze, 25 fps | Não temos | Médio (visual e útil para ajuste) |
| **Tuner** | Afinação até 25 Hz (baixo/drop) + visão polifônica de 6 cordas | Tuner stock (faixa limitada ~52 Hz?) | Baixo/Médio (baixo é fácil) |
| **Favoritos de blocos** | Até 128 blocos salvos por nome (modelo + valores), lista própria no seletor | Não temos | Médio (conveniência) |
| **Spillover de preset** | Caudas de delay/reverb do preset anterior continuam ao trocar preset (dois pools de memória lado a lado) | Não temos; nosso DSP usa regiões fixas de blobs Hotone e RAM apertada | Alto, mas **muito caro/impraticável** aqui |
| **Latência / nível** | Medidor de latência (chirp loopback/PRESET) e PC tool de LUFS + Reamp USB | Temos medidor de carga DSP; sem medidor de latência/LUFS | Baixo/Médio |
| **Recovery / crash** | Watchdog, registra crash, reinicia e pula preset que crasha; escreve preset em log à prova de queda de energia | Asserts param o sistema; gravações novas são setor+CRC (sem journal) | Médio (robustez) |
| **SDK / módulos ELF / Studio / packs / TONE3000 / captura** | Ecossistema PC e módulos dinâmicos | Fora do escopo do fork pessoal | Baixo |

## 2. Limites do nosso hardware/arquitetura (para escolher o que é viável)

- **DSP**: RT1052 600 MHz, blocos de 64 amostras (1,45 ms ≈ 870 k ciclos). Build B012: FIRMWARE_RAM 78.272 B (87,86%, ~10,8 KB livres), OCRAM 27.268 B (83,22%, ~5,5 KB livres). O arena nativo tem **12 KB de DTCM** (alocação por slot) + **512 KB de SDRAM** + regiões legadas reclamadas quando a categoria não é usada (AMP 6 KB/256 KB, FX1 etc.).
- **Flash MCU**: app 5.898.240 B; B012 usa 4.911.320 B → **986.920 B livres** para código/tabelas/const.
- **Flash de dados**: sobram ~192 KB livres na cauda do `FLASH_RSER_BANK_DATA` (0x7C1000..0x7F0000) para snapshots/moduladores/favoritos por preset (99 presets).
- **Efeitos nativos**: `Components/Effects/NativeFX/native_fx_registry.c` + `MainDSP/Audio/app_algorithm.c` (aloca estado no arena, vtable `init/process`, sem `poll` de main-loop hoje).
- **MCU**: emWin 800×480; telas novas custam código/UI; nosso modelo de presets é o `PresetPara_t` stock + extensões (`PresetExtSlots_t`, `PresetSnapshots_t`, `camps_settings`).

## 3. Candidatos detalhados (fonte no waveod, custo, esforço, risco)

### A. Moduladores (LFO / Envelope / Sequence / ADSR + PICK) — **recomendado nº 1**
- Fonte: `src/engine/modulators.c` (386 linhas), `src/engine/modulators.h`, `src/model/modulation.c/.h`, `src/fw/preset_format.h` (`struct preset_mods`), `docs/modulators.md`.
- Custo no DSP: **~0,1 k instruções por rota/modulador por bloco** (irrelevante frente aos 870 k). Cabe fácil.
- Como integrar: rodar os moduladores no `algorithm_list_process()` do MainDSP antes de chamar `dsp_run_slot()`, escrevendo `algorithm_list[slot].param_val[knob]` por bloco; rotas/moduladores enviados por SPI (mensagens novas tipo snapshot staging) e persistidos por preset nos ~192 KB livres; gatilhos de ADSR via footswitch/MIDI (e PICK lendo o envelope da entrada no DSP).
- UI: tela nova (4 moduladores, tipo, taxa/sync, passos, ADSR, rotas) ou página em GLOBAL/CTRL/EXP; trabalho médio no emWin.
- Esforço: médio-alto. Risco: médio (áudio em tempo real, mas custo ínfimo). Impacto: muito alto.

### B. Snapshots inspirados nas Scenes do waveod — **recomendado nº 2 (baixo risco)**
- Fonte: `docs/manual/06-scenes.md`, `src/model/rig.c` (scene copy/fill/saved), `src/ui/screens/scr_scenes.c`.
- O que trazer:
  1. **Copiar snapshot** (S1→S2…), **Back to saved**, renomear opcional.
  2. **Preencher valor em todos os S** / "manter em todos" (para knobs que devem ser globais no preset).
  3. **Preservar valores por snapshot ao trocar modelo/categoria** (clamp na faixa do novo modelo) em vez de resetar os 4 snapshots iguais — resolve o que você relatou do AMP ("reconfigurar em cada S").
  4. Transição suave de knobs (nossa troca atômica já é sem clique; podemos interpolar ~30 ms para valores contínuos).
- Esforço: baixo-médio (só MCU/flash). Risco: baixo. Impacto: alto.

### C. Drives de circuito — **recomendado nº 3**
- Fonte: `src/sdk/wvdk.h` (27 KB), `src/sdk/wvos.h` (5,6 KB), `src/blocks/{green_drive,rodent_dist,round_fuzz,treble_boost,dark_muff,dark_muff_lite}.c`, `src/blocks/circuits/*.h`, `docs/drives.md`.
- Custo por bloco (orçamento waveod 870 k):
  | Efeito | Knobs | Ciclos/bloco | % do bloco |
  |---|---|---|---|
  | Green Drive (TS808) | Drive, Tone, Level | 72–83 k | 8–10% |
  | Dark Muff Lite | Sustain, Tone, Volume | ~92 k | 11% |
  | Treble Boost (Rangemaster) | Boost | 89–127 k | 10–15% |
  | Rodent Dist (RAT) 2x | Distortion, Filter, Volume, Quality | 155–193 k | 18–22% |
  | Round Fuzz (Fuzz Face) 2x | Fuzz, Volume, Quality | 183–222 k | 21–25% |
- Estado 8–16 KB (cabe no arena de 12 KB para Green/Muff Lite/Treble; Fuzz/Rodent 2x pode precisar de região legada reclamada). Precisa de um `poll` no MainDSP para reconstruir as matrizes (método DK) fora do bloco de áudio quando o knob muda — hoje não temos esse hook; adicionar no ciclo de mensagens do DSP.
- Esforço: médio. Risco: médio (CPU e rebuild de matriz). Impacto: alto (timbre novo, modelagem real).

### D. Motores polifônicos (Poly Octave / Poly Harmony / Scale Harmony)
- Fonte: `src/blocks/shifter/{mrv.h,mrv_tab.h,splice.h,mf0.h}`, `src/blocks/poly_{octave,harmony}.c`, `scale_harmony.c`; `docs/poly_*.md`, `scale_harmony.md`.
- Custo/estado: Poly Octave 45 KB estado, 25,7 KB código, 9–16% CPU; Poly Harmony 49 KB, 32 KB código, 11–20%; Scale Harmony 27 KB estado + 32 KB buffer, 4–7% CPU.
- Obstáculo nosso: OCRAM/FIRMWARE_RAM quase cheios (~5,5 KB OCRAM livre) — estado iria para SDRAM (cacheada) ou regiões legadas reclamadas; precisa medir no bench (nosso `Tools/bench/`) antes de integrar. Código/tabelas em flash cabem nos ~987 KB livres (tabelas ~236 KB).
- Esforço: médio-alto. Risco: alto (CPU/RAM). Impacto: alto se rodar liso.

### E. Analisador de espectro no EDIT
- Fonte: `src/dsp/spectrum.c` (83 linhas), `src/dsp/rfft.c`, `src/engine/scope.c`, `src/ui/widgets/analyzer.c`, `docs/spectrum.md`.
- waveod: 4096-pt Hann, 2 FFTs, 25 fps, ~1,47 M instr/frame no main loop (~6% CPU), ~0,45 MB SDRAM.
- Para nós: mais barato — calcular bandas (ex.: 32 bandas log) no MainDSP ou no MCU e desenhar barras no emWin; precisa de tap no buffer antes/depois do bloco e um SPI de telemetria (novo comando). Não afeta o áudio se fora do caminho crítico.
- Esforço: médio. Risco: baixo-médio. Impacto: médio.

### F. Tuner 25 Hz + polytuner
- Fonte: `src/dsp/pitch.c` (YIN), `src/dsp/polytune.c`, `src/dsp/halfband.h`, `docs/tuner_low.md`.
- Baixo (25 Hz): port pequeno — análise longa em 11,025 kHz (~198 k multiply-adds/estimativa no main loop do MCU em vez de ~425 k atuais), +4 KB SDRAM. Impacto para baixo/drop.
- Polytuner 6 cordas: mais trabalho (pirâmide, 6 parciais, UI nova), mas possível.
- Esforço: baixo (faixa baixa) / médio (poli). Risco: baixo. Impacto: médio.

### G. Favoritos de blocos
- Fonte: `src/model/favorites.c`, `src/fw/wv_favorite.c`, manual.
- Salvar bloco (modelo + parâmetros) por nome em flash, lista ★ no seletor do Edit1. Cabe num setor livre; precisa UI de salvar/listar.
- Esforço: médio-baixo. Risco: baixo. Impacto: médio.

### H. Mic virtual / Dual Mic (Cab/IR)
- Fonte: `src/engine/cabmic.c` (8 KB), `src/engine/cabmic_tables.c` (26 KB), `src/engine/cabir.c`, `docs/cab.md`.
- Nosso CAB nativo já tem Mic Type, Position X/Y/Z, Low/Hi Cut (stock); faltam curvas medidas (posição/distância/ângulo/tipo) e **mic B** (2º IR, mix, delay, fase). Aplicação é filtro de fase mínima no IR (FFT 2048/cepstrum) no main loop; audio toca uma convolução só.
- Obstáculo: nosso CAB usa um único `IR_wav_data[1024]` global; mic B precisa segundo IR e mexer nos 7 parâmetros stock de CAB (compatibilidade do editor Hotone). Pode virar efeito nativo novo (ex.: "Dual Cab" em FX) para não quebrar CAB stock.
- Esforço: alto. Risco: médio. Impacto: médio-alto.

### I. Coisas que o waveod tem e **não recomendamos agora**
- **Spillover entre presets**: exige dois jogos completos de pools de memória (blobs legados em endereços fixos) e orçamento de CPU para dois presets; nosso layout fixo/RAM não permite sem reescrever o motor. Muito alto risco.
- **Módulos ELF / SDK / Studio / TONE3000 / captura no pedal / packs**: ecossistema e hardware diferentes; fora do escopo de um fork pessoal.
- **Reamp / LUFS / preset leveling**: é majoritariamente ferramenta PC via USB; dá para fazer um script Python externo medindo LUFS e gravando via USB depois, sem tocar no firmware.
- **Recovery/watchdog**: desejável, mas exige mexer no boot/HardFault e testar muito; podemos incluir depois uma gravação à prova de queda (journal/2 setores) para os dados novos (ext slots/snapshots/mods/favoritos).

## 4. Roadmap sugerido (pacotes para um build consolidado cada)

1. **Pacote A (rápido, baixo risco)**: Snapshots 2.0 (copiar, voltar ao salvo, preencher/igualar em todos, preservar por S ao trocar modelo) + Tuner 25 Hz + Favoritos de blocos + pular splash com toque/tecla.
2. **Pacote B (som novo)**: Drives de circuito — Green Drive, Dark Muff Lite, Treble Boost (+ Rodent Dist 2x se o CPU permitir) como efeitos nativos [N] em FX1/FX2/FX3; inclui hook `poll` no DSP para rebuild das matrizes e benchmarks DSP.
3. **Pacote C (performance/criatividade)**: Moduladores 4 por preset (LFO/Envelope/ADSR primeiro; Sequence e PICK depois) com rotas a qualquer parâmetro, trigger por footswitch/MIDI, persistência e UI.
4. **Pacote D (extra)**: Analisador de espectro no EDIT; Poly Octave/Harmony/Scale Harmony após bench de CPU/RAM; Mic virtual dual-cab; latência/LUFS.
5. **Robustez contínua**: gravação journaled/CRC com dupla cópia para os novos dados e ext slots/snapshots; opção "engine original vs nativo" para A/B (ideia do waveod CAB ENGINE).

## 5. Licença
waveod é MIT (Copyright (c) 2026 Marcos Medeiros). Podemos portar/adaptar algoritmos mantendo o aviso de copyright e a licença MIT nos arquivos derivados (adicionar `THIRD_PARTY`/nota em `Docs/`), como já fazemos com Zoom/outros.
