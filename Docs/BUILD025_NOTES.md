# Build 025 — NAM v0.7 / SlimmableContainer definitivo + performance B023 + WORSHIP

## Objetivo
Resolver de vez o suporte a NAM no Ampero+ (firmware Champs Lab), aceitando os arquivos `.nam`
modernos do TONE3000/NAM v0.7 que antes falhavam no conversor (`SlimmableContainer`, 23 camadas,
kernels variáveis, head Conv1D) e mantendo o motor leve para a pedal.

## O que foi corrigido/adicionado
- **`Tools/nam_tool.py`**:
  - Suporte a `SlimmableContainer`: escolhe automaticamente o maior submodelo que cabe no
    MainDSP (para os packs TONE3000 atuais é o submodelo `max_value=0.5`, 1.870 pesos, ring
    39.552 floats). `--slim <max_value>` força um submodelo específico e `inspect` mostra os
    disponíveis e o custo estimado.
  - Suporte a NAM v0.7 WaveNet: `kernel_sizes` por camada (até 16), `activation` por camada,
    `gating_mode` (`none`/`gated`/`blended`), `head` aninhado com `kernel_size` até 16,
    `head1x1.out_channels`, `groups_input_mixin=1` e `head_scale` no peso final.
  - Formato `.nama2` **v2**: header 824 bytes (72 + 4 × 188), descritor de array com 24
    dilations/kernels/ativações/gating/slopes, limite de 15.900 pesos, ring pool de 40.960
    floats (160 KiB). Modelos `.nama2` v1 antigos precisam ser reconvertidos/re-enviados.
- **`Components/Effects/nam_a2_engine.c` / `.h` / `nam_a2_format.h`**:
  - Motor nativo com até 24 camadas por array, kernel de camada até 16, kernel de head até 16,
    ativação/gating por camada, Conv1D de head com histórico causal e carry de head entre arrays.
  - `layer1x1.active=false` agora usa residual identidade (semântica NAM v0.7).
  - Arena SDRAM de 256 KiB: `ring_pool` cresceu para 160 KiB e o staging de upload (32 KiB)
    compartilha a mesma memória (o blob é consumido antes de o ring pool ser zerado).
  - Funções frias (load/CRC/plano de ring/glue de upload/BIQUAD de knobs) compiladas em `-Os`;
    o núcleo de áudio (`run_wavenet_core`) segue em `-O3`. Resultado: DSP `FIRMWARE_ROM`
    **142.464 / 144.384 B (98,67%)**, com folga de 1.920 B.
  - Correção pós-revisão: `next_pow2` sem teto de 4096 (K=16 × dilation=512 agora aloca ring 8192),
    validação de encadeamento entre arrays (`input_size == channels` anterior e head input ==
    `head_size` anterior) e pré-validação no MCU de pesos/CRC/payload/ring com os helpers
    compartilhados de `nam_a2_format.h` antes de gravar o Flash. Se o commit do DSP falhar,
    o modelo é invalidado (passthrough) e o slot não fica marcado como carregado.
- **Validação contra o renderer oficial NAM**:
  - Modelos reais SlimmableContainer (`Clean Eubank.nam`, `FNDR BFDRI VB Clean BAL2 CAB.nam`,
    `TRCRS_ER30_KLN.nam`, `FNDR_DUOVERB.nam`) convertidos para `.nama2` e renderizados no
    harness C contra o `core_render.exe` oficial: ESR de cauda ~1,7e-7 (Clean Eubank) até
    ~1,6e-4 (TRCRS, alta taxa de loop), sem divergência de layout.
  - Lote local: 52/52 arquivos NAM utilizáveis (todos os SlimmableContainer + Nano500 +
    Ruby/Champs Lite) convertem; apenas os WaveNet full-size de 13.802 pesos / 110.592 floats
    de ring (~236% de CPU) são corretamente rejeitados por não caberem no hardware.
- **`Tools/tests/test_nam_a2.py`**: novos testes de SlimmableContainer (seleção e paridade
  C×Python do submodelo de 23 camadas) e de WaveNet v0.7 (kernels/ativações/gating mistos,
  head Conv1D, layer1x1 inativo, multi-array com head carry, ring K=16/D=512 e rejeição de
  multi-array inconsistente). Suíte host: **72/72 OK**.

## Versão / binários
- **`V2.2 Ampero+ ChampsLab B025`**
- Testes host: **72/72 OK** (inclui NAM v2 + SlimmableContainer + ring 8192 + guarda B024).
- Build limpo: **0 warnings / 0 erros**.
- DSP `FIRMWARE_ROM`: 142.464 / 144.384 B (98,67%); `FIRMWARE_RAM`: 85.304 / 89.088 B (95,75%).
- MCU `FIRMWARE_ROM`: 323.420 / 325.888 B (99,24%); `FIRMWARE_RAM`: 104.308 / 110.592 B (94,32%).
- `Ampero_Plus_Worship_Build025.bin` — 7.880.200 bytes — SHA-256 `298c688c6800a762388183745f4de64ae9e017ed234536b071bfa00195848f4e`
- `Ampero_Plus_ChampsLab_Build025.bin` — 7.880.200 bytes — SHA-256 `772aade8fa6df7d731643001330fc548ec93a2fcb03363bc6fe70256ce9c3aa6`
- Publicados no GitHub Release `v2.2-b025-worship`.

## Uso rápido NAM
```bash
python3 Tools/nam_tool.py inspect "meu_modelo.nam"
python3 Tools/nam_tool.py convert "meu_modelo.nam" -o "meu_modelo.nama2" --name "Meu Amp"
python3 Tools/nam_tool.py upload "meu_modelo.nam" --slot 0 --name "Meu Amp"
```
- Em `SlimmableContainer`, o padrão escolhe o maior submodelo que cabe (0.5 nos packs TONE3000
  atuais, ~40% de carga estática estimada no MainDSP). Use `--slim 0.5` para forçar.
- Após atualizar para o B025, **re-envie os modelos NAM** (o formato `.nama2` mudou para v2).
