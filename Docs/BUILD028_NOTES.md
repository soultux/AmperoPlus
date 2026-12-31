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
    restaura o default stock/OFF (EQ customizado do usuário é preservado).
- **Infraestrutura genérica preservada** (não é WORSHIP): `snapshot_load_for_preset` e
  `ReadParaSet` continuam aceitando snapshots/ext-slots no tail do SysBank de fábrica
  (o banco stock deixa esse tail vazio, então cai no fallback normal), e
  `ReadFlashPresetSnapshots/ExtSlots/Modulators` + `FLASH_SYS_BANK_*_OFFSET` continuam
  disponíveis para futuros bancos de fábrica com cenas/mapas/moduladores. Apenas o pacote
  WORSHIP e o contorno/migração de Global EQ WORSHIP foram removidos.
- Todas as outras melhorias preservadas: snapshots/ext-slots/moduladores (inclusive tail
  de fábrica genérico), NAM v0.7/SlimmableContainer, performance B022/B023, hotfixes B024–B027.

## Versão / validação
- **`V2.2 Ampero+ ChampsLab B028`** (versão única; binário stock).
- Testes host: **69/69 OK** (75 anteriores − 7 do Worship + guarda de reversão).
- Build limpo: **0 warnings / 0 erros**.
- DSP `FIRMWARE_ROM`: 142.464 / 144.384 B (98,67%); RAM 85.304 / 89.088 B (95,75%).
- MCU `FIRMWARE_ROM`: 324.508 / 325.888 B (99,58%); RAM 104.308 / 110.592 B (94,32%).
- `Ampero_Plus_ChampsLab_Build028.bin` — 7.881.200 bytes — SHA-256 `7c8f162f4c240cc21b6b8da4fb514883a215bae8456a327eb10eecc928c943b1`
- Release único: `v2.2-b028` (binário stock, sem WORSHIP).
