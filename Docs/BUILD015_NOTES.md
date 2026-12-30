# Champs Lab Build 015 — notas de release

Branch: `champs-lab-build013-rc` (base do B014, commit `94cacaf`). `main` intocada.

## Novidade: Polytune (6 cordas) + afinador monofônico até 25 Hz no MainDSP

O afinador deixa de depender apenas do comparador por pulsos do MCU (`PEAKTIME`/`tunerlib3.lib`) e passa a analisar o áudio digital de entrada no **MainDSP**, com o resultado enviado ao MCU por um novo comando SPI. O caminho stock continua existindo como fallback quando a tela do afinador não está aberta.

### Motor no MainDSP

- **Captura**: `TunerDspAudio()` recebe o áudio de entrada já com o ganho de entrada (`intput_audio_buff`), em blocos de 64 frames estéreo a 44,1 kHz, inclusive no modo **Mute** do afinador. O caminho de áudio só faz a decimação 44,1 → 22,05 kHz com half-band e enfileira amostras num ring buffer em SDRAM (~1 µs/bloco); nenhuma análise roda no ISR de áudio (PendSV).
- **Análise em background**: uma tarefa no **TMR2 a 1 ms, prioridade 7** (abaixo do PendSV de áudio, prioridade 5) drena o ring em blocos de 512 amostras a 22,05 kHz (~23 ms):
  - **Polytune**: pirâmide de half-bands até 2,756 / 1,378 / 689 Hz, FFT real de 256 pontos por tier e leitura do 2º parcial de cada corda (E2 A2 D3 G3 B3 E4), com mediana das últimas 64 leituras (0,74 s), `MIN_FRAMES=12`, piso de nível (-80 dBFS), `-30 dB` relativo à corda mais forte e teste de dispersão (15 cents na metade central). Código derivado do waveod (MIT, © 2026 Marcos Medeiros).
  - **YIN monofônico**: estimativa curta a 22,05 kHz (janela de 512, 52 Hz–1,1 kHz) e longa a 11,025 kHz (janela 890, períodos 14–441 → até **25 Hz**, cobre baixo de 5 cordas em B0). A leitura longa é usada abaixo de 54 Hz e para desambiguar oitava em notas baixas com fundamental fraca.
  - **Lógica de exibição**: mesma histerese do waveod — uma nota precisa de 2 estimativas para trocar, `clarity ≥ 0,80`, suavização de 35% nos cents enquanto a nota se mantém, apagamento após ~414 ms sem pitch claro; visão de 6 cordas entra após 3 estimativas sem pitch claro com pelo menos 2 cordas graves soando e sai após 3 estimativas com menos de 2.
- **Estado**: ~32,7 KB em SDRAM (`TUNER_WORK_SDRAM`, NOLOAD), incluindo buffers de FFT/PolyTune/YIN e o ring de 2.048 amostras (~93 ms). Buffers grandes de scratch foram movidos para a estrutura em SDRAM para caber na pilha de 2 KB do DSP (uso de pilha do caminho de análise < 300 B).
- **Troca de config**: `ADDR_TUNER_CONFIG` (`0x30010064`, enable + A4 em Hz) é aplicado por época no background; `ADDR_GET_TUNER` (`0x30010065`) devolve 17 bytes (nibbles no protocolo SPI de 96 bytes): `valid, note, octave, cents, strummed, str_valid[6], str_cents[6]`. Publicação/leitura usa seqlock (escritor único no TMR2, leitor no loop SPI do DSP).
- **Desempenho**: a análise roda a cada 512 amostras (23 ms), metade da taxa do waveod, reduzindo o custo dos dois YINs; com `-O3` nos quatro arquivos do tuner. O áudio continua tendo prioridade de interrupção sobre o tuning.

### MCU / UI

- Novo cliente `MainMCU/Audio/tuner_dsp.c/.h`: envia enable/A4 ao abrir/fechar a tela, reenvia config ao mudar a referência (432–447 Hz) e faz polling do resultado a cada **50 ms**.
- Enquanto a tela do afinador está aberta, o `Tuner()` stock (comparador/pulsos) é suprimido no timer do MCU; ao sair, o fluxo stock volta a rodar.
- **Visão de 6 cordas**: quando o DSP sinaliza `strummed`, a tela esconde a nota grande/ícone OK e desenha no painel do afinador (~500×182 px) as seis linhas E2 A2 D3 G3 B3 E4, com marca por corda (verde dentro de ±3 cents com histerese até ±6, ciano até ±20, azul acima), linha central e valor em cents. O desenho é incremental (só a corda que mudou é redesenhada) e é restaurado no `WM_PAINT`.
- **Nota única**: continua usando a nota grande + sustenido + agulha de 21 segmentos; o resultado do DSP é mapeado para `HardwareParamter.Tuner` (`PitchName`, `Sharp`, `OffsetTarget`, `Flag`), preservando `GetTunerNote/Sharp/Offset` e o MIDI/saída de estado existentes. O campo `PitchName` agora é a letra-base (A–G) e `Sharp` indica o sustenido.
- O modo do afinador (Mute / Thru / Bypass), a referência A4 e o layout dos controles inferiores não mudaram. O áudio de entrada continua sendo capturado mesmo em Mute.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Mini_ChampsLab_Build015.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Mini_ChampsLab_Build015.bin`
- Tamanho: **7.893.960 bytes**
- SHA-256: **`91551caeefb31186f5451d7c9100869095f20f576cfd985a7b9dec55b7452831`**
- Identificação na pedal: **V2.2 ChampsLab B015** (splash + Global > About)
- Build limpo: **0 warnings / 0 erros**; testes host: **53/53 OK**.

## Orçamento de memória (DSP/MCU)

| Região | Usado | Limite | Uso | Folga |
|---|---:|---:|---:|---:|
| MainDSP `FIRMWARE_ROM` (ITCM) | 157.296 B | 195.584 B | 80,42% | ~38,3 KB |
| MainDSP `FIRMWARE_RAM` (DTCM) | 85.304 B | 89.088 B | 95,75% | ~3,8 KB |
| MainDSP `TUNER_WORK_SDRAM` (SDRAM) | 33.432 B | — | NOLOAD | — |
| MainDSP `VOIDEO_SDRAM` | 2.628.864 B | 3.997.696 B | 65,76% | — |
| MainMCU ROM | 322.660 B | 325.888 B | 99,01% | ~3,2 KB |
| MainMCU RAM | 104.444 B | 110.592 B | 94,44% | ~6,1 KB |

## Testes host adicionados

- `Tools/tests/test_tuner_polytune.py`:
  - Compila o motor real (`tuner_engine.c`, `polytune.c`, `pitch.c`, `rfft.c`) com `-Wall -Wextra -Werror` e alimenta sinais sintéticos em blocos de 64 frames: A4 (440 Hz), E2 (82,4 Hz), B0 (30,87 Hz — valida o caminho longo até 25 Hz) e um strum sintético das 6 cordas com desvios conhecidos (-12, +3, +18, -7, +25, -20 cents), conferindo a visão de 6 cordas e os cents por corda.
  - Guardas estáticas de protocolo/arquitetura: endereços SPI iguais nos dois lados, tamanho de 17 bytes, handlers DSP/MCU, call site do áudio, timer TMR2 na prioridade 7, ausência de arrays grandes na pilha em `frame()` (scratch em `struct polytune`), seção SDRAM `TUNER_WORK_SDRAM`, arquivos nos `.uvprojx`, versão B015 e UI de 6 cordas.
  - Verifica também a correção do `memcpy` dos bins anteriores do Polytune (`sizeof(p->fX)`).

## Checklist rápido na pedal

1. Gravar B015 e conferir splash **V2.2 ChampsLab B015**.
2. Abrir o afinador (mesmo no modo **Mute**, que é o padrão) e tocar uma corda isolada: deve aparecer a nota grande (C, C#…) com agulha e, se estiver perto, o OK; a resposta deve ser fluida (poll 50 ms).
3. Tocar um **acorde/strum** com as 6 cordas soltas: a tela deve trocar para a visão de 6 linhas (E2 A2 D3 G3 B3 E4), com marcador verde nas cordas afinadas e cinza/“--” nas que não soam.
4. Voltar a tocar uma corda isolada: a tela deve voltar para a nota única/agulha (histerese de ~70 ms).
5. Testar corda grave (E2) e, se tiver baixo de 5 cordas, B0 (30,87 Hz): a nota deve aparecer em ~0,4 s (caminho longo do YIN).
6. Ajustar A4 em 432–447 Hz: a leitura deve recalcular e continuar coerente.
7. Testar os modos Mute / Thru / Bypass e o botão Back; voltar ao afinador outra vez.
8. Regressão de áudio/efeitos: o som não deve apresentar falhas nem estouros ao abrir/tocar/fechar o afinador, inclusive com preset carregado; snapshots/presets intactos.

## Riscos/observações

- A análise do tuner consome CPU extra apenas enquanto a tela do afinador está aberta; o TMR2 roda abaixo do ISR de áudio, então o deadline do áudio é preservado, mas em presets muito pesados no modo **Thru** o medidor de carga pode subir durante o tuning. Em caso de overrun, a UI continua responsiva (o áudio tem prioridade).
- O MCU está com **99,01% de ROM** (~3,2 KB livres); futuras melhorias de UI podem exigir enxugar strings/código ou ampliar a região. O `FIRMWARE_RAM` do DSP tem ~3,8 KB livres; o estado do tuner foi para SDRAM justamente para não consumir esse espaço.
- A primeira leitura após abrir o afinador ou trocar A4 leva ~50 ms (poll) + ~0,1–0,4 s de histórico para a visão de 6 cordas; é esperado.
- O código derivado do waveod (Polytune/YIN/FFT/half-band) mantém a atribuição MIT (© 2026 Marcos Medeiros). O estado do Polytune usa buffers de scratch na própria estrutura para respeitar a pilha de 2 KB do MainDSP.
- O afinador stock por comparador deixa de atualizar `HardwareParamter.Tuner` enquanto a tela está aberta (o DSP passa a ser a fonte); fora da tela, o comportamento stock permanece.
