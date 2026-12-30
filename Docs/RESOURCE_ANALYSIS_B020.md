# Análise de recursos e redundância — base Build 020

Data: 2026-12-30. Sem alteração de firmware nesta etapa (o B020 entregue só inverte os LEDs).

## 1. Orçamento atual (Build 020)

| Região | Usado | Limite | % | Livre |
|---|---:|---:|---:|---:|
| MainDSP `FIRMWARE_ROM` (ITCM) | 143.584 B | 144.384 B | **99,45%** | **800 B** |
| MainDSP `FIRMWARE_RAM` (DTCM) | 85.304 B | 89.088 B | 95,75% | 3.784 B |
| MainDSP OCRAM | 27.268 B | 32.768 B | 83,22% | 5.500 B |
| MainDSP SDRAM | 2.629.008 B | 3.997.696 B | 65,76% | ~1,37 MB |
| MainMCU `FIRMWARE_ROM` | 322.660 B | 325.888 B | **99,01%** | 3.228 B |
| MainMCU `FIRMWARE_RAM` | 104.444 B | 110.592 B | 94,44% | 6.148 B |
| MainMCU SDRAM | 12.991.552 B | 29.360.128 B | 44,25% | ~15,6 MB |

> As regiões de ITCM legadas **não podem ser deslocadas** (blobs `ADSP_Algor` usam endereços absolutos). O espaço para o NAM precisa sair de código nativo dentro do `FIRMWARE_ROM`.

## 2. Onde está o `.text` do DSP (ITCM, medido nos objetos do B020)

| Bloco | `.text` (B) | Observação |
|---|---:|---|
| Drives waveod (6) | **41.596** | 29% da ROM do DSP |
| — Rodent Dist (RAT) | 9.926 | único; mais caro do grupo depois do Treble/Fuzz |
| — Round Fuzz (Fuzz Face) | 7.840 | sobrepõe Face Fuzz/Bend Fuzz stock |
| — Dark Muff Lite | 6.222 | sobrepõe Big Pie (Muff) stock |
| — Treble Boost | 6.172 | único; **muito pesado no host** |
| — Morning Glory | 5.802 | único (Blues Breaker) |
| — Green Drive (TS808) | 5.634 | sobrepõe Green Drive/Screamood/Blues Butter/Zen stock |
| NAM A2 engine | 13.000 | alvo da próxima melhoria |
| Poly Whammy | 7.296 | + 16.384 B de scratch DTCM + 61.192 B SDRAM (FX3) |
| Tuner/Polytune (YIN+FFT) | 6.916 | `pitch` 1.428, `polytune` 2.404, `tuner_engine` 2.084, `rfft` 1.000 |
| NativeFX (OD/Gate/PEQ/Tape/Plate/Shimmer) | 5.608 | |
| Moduladores | 2.838 | |
| Cabinet IR | 3.116 | |
| Zoom effects (Pitch/Vibrato/RackComp/LoFi/Stone) | 8.280 | |
| Barber Pha | 1.748 | |

## 3. Uso dos efeitos nos 99 presets de fábrica

Nenhum modelo nativo/novo (waveod, Poly Whammy, Native OD/Stone/Barber/Zoom nativos, NAM A2) aparece nos 99 presets de fábrica — o banco é o stock e usa os modelos legados. Isso significa que remover modelos nativos **não quebra os presets de fábrica**; presets de usuário que usem esses modelos precisam de aviso/fallback.

Destaques de uso ativo no banco stock:
- **AMP**: 40 modelos usados; top: Acoustic Preamp 1 (11), Glacian Clean (8), Tweed Lux (5), Jazz Clean (5), Marshell 50/800/Emperor Clean/Voxy 30HW TB (4 cada).
- **NR**: Fast Gate 94, Smart Gate 2.
- **REVB**: Hall 43, Room 11, Spring 12, Plate 10; Shimmer stock 2.
- **DLY**: Analog Eko 15, Recaller 7, Ping Pong/Mag Eko/Vintage Rack/Sweetie 4 cada.
- **FX2 stock**: FET Boost 8, Screamood 7, AC Sim 6, Enhancer 3; Green Drive 2, Smooth Dist 2, Bend Fuzz 2, Big Pie 2, Harmony 2.
- **FX1 stock**: Squeezer 9, Comprosso 8, FET Boost 7, Enhancer 3, Zen Garden 2, Fast Gate 2.
- **FX3 stock**: Liquid C 8, Aozora Chorus 5, Satisfaction 4, Helicopter 3, 90 Phaser 2.

## 4. Benchmark host (x86, ns por frame de 64 amostras; relativo — não é o M7)

Rodado com `Tools/bench/bench_effects.py --frames 300` (harness corrigido para incluir os 6 drives waveod):

| Efeito | O2 | O3 | O3+FMA | Leitura |
|---|---:|---:|---:|---|
| Poly Whammy (+12 st) | 19.193 | 19.200 | **16.095** | referência pesada |
| Poly Whammy (+24 st) | 36.974 | 37.129 | **30.457** | ~1,9× o +12 st |
| NAM A2 Lite C8 | 12.286 | 12.267 | **12.027** | pesado, esperado |
| Waveod Treble Ckt | 64.353 | 54.053 | **52.618** | **~3,3× Poly Whammy +12** |
| Waveod Fuzz Ckt | 31.195 | 23.889 | **22.672** | ~1,4× Poly Whammy +12 |
| Waveod Morning Glory | 22.275 | 16.091 | **15.415** | parecido com Poly Whammy +12 |
| Waveod RAT Ckt | 14.678 | 12.912 | **11.181** | ok |
| Waveod Muff Lite | 10.640 | 7.916 | **7.866** | ok |
| Waveod TS808 Ckt | 9.142 | 8.388 | **8.289** | ok |
| Barber Pha | 5.270 | 5.288 | **4.269** | médio |
| Native Plate/Shimmer | ~3.800 | ~3.500 | **~3.100** | médio |
| Zoom Pitch SHFT | 1.150 | 1.146 | **962** | leve |
| Zoom Vibrato | 1.639 | 1.652 | **1.419** | leve |
| Zoom RackComp | 1.185 | 1.197 | **1.056** | leve |
| Zoom LoFi Delay | 1.626 | 1.629 | **1.374** | leve |
| Stone Pha | 1.379 | 1.477 | **1.639** | leve |
| Native OD / Gate / PEQ / Tape | 0,6–1,9 µs | — | — | leves |

Atenção: no host os waveod foram compilados com `-O3`/FMA; no firmware eles estão em `-Os` (exceto Poly Whammy/NAM/YIN em `-O3`), então a diferença de CPU no M7 pode ser ainda pior para Treble/Fuzz. Confirmar na pedal com `DSP_PROFILE_SLOTS=1` (patches P1/P2 e waveod) antes de decidir.

## 5. Redundância por função (candidatos a enxugar)

| Grupo | Modelos que se sobrepõem | Situação |
|---|---|---|
| Fuzz | **Round Fuzz nativo** × Face Fuzz/Bend Fuzz stock | Fuzz nativo é pesado e duplica timbre stock; **corte Tier A** libera 7,84 KB |
| Muff | **Dark Muff Lite nativo** × Big Pie stock | idem; **corte Tier A** libera 6,22 KB |
| TS/Overdrive | **Green Drive/TS808 nativo** × Green Drive/Screamood/Blues Butter/Zen stock + Native OD | **Tier B**: libera 5,63 KB |
| Treble/Fuzz | **Treble Boost nativo** (único, mas 52,6 µs/frame) | manter só se perfil na pedal confirmar; senão otimizar ou cortar (6,17 KB) |
| Phasers | Stone Pha/Barber Pha nativos × 90 Phaser/Green Phaser stock | pequenos (1,4–1,8 KB cada); cortar pelo menos um se precisar |
| Vibrato | Zoom Vibrato × Grand Vibrato/Detune stock | 1,42 KB; candidato a corte de menu/código |
| Compressores | Zoom RackComp × Comprosso/Squeezer stock | 1,03 KB; baixo custo, manter se útil |
| Pitch | Poly Whammy × Zoom Pitch Shift × Pitch Shift stock × Octa/Harmony/Classic PS | Poly Whammy é o pesado e único polifônico; Zoom Pitch é leve (0,96 µs) e útil como alternativa econômica |
| Delays | Dual Tape/Lo-Fi nativos × 17 delays stock (Sweetie/Analog/Tube/Lofi Eko…) | Lo-Fi 2,37 KB, Dual Tape dentro de `native_fx_engines`; função já coberta por stock |
| Reverbs | FDN Plate/Shimmer × Plate/Shimmer/Cloud/Northstar stock | dentro de `native_fx_engines` (5,6 KB somados); sobreposição grande |

### Proposta de corte faseado
- **Tier A (recomendado para começar)**: remover **Round Fuzz** e **Dark Muff Lite** do build nativo → **~14 KB de ROM do DSP** + corta dois efeitos pesados; mantém Morning Glory, RAT, Treble, TS808.
- **Tier B (se precisar de mais folga)**: remover **Green Drive/TS808 nativo** (~5,6 KB) e/ou **Stone Pha + Zoom Vibrato** (~2,8 KB) e/ou **Zoom RackComp** (~1 KB).
- **Manter**: Morning Glory (único, 5,8 KB), Rodent Dist (RAT, 9,9 KB), Poly Whammy, tuner.
- Presets de fábrica não usam nenhum desses modelos nativos; presets de usuário antigos que referenciem um modelo removido precisam de fallback documentado (mapear para o primeiro modelo da categoria).

## 6. Poly Whammy — onde dá para melhorar

Números atuais: 7,3 KB de código, **16,4 KB de DTCM** (`g_pw_dtcm_time` 8 KB + `g_pw_dtcm_freq` 8 KB), 61,2 KB de SDRAM (estado FX3), host +12 st 16,1 µs / +24 st 30,5 µs por frame; comentários do código estimam ~10–14% de CPU no M7 para -48..+12 st e ~22% em +24 st (confirmar na pedal com o perfilador).

Oportunidades, em ordem de menor risco:
1. **Cortar o custo de `atan2f` no stage 1**: hoje cada pico (até 128) calcula 3 `pw_fast_atan2f` (fase atual, anterior da análise e anterior da síntese). Guardar as fases anteriores em SDRAM/DTCM evita 2/3 desses cálculos; deve reduzir o pico em trechos com muitos harmônicos.
2. **Revisar os 16 KB de scratch DTCM**: Stage 0 e Stage 1 usam `fft_time` + `fft_freq` em momentos separados. Se o CMSIS `arm_rfft_fast_f32` aceitar buffer único (ou um buffer compartilhado com cópia controlada), libera até **8 KB de DTCM** — excelente para NAM/outros estados. Medir o custo/benefício antes.
3. **Contadores de posição `int64_t`**: no M7 são operações de 64 bits em software; migrar para `int32_t` com aritmética modular/wrap-safe pode economizar ciclos no caminho por amostra (o resampler roda 64 pares por bloco).
4. **Modo ECO opcional** (parâmetro/when needed): limitar o número de picos ou usar hop maior em +13..+24 st; não altera o modo padrão.
5. Eliminar a entrada duplicada de Poly Whammy em FX3 (economia de menu, não de ROM; o código é compartilhado).

## 7. Próximos passos propostos

1. **Build 021 — Enxugamento Fase A + Poly Whammy**:
   - remover Tier A (Round Fuzz + Dark Muff Lite) e, se aprovado, Tier B;
   - otimizações 1 e 3 do Poly Whammy (medição antes/depois no perfilador da pedal);
   - atualizar todas as tabelas (`waveod_drive`, registry, SyncTab, defaults, MIDI, entradas de menu) com guardas de regressão;
   - meta: liberar **14–20 KB de ROM do DSP** e manter boot/legacy 100%.
2. **Build 022 — NAM A2-Lite/SlimmableContainer + TONE3000**:
   - `nam_tool.py` aceitar `SlimmableContainer`;
   - engine A2-Lite no DSP usando a folga liberada;
   - upload/USB e validação de CPU/RAM.
3. **Paralelo**: perfil real na pedal (`DSP_PROFILE_SLOTS=1`) com patches P0..P7 + waveod para substituir as estimativas host por números do M7.

Ferramentas alteradas nesta análise: `Tools/bench/bench_effects.py` e `Tools/bench/bench_native_fx.c` (agora incluem os 6 drives waveod no harness host).
