# Build 028 — PC Editor stock-compatible + WORSHIP removido

## Parte 1 — PC Editor stock-compatible
- Sintoma: no B027 o PC Editor ainda não abria/listava parâmetros porque o editor stock
  Hotone só conhece as tabelas originais V2.2; efeitos nativos novos, NAM e slots
  remapeados Any-Effect exportavam IDs que o editor não mapeia.
- Correção:
  - `PcEditorCompatibleModel(slot, category, model)` (`MainMCU/Audio/audio.c`): mantém o
    modelo real apenas quando o slot usa a categoria stock e o modelo está na faixa original
    V2.2 (FX1/FX2/AMP=60, NR=2, CAB=70, EQ=7, FX3=30, DLY=17, REVB=11); senão retorna o
    modelo 0 (placeholder stock do slot).
  - `Upload_Preset_Data`, `UploadUseData`, respostas EXP/Quick Access, `AudioToMidi.c` e
    `SysExRequestDeal` usam sempre o encode stock-compatible por slot; slots placeholder
    enviam parâmetros default do modelo 0. O preset real na pedal não é alterado.
  - Cobre o preset stock **Deluxe Organ** (export stock válido) e mantém B024–B027.
  - Limitação conhecida: no PC Editor, slots custom/remapados aparecem como efeito stock
    placeholder (modelo 0); a edição real desses slots continua na UI da pedal.

## Parte 2 — WORSHIP revertido por completo
- Removidos: `Tools/worship/`, `Tools/worship_presets.py`,
  `Tools/tests/test_worship_presets.py`, `Docs/WORSHIP_PACK.md`,
  `Docs/WORSHIP_BUILD023_NOTES.md` e o pacote/binário WORSHIP (release único agora é o
  binário stock `Ampero_Plus_ChampsLab_Build028.bin`).
- `MainMCU/Audio/Algorithm/GlobalEQ/global_eq_parameters.c`: restaurado o default stock
  `Global_EQ_Def_Value` (contorno flat/utilitário original).
- `MainMCU/Audio/audio.c`:
  - removido `WorshipGlobalEQMigrate`; `DefaultGlobalPara` volta a `EQ_ONOFF = 0`;
  - adicionada reversão única: se a pedal ainda tiver exatamente o contorno WORSHIP salvo,
    restaura o default stock/OFF (EQ customizado do usuário é preservado);
  - `snapshot_load_for_preset` e `ReadParaSet` voltam a ler snapshots/ext-slots somente do
    banco do usuário (sem tail de fábrica do SysBank).
- `Drivers/FlexSPI/FlashDataProcess.c`: `ReadFlashPresetSnapshots`,
  `ReadFlashPresetExtSlots` e `ReadFlashPresetModulators` voltam ao comportamento stock
  (sem offsets de tail WORSHIP no SysBank).
- `MainMCU/Config/FlashSpaceConfig.h`: removidos `FLASH_SYS_BANK_*_OFFSET` e asserts.
- Todas as outras melhorias preservadas: snapshots/ext-slots/moduladores para presets do
  usuário, NAM v0.7/SlimmableContainer, performance B022/B023, hotfixes B024–B027.

## Versão / validação
- **`V2.2 Ampero+ ChampsLab B028`** (versão única; binário stock).
- Testes host: **69/69 OK** (75 anteriores − 7 do Worship + guarda de reversão).
- Build limpo: **0 warnings / 0 erros**.
- DSP `FIRMWARE_ROM`: 142.464 / 144.384 B (98,67%); RAM 85.304 / 89.088 B (95,75%).
- MCU `FIRMWARE_ROM`: 324.444 / 325.888 B (99,56%); RAM 104.308 / 110.592 B (94,32%).
- `Ampero_Plus_ChampsLab_Build028.bin` — 7.881.136 bytes — SHA-256 `28554d73fed995f0a12627f4e559fdef5ef657dc9d6141a353fc8aaf52dc4302`
- Release único: `v2.2-b028` (binário stock, sem WORSHIP).
