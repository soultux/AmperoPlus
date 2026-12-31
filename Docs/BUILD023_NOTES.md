# Champs Lab Build 023 — Performance: Morning Glory (sem picos), TS808 e Poly Whammy

Branch: `champs-lab-build013-rc` (base do B022, commit `04523c9`). `main` intocada.

## Morning Glory — pico de DSP ao manusear knobs

- Causa: `native_fx_poll_all()` roda dentro do `msg_process_task()` no mesmo PendSV do áudio; cada mudança de knob chamava `build()` completo (3 `dk_build` + `dk_tab_build` de 512 pontos) **em um único bloco de áudio**, gerando os picos no medidor.
- Correção:
  - **Debounce de 3 blocos** (~4 ms) até o knob parar de mudar;
  - rebuild **espalhado por ~11 blocos** (~16 ms): `dk_build` de um estágio por bloco + tabela S2 em chunks de 64 pontos + publicação no final;
  - durante o rebuild o áudio continua usando o conjunto anterior (double-buffer), sem pico e sem corte;
  - se o knob voltar a mexer no meio, o rebuild é abortado e recomeça após estabilizar.
- O som e a tabela gerada são os mesmos (mesma sequência Newton); `MORNING_OK` valida que o poll incremental publica os knobs assentados.

## TS808 (Green Drive) — caminho de áudio otimizado

- `green_drive.c` reescrito no mesmo padrão do Morning Glory: estágios S1/S2 e cadeia 2x/4x half-band **inline**, leitura direta da tabela de diodos, sem callbacks por amostra; compilado com **`-O3`**.
- Saída conferida contra o original: diferença máxima **5,4e-8** (mesmo modelo).
- Host (x86 relativo): ~12,0 µs → ~10,0 µs/frame no harness direto; no `bench_native_fx` ~5,95 µs/frame. Na pedal o ganho tende a ser maior pela eliminação de chamadas por amostra e pelo `-O3` (mesmo efeito observado no Morning Glory).

## Poly Whammy — FFT própria em DTCM (principal corte)

- Substituído o `arm_rfft_fast_f32`/CMSIS (que lia ~19,6 KB de tabelas de twiddle + bit-reversal **em SDRAM** a cada FFT, poluindo o D-cache de 32 KB) por uma **FFT real 2048 in-place** com núcleo complexo radix-4 de 1024 pontos:
  - buffer único de FFT de 8 KB + tabela de twiddles `W_2048^k` de 8 KB, **ambos em DTCM zero-wait**;
  - sem tabela de bit-reversal (permutação base-4 analítica);
  - sem escrita/leitura de espectro em SDRAM fora do necessário (o buffer faz forward/unpack e inverse/pack no lugar).
- Mantido o layout empacotado e o comportamento: os testes DSP do Poly Whammy passam com os mesmos resultados (latência de uníssono 679 amostras / 15,40 ms; senoides, acordes, sweep/dive e duas instâncias).
- Mantidas as melhorias do B022: sem `syn_buf`, metadados compactos de picos, fases anteriores reaproveitadas e hop adaptativo para downshifts.
- Host (x86 relativo, FFT própria vs FFT genérica do harness): +12 st ~17,6 → ~10,3 µs/frame (~1,7x); +24 st ~32,9 → ~17,8 µs/frame (~1,85x). Na pedal o corte deve ser maior por sair das tabelas SDRAM.

## ROM / RAM
- `dk_build` (método DK) foi movido para um único `waveod_dk.c` compartilhado (-Os), em vez de ser emitido dentro de cada um dos 4 drives waveod — liberou espaço para o TS808 -O3 e a FFT própria.
- DSP `FIRMWARE_ROM`: **142.512 / 144.384 B (98,70%)** — 1.872 B livres.
- DSP `FIRMWARE_RAM`: 85.312 / 89.088 B (95,76%).
- MCU `FIRMWARE_ROM`: 322.780 / 325.888 B (99,05%).
- Testes host: **60/60 OK** (1 skip de ambiente); build limpo: **0 warnings / 0 erros**.

## Versão e binário
- **`V2.2 Ampero+ ChampsLab B023`**
- Arquivo: `Tools/Output/Ampero_Plus_ChampsLab_Build023.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Plus_ChampsLab_Build023.bin`
- Tamanho: **7.879.464 bytes**
- SHA-256: **`82feb8058834705f48bef3d86e16f82788440d3c957e22befa14638840199a64`**

## Checklist rápido
1. Gravar o B023; confirmar boot e versão `V2.2 Ampero+ ChampsLab B023`.
2. Morning Glory: girar Drive/Tone/Level/Hi Cut e observar o medidor — não deve mais dar picos grandes; conferir o som dos knobs após ~20 ms.
3. Poly Whammy: medir carga em +12 e +24 (e -12); conferir afinação/acordes e latência.
4. TS808: medir carga e conferir o som (Drive/Tone/Level) contra o B022.
5. Regressão: Detune stock, Polytune, presets de fábrica, snapshots ciano e LEDs azul/ciano.
