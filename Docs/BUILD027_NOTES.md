# Build 027 — Hotfix PC Editor (sync/leitura de presets remapeados)

## Sintoma
No **Build 026**, a tela de assert da linha 433 sumiu, mas o **PC Editor não abria**
(ficava preso/caía durante o carregamento inicial ~16%), principalmente com o pack
WORSHIP ou com presets de usuário que usam **Any-Effect / slots remapeados**.

## Causa
`UploadUseData()` e `Upload_Preset_Data()` (respostas de leitura de preset/estado
para o PC Editor) ainda usavam o **índice do slot** como se fosse a **categoria** em
`GetPareNum()` / `JudgeSyncProc()`. Em preset remapeado (ex.: slot 0 = AMP), o modelo
pode ter ID maior que a tabela da categoria original (FX1) → leitura fora do limite /
laço de parâmetros inválido no MCU, travando o carregamento do PC Editor.
Além disso, `Upload_Preset_Data()` usava `GetSlotCategory()` do preset **vivo** em vez
do mapa `ext_slots` do preset sendo exportado.

## Correção
- `UploadUseData()` (preset atual): resolve `cat = GetSlotCategory(j)` e usa
  `GetPareNum(cat, model)` / `JudgeSyncProc(cat, model)` / model clampado.
- `Upload_Preset_Data()` (preset do banco): carrega o `PresetExtSlots_t` do preset
  exportado (`ReadFlashPresetExtSlots(patchNum, &sysex_ext)`) e usa
  `PresetExportCategory(ext, slot)` para EXP targets, Quick Access knobs, slots,
  `GetPareNum` e `JudgeSyncProc`.
- EXP/Quick Access exports inicializam `AlgorEncode[0] = 0` e clampam modelos
  inválidos; helpers bounds-safe do Build 026 continuam valendo.
- Nenhuma mudança de layout de preset, NAM ou áudio.

## Versão / validação
- **`V2.2 Ampero+ ChampsLab B027`**
- Testes host: **74/74 OK** (inclui guarda estática do export remapeado).
- Build limpo: **0 warnings / 0 erros**.
- DSP `FIRMWARE_ROM`: 142.464 / 144.384 B (98,67%); RAM 85.304 / 89.088 B (95,75%).
- MCU `FIRMWARE_ROM`: 323.548 / 325.888 B (99,28%); RAM 104.308 / 110.592 B (94,32%).
- `Ampero_Plus_Worship_Build027.bin` — 7.880.224 bytes — SHA-256 `d5180b0baaa36d85cb6eb0bcf565773fb8bcaf2e411d62d12c871a1acea0a58b`
- `Ampero_Plus_ChampsLab_Build027.bin` — 7.880.224 bytes — SHA-256 `effbdc9615f58d70e92ff11a37559d1f28e1ede0b14a4dca5990ad62ef4190e9`
- Release: `v2.2-b027-worship`.
