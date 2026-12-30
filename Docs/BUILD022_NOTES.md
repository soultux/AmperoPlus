# Champs Lab Build 022 — Otimização de CPU: Morning Glory, Detune e Poly Whammy

Branch: `champs-lab-build013-rc` (base do B021, commit `85c310e`). `main` intocada.

## Morning Glory (estava ~45% de DSP sozinho)

- Estágio de clipping S2: os dois pares de 1N4148 em série foram colapsados no par antiparalelo equivalente (mesmo `Is`, `nvt x2`) e **tabulados** (512 pontos, `Qmax = 32`), eliminando o Newton de 2 portas + `exp/div` em cada amostra 4x.
- Cadeia 2x/4x com estágios DK e filtros half-band totalmente inline no laço de bloco (`morning_run`), sem callbacks por amostra.
- Compilado com `-O3` (o `dk_build` continua `-Os` via `DK_BUILD_ATTR` para não inflar a ROM).
- Estado ganhou a tabela `tab[2][513]` (~4,1 KB), ainda dentro do arena de 16 KB.
- Precisão: diferença máxima ~1,4e-4 contra o modelo original; host caiu de ~17 µs para ~5–8 µs/frame (benchmark relativo x86). O medidor da pedal é a referência final.

## Detune (estava ~40% de DSP sozinho)

- O modelo stock (índices FX1[41] / FX2[41] / FX3[4]) agora é executado por um **motor nativo otimizado** no MainDSP — mesma posição de menu e mesmos presets, sem mudar IDs/PC encodes.
- Removido o `pow(2, ...)` em precisão dupla por amostra: o ratio é recalculado só quando o Range (com slew) muda, uma vez por bloco.
- Janela de crossfade `|cos(...)|` lida de tabela quarter-wave (129 floats) com interpolação linear, sem `cosf()` por amostra.
- Loop mono enxuto com buffers SDRAM de 2x4096 floats (32 KB) no arena nativo; estado pequeno no DTCM.
- Teste host compara amostra a amostra com o `Detune.c` decompilado stock em vários ajustes/bypass (diferença máxima < 2e-3; aprovado).
- Host: ~0,6 µs/frame (era dominado por `pow`/`cosf`; a queda na pedal deve ser grande).

## Poly Whammy

- **Removido o `syn_buf[2][2048]` (16 KB de SDRAM por instância)**: a fase do espectro sintetizado anterior é reconstruída por metadados compactos dos picos (região de vale, fase de análise e delta de rotação), em vez de gravar um segundo espectro completo a cada hop. Stage 1 escreve só em `fft_freq` (DTCM) e usa `memset` no corte brickwall.
- Fases de análise anteriores são reaproveitadas nos picos persistentes; `atan2f` da síntese anterior deixou de existir (de 3 para 1–2 `atan2` por pico).
- Scheduler de hop adaptativo para **downshifts** (`r < 1`): `ha = min(128, 64/r)`, mantendo `Hs = 64` e a latência de uníssono intacta (679 amostras / 15,40 ms no teste), mas com até **2x menos FFTs** em shifts negativos.
- Up shifts (+13..+24 st) e uníssono mantêm a taxa/latência anteriores; a latência do teste de uníssono continua 15,40 ms.
- Testes DSP completos do Poly Whammy passam (sine, acordes, sweep/dive, duas instâncias, latência).
- Host benchmark (x86 relativo): +12 st praticamente igual (FFT-bound); -12 st ~2x mais rápido. Na pedal o ganho tende a ser maior pela eliminação de 8 KB de escritas SDRAM por hop e pela taxa menor em downshift.

## Orçamento e testes
- DSP `FIRMWARE_ROM`: **140.848 / 144.384 B (97,55%)** — **3.536 B livres** (Mesmo após Morning Glory + Detune nativo + Poly Whammy).
- DSP `FIRMWARE_RAM`: 85.304 / 89.088 B (95,75%).
- DSP SDRAM: 2.627.960 / 3.997.696 B (65,74%).
- MCU `FIRMWARE_ROM`: 322.652 / 325.888 B (99,01%).
- Testes host: **59/59 OK** (novos testes do Detune nativo + guarda das otimizações B022).
- Build limpo: **0 warnings / 0 erros**.

## Firmware para gravar
- Arquivo: `Tools/Output/Ampero_Plus_ChampsLab_Build022.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Plus_ChampsLab_Build022.bin`
- Tamanho: **7.877.872 bytes**
- SHA-256: **`1bc89ac48894e693e6409d20556e3586388c004b9e9b06bf814549b8749617cc`**
- Build: `make clean && make -j4 pack PACK_ARGS="--output Tools/Output/Ampero_Plus_ChampsLab_Build022.bin"`

## Checklist rápido
1. Gravar o B022 e confirmar boot normal + rodapé `V2.2 Ampero+ ChampsLab B022`.
2. Abrir o medidor de carga DSP: conferir Morning Glory, Detune (stock) e Poly Whammy (+12 e -12) antes/depois.
3. Testar som: Morning Glory (Drive/Tone/Level/Hi Cut), Detune em preset stock, Poly Whammy (+12, -12, +24, sweep), TS808/RAT/Treble e efeitos legados stock.
4. Conferir Polytune, snapshots em ciano e LEDs (azul padrão / ciano no tap).
