# Solicitação de firmware — PC Link v2

**Para:** desenvolvedor do firmware Ampero+ ChampsLab (MainMCU / MainDSP)  
**De:** equipe do PC Editor **Ampero+ Studio**  
**Assunto:** expor via USB MIDI 100% dos recursos do firmware que hoje não têm caminho de leitura/escrita pelo PC  
**Alvo de referência:** Build 027 (`b474dc2`) — mas o pedido vale para builds seguintes (incluindo correção do export do Build 028)  
**Versão deste documento:** 1.0

---

## 1. Resumo executivo

O **Ampero+ Studio** já cobre o preset base (920 B), edição ao vivo, salvar/carregar, NAM (upload/lista/delete), Sound Clone (upload/rename/delete), IRs (upload/rename/delete), backup/restore e leitura de globais. O que falta para dizer que **100% dos recursos do firmware estão disponíveis via PC** não é interface: é **protocolo**.

Os dados que o pedal guarda ou controla e que hoje **não têm leitura/escrita pelo PC** são, principalmente:

1. **Snapshots S1–S4** (`PresetSnapshots_t`, 1.172 B por preset) — o PC só tem recall via CC 92.
2. **Moduladores 4×4** (`PresetModulators_t`, 312 B por preset) — sem leitura/escrita.
3. **Mapa Any-Effect / slots estendidos** (`PresetExtSlots_t`, 64 B por preset) — o PC não consegue ler a categoria/modelo reais de um bloco remapeado nem gravar um novo mapa.
4. **Globais completos** — o blob `MIDI_GLOBAL_DATA` tem colisões de índice (EQ × Looper FS, etc.), só algumas escritas existem e a maioria dos campos é somente leitura.
5. **Leitura de volta dos ativos** — o PC envia NAM/IR/Clone, mas não baixa o corpo de um NAM, IR ou Clone que já está no pedal (o backup de NAM depende do cofre local; IR/Clone em USB dependem de cache local).
6. **Calibração de EXP1/EXP2** (`EXPCalibration_t`) — sem leitura/escrita.
7. **Estado/telemetria de ferramentas** — afinador (resultado de 17 B já existe no DSP/MCU), status de drum/looper, snapshot ativo, geração do preset, etc.

### O que pedimos

Implementar no **MainMCU** um bloco de extensão SysEx aditivo, **PC Link v2**, em endereços novos (`0x00030000–0x0003005F`), reutilizando:

- o envelope SysEx atual (`F0 21 25 7F 4D 50 2D 32 … F7`, comandos `0x11`/`0x12`);
- as estruturas e validadores que já existem (`snapshot.h`, `modulators.h`, `ext_slots.h`, `champs_settings.h`, `GlobalPara_t`, `EXPCalibration_t`);
- as funções de flash existentes (`ReadFlashPresetSnapshots/ExtSlots/Modulators`, `ReadFlashNamA2Data`, `ReadFlashIRData`, `ReadFlashCloneData`);
- o buffer de staging já existente (`MidiIRPatchDataBuff`, ~17 KiB) para as escritas.

**Boa notícia:** o P0 (Snapshots + Moduladores + Any-Effect + Globais V2 + leitura de NAM/IR/Clone + calibração) é **quase todo no MainMCU**, **não muda layout de flash**, **não muda o protocolo stock** e **quase não toca no MainDSP**. Não é preciso criar novos recursos de áudio: é expor o que já existe.

### Prioridades

| Fase | Conteúdo | Resultado no PC |
| :--- | :--- | :--- |
| **P0 — obrigatório para “100%”** | Containers do preset (snapshots/ext/moduladores), leitura de ativos, globais V2 + calibração, estado do preset | Editor de cenas, editor de moduladores, Any-Effect livre por bloco, globais completos, backup/restore 100% fiel |
| **P1 — completo** | Bundle transacional de preset, status ao vivo (DSP load, tuner, drum, looper), trigger de modulador, estado de geração | Import/restore atômico e ferramentas de performance no PC |
| **P2 — opcional** | Caminho documentado de atualização de firmware (ou comandos de updater) | Atualização de firmware pelo próprio Ampero+ Studio |

---

## 2. O que já existe hoje (verificado no código)

| Recurso | Onde vive no firmware | O que o protocolo atual oferece |
| :--- | :--- | :--- |
| Preset base | `PresetPara_t` (556 B), `MainMCU/Config/config.h` | `MIDI_PRESENT_DATA` / `MIDI_RUNING_DATA` (wire 920 B), edição ao vivo (`U*`/`F*`), `CURRENT_*`, `SAVE_CTRL`, `UPATCH_NAME_1` |
| Snapshots | `PresetSnapshots_t` em `0x00798000` (user) e no tail do `SysBank` (`+0x10000`) | Apenas recall via **CC 92** (`0..3`, `126`, `127`); sem leitura nem escrita |
| Moduladores | `PresetModulators_t` em `0x007C1000` (user) e no tail do `SysBank` (`+0x34000`) | Nada via PC |
| Any-Effect | `PresetExtSlots_t` em `0x007B8000` (user) e no tail do `SysBank` (`+0x30000`) | Nada via PC; o export do Build 027 usa heurística de `encoded` e pode marcar `remap_uncertain` |
| Globais | `GlobalPara_t` (`FLASH_GLOAB_DATA`) + `ChampsSettings_t` (`0x007C0000`) + `EXPCalibration_t` | `MIDI_GLOBAL_DATA` (202 B) com colisões de índice; poucos setters SysEx; a maior parte somente leitura |
| NAM | 8 × 32 KiB em `0x00620000`, `.nama2` v2 (824 B header + payload) | Query/upload/delete; **não há download do blob** |
| IRs | 60 fábrica (`SysWavIR.bin`) + 10 user (`0x006C0000`) | Lista do user via 69 B (nome + checksums); upload/rename/delete; **não há leitura do corpo** |
| Sound Clones | 10 slots em `0x00640000` (`CloneNam_t`, 8.224 B) | Lista via 69 B; upload/rename/delete; **não há leitura do corpo** |
| Calibração EXP | `EXPCalibration_t` (`FLASH_EXP_CALIBRATION_DATA`) | Nada via PC |
| Afinador | resultado de 17 B já disponível no MCU (`TunerDspGetResult`/`ADDR_GET_TUNER`) | Nada via SysEx para o PC |
| Firmware | MainMCU + MainDSP + `FRMW` | `SOFTWARE_JUMP`/updater stock; protocolo do bootloader não documentado no repositório |

### Bugs/limitações existentes que a extensão deve evitar ou corrigir

1. **`WriteFlashPresetModulators()` grava sempre na região user** (`FLASH_USER_MODULATORS_START_ADDER + BankNum * 312`), mesmo quando `BankNum > 98` (factory). O novo código **deve rejeitar escrita em factory**; recomendo corrigir a função existente para `BankNum > USER_BANK_NUM_MAX → erro`, como já ocorre com snapshots/ext slots.
2. **`UploadGlobalData()`** sobrescreve/colide índices lógicos (ex.: 53 = `EQ_ONOFF` × Looper FS; 54–55 = `EQ_PARA1` × `BPM_SYNC`). O PC Link v2 deve ler/escrever pelos getters/setters reais, não pelo blob de 100 bytes. O blob legado pode ficar como está (ou ser marcado obsoleto).
3. **Export do Build 028**: os commits que trocam efeitos nativos/NAM/remapeados por placeholders stock no export não podem valer para o PC Link v2. Com `PresetExtSlots_t` legível, o editor não precisa de heurística; o wire base continua compatível com o editor stock.
4. **`_assert_` no MCU**: vários setters existentes usam `_assert_` (ex.: `SetInputGain`, `SetDrumVol`, `SetTunerRefFre`, `SetAlgor`). O handler V2 **precisa validar faixas antes de chamar qualquer setter**; valor inválido retorna `RANGE`/`INVALID_ARG`, nunca chega ao assert (assert no MCU congela o pedal).
5. **Orientação de flash**: `ReadFlashPresetModulators` já lê factory (`BankNum > 98`) do tail do SysBank, mas a gravação correspondente nunca deve ser chamada para factory.

---

## 3. Princípios da extensão

- **Aditiva e retrocompatível.** Nenhum endereço/comando existente muda de comportamento. PC Editors antigos e o editor stock continuam funcionando.
- **Sem mudança de layout de flash.** Os containers e partições atuais são a fonte da verdade. Nada de novos setores, nada de migrar dados existentes.
- **Validação antes de mutação.** CRC-32 do bloco, CRC-16 e validação semântica da estrutura; qualquer erro deixa o estado/ flash como estava.
- **“Current” é RAM; “user slot” é flash.** O PC pode editar o preset corrente (RAM) e depois salvar com `SAVE_CTRL` (que já persiste snapshots/ext/moduladores), ou gravar direto em um slot user 0..98 para restore/backup. Factory é sempre somente leitura.
- **Sem sanitização silenciosa.** `ModulatorsRefreshCrc`/`ExtSlotsRefreshFlagsAndCrc` corrigem campos fora de faixa; no V2, um container inválido deve ser **rejeitado** com `RANGE`/`INVALID_ARG` (o editor envia dados já válidos). Se for inevitável normalizar, devolver o container normalizado no ACK.
- **Sem lixo no barramento.** Nada de respostas para endereços desconhecidos do bloco V2 sem `status`; falha explícita é sempre `[status]`.
- **Não usar `_assert_` para entradas do PC.**
- **Firmware como fonte da verdade:** o editor sempre relê após escrever (e o handler V2 retorna o valor/CRC confirmado).

---

## 4. Convenções do PC Link v2

### 4.1 Envelope e comandos

Igual ao protocolo atual:

```text
F0 21 25 7F 4D 50 2D 32 <CMD> <ADDR3> <ADDR2> <ADDR1> <ADDR0> <PAYLOAD 7-bit...> F7
CMD 0x11 = requisição de leitura/consulta
CMD 0x12 = escrita/ação (e também é o CMD de toda resposta)
```

- O host mantém **no máximo uma requisição V2 em voo** (o backend do editor serializa). O firmware pode tratar cada frame de forma síncrona, como no `SysExSendDeal` atual.
- Toda resposta usa `CMD = 0x12`, **mesmo endereço** da requisição, e começa com o byte `status`.
- Endereços V2 ficam em `0x00030000–0x0003005F` (os bytes de endereço no frame são os 4 bytes big-endian usuais).
- Firmware antigo sem V2 simplesmente ignora os endereços novos; o PC primeiro pergunta `CAPS` e, se não houver resposta, opera em modo legado (Build 027).

### 4.2 Codificação dos operandos

- **Valores de controle** (slot, índice, tamanho, offset, field id, CRC-32): inteiros **little-endian em grupos de 7 bits**:
  - `u7(v)  = [v & 0x7F]`
  - `u14(v) = [v & 0x7F, (v >> 7) & 0x7F]`
  - `u21(v) = [v & 0x7F, (v >> 7) & 0x7F, (v >> 14) & 0x7F]` (offsets/tamanhos até 2.097.151; cobre 32.768 do NAM)
  - `u35(v) = 5 bytes` com os 32 bits do CRC-32 IEEE divididos em grupos de 7 bits (LSB primeiro).
- **Dados binários crus** (conteúdo de containers, ativos, wire, blob): **nibble pairs** como em `ArrayPack8`/IR/Clone/NAM: para cada byte, primeiro o nibble alto (`byte >> 4`), depois o baixo (`byte & 0x0F`). Cada byte cru ocupa 2 bytes no payload.
- **`len` máximo de dados crus por frame:** **48 bytes** (`96` bytes nibble no payload). Mantém todos os frames bem abaixo dos buffers atuais (`CACHE_SIZE 512`, `MidiCmdDataBuff[128]`).
- **CRC-32:** IEEE 802.3 (polinômio `0xEDB88320`, init `0xFFFFFFFF`, xorout `0xFFFFFFFF`), calculado sobre os **bytes crus** do recurso no layout canônico (little-endian), não sobre os nibbles.

### 4.3 Códigos de status

| Status | Nome | Significado |
| :---: | :--- | :--- |
| 0 | `OK` | Operação concluída |
| 1 | `INVALID_CMD` | Endereço V2 desconhecido ou comando inválido para ele |
| 2 | `INVALID_ARG` | Argumento/offset/tamanho/container inválido |
| 3 | `CRC_MISMATCH` | CRC-32 ou CRC-16 do container não confere |
| 4 | `RANGE` | Valor fora da faixa permitida |
| 5 | `READ_ONLY` | Alvo factory ou campo somente leitura |
| 6 | `NOT_FOUND` | Slot/ativo/container inexistente ou vazio |
| 7 | `BUSY` | Já existe staging aberto ou recurso ocupado |
| 8 | `TOO_LARGE` | Tamanho maior que o buffer/limite do container |
| 9 | `UNSUPPORTED_VERSION` | Versão de protocolo/container não suportada |
| 10 | `CONFLICT` | Combinação proibida (ex.: NAM + outro AMP, clone legado etc.) |
| 11 | `HARDWARE_ERROR` | Falha de flash/leitura/escrita/verificação |
| 12 | `NOT_READY` | Recurso temporariamente indisponível (ex.: DSP não respondeu) |

### 4.4 Identificação e capacidades — `CAPS` (`0x00030000`, `0x11`)

Requisição sem payload. Resposta:

```text
[status, ver_major=1, ver_minor=0, max_raw=48, caps_lo, caps_hi, fw_len, fw_version_nibbles...]
```

- `fw_version` = string ASCII do build (ex.: `V2.2 Ampero+ ChampsLab B027` ou só `B027`), nibble-paired.
- `caps` = bitmap de 14 bits (`caps_lo = bits 0..6`, `caps_hi = bits 7..13`):

| Bit | Recurso |
| :---: | :--- |
| 0 | `PRESET_EXT` (snapshots/ext/moduladores) |
| 1 | `ASSET_READ` (NAM/IR/Clone) |
| 2 | `GLOBAL_V2` (campos + calibração) |
| 3 | `BUNDLE` |
| 4 | `LIVE_STATUS` |
| 5 | `TUNER_RESULT` |
| 6 | `MOD_TRIGGER` |
| 7 | `PRESET_STATE` |
| 8 | `UPDATER_V2` (se P2 for implementado) |
| 9–13 | reservados (0) |

### 4.5 Modelo de alvo para containers

```text
kind = 0  -> current (RAM, preset corrente, mesmo que ainda não salvo)
kind = 1  -> user slot  (índice 0..98; flash)
kind = 2  -> factory slot (índice 0..98; somente leitura; índice 0 = P01)
```

- `container` IDs:

| ID | Container | Tamanho canônico | Estrutura |
| :---: | :--- | ---: | :--- |
| `0x01` | `SNAPSHOTS` | 1172 B | `PresetSnapshots_t` (`snapshot.h`) |
| `0x02` | `EXT_SLOTS` | 64 B | `PresetExtSlots_t` (`ext_slots.h`, v2) |
| `0x03` | `MODULATORS` | 312 B | `PresetModulators_t` (`modulators.h`) |

Todos os bytes são o **layout C cru little-endian**, incluindo magic/version/CRC internos. O CRC-32 do V2 é calculado sobre esses bytes.

---

## 5. Módulo A — Containers do preset (P0)

### 5.1 `PRESET_EXT_GET` (`0x00030001`, `0x11`)

Requisição:

```text
[kind, index, container, offset(u21), len]
```

- `len` 1..48; `offset` 0-based; `offset + len` pode passar do fim — o dispositivo retorna só `min(len, total_len - offset)` bytes.
- `kind=0` ignora `index` (usar 0).
- `kind=2` lê do tail factory (`ReadFlashPresetSnapshots/ExtSlots/Modulators` com `BankNum = 99 + index`).

Resposta:

```text
[status, kind, index, container, origin, total_len(u21), crc32(u35), len, data(len bytes nibble-paired)]
```

- `origin`: `0` = lido da flash, `1` = sintetizado a partir do padrão efetivo (container ausente/inválido na flash), `2` = RAM viva (`kind=0`).
- `crc32` cobre o recurso completo (todos os `total_len` bytes), não só o slice.
- `data` em nibble pairs.

**Regras de leitura efetiva (importante para factory/legado):**

- `SNAPSHOTS`:
  - `kind=0`: antes de serializar, chamar `SnapshotSyncLiveToActive()` para incluir tweaks ao vivo não salvos no snapshot ativo; retornar `s_cur_snapshots` (origin 2).
  - `kind=1`: ler flash do slot user; se ausente/inválido, usar o mesmo fallback do `ReadParaSet` (preset factory de mesmo índice) como base e sintetizar, `origin=1`.
  - `kind=2`: ler tail factory; se inválido/ausente (ex.: presets stock) → sintetizar 4 snapshots clones do preset base factory, `origin=1`.
- `EXT_SLOTS`:
  - `kind=0`: `s_cur_ext_slots` (RAM, origin 2).
  - `kind=1/2`: ler flash/tail; se inválido/ausente → sintetizar o mapa padrão `slot[i].category = i`, `flags = 0`, `effect_id = modelo efetivo do slot i do preset base`, `version=2`, CRC-16 correto, `origin=1`.
- `MODULATORS`:
  - `kind=0`: `*ModulatorsGetCurrent()` (origin 2).
  - `kind=1/2`: ler flash/tail; se inválido/ausente → `ModulatorsInitDefault` (todos OFF, rotas desabilitadas, `origin=1`).
- Container desconhecido → `INVALID_ARG`. Índice fora de 0..98 → `RANGE`.

### 5.2 `PRESET_EXT_WRITE_BEGIN` (`0x00030002`, `0x12`)

```text
[kind, index, container, total_len(u21), crc32(u35)]
```

- `total_len` deve ser exatamente o tamanho canônico do container; senão `INVALID_ARG`/`TOO_LARGE`.
- `kind=2` → `READ_ONLY`. `kind=0` ignora `index`.
- Se já houver staging aberto (V2) → `BUSY`. Um staging expira após **30 s** sem uso (checado por `SysTime` em qualquer chamada V2), liberando o buffer.
- Resposta: `[status, token]` — `token` u7 não nulo (ex.: 1..127), escolhido pelo firmware. O staging usa o buffer de upload existente (ou buffer dedicado ≥ 1172 B).

### 5.3 `PRESET_EXT_WRITE_CHUNK` (`0x00030003`, `0x12`)

```text
[token, offset(u21), len, data(len bytes nibble-paired)]
```

- Escrita **sequencial**: `offset` deve ser igual ao total já recebido; `1 <= len <= 48`; `offset+len <= total_len`.
- Resposta: `[status, token, received_total(u21)]`.
- Em erro de chunk o staging permanece aberto para o host reenviar o chunk (não altera o já recebido).

### 5.4 `PRESET_EXT_WRITE_COMMIT` (`0x00030004`, `0x12`)

```text
[token]
```

Passos obrigatórios no firmware, nesta ordem:

1. `received_total == total_len` e CRC-32 do buffer == `crc32`; senão `CRC_MISMATCH` (fechar staging, nada muda).
2. Validar a estrutura:
   - `SNAPSHOTS`: `PresetSnapshotsIsValid` + regras semânticas:
     - `default_snap <= 3`; `flags == 0`; `reserved == 0`;
     - cada `SnapshotSlot_t`: magic/version/CRC-16 válidos; `color_id <= 3`; `name[8]` ASCII imprimível (0x20..0x7E) ou zeros, sempre com NUL final; `bypass_mask & ~0x01FF == 0`; `patch_vol <= 100`; `tap_tempo_ms == 0` ou `240..1500`; `reserved == 0`;
     - `param_val[b][p]`: o conteúdo é a **representação interna armazenada**, igual à de `PresetPara_t.AlgorPresetPara`: para cada bloco `b`, resolver `(categoria, modelo)` efetivos (via `EXT_SLOTS` do mesmo preset / modelo atual) e, para cada `p`:
       - `p >= param_count` → valor deve ser `0`;
       - parâmetro **sync-linked** (`SyncTab.c`: `sync.toggle != 0` no próprio snapshot) → valor é o índice interno `0..10` (não `0..max`);
       - demais parâmetros → valor `0..GetParaMaxVal(categoria, modelo, p)`.
       O editor já envia os valores nessa representação interna (é a mesma que o export do wire usa).
     - `CAB param 0` (IR) é preset-level; não é usado pelo recall. Aceitar o valor armazenado desde que dentro do range do modelo.
   - `EXT_SLOTS`: `ExtSlotsIsValid` (magic/version 2/CRC-16) + todas as validações de `ExtSlotsValidate` (categoria 0..8, `effect_id < AudioAlgorCun[cat]`, conflitos NAM×AMP, clones legados, orçamento nativo/CPU, `flags` coerentes, `reserved` zero) + `flags` do container coerente com `EXT_SLOTS_CONTAINER_CUSTOM`.
   - `MODULATORS`: `ModulatorsIsValid` + validação semântica **sem sanitizar**: `type <= 4`, `shape <= 6`, `sync <= 11`, `trig <= 3`, `steps 1..16`, `phase <= 99`, `glide <= 100`, `sens <= 60`, `thresh <= 60`, `curve[0..2] <= 100`, `rate 5..2000`, `attack/decay <= 2000`, `sustain <= 100`, `release <= 4000`, `hold <= 10000`, `step[16]` <= 100, `route.enabled ∈ {0,1}`, `route.slot <= 8`, `route.param <= 14`, `route.depth <= 100`, padding/`reserved` zero.
   - Qualquer violação → `RANGE`/`INVALID_ARG`/`CONFLICT`, staging fechado, **nada é aplicado nem gravado**.
3. Aplicar:
   - `kind=0` (current): **somente RAM**; não gravar flash. Depois o editor pode chamar `SAVE_CTRL`/`UPATCH_NAME_1` para persistir tudo junto.
     - `SNAPSHOTS`: copiar para `s_cur_snapshots`; `s_active_snap = default_snap`; aplicar ao preset vivo via o mesmo caminho de `RecallSnapshot`/`snapshot_apply_slot_to_live` (atômico no DSP, sem clique). Atualizar `PatchVol`, `TepTempoTime` (se modo preset), parâmetros/bypass no MCU e `HardwareParamter`.
     - `MODULATORS`: copiar para `*ModulatorsGetCurrent()`; `ModulatorsSyncToDsp(1)`; `ModulatorsStore` **não** deve ser chamado aqui (persistência só no save/kind=1).
     - `EXT_SLOTS`: substituir `s_cur_ext_slots`; revalidar e recompilar a cadeia atual com o mesmo caminho seguro de carga (pode haver uma breve reinit de blocos; o editor mostra estado ocupado). Manter `HardwareParamter.PresetPara.LoadAlgorNum` compatível com o editor stock (como em `SavePara`).
   - `kind=1` (user slot): gravar o container na flash do slot (respeitando `WriteFlash...`); se o slot for o preset user corrente, aplicar também em RAM como acima. Ler de volta para conferir.
   - `kind=2`: nunca chega aqui (`READ_ONLY`).
4. Resposta: `[status, token, kind, index, container, applied]` — `applied=1` se a RAM corrente foi atualizada; `0` se só gravou slot não ativo. Fechar staging em sucesso ou erro.
5. Incrementar `generation` (ver `PRESET_STATE_GET`) e atualizar a UI do pedal / notificar o editor.

### 5.5 `PRESET_EXT_WRITE_ABORT` (`0x00030005`, `0x12`)

`[token]` → `[status, token]`. Fecha o staging sem aplicar/gravar.

### 5.6 `PRESET_STATE_GET` (`0x00030006`, `0x11`)

Sem payload. Resposta:

```text
[status, generation(u14), current_kind, current_index, active_snap, default_snap, edit_all, flags]
```

- `current_kind`: 0 = user, 1 = factory (como `GetBankNum()`: 0..98 user, 99..197 factory). `current_index` 0..98.
- `active_snap` 0..3; `default_snap` = `s_cur_snapshots.default_snap` (ou `active_snap` se não inicializado); `edit_all` 0/1.
- `flags`: bit0 = há modulador ativo (`ModulatorsAnyActive()`); bit1 = mapa ext é custom; bit2 = snapshots vieram da flash (0 = sintetizados); bit3 = preset corrente sujo/não salvo (se firmware souber); demais 0.
- `generation` incrementa em toda mudança que altera o preset corrente/containers (load por PC, save, `CURRENT_*`, write V2, recall de snapshot, troca de modelo/bypass/param ao vivo, reset). Serve ao editor para invalidar cache e evitar misturar leituras.

### 5.7 `MOD_TRIGGER` (`0x00030007`, `0x12`) — P1

`[mod 0..3, action 1..3]` → `[status, mod]`. Mapeia para `ModulatorsTrigger(mod, action)` (`1=GATE_DOWN`, `2=GATE_UP`, `3=TAP`; para o botão TRIG de ADSR o editor envia `action=3`). Rejeitar `mod > 3`/`action` fora de 1..3 com `RANGE`.

---

## 6. Módulo B — Leitura de ativos (P0)

Um único endereço de leitura paginada, para backup completo e verificação:

### 6.1 `ASSET_GET` (`0x00030010`, `0x11`)

Requisição:

```text
[asset_type, slot, offset(u21), len]
```

| `asset_type` | Recurso | `slot` | Tamanho lógico | Layout lógico |
| :---: | :--- | :---: | ---: | :--- |
| 1 | IR user | 0..9 | 4128 B | `IRWav_t`: nome 32 B + 1024 × int32 Q23 LE |
| 2 | IR factory | 0..59 | 4128 B | idem (lido de `SysWavIR.bin`) |
| 3 | Sound Clone | 0..9 | 8224 B | `CloneNam_t`: nome 32 B + 2048 × uint32 LE |
| 4 | NAM A2 | 0..7 | `hdr` 824..32768 B | blob `.nama2` v2 completo como está na flash |

- `len` 1..48; `offset` 0-based; mesma regra de slice da §5.1.
- Slots vazios/ inválidos → `NOT_FOUND`.

Resposta:

```text
[status, asset_type, slot, total_len(u21), crc32(u35), len, data(len bytes nibble-paired)]
```

- `crc32` = CRC-32 IEEE sobre todos os bytes do recurso lógico.
- Para NAM, `total_len` = `824 + payload_bytes` do header; `offset=0,len=1` já devolve `total_len` e `crc32`, permitindo ao PC planejar os chunks.
- Leitura sem efeitos colaterais; pode ser chamada a qualquer momento (não precisa parar áudio).
- Recomendado: usar as funções já existentes `ReadFlashIRData`, `ReadFlashCloneData`, `ReadFlashNamA2Data`/leitura direta da partição NAM; nada de novo armazenamento.

**Ganho:** backup/restore de NAM/IR/Clone deixa de depender de cofre/cache local; o editor consegue exportar/duplicar qualquer ativo que esteja no pedal, e o teste de integridade (`crc32`) fica do lado do PC.

---

## 7. Módulo C — Globais V2 (P0)

### 7.1 Operações

- `GLOBAL_GET_FIELD` — `0x00030030`, `0x11`: `[field_id(u14)]` → `[status, field_id(u14), value(u21)]` (leitura pura, sem side effects).
- `GLOBAL_SET_FIELD` — `0x00030031`, `0x12`: `[field_id(u14), value(u21)]` → `[status, field_id(u14), readback(u21)]`.
  - Validar `field_id` conhecido e `access` (RW) e faixa **antes** de chamar qualquer setter. `READ_ONLY`/`RANGE` em erro, sem mutação.
  - Chamar o setter existente (ou atribuir ao campo + `GlobalSave`). Persistir em flash para campos persistidos (alguns setters já chamam `GlobalSave()`; outros não — garantir). Para `ChampsSettings`, usar `ChampsSettingsStore`; para calibração, `SaveEXPCalibrationData`.
  - Reler pelo getter após gravar; se não conferir → `HARDWARE_ERROR`.
  - O editor faz um PATCH por field alterado (não precisa batch neste primeiro momento).
- Opcional recomendável: `GLOBAL_GET_ALL` (`0x00030032`, `0x11`) paginado como `ASSET_GET`, retornando uma sequência canônica de `[field_id(u14), value(u21)]` em ordem crescente de ID (para acelerar o carregamento). Se não implementar, o editor faz ~55 `GET_FIELD` no connect.

**Importante:** o blob legado `MIDI_GLOBAL_DATA` (0x20900) não precisa mudar, mas o editor deixará de usá-lo para lógica. Se quiser, corrija também as colisões de índice, mas o V2 é a fonte de verdade.

### 7.2 Tabela de campos (IDs estáveis)

Valores = **unidades dos getters/setters atuais** (o editor converte para exibição). “R” = leitura, “RW” = leitura/escrita, “vol” = volátil (não persiste; zera ao carregar preset/fábrica).

| Field ID | Nome | Getter / Setter de referência | Acesso | Observação |
| :---: | :--- | :--- | :---: | :--- |
| `0x0001` | `input_gain` | `GetInputGain` / `SetInputGain` | RW | faixa do setter (assert ≤40) |
| `0x0002` | `unbal_output_gain` | `GetUnbalOutputGain` / `SetUnbalOutputGain` | RW | |
| `0x0003` | `bal_output_gain` | `GetBalOutputGain` / `SetBalOutputGain` | RW | |
| `0x0004` | `unbal_output_cab_state` | `GetUnbalOutputCABState` / `SetUnbalOutputCABState` | RW | |
| `0x0005` | `lcd_brightness` | `GetLCDBacklight` / `SetLCDBacklight` | RW | |
| `0x0006` | `lcd_contrast` | `GetLCDContrast` / `SetLCDContrast` | RW | |
| `0x0007` | `usb_midi_channel` | `GetUSBMIDI_CH` / `SetUSBMIDI_CH` | RW | 0 = Omni, 1..16 |
| `0x0008` | `usb_audio_rec_l` | `GetUSBAudioRecSelect(0)` / `SetUSBAudioRecSelect(0,…)` | RW | |
| `0x0009` | `usb_audio_rec_r` | `GetUSBAudioRecSelect(1)` / `SetUSBAudioRecSelect(1,…)` | RW | |
| `0x000A` | `active_ir_num` | `GetIRWavNum` | R | modelo/IR ativo (0..69) |
| `0x0010` | `fs1_click` | `GetFS_Fun(0)` / `SetFS_Fun(0,…)` | RW | valores do enum de função |
| `0x0011` | `fs1_hold` | `GetFS_Fun(1)` / `SetFS_Fun(1,…)` | RW | |
| `0x0012` | `fs2_click` | `GetFS_Fun(2)` / `SetFS_Fun(2,…)` | RW | |
| `0x0013` | `fs2_hold` | `GetFS_Fun(3)` / `SetFS_Fun(3,…)` | RW | |
| `0x0014` | `fs3_click` | `GetFS_Fun(4)` / `SetFS_Fun(4,…)` | RW | |
| `0x0015` | `fs3_hold` | `GetFS_Fun(5)` / `SetFS_Fun(5,…)` | RW | |
| `0x0016` | `fs4_click` | `GetFS_Fun(6)` / `SetFS_Fun(6,…)` | RW | |
| `0x0017` | `fs4_hold` | `GetFS_Fun(7)` / `SetFS_Fun(7,…)` | RW | |
| `0x0018` | `fs1_fs2_click` | `GetFS_Fun(8)` / `SetFS_Fun(8,…)` | RW | |
| `0x0019` | `fs2_fs3_click` | `GetFS_Fun(9)` / `SetFS_Fun(9,…)` | RW | |
| `0x001A` | `fs3_fs4_click` | `GetFS_Fun(10)` / `SetFS_Fun(10,…)` | RW | |
| `0x0020` | `drum_style` | `GetDrumType` / `SetDrumType` | RW | 0..99 |
| `0x0021` | `drum_bpm` | `GetDrumBpmVal` / `SetDrumBpmVal` | RW | 40..250 |
| `0x0022` | `drum_volume` | `GetDrumVol` / `SetDrumVol` | RW | 0..255 (raw; UI mostra 0..99) |
| `0x0028` | `looper_pre_post` | `GetLoopPRE_POST` / `SetLoopPRE_POST` | RW | |
| `0x0029` | `looper_speed` | `GetLoopPlaySpeed` / `SetLoopPlaySpeed` | RW | |
| `0x002A` | `looper_reverse` | `GetLoopPlayOrder` / `SetLoopPlayOrder` | RW | |
| `0x002B` | `looper_rec_level` | `GetLoopRecVol` / `SetLoopRecVol` | RW | |
| `0x002C` | `looper_play_level` | `GetLoopPlayVol` / `SetLoopPlayVol` | RW | |
| `0x0030` | `tuner_ref_hz` | `GetTunerRefFre` / `SetTunerRefFre` | RW | 432..447 |
| `0x0031` | `tuner_mode` | `GetTunerMode` / `SetTunerMode` | RW | faixa do setter |
| `0x0038` | `nocab_isolate` | `GetNoCAB_Isolate` / `SetNoCAB_Isolate` | RW | |
| `0x0039` | `bank_preselect_flag` | `GetBankPreSeleFlag` / `SetBankPreSeleFlag` | RW | |
| `0x003A` | `exp2_connect_type` | `GetEXP2ConnectType` / `SetEXP2ConnectType` | RW | |
| `0x003B` | `usb_input_gain` | `GetUSB_INGain` / `SetUSB_INGain` | RW | 0..40 |
| `0x003C` | `usb_output_gain` | `GetUSBOut_Gain` / `SetUSBOut_Gain` | RW | 0..26 |
| `0x003D` | `name_num_sel` | `GetNameNumSel` / `SetNameNumSel` | RW | |
| `0x003E` | `dream_looper_sync` | `GetDreamLoopSync` / `SetDreamLoopSync` | RW | |
| `0x0040`–`0x0044` | `ext_fs_l_click`, `ext_fs_l_hold`, `ext_fs_r_click`, `ext_fs_r_hold`, `ext_fs_lr_click` | `GetFS_Fun` / `SetFS_Fun` (11..15) | RW | |
| `0x0048` | `skin` | `GetSkin` / `SetSkin` | RW | |
| `0x0049` | `language` | `Getlanguagetype` / `Setlanguagetype` | RW | |
| `0x004A` | `bpm_sync` | `GetBpmSync` / `SetBpmSync` | RW | |
| `0x004B` | `midi_clock_sync` | `GetMidiClockSync` / `SetMidiClockSync` | RW | 1 = ligado (converter do Reserve[17] invertido) |
| `0x004C` | `sleep_time` | `GetSleepTime` / `SetSleepTime` | RW | |
| `0x004D` | `global_eq_onoff` | `GetEQOnOff` / `SetEQOnOff` | RW | 0/1 |
| `0x004E`–`0x0055` | `global_eq_para[0..7]` | `GetGlobalEQPara(i)` / `SetGlobalEQPara(i,…)` | RW | 16 bits cada |
| `0x0056`–`0x0059` | `looper_fs_func[0..3]` | `GetLooperFS_Fun` / `SetLooperFS_Fun` | RW | |
| `0x005A` | `ctrl2_fs_switch` | `GetCTRL2_FS` / `SetCTRL2_FS` | RW vol | não persistir |
| `0x005B` | `ctrl3_fs_switch` | `GetCTRL3_FS` / `SetCTRL3_FS` | RW vol | não persistir |
| `0x0060` | `tap_tempo_mode` | `GetGlobalTapTempoMode` / `SetGlobalTapTempoMode` | RW | 0 = preset, 1 = global (`ChampsSettings_t`) |
| `0x0061` | `global_tap_ms` | `GetGlobalTapTempoMs` / set via `SetGlobalTapTempoMode`/store | RW | 240..1500 ms; só tem efeito no modo global |
| `0x0064`–`0x0066` | `exp1_min`, `exp1_max`, `exp1_trigger` | `GetEXPCalibrationMinMax(0,…)` / `SetEXPCalibrationMinMax(0,…)` + `SaveEXPCalibrationData` | RW | validação min < max e faixa ADC |
| `0x0067`–`0x0069` | `exp2_min`, `exp2_max`, `exp2_trigger` | idem EXP 1 (`EXP_Num=1`) | RW | |

Notas:

- Se algum getter/setter não existir exatamente com este nome, usar o equivalente real e **documentar a tabela final em `Docs/PC_LINK_V2.md`**. Os IDs e a semântica (unidade) devem ser estáveis.
- Campos `tuner.on`, `drum.playing`, progressos e estados de looper são **runtime** e ficam no `LIVE_STATUS_GET` (§9), não nesta tabela.
- `SetGlobalEQPara` já faz clamp silencioso; para o V2, validar antes e retornar `RANGE` se fora da faixa, sem clamp.
- Persistência: campos globais em `GlobalPara_t` devem sobreviver a reboot; calibrar e gravar `EXPCalibration` deve chamar `SaveEXPCalibrationData`; `ChampsSettings` deve chamar `ChampsSettingsStore`.
- **`global_tap_ms`**: hoje não existe um `SetGlobalTapTempoMs` público (só `SetGlobalTapTempoMode`, que inicializa o tempo global a partir do tempo corrente). Para o field `0x0061` ser RW, adicionar um setter interno que valide `240..1500`, grave `s_champs_settings.global_tap_ms`, chame `ChampsSettingsStore()` e, se `tap_mode == GLOBAL`, aplique o novo tempo ao vivo/DSP como em `ApplyCurrentTapTempo()`.

---

## 8. Módulo D — Bundle transacional de preset (P1, recomendado)

Para import/restore de um preset completo (base + Any-Effect + snapshots + moduladores) sem risco de estado parcial. Reutiliza o mesmo staging e token da §5 (um staging ativo por vez).

Layout canônico do **`APB1` bundle** (2472 bytes):

| Offset | Tamanho | Conteúdo |
| ---: | ---: | :--- |
| 0 | 4 | magic ASCII `APB1` |
| 4 | 920 | `base_wire[920]`: exatamente o wire nibble-packed devolvido por `MIDI_PRESENT_DATA`/`MIDI_RUNING_DATA` (920 bytes de valores 0..15, incluindo os 2 de CRC soma) |
| 924 | 64 | `PresetExtSlots_t` |
| 988 | 1172 | `PresetSnapshots_t` |
| 2160 | 312 | `PresetModulators_t` |

Operações:

- `BUNDLE_WRITE_BEGIN` — `0x00030021`, `0x12`: `[kind, index, total_len(u21)=2472, crc32(u35)]` → `[status, token]`. `kind`: 0 = current (RAM), 1 = user slot. `kind=2` → `READ_ONLY`.
- `BUNDLE_WRITE_CHUNK` — `0x00030022`, `0x12`: igual ao chunk de container (`[token, offset(u21), len, data]` → `[status, token, received_total(u21)]`).
- `BUNDLE_WRITE_COMMIT` — `0x00030023`, `0x12`: `[token]` → `[status, token, kind, index, applied, generation(u14)]`.
- `BUNDLE_WRITE_ABORT` — `0x00030024`, `0x12`: `[token]` → `[status, token]`.

No commit, validar **tudo antes de qualquer escrita**: CRC-32 do bundle; CRC soma/semântica do `base_wire` (mesmas regras do `CURRENT_DATA_END`/`PresetEffective`, incluindo modelo/params/faixa, `sequence` permutação, remap representável nas regras do editor — ou seja, base stock-compatible + ext map real); `ExtSlotsIsValid` + `ExtSlotsValidate`; snapshots (com modelos/categorias do ext map); moduladores. Depois:

- `kind=1`: gravar base preset (como `CURRENT_*`/`SavePara`), ext, snapshots e moduladores no slot user; aplicar ao corrente se for o slot ativo; ler de volta e confirmar.
- `kind=0`: aplicar base + containers na RAM corrente (mesmo caminho do `PresetEffective` + aplicação dos containers); sem gravar flash.
- Nunca tocar em factory.

Se o bundle for rejeitado, nada muda (nem RAM, nem flash). Este é o caminho que o editor usará para **importar `.ampreset.json` completo** e para **restore de preset**; a falta dele não impede o P0, mas melhora muito a segurança.

---

## 9. Módulo E — Status ao vivo e ferramentas (P1)

### 9.1 `LIVE_STATUS_GET` — `0x00030040`, `0x11`

Leitura paginada de um snapshot binário fixo, com o mesmo padrão de `ASSET_GET` (requisição `[offset(u21), len]`; resposta `[status, total_len(u21), crc32(u35), offset_echo(u7), len, data]`). Layout sugerido (o firmware pode fixar/detalhar em `pc_link_v2.h`; o editor só precisa dos campos):

- cabeçalho: `schema_version`, `flags`;
- preset corrente: `kind` (0 user/1 factory), `index`, `active_snap`, `default_snap`, `edit_all`, `generation`;
- DSP: `process_time_us` / `dsp_load_permille` (do `ADDR_GET_AUDIO_PROCESS_TIME`, 0..1000), `overload` 0/1;
- afinador: `valid`, `note`, `octave`, `cents` (int8/16), `strummed`, `str_valid[6]`, `str_cents[6]` (mesmo conteúdo dos 17 B de `TunerDspResult_t`);
- drum: `playing`, `style`, `bpm`, `volume`, `progress`;
- looper: `state`, `speed`, `reverse`, `undo_available`, `progress`, `rec_time_ms`;
- `active_ir_num`, `mod_active`, `ext_custom`.

Os valores são lidos das fontes já existentes (`HardwareParamter`, `TunerDspGetResult`, `GetDrum*`, `GetLoop*`, `ADSP_GetAudioProcessTime`); **não** é necessário novo processamento de áudio.

### 9.2 `TUNER_RESULT_GET` — `0x00030041`, `0x11`

`[enable]` → `[status, enable, tuner_result(17 bytes nibble-paired)]`.

- `enable=1`: liga a análise do afinador no DSP com a referência atual (`ADDR_TUNER_CONFIG`), sem abrir a tela; retorna o último resultado (`TunerDspGetResult`/`TunerDspPackResult`, 17 B).
- `enable=0`: desliga a análise do PC (se a tela do afinador do pedal não estiver aberta) e retorna o último resultado/zeros.
- O editor faz polling enquanto a tela de afinador do PC estiver aberta. Não interferir no afinador da tela do pedal; se a tela do pedal estiver aberta, apenas devolver o resultado corrente.

### 9.3 Controles de drum/looper/tuner

Continuam pelos CCs existentes (o editor já os conhece). O status vem do `LIVE_STATUS_GET`; `MOD_TRIGGER` cobre o botão TRIG de ADSR.

---

## 10. Módulo F — Atualização de firmware (P2, opcional)

Hoje o editor não atualiza firmware; o caminho é o PC Editor stock + bootloader residente (`FRMW`). Para 100% também nessa área, pedimos **uma das duas opções**:

1. **Documentar** o protocolo do bootloader/updater stock (sequência de frames USB/`FRMW`, comandos, ACKs, entrada em modo update, verificação de assinatura/CRC, recuperação) e fornecer vetores de teste; ou
2. Implementar no firmware aplicativo um caminho seguro de manutenção (ex.: `0x00030050 UPDATE_ENTER`, `0x00030051 UPDATE_STATUS`) que reinicie no modo updater e permita o envio do `FRMW` sem o editor stock.

Requisitos mínimos: verificação de integridade antes de apagar/escrever, nunca tocar no bootloader, possibilidade de cancelar antes da primeira gravação, e mensagem clara de recuperação. Se o bootloader for fora do escopo do colega, basta a documentação da opção 1 para o editor implementar.

---

## 11. O que **não** estamos pedindo

- Novos efeitos, novos amps, novos algoritmos de DSP, captura NAM no pedal, IR sintético, etc.
- Mudar o layout de flash ou migrar dados existentes.
- Editar o `PresetPara_t` stock de forma incompatível: o wire base continua igual; snapshots/ext/moduladores continuam em seus containers atuais.
- Favoritos de blocos, bancos de drum customizados, analisador de espectro, reamp/LUFS/latência via protocolo: **não existem no firmware atual** e ficam fora desta solicitação (reamp/nível/latência são feitos no PC via USB Audio, se e quando o editor implementar).
- Alterar o comportamento do editor stock; os endereços V2 são novos e aditivos.

---

## 12. Critérios de aceite (o que o editor vai testar)

### P0

1. **CAPS**: `CAPS` responde status 0, versão 1.0, `max_raw=48`, bitmap com os bits 0..3 e 7 ligados (e 4..6 se P1), versão do firmware legível. Firmware sem V2 não responde (editor cai no legado).
2. **Snapshots**:
   - Ler `SNAPSHOTS` (1172 B) de `current`, de um user slot e de P01 factory; CRC-32 confere; `origin` correto.
   - Editar nome (até 7 ASCII + NUL), `color_id`, `default_snap`, bypass, volume, tempo e parâmetros dos 4 snapshots; COMMIT em `current` aplica imediatamente; `SAVE_CTRL` persiste; após reboot a leitura devolve exatamente o que foi salvo.
   - `CC 92` continua funcionando; após `Recall`, `PRESET_STATE_GET` informa `active_snap` correto.
   - Container com CRC-16/CRC-32 inválido, modelo/param fora de faixa, `default_snap=4` ou nome inválido → erro, **nenhuma mutação**.
3. **Moduladores**:
   - Ler/gravar `MODULATORS` (312 B) em current e em user slot; testar LFO/ENV/SEQ/ADSR com todas as rotas e campos; aplicar em current reinicia o motor no DSP (`ModulatorsAnyActive` reflete); salvar e reiniciar mantém; `MOD_TRIGGER` (P1) dispara ADSR.
   - Struct com magic/versão/CRC-16 errado, campo fora de faixa ou padding sujo → erro sem mutação.
4. **Any-Effect**:
   - Ler `EXT_SLOTS` de P01 stock (origin=1, mapa padrão) e de um preset com remap; editar para colocar qualquer categoria/modelo em qualquer slot permitido; COMMIT em current altera o modelo/categoria efetivos (via leitura de preset/containers) e o áudio; salvar persiste; após reboot mantém.
   - Escrita em factory → `READ_ONLY`; conflitos NAM×AMP/clone legado → `CONFLICT` sem mutação.
5. **Ativos**:
   - `ASSET_GET` lê NAM (0..7), IR user (0..9), IR factory (0..59) e Clone (0..9) em chunks de 48 B; `total_len` e CRC-32 conferem com `crc32` calculado no PC; slot vazio → `NOT_FOUND`; offset/len inválidos → `INVALID_ARG`/`RANGE`.
   - Um NAM enviado pelo editor e baixado de volta é byte a byte igual ao `.nama2` enviado; IR/Clone idem em relação ao corpo lógico.
6. **Globais V2**:
   - `GLOBAL_GET_FIELD` lê todos os campos da tabela; `GLOBAL_SET_FIELD` altera cada campo RW com valor válido, relê e persiste após reboot; campos R retornam `READ_ONLY`; valores fora da faixa retornam `RANGE` sem chamar setter/assert.
   - Calibração EXP1/EXP2 persiste e é lida de volta; `tap_tempo_mode/global_tap_ms` idem.
7. **Compatibilidade e segurança**:
   - Os 99 factory presets continuam intactos; `WRITE_*` com `kind=2` nunca escreve flash; nenhum `_assert_` é alcançável por entrada V2.
   - Testes de regressão do protocolo stock (leitura de preset, edição ao vivo, NAM/IR/Clone upload, CCs) continuam passando.
   - Testes de estresse: 200 ciclos abrir staging → chunks → abort; 100 ciclos write/read de cada container; CRC-32/CRC-16 corrompidos em cada posição; reboot após cada commit user.

### P1

8. **Bundle APB1**: importar/restore de preset completo em user slot reproduz base + ext + snapshots + moduladores byte a byte; qualquer corrupção em qualquer byte rejeita sem mutação; `current` aplica sem gravar; factory nunca é alvo.
9. **LIVE_STATUS / TUNER_RESULT**: campos batem com o painel do pedal (DSP load, preset/snapshot ativo, tuner, drum, looper); `TUNER_RESULT_GET` devolve os 17 B coerentes com `TunerDspResult_t`.
10. **MOD_TRIGGER**: ADSR dispara com `action=3` e é observável no áudio/estado.

Entregáveis do firmware para o aceite:

- `pc_link_v2.h` (ou equivalente) com endereços, status, IDs de container, tamanhos e tabela de field IDs **como no código**.
- `Docs/PC_LINK_V2.md` com a especificação final (incluindo a tabela de campos globais, se algum ID/faixa divergir desta proposta) e exemplos de frames.
- Testes host (C) ou vetores dourados (hex) para cada operação; se possível um cliente Python de referência que o editor possa usar nos testes de contrato.
- Build de firmware com o bloco V2 habilitado (e, se o orçamento de ROM exigir, uma flag de build documentada).

---

## 13. Orçamento, arquivos e ordem sugerida de implementação

- **MainMCU ROM**: o Build 027 está em ~99,28% (≈3,2 KB livres). Para caber, sugerimos:
  - um único arquivo novo `pc_link_v2.c/.h` com handlers enxutos e sem strings grandes (a maioria das respostas é binária);
  - reutilizar getters/setters/validadores e o `MidiIRPatchDataBuff` como staging;
  - se faltar ROM, realocar strings de UI duplicadas ou compilar V2 atrás de `#define AMPERO_PC_LINK_V2 1` (habilitado por padrão nos builds oficiais);
  - **não** é necessário novo espaço em flash: os containers e ativos já estão nas regiões atuais.
- **MainDSP**: nenhuma alteração obrigatória para P0. Para P1, `LIVE_STATUS`/`TUNER_RESULT` usam `ADDR_GET_TUNER`/`ADDR_GET_AUDIO_PROCESS_TIME`/estado já existentes; `MOD_TRIGGER` usa `ModulatorsTrigger` já existente.
- **Arquivos prováveis**: `Components/MIDI/MidiDeal.c/.h` (dispatch dos novos endereços), novo `Components/MIDI/pc_link_v2.c/.h` (ou `MainMCU/Audio/`), `Docs/PC_LINK_V2.md`, testes em `Tools/tests/` ou host tests.
- **Ordem sugerida**:
  1. `CAPS` + `PRESET_EXT_GET/WRITE_*` para `SNAPSHOTS` (libera cenas no PC).
  2. `EXT_SLOTS` + `MODULATORS` (com `MOD_TRIGGER` simples).
  3. `ASSET_GET` (libera backup completo).
  4. `GLOBAL_GET_FIELD/SET_FIELD` + calibração (libera globais).
  5. `PRESET_STATE_GET`, `BUNDLE`, `LIVE_STATUS`, `TUNER_RESULT`.
  6. P2 updater.

---

## 14. O que o Ampero+ Studio fará quando o V2 existir

- **Cenas (Snapshots)**: tela com S1–S4, nomes/cores, copiar/colar, preencher valor em todos, definir padrão, editar todos os parâmetros/bypass/volume/tempo por cena, salvar e restaurar; recall por CC 92 continua.
- **Moduladores**: editor visual dos 4 moduladores × 4 rotas (LFO/ENV/SEQ/ADSR, formas, sync, passos, curvas, trigger), com botão TRIG e (P1) acompanhamento de estado.
- **Any-Effect**: arrastar qualquer efeito para qualquer bloco, com validação de conflitos e leitura real do mapa (sem heurística/`remap_uncertain`).
- **Globais**: tela completa de I/O, display, footswitches, EXP, drum, looper, EQ global, tap tempo e calibração.
- **Backup 100%**: `.ampbak` com preset base + snapshots + moduladores + ext slots + IRs + Clones + NAM (blobs baixados do pedal), com restore transacional quando P1 estiver disponível.
- **Performance**: afinador poly e telemetria de DSP/drum/looper na interface do PC (P1).

Se algo desta proposta conflitar com o firmware, proponha a alternativa e documente em `Docs/PC_LINK_V2.md`; o importante é que os recursos e os critérios de aceite da §12 sejam atendidos. Qualquer dúvida de formato pode ser alinhada com o backend do editor (`pc_editor/backend/ampero_studio/protocol.py`).

---

## Anexo A — Resumo dos endereços V2

| Endereço | Nome | CMD | Fase |
| :---: | :--- | :---: | :---: |
| `0x00030000` | `CAPS` | 0x11 | P0 |
| `0x00030001` | `PRESET_EXT_GET` | 0x11 | P0 |
| `0x00030002` | `PRESET_EXT_WRITE_BEGIN` | 0x12 | P0 |
| `0x00030003` | `PRESET_EXT_WRITE_CHUNK` | 0x12 | P0 |
| `0x00030004` | `PRESET_EXT_WRITE_COMMIT` | 0x12 | P0 |
| `0x00030005` | `PRESET_EXT_WRITE_ABORT` | 0x12 | P0 |
| `0x00030006` | `PRESET_STATE_GET` | 0x11 | P0 |
| `0x00030007` | `MOD_TRIGGER` | 0x12 | P1 |
| `0x00030010` | `ASSET_GET` | 0x11 | P0 |
| `0x00030021` | `BUNDLE_WRITE_BEGIN` | 0x12 | P1 |
| `0x00030022` | `BUNDLE_WRITE_CHUNK` | 0x12 | P1 |
| `0x00030023` | `BUNDLE_WRITE_COMMIT` | 0x12 | P1 |
| `0x00030024` | `BUNDLE_WRITE_ABORT` | 0x12 | P1 |
| `0x00030030` | `GLOBAL_GET_FIELD` | 0x11 | P0 |
| `0x00030031` | `GLOBAL_SET_FIELD` | 0x12 | P0 |
| `0x00030032` | `GLOBAL_GET_ALL` (opcional) | 0x11 | P1 |
| `0x00030040` | `LIVE_STATUS_GET` | 0x11 | P1 |
| `0x00030041` | `TUNER_RESULT_GET` | 0x11 | P1 |
| `0x00030050` | `UPDATE_ENTER` (P2, se opção 2) | 0x12 | P2 |
| `0x00030051` | `UPDATE_STATUS` (P2, se opção 2) | 0x11 | P2 |

## Anexo B — Exemplo de leitura de snapshots (bytes no fio)

Ler os primeiros 48 bytes dos snapshots correntes (`kind=0`, `index=0`, `container=1`, `offset=0`, `len=48`):

```text
F0 21 25 7F 4D 50 2D 32  11  00 03 00 01  00 00 01 00 00 00 30  F7
```

| Campo | Bytes |
| :--- | :--- |
| Envelope Hotone | `F0 21 25 7F 4D 50 2D 32` |
| Comando | `11` (requisição) |
| Endereço | `00 03 00 01` (`0x00030001` = `PRESET_EXT_GET`) |
| `kind`, `index`, `container` | `00 00 01` (current, 0, SNAPSHOTS) |
| `offset` u21 | `00 00 00` |
| `len` | `30` (48 bytes crus) |
| Fim | `F7` |

Resposta esperada (esquemática; `<...>` representa 5 bytes de CRC e 96 bytes de dados nibble-paired = 48 bytes crus):

```text
F0 21 25 7F 4D 50 2D 32  12  00 03 00 01
   status kind index container origin total_len(u21) crc32(u35) len data...  F7
   00     00   00    01        02     14 09 00       <5 bytes>   30  <96 bytes>
```

- `status=00` (OK), `kind=00`, `index=00`, `container=01`, `origin=02` (RAM viva).
- `total_len = 1172 (0x494)` → `u21 = 14 09 00`.
- `len = 30` (48 bytes).
- Os bytes de CRC são ilustrativos; o CRC real depende do conteúdo.

## Anexo C — Onde olhar no código atual

| Assunto | Arquivo |
| :--- | :--- |
| Handlers SysEx atuais, endereços, buffers | `Components/MIDI/MidiDeal.c`, `Components/MIDI/MidiDeal.h` |
| Estruturas e validadores | `Components/Effects/snapshot.h`, `modulators.h`, `ext_slots.h`, `champs_settings.h` |
| Persistência e validação de containers | `Drivers/FlexSPI/FlashDataProcess.c` (linhas ~370–520), `MainMCU/Config/FlashSpaceConfig.h` |
| Snapshots no MCU (load/save/recall/resync) | `MainMCU/Audio/audio.c` (`snapshot_load_for_preset`, `SnapshotSyncLiveToActive`, `SnapshotRevertActiveToSaved`, `SavePara`, `snapshot_resync_slot_params`) |
| Moduladores no MCU | `MainMCU/Audio/modulators_ctrl.c/.h`, `Components/Effects/modulators.h` |
| Globais e getters/setters | `MainMCU/Config/config.h` (`GlobalPara_t`), `MainMCU/Audio/audio.c`, `audio.h` |
| NAM/IR/Clone no flash | `Drivers/FlexSPI/FlashDataProcess.h/.c` (`ReadFlashNamA2Data`, `ReadFlashIRData`, `ReadFlashCloneData`) |
| Afinador (17 B) | `Components/Tuner/tuner_dsp_protocol.h`, `MainMCU/Audio/tuner_dsp.c`, `Docs/BUILD015_NOTES.md` |
| Formato do wire de preset e limitações atuais | `pc_editor/docs/PROTOCOL.md`, `pc_editor/docs/DATA_MODEL.md` |
