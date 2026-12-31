# Build 024 — Hotfix: assert ao salvar preset (`AlgorNumberToEncode`)

## Erro relatado
Tela `Record the error and restart` com:
- `error code: AlgorNumber < Encode_AlgorCun[Paratype]`
- arquivo `..\..\Drivers\audio\AlgorEncodeNumber.c`, linha `433`.

## Causa
`AlgorNumberToEncode()` é chamado por `SavePara()` para converter cada `LoadAlgorNum[i]` no PC-encode de 16 bits do `PresetPara_t`. Havia dois caminhos para chegar ao assert:

1. **Sentinel `0xFFFF` preso no slot**: `SetSlotCategory()` grava `LoadAlgorNum[slot] = 0xFFFF` para forçar o `SetAlgor()` a reconfigurar o modelo. Se o `SetAlgor()` retornava cedo (guarda de conflito legacy), o sentinel **ficava no preset vivo**; ao salvar, `AlgorNumberToEncode(i, 0xFFFF)` disparava o assert.
2. **ID fora da faixa da categoria**: `SavePara()` só zerava `safe_id` quando a categoria do slot era diferente do índice do slot; não conferia `safe_id < AudioAlgorCun[cat]` para slots não remapeados (preset antigo/corrompido ou estado transitório). Os slots 9..11 (DRUM/LOOP/TUNER) também não eram forçados a 0.

## Correção
- `SavePara()` agora sanitiza **todos** os slots antes de `AlgorNumberToEncode()`:
  - slot remapeado (`GetSlotCategory(i) != i`) → `safe_id = 0`;
  - `safe_id >= AudioAlgorCun[cat]` → `safe_id = 0` (fallback seguro para o primeiro modelo da categoria);
  - slots 9..11 (DRUM/LOOP/TUNER) → `safe_id = 0`.
- `SetSlotCategory()`: se `SetAlgor()` recusar o modelo (`LoadAlgorNum[slot]` continuar `0xFFFF`), restaura `prev_id`, `s_cur_ext_slots` (categoria/efeito/flags) e devolve `0` para a UI mostrar o erro em vez de deixar o preset inválido.
- Nenhuma mudança de performance/som/presets; apenas robustez de edição/salvamento.

## Versão / binários
- **`V2.2 Ampero+ ChampsLab B024`**
- Testes host: **68/68 OK** (inclui guarda B024).
- Build limpo: **0 warnings / 0 erros**.
- DSP `FIRMWARE_ROM`: 142.512 / 144.384 B; MCU `FIRMWARE_ROM`: 322.908 / 325.888 B.
- `Ampero_Plus_Worship_Build024.bin` — 7.879.672 bytes — SHA-256 `80f42c0a23ac7a6df5cc063441e7e83c2250628c2b70642eb6b656b0e4746681`
- `Ampero_Plus_ChampsLab_Build024.bin` — 7.879.672 bytes — SHA-256 `c0ba4a09001a2b9f76ca5d4e687fefb6846964abda75066b7ac9bf9dd96175ff`
- Publicados no GitHub Release `v2.2-b024-worship`.
