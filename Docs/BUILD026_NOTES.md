# Build 026 — Hotfix definitivo do assert `AlgorNumberToEncode` (linha 433)

## Sintoma
Pedal voltou a mostrar `Record the error and restart` com:
- `error code: AlgorNumber < Encode_AlgorCun[Paratype]`
- `ErrorFile: ..\..\Drivers\audio\AlgorEncodeNumber.c`
- `ErrorLine: 433`
- fundo no preset stock **P01-1 / “WelcomeToAmpero”**, cena S1.

## Causa
O Build 024 blindou apenas o `SavePara()` e o `SetSlotCategory()`. O assert
`AlgorNumberToEncode(Paratype, algorNumber, ...)` continuava ativo em **outros
chamadores** do firmware:
- exportação de preset/estado atual para o PC Editor (`Upload_Preset_Data` / `UploadUseData`);
- alvos de EXP (`ReturnEXPControlAlgorTarget`, `send_pedal_algo_target_to_pc`,
  leitura/escrita de `EXP*_TARGET*`);
- Quick Access knobs (`ReturnKnobControl`) e `SetAlgor` ao atualizar alvos de EXP/knob;
- `SavePara`/`DefaultPresetPara` originais.
Esses caminhos podiam receber um slot remapeado (Any-Effect / WORSHIP) ou um valor
fora da faixa `Encode_AlgorCun[Paratype]` e derrubar a pedal no assert.

## Correção
- `MainMCU/Audio/algorithm_id_map.c`:
  - `AlgorNumberToEncode()` e `AlgorEncodeToNumber()` agora são **bounds-safe**:
    verificam `Paratype < MAX_ALGOR_NUM`, `algorNumber < Encode_AlgorCun[Paratype]`,
    `algorEncode != NULL`, retornam `1` e escrevem `0` (unmapped) em vez de `_assert_`.
    Nenhum caminho de áudio/UI/PC Editor consegue mais disparar a tela de erro por esse assert.
  - `ReadParaSet()` em `MainMCU/Audio/audio.c` deixou de decrementar indefinidamente
    valores codificados inválidos (tenta até 16 passos e cai em `0`).
- Chamadores corrigidos para resolver **slot → categoria** antes de codificar
  (`GetSlotCategory`): exportação de preset/estado, EXP targets, Quick Access knobs,
  `AudioToMidi.c` e `MidiDeal.c`.
- Mantidas as proteções do Build 024 (`SavePara`/`SetSlotCategory`) e o NAM v0.7 /
  SlimmableContainer do Build 025.

## Versão / validação
- **`V2.2 Ampero+ ChampsLab B026`**
- Testes host: **73/73 OK** (72 anteriores + guarda estática do encode bounds-safe).
- Build limpo: **0 warnings / 0 erros**.
- DSP `FIRMWARE_ROM`: 142.464 / 144.384 B (98,67%); RAM 85.304 / 89.088 B (95,75%).
- MCU `FIRMWARE_ROM`: 323.420 / 325.888 B (99,24%); RAM 104.308 / 110.592 B (94,32%).
- `Ampero_Plus_Worship_Build026.bin` — 7.880.096 bytes — SHA-256 `d6e16c3796e6295548e1aae25e63371d3a898037dffbb2808392966ce2a2a99c`
- `Ampero_Plus_ChampsLab_Build026.bin` — 7.880.096 bytes — SHA-256 `05f0cb1c2dd2424b4a4cf732d909697533e30991432857c114b16d0a04e0357e`
- Release: `v2.2-b026-worship` (dois binários anexados).

## Observação na pedal
Se o erro aparecer **antes mesmo de atualizar para o B026**, confirme em
**Global › About** a versão instalada: builds anteriores ao B024/B026 ainda contêm o
assert. Depois de gravar o B026, o erro não deve mais ocorrer em nenhuma ação de
edição/salvamento/PC Editor/EXP/knob.
