# Análise do PC Editor Ampero+ Studio e da solicitação PC Link v2

**Data:** 2026-12-31  
**Firmware analisado:** Release 1.0 = Build 029 (`45e52bc`; tag de release `v1.0`)  
**Solicitação analisada:** [`PC_LINK_V2_REQUEST.md`](PC_LINK_V2_REQUEST.md) (versão 1.0, alvo original Build 027)  
**Software analisado:** `pc_editor/` — Ampero+ Studio 1.0.0 (FastAPI + vanilla JS + `mido` + dispositivo demo)

---

## 1. Parecer executivo

O **Ampero+ Studio** é um editor de PC coerente e bem acabado para o que o protocolo stock/B027 oferece: presets base, edição ao vivo, salvar/carregar, IRs, Sound Clones, NAM, backup/restore e leitura de globais. A solicitação **PC Link v2** é, na maior parte, aditiva, compatível com o protocolo stock, não exige mudança de layout de flash e não exige alteração obrigatória no MainDSP para o P0.

Ela **não pode ser implementada literalmente como está escrita**. Há quatro pontos que precisam ser corrigidos/decididos antes de começar:

1. **O `base_wire` stock não serve como base canônica no firmware 1.0 (Build 029).** Desde o Build 028, `PcEditorCompatibleModel` substitui modelo e parâmetros de slots nativos/NAM/remapeados por um placeholder stock (modelo 0) nas leituras/notificações `MIDI_PRESENT_DATA`/`MIDI_RUNING_DATA`/`CURRENT_*`. `PRESET_EXT_GET` recupera categoria/modelo real, mas **não** recupera os parâmetros reais desses slots. O `BUNDLE` proposto (base wire + ext + snapshots + moduladores) perderia os parâmetros reais de qualquer preset com efeito nativo, NAM ou Any-Effect. É preciso expor também o **preset base real** (sem máscara de compatibilidade stock) por um endereço V2 novo.
2. **O orçamento de ROM do MainMCU é muito menor do que o documento supõe.** O Build 029/Release 1.0 está com **324.700 / 325.888 B de `FIRMWARE_ROM` (99,64%, apenas 1.188 B livres)**, não os ~3,2 KB do Build 027. Um `pc_link_v2.c` completo (P0 + P1) não cabe sem uma estratégia explícita de ROM: flag de compilação, otimização agressiva e/ou recuperação de espaço no firmware.
3. **As funções de gravação/validação existentes não atendem ao contrato “validar antes, sem sanitizar”.** `WriteFlashPresetModulators` aceita `BankNum` 99..197 e calcula endereço na região user (bug real de escrita em endereço errado); `WriteFlashPresetSnapshots`, `WriteFlashPresetExtSlots` e `WriteFlashPresetModulators` reescrevem magic/version/CRC/flags antes de gravar; `ExtSlotsValidate` não existe; `ModulatorsIsValid` só confere magic/version/CRC, sem validação semântica. O V2 precisa de validadores estritos e gravadores “sem mutação” novos/derivados.
4. **Há erros factuais e lacunas na tabela de globais e no mapa de flash.** Exemplos: o endereço inicial dos Clones é `0x00660000` (não `0x00640000`) e o dos IRs de usuário é `0x006E0000` (não `0x006C0000`); `SetGlobalTapTempoMs` não existe; a calibração EXP grava `Min + 3` no setter; o hardware Ampero Mini só implementa um subconjunto de `GetFS_Fun/SetFS_Fun`; `GlobalSave()` é diferido em 10 ms; vários setters têm `_assert_`/clamp/limites que o handler V2 precisa validar antes de chamar.

**Recomendação:** tratar o PC Link v2 como um projeto de firmware próprio (por exemplo, Build 030 ou Release 1.1), com contrato `pc_link_v2.h` + `Docs/PC_LINK_V2.md` + vetores dourados, começando pela Fase 0 (higiene/validação/ROM) e depois P0. O PC Editor pode continuar operando em modo legado contra o firmware 1.0 para presets stock, mas **só ficará 100% funcional contra o firmware novo após o V2 incluir o preset base real** e o editor passar a usar o V2 para leitura/escrita completa.

---

## 2. O que o PC Editor já entrega hoje

### 2.1 Arquitetura e maturidade

- Backend FastAPI local em `127.0.0.1:8765`, 1 worker, fila única de comandos, SSE (`/api/events`), jobs para uploads, modo demo persistente e transporte USB via `mido`/`python-rtmidi`.
- Frontend vanilla ES modules, sem Node/bundler/CDN, 8 telas (Conexão, Editar, Presets, NAM, Sound Clone, IRs, Backup, Global), pt-BR.
- Cobertura de testes declarada no RC2: 51 testes de backend, QA-A 51/51, QA-B 54/54, QA-C 52/52, design OK; 42/42 critérios `ACC-*` de software.
- **Alvo real: Build 027 (`b474dc2`).** O próprio README/`ARCHITECTURE.md` §11 (L-17) declara que **o Build 028 não é suportado** porque `PcEditorCompatibleModel` troca nativos/NAM/remapeados por placeholders stock. O Release 1.0 (Build 029) mantém exatamente esse comportamento de export do Build 028.
- **Validação física pendente:** HWP-01..10 (USB real, pedaleira física, tempos, uploads reais, gravação em flash) não foram executados; tudo foi validado contra o demo/portas falsas.

### 2.2 Recursos que o editor já cobre (contra B027)

| Recurso | Estado no editor | Depende de quê no firmware |
| :--- | :--- | :--- |
| Preset base (99 factory + 99 user) | Ler, editar ao vivo (modelo/params/bypass/volume/BPM/ordem), salvar em U01–U99, exportar/importar `.ampreset.json` | `MIDI_PRESENT_DATA`/`MIDI_RUNING_DATA`, `U*_TYPE`/`U*_PARAMETERS`, CCs, `SAVE_CTRL`/`UPATCH_NAME_1`, `CURRENT_*` (só representável) |
| NAM A2 (8 slots) | Preview/`.nam`→`.nama2`, upload por job, lista, delete, cofre local por SHA-256 | `NAM_A2_UPLOAD_BEGIN/CHUNK/COMMIT`, `NAM_A2_DELETE_SLOT`, `Tools/nam_tool.py` |
| IRs (60 factory + 10 user) | Preview WAV, upload, rename, delete, lista | `MIDI_IR_DATA`, `IR_RENAME`, `DELET_IR_FILE`, `Tools/Bin/SysWavIR.bin` |
| Sound Clone (10 slots) | Upload `.ampclone.json`/`.bin`, rename, delete, lista | `MIDI_CLONE_DATA`, `CLONE_RENAME`, `DELET_CLONE_FILE` |
| Backup/restore | `.ampbak` com hashes, dry-run, pré-backup; IR/Clone dependem de cache local de uploads; NAM depende do cofre local | Limitação de protocolo: não há leitura do corpo de IR/Clone/NAM |
| Globais | Leitura via `MIDI_GLOBAL_DATA` + consultas dedicadas; **escrita apenas do canal MIDI** (0..16) | Blob legado com colisões de índice; setters SysEx existentes limitados |
| Snapshots | Apenas recall S1–S4 via CC 92 | Sem leitura/escrita dos containers |
| Moduladores | Nenhuma UI/API de edição | Sem protocolo |
| Any-Effect (remap) | Exibe heurística/`remap_uncertain`; bloqueia edição de modelo/params quando incerto | Sem leitura/escrita do `PresetExtSlots_t` |
| Atualização de firmware | Fora do escopo | Bootloader/updater não documentado no repositório |

Consequências da limitação de protocolo atual (L-02..L-17 em `pc_editor/docs/ARCHITECTURE.md`): snapshots/moduladores/ext-slots não trafegam; backup em USB não baixa o corpo de IR/Clone/NAM; não há comando para apagar preset user; `CURRENT_*` só aceita presets representáveis (categoria = slot, sem remap); canais/extras de globais são somente leitura.

### 2.3 Impacto do Build 028/029/1.0 sobre o editor atual

O `PcEditorCompatibleModel` (`MainMCU/Audio/audio.c:1765`) retorna modelo 0 quando o slot não usa categoria stock/modelo na faixa stock. Em `Upload_Preset_Data` (`Components/MIDI/MidiDeal.c:1099`) e `UploadUseData` (`:1367`), para slots placeholder o modelo vira 0 **e os parâmetros são substituídos pelos defaults do modelo 0**; o mesmo vale para alvos de EXP/Quick Access e notificações (`AudioToMidi.c`).

O `SavePara` (`MainMCU/Audio/audio.c:3247`) grava no `PresetPara_t` uma cópia com `LoadAlgorNum` mascarado para 0, mas mantém os parâmetros reais em `AlgorPresetPara` e grava o ID/categoria real no `PresetExtSlots_t`. No carregamento, `ReadParaSet` (`:3140`) lê o preset base, sobrescreve `LoadAlgorNum` com os IDs reais do ext-slots e valida/abre pelo modelo real. Ou seja, **no pedal os dados reais existem**, mas o caminho SysEx stock os esconde de propósito para o PC Editor oficial continuar abrindo.

Isso confirma o item 3 da solicitação e reforça a necessidade de um caminho V2 **sem máscara** para o preset real; apenas `PRESET_EXT_GET` + o wire stock atual não basta.

---

## 3. Lacuna crítica do contrato proposto: `BUNDLE` e preset base real

O documento propõe:

- `BUNDLE` com `base_wire[920]` “exatamente o wire devolvido por `MIDI_PRESENT_DATA`/`MIDI_RUNING_DATA`”;
- `PRESET_EXT_GET` para `EXT_SLOTS` e os demais containers.

No Release 1.0 isso é inconsistente para presets com efeitos nativos, NAM ou slots remapeados:

- `MIDI_RUNING_DATA`/`MIDI_PRESENT_DATA` devolvem **placeholder** (modelo 0 + parâmetros default) para esses slots;
- `EXT_SLOTS` informa a categoria/modelo real, mas não os parâmetros reais;
- portanto, um round-trip `BUNDLE` feito a partir do wire stock **apaga/substitui os parâmetros reais** dos slots afetados;
- o mesmo vale para `GET /api/current` do editor atual contra o 1.0: blocos nativos/NAM/remap aparecem como modelo stock placeholder (L-17).

**Correção necessária no contrato V2:**

1. Adicionar um caminho de leitura do preset base real. Opções:
   - `PRESET_BASE_GET` (`0x00030008` ou um `container=0x00 BASE` dentro de `PRESET_EXT_GET`), retornando o wire canônico **sem máscara** (modelo/params reais, categoria real via `EXT_SLOTS`), ou o `PresetPara_t` bruto (556 B) + `EXT_SLOTS`.
   - Melhor para o editor: um wire canônico V2 de 920 B com os mesmos offsets do wire stock, mas com `model` codificado pela **categoria real** do slot e parâmetros reais convertidos para a representação de wire do editor; o `EXT_SLOTS` continua dizendo qual categoria/modelo decodifica cada bloco. Documentar em `Docs/PC_LINK_V2.md` como valores sync-linked são convertidos, para não repetir as ambiguidades atuais.
2. Definir que o `base_wire` do `APB1` bundle é **esse wire real V2**, não o wire mascarado de `MIDI_PRESENT_DATA`/`CURRENT_*`. OU incluir no bundle o `PresetPara_t` bruto/real separado.
3. Manter `MIDI_PRESENT_DATA`/`MIDI_RUNING_DATA`/`CURRENT_*` com o comportamento stock-compatible para não quebrar o PC Editor oficial Hotone; o PC Link v2 é o caminho de fidelidade total para o Studio.
4. Critério de aceite novo: preset com efeito nativo (ex.: Morning Glory), NAM (AMP 60..67) e remap (ex.: FX1 no slot REVB) deve fazer round-trip V2 **byte a byte**, incluindo todos os parâmetros, bypass, assignments, snapshots, moduladores e ext-map.

Sem essa correção, o P0 “100%” não é atingido para justamente os recursos que motivaram o Build 028.

---

## 4. Orçamento de ROM/RAM e estratégia de implementação

### 4.1 Números atuais (Release 1.0 / Build 029)

| Região | Usado | Limite | Uso | Livre |
| :--- | ---: | ---: | ---: | ---: |
| MainMCU `FIRMWARE_ROM` | 324.700 B | 325.888 B | 99,64 % | **1.188 B** |
| MainMCU `FIRMWARE_RAM` | 104.308 B | 110.592 B | 94,32 % | 6.284 B |
| MainDSP `FIRMWARE_ROM` (ITCM) | 142.544 B | 144.384 B | 98,73 % | 1.840 B |
| MainDSP `FIRMWARE_RAM` (DTCM) | 85.576 B | 89.088 B | 96,06 % | 3.512 B |
| MainDSP `VOIDEO_SDRAM` | 2.627.888 B | 3.997.696 B | 65,74 % | 1.369.808 B |

O documento cita ~3,2 KB livres no Build 027; no Build 029 há **menos de 1,2 KB**. O P0 (containers + assets + globais + state) e mais ainda o P1 (bundle + live status + tuner + trigger) não cabem sem planejamento.

### 4.2 Memória de trabalho disponível

- Existe `MidiIRDataBuff_t` (`LARGEBUFFLEN = 17*1024`, `MidiIRPatchDataBuff` em `Components/MIDI/MidiDeal.c:120`) usado por IR/Clone/preset. É suficiente para um staging de container (máx. 1.172 B) e bundle (2.472 B), mas é **compartilhado** com os fluxos legados. O V2 precisa de estado de posse (`BUSY`), token, timeout de 30 s e limpeza em abort/erro; nunca assumir o buffer se um upload legado estiver aberto.
- `s_nam_a2_scratch` (`NAM_A2_SLOT_BYTES = 32.768 B`, em `MainMCU/Audio/audio.c:1726`) é acessível via `GetNamA2ScratchBuf()`. É grande o suficiente para `ASSET_GET` de NAM, mas **também é usado por upload/commit NAM e `SetNamA2Slot`**; reutilizar exige serialização e proteção contra concorrência.
- Novos estáticos do V2 (`token`, `deadline`, `crc_cache`/metadados por slot, flags) são pequenos (<~200 B), mas cuidado com buffers locais de 1.172 B (snapshot) ou 2.472 B (bundle) na pilha do handler; preferir o staging persistente.

### 4.3 Recomendações de ROM

1. **Não adicionar P0 e P1 no mesmo commit.** Implementar em fases e medir `FIRMWARE_ROM` a cada uma.
2. Compilar `pc_link_v2.c` com `-Os` e sem strings de UI (o contrato é binário; mensagens de erro só códigos/status). Não usar `printf`/tabelas de texto.
3. Reutilizar ao máximo os getters/setters/validadores existentes em vez de duplicar lógica; handlers enxutos em `switch` de endereço (o `SysExSendDeal`/`SysExRequestDeal` atual já tem milhares de linhas; adicionar novos `case` lá também consome ROM).
4. Criar `#define AMPERO_PC_LINK_V2 1` (ou flag de build equivalente) para permitir builds sem V2 e isolar o custo; decidir se o build oficial 1.1 sai com P0 (e P1 depois).
5. Se necessário, recuperar ROM em código/strings existentes (auditar `MainMCU.map`: strings de UI duplicadas, código legado/obsoleto, funções de diagnóstico). O mapa atual tem margem quase nula; **não prometer P0+P1 sem essa recuperação**.
6. Evitar aumentar o MainDSP: P0 é todo no MainMCU; `MOD_TRIGGER` e `TUNER_RESULT` P1 reutilizam `ADDR_MOD_TRIGGER`/`ADDR_GET_TUNER` existentes. DSP RAM/ROM não são o gargalo para P0.

---

## 5. Auditoria por módulo da solicitação

### 5.1 `CAPS` (`0x00030000`) e convenções gerais

- Viável e barato. `GetVersions1()` (`MainMCU/Audio/audio.c:4946`) já retorna `DISPLAY_VERSIONS` (`"V2.2 Ampero+ ChampsLab B029"`), então o firmware pode preencher `fw_version` sem string nova; o handler deve limitar o tamanho ao buffer e definir o que ocorre se o texto for maior que o espaço do frame.
- Separar claramente **versão do protocolo V2** (`ver_major=1, ver_minor=0`) de **release do firmware** (1.0/Build 029). O documento usa “1.0” para ambos; isso pode confundir o editor. Sugestão: `CAPS` retorna `proto_major/minor` e `fw_version` ASCII separado; o editor deve testar `CAPS` (não a string) para decidir o caminho V2.
- `max_raw=48` é compatível com os buffers atuais: frame de escrita máximo = 14 + 1(token)+3(offset)+1(len)+96(nibbles) = 115 B; resposta `PRESET_EXT_GET` ≈ 110 B de dados + envelope = ~124 B; `MidiCmdDataBuff`/`MidiDataBuff` tem 512 B (`CACHE_SIZE=512`) e o USB MIDI tem 9 KB de buffers de entrada/saída. O limite real é o `SysExRequestSend` que só copia se `MidiCmdLen < sizeof(SendDataBuff)` (512) — qualquer resposta V2 deve ficar bem abaixo disso.
- O filtro do USB (`USBD_MIDI.c`) entrega o SysEx completo em `MIDI_F0_Proc`; o editor serializa uma requisição por vez, então não é necessário protocolo concorrente.
- `caps` só deve anunciar bits realmente implementados. Se P1/P2 não estiverem no build, bits 4..8 devem ser 0; o editor precisa degradar graciosamente por capacidade, não por versão.
- O PC Editor precisa atualizar `protocol.py` (`READ_ADDRESSES`, `write_address_allowed`, `send_frame_allowed`, `MAX_RAW`), `demo_device.py` e os testes para reconhecer o bloco V2; hoje a allowlist rejeita qualquer endereço novo e o demo só fala B027. Isso é trabalho do lado do editor, mas é necessário para o teste de contrato.

### 5.2 Containers do preset (`PRESET_EXT_GET/WRITE_*`, `PRESET_STATE_GET`)

**O que já existe:**

- Estruturas e tamanhos corretos: `PresetSnapshots_t` 1.172 B, `PresetExtSlots_t` 64 B, `PresetModulators_t` 312 B.
- `ReadFlashPresetSnapshots/ExtSlots/Modulators` já leem user e factory tail (`BankNum` 0..98 user, 99..197 factory; tail em `0x700000 + 0x10000/0x30000/0x34000`).
- `GetCurrentExtSlots()` e `ModulatorsGetCurrent()` existem; `RecallSnapshot`, `SnapshotSetEditAll`, `SnapshotGetEditAll`, `GetActiveSnapshot`, `SnapshotSyncLiveToActive` existem; `ModulatorsAnyActive`, `ModulatorsSyncToDsp`, `ModulatorsTrigger` existem.
- `PresetSnapshotsIsValid`, `SnapshotSlotIsValid`, `ExtSlotsIsValid`, `ModulatorsIsValid` fazem validação básica de magic/version/CRC.

**Lacunas e riscos:**

1. **Acesso aos snapshots atuais:** `s_cur_snapshots` e `s_active_snap` são `static` em `audio.c:1430-1431`; não há getter/setter de container nem função pública para aplicar um container de snapshots sem duplicar a lógica de `snapshot_apply_slot_to_live` (também `static`). É preciso adicionar APIs internas em `audio.c` (ou mover o handler V2 para dentro de `audio.c`/um módulo com acesso via funções) para:
   - obter uma cópia/ponteiro consistente de `s_cur_snapshots` (e `default_snap`, `active_snap`, `edit_all`);
   - validar semanticamente snapshots contra o ext-map/modelos efetivos;
   - aplicar um container `kind=0` atomicamente (ou aplicar o snapshot ativo via o mesmo caminho de `RecallSnapshot`/`snapshot_apply_slot_to_live`), atualizando `HardwareParamter.PresetPara`, volume, tempo, bypass e DSP;
   - gravar `kind=1` sem alterar o preset corrente.
2. **`PRESET_EXT_GET` kind=0 SNAPSHOTS:** o documento pede chamar `SnapshotSyncLiveToActive()` antes de serializar. Isso é uma **mutação em RAM** durante uma leitura e altera o CRC do container ativo; é aceitável se o contrato disser que “GET current sincroniza tweaks vivos”, mas o editor precisa saber que o CRC/bytes podem mudar depois de um GET e que `default_snap`/`active_snap` podem ser afetados. Alternativa mais limpa: capturar uma cópia temporária do snapshot ativo sem alterar o estado, ou documentar explicitamente o efeito colateral e incluí-lo no `generation`.
3. **`SavePara` x `default_snap`:** `SavePara` (`audio.c:3314-3318`) captura o estado vivo no snapshot ativo e **força `s_cur_snapshots.default_snap = s_active_snap`** antes de gravar. Se o V2 setar `default_snap` diferente de `active_snap` e depois o usuário salvar o preset por `SAVE_CTRL`, o valor será sobrescrito. Definir a semântica (ex.: `active_snap` é sempre o default no save? ou separar “snapshot ativo” de “default_snap”?) e ajustar `SavePara`/contrato.
4. **Validação sem sanitização:** `WriteFlashPresetSnapshots` (`FlashDataProcess.c:394`) altera `default_snap` inválido para 0, reescreve magic/version/CRC de cada slot; `WriteFlashPresetExtSlots` (`:446`) chama `ExtSlotsRefreshFlagsAndCrc` (sanitiza categoria/flags/CRC); `WriteFlashPresetModulators` (`:498`) chama `ModulatorsRefreshCrc` e tem o bug de aceitar `BankNum` 99..197. O V2 deve validar **antes** e gravar uma cópia canônica sem “consertar silenciosamente”; se normalizar, devolver o container normalizado no ACK (o documento já prevê, mas as funções atuais não seguem isso).
5. **`ExtSlotsValidate` não existe:** `ExtSlotsIsValid` só verifica magic/version/CRC e a regra AMP NAM vs múltiplos AMP; **não** verifica `effect_id < AudioAlgorCun[cat]` (isso é feito indiretamente em alguns pontos), conflitos de legado/clone, coerência de `flags` (`EXT_SLOT_FLAG_NATIVE`, `EXT_SLOTS_CONTAINER_CUSTOM`), `reserved == 0`, orçamento de CPU (`EXT_SLOTS_MAX_CPU_PCT`) nem todos os campos. `ExtSlotsRefreshFlagsAndCrc` recalcula flags/CRC. É preciso criar um `ExtSlotsValidateStrict(const PresetExtSlots_t*)` em `ext_slots.h` (compartilhado com testes host) que valide sem mutar.
6. **`ModulatorsValidateStrict` não existe:** `ModulatorsIsValid` só valida magic/version/CRC. `ModulatorsRefreshCrc` sanitiza campos fora de faixa. É preciso validar semântica strictamente (todos os campos da §5.4 do documento, incluindo pads/reserved zero, `steps 1..16`, ranges de rate/attack/... e rotas) sem chamar `ModulatorsRefreshCrc`.
7. **Escrita `kind=1` sem carregar o preset:** `SavePara(PresetNum)` é a única rotina de gravação de preset civil e faz `ReadParaSet(PresetNum, 1, ...)` no final, ou seja, **carrega o slot no estado vivo** e dispara DSP/IR/NAM/moduladores. Para V2 `PRESET_EXT_WRITE_COMMIT kind=1` em slot não corrente, é preciso uma rotina nova que grave base + ext + snapshots + moduladores no slot sem tocar no preset atual (ou documentar que `kind=1` só é permitido no slot corrente, o que não atende restore/backup). O bundle também precisa disso.
8. **Aplicação de `EXT_SLOTS` em `kind=0`:** substituir `s_cur_ext_slots` e recompilar a cadeia atual é mais complexo do que “copiar e revalidar”:
   - `PresetParaCheck` recebe contexto de ext-map e pode **sanitizar** parâmetros para default/clamp;
   - `PresetParaChange` usa `GetSlotCategory`, `SetIRWavNum`/`SetNamA2Slot` e `ADSP_SetPresetPara`; precisa atualizar `HardwareParamter.PresetPara.LoadAlgorNum` real, `AlgorPresetPara` e `s_cur_ext_slots` juntos;
   - `SetSlotCategory` mexe em um slot e tem rollback próprio; para um mapa completo, é preciso funções `ApplyExtSlotsToCurrent`/`ApplyPresetState` com validação prévia e caminho de rollback em caso de falha de DSP/SPI;
   - snapshots antigos podem ficar inconsistentes com modelos/categorias novos; decidir se o V2 recalcula/clampa snapshots no commit de ext-map ou se rejeita por conflito.
9. **`generation` não existe:** não há contador de geração nem tracking de “dirty”/“snapshots vieram da flash” no MCU atual. O `PRESET_STATE_GET` proposto precisa de:
   - um `uint32_t`/`uint16_t generation` incrementado em todos os pontos que mudam o preset corrente/containers: `ReadParaSet(flag=1)`, `SavePara`, `CURRENT_*`, `ADDR_SET_*` (parâmetro/modelo/bypass/volume/BPM/sequência), `RecallSnapshot`, `SnapshotCopy/Revert`, `SetSlotCategory`, `SetAlgor`, `ClearUserPara`, carga por PC/CC/PC, etc.;
   - definição de quais edições incrementam geração e se `PRESET_STATE_GET` só lê;
   - flags `snapshots_from_flash`, `ext_custom`, `dirty`, `mod_active`: algumas deriváveis (`ModulatorsAnyActive`, `GetCurrentExtSlots`, `SnapshotGetEditAll`), outras novas (`from_flash`, `dirty`).
10. **CRC-32:** `crc32()` em `FlashDataProcess.c:577` é `static` e não exportada; `nam_a2_compute_blob_crc32` é inline em `nam_a2_format.h` com semântica específica (zera campo CRC). Para o V2, criar helper CRC-32 IEEE único (tabela ou bitwise) compartilhado e usado em containers/assets; cuidado com custo de CPU/ROM (tabela de 256 entradas = 1 KB de ROM se não for reutilizada a existente; verificar se `crc32tab` já está no binário e expor/uso por outro arquivo).
11. **Staging/token/timeout:** `MidiIRDataBuff_t` é um buffer único global; não há estado de staging V2. Adicionar `s_v2_stage` (kind, container, index, total_len, crc, received, token, deadline via `GetSysTime()`, flags) e garantir que `PRESET_EXT_WRITE_BEGIN`/`BUNDLE_WRITE_BEGIN` falhem com `BUSY` se houver staging V2 ou upload legado em curso; expirar em 30 s e limpar em abort/erro/sucesso. O código legado de IR/Clone/CURRENT usa o mesmo buffer sem dono; o handler deve negar `BUSY` se `PresentCurentNum`/upload legado estiver ativo, ou usar um buffer dedicado de 2,5 KB se houver RAM.

### 5.3 `MOD_TRIGGER` (`0x00030007`)

- Existe `ModulatorsTrigger(uint16_t mod, uint8_t action)` em `modulators_ctrl.c:210`, que chama `ADSP_ModTrigger` (`dsp_realtime_control.c:1086`). O retorno de `ADSP_ModTrigger` é hoje ignorado (`ModulatorsTrigger` retorna `void`), então não há como o V2 devolver `NOT_READY`/`HARDWARE_ERROR` se o DSP não responder.
- Ação: alterar/adicional função que valide `mod < MOD_COUNT`, `action ∈ {1,2,3}` e retorne o status do SPI; atualizar `ModulatorsTrigger` ou criar `ModulatorsTriggerEx`. `ADSP_ModTrigger` usa `adsp_send_snapshot_frame`, que retorna 0/1; mapear para `NOT_READY`/`HARDWARE_ERROR` sem derrubar o preset.
- P1, baixo custo; não requer mudança no MainDSP (endereço `ADDR_MOD_TRIGGER` já tratado em `Process1`? confirmar: `Process1` case `ADDR_MOD_TRIGGER` chama `ModEngineTrigger`; e `MIDI_write_data` reconhece o endereço — já existe no build atual).

### 5.4 `ASSET_GET` (`0x00030010`)

**Já existe:**

- `ReadFlashIRData(file, &IRWav)` lê IRs factory 0..59 (`FLASH_SYS_IR_WAV_DATA_START_ADDER + FileNum*sizeof(IRWav_t)`) e user 60..69 (`FLASH_RSER_IR_WAV_DATA_START_ADDER + (FileNum-60)*sizeof(IRWav_t)`). `IRWav_t` = 32 B nome + 1.024 × int32 = 4.128 B.
- `ReadFlashCloneData(0..9, &CloneNam)` lê `FLASH_RSER_CLONE_NAM_DATA_START_ADDER + FileNum*sizeof(CloneNam_t)`. `CloneNam_t` = 32 B + 2.048 × uint32 = 8.224 B.
- `ReadFlashNamA2Data(slot, buf, maxlen, &outlen)` lê header+payload e confere CRC-32; `ReadFlashNamA2Name` lê só o nome; `NAM_A2_HEADER_SIZE = 824`, `NAM_A2_SLOT_BYTES = 32.768`.
- `ReadFlash...` endereços: **ver correção no §6**: Clone começa em `0x00660000` (128 KB), IR user em `0x006E0000` (128 KB), NAM em `0x00620000` (256 KB), factory IR em `0x00680000` (384 KB).

**Lacunas/decisões:**

1. **`MidiIRPatchDataBuff` (17 KB) não comporta NAM de até 32 KB.** O documento sugere usar o staging existente de 17 KB, mas `ReadFlashNamA2Data` exige um buffer com `total_len` de até 32.768 B. Opções: usar `GetNamA2ScratchBuf()` (32 KB, já existente), mas protegendo contra conflito com upload/commit/NAM ativo; ou fazer leitura paginada direta da flash (PageRead por chunk) com CRC incremental e sem buffer de 32 KB. A segunda opção é mais limpa para memória/segurança, mas mais código.
2. **CRC-32 e total_len por chunk:** a resposta sempre inclui `total_len` e `crc32` do recurso completo. Se o handler recalcular CRC de 32 KB a cada chamada de 48 B, uma leitura de NAM (até ~683 chunks) leria ~22 MB de flash e recalcularia CRC 683 vezes — inaceitável em tempo real/UI. É preciso cachear `(total_len, crc32, valid)` por asset/slot (invalidar em upload/delete/rename/commit) ou permitir `crc32=0`/cálculo só no primeiro chunk com contrato explícito. O mesmo vale para IR/Clone (cerca de 86/172 chunks; cachear é recomendável).
3. **NAM: primeiro chunk:** `offset=0,len=1` ainda precisa ler o header para obter `payload_bytes` e `total_len`, e validar CRC do blob inteiro. Definir se um NAM com CRC inválido retorna `NOT_FOUND`/`CRC_MISMATCH`/`HARDWARE_ERROR`; `ReadFlashNamA2Data` retorna erro genérico. O `ASSET_GET` deve validar e devolver `NOT_FOUND` para slot vazio/inválido.
4. **Detecção de “vazio”:** IR user vazio hoje é detectado por `CheckUserIRWav` se **qualquer** byte do nome (primeiros 32 B) for `0xFF`; Clone vazio é detectado em `CheckUserCloneNam` de forma esquisita (checa só os primeiros `sizeof(CloneName)/2` = 16 bytes?); IR/Clone factory não têm noção de vazio. Definir critérios estáveis (ex.: nome todo `0xFF`/`0x00`/CRC zero) e documentar; o editor precisa distinguir slot vazio de ativo inválido.
5. **Mapeamento de argumentos:** o documento define `asset_type=1` IR user 0..9, `2` IR factory 0..59, `3` Clone 0..9, `4` NAM 0..7. Internamente `ReadFlashIRData` usa `FileNum` absoluto (0..59 factory; 60..69 user) e `ReadFlashCloneData` usa 0..9; o handler precisa converter corretamente (`slot + USER_IR_NUM_MIN` para user IR, `slot` para factory), não confundir com o índice lógico do editor.
6. **`ASSET_GET` response fields:** status+type+slot+total_len(u21=3)+crc32(u35=5)+len+96 nibbles = 108 B, cabe; `offset=(u21)` e `len` validar 1..48, `offset < total_len`; se `offset >= total_len` → `INVALID_ARG`/`RANGE`; se `len` passa do fim, retornar só o disponível (como o documento já define). Para NAM, `total_len` pode ser 824..32.768; `u21` cobre.
7. **Flash read performance/blocking:** PageRead de IR/Clone/NAM na main loop do MCU pode bloquear o atendimento de UI/MIDI; cache e streaming por chunk ajudam. Testar tempo de resposta USB.

### 5.5 Globais V2 (`GLOBAL_GET_FIELD/SET_FIELD`)

**Getters/setters existentes:** a maior parte dos nomes citados existe em `audio.h`/`audio.c`; porém há divergências importantes entre a proposta e o firmware real:

1. **`SetGlobalTapTempoMs` não existe.** Existe `GetGlobalTapTempoMode/SetGlobalTapTempoMode` e `GetGlobalTapTempoMs`, mas não um setter de `global_tap_ms`. É preciso adicionar uma API validada (`240..1500`), gravar `ChampsSettingsStore` (`s_champs_settings.global_tap_ms`) e, se `tap_mode == GLOBAL`, aplicar ao vivo via `SetTapTemmpoVal`/`ApplyCurrentTapTempo` (hoje `ApplyCurrentTapTempo` é `static` em `audio.c:77`). Além disso, `SetGlobalTapTempoMode` atual **não chama `ApplyCurrentTapTempo`** ao trocar o modo; o V2 precisa de um wrapper que altere modo e aplique o tempo imediatamente, ou o editor terá que chamar `GLOBAL_SET_FIELD(global_tap_ms)` depois.
2. **Calibração EXP:** `GetEXPCalibrationMinMax` retorna o valor armazenado em `HardwareParamter.EXPCalibration.EXPCalibrationMin/Max/Trigger`; `SetEXPCalibrationMinMax(EXP_Num, Min, Max, Trigger)` grava `Min + 3` em `EXPCalibrationMin[EXP_Num]` (`audio.c:4500-4507`), **não valida faixa**, **não salva** (o chamador precisa de `SaveEXPCalibrationData`). Se o editor fizer GET (recebe `Min`) e SET com o mesmo valor, o mínimo cresce +3 a cada round-trip. É preciso:
   - definir se o field V2 expõe o valor “lógico” (sem o offset +3) ou o armazenado;
   - corrigir/adicionar setter sem o +3 (ou aplicar `-3` antes de chamar) e validar min/max/trigger na faixa real do ADC (conferir `GetADVal`/`EXPProcess`, que usam leituras de 0..~255/ADC escalado; o boot aplica `EXPCalibrationDataCheck` com clamps);
   - chamar `SaveEXPCalibrationData()` no commit e reler.
3. **Tabela de FS (footswitches):** `GetFS_Fun` (`audio.c:4597`) só retorna valores reais para os casos 0,1,2,3 (FS1/FS2 click/hold), 8 (`FS1AndFS2_Click`) e 11/13 (`ExternalFS_L_Click`/`ExternalFS_R_Click`); casos 4-7,9,10,12,14,15 retornam 0; `SetFS_Fun` ignora os casos 4-7,9,10,12,14,15. O documento lista `fs3_click/hold`, `fs4_click/hold`, `fs1_fs2_click`, `fs2_fs3_click`, `fs3_fs4_click`, `ext_fs_l/r_hold`, `ext_fs_lr_click` como RW — no Ampero Mini **não há FS3/FS4 físicos** nem setters para esses casos. A tabela V2 deve listar apenas campos implementados ou marcá-los `READ_ONLY`/ausentes; não prometer escrita que o hardware ignora.
   - Além disso, os setters/getters usam o enum **interno** `FS_Fun` (0..`FS_MAX_FUN-1` = 0..22; `FS_FUN_PC_MCU[]` faz o mapeamento para o PC legado). O contrato V2 precisa dizer se `value` é o enum interno ou o PC; o editor atual lê o blob legado com mapeamento `FS_FUNC_PC_MCU` e precisará de uma tabela explícita para exibir nomes. Escolher o enum interno estável e documentar a tabela completa em `pc_link_v2.h`/`Docs/PC_LINK_V2.md`.
   - `SetFS_Fun` valida `FS_Fun < FS_MAX_FUN` (23); `SetLooperFS_Fun` **não valida** o valor (só `FS_Num < 4`), limite real `LOOPER_FS_MAX_FUN=9`; validar antes.
4. **`lcd_brightness`:** `GetLCDBacklight/SetLCDBacklight` são **0/1** (liga/desliga backlight), não um brilho 0..100; `SetLCDContrast` é 0..100. O editor deve rotular corretamente ou o contrato deve chamar de `lcd_backlight` (0/1) e documentar.
5. **`skin`:** `SetSkin` (`audio.c:4977`) **clampa** valores ≥ `SKINCOLOR_NUM` para 0 silenciosamente; o V2 deve validar `value < SKINCOLOR_NUM` e retornar `RANGE` em vez de deixar o setter mascarar.
6. **`sleep_time`:** `SetSleepTime` (`audio.c:4992`) indexa `uint8_t time[9]` com `SleepTime` sem bounds check — valor >8 é leitura fora do array (risco de corrupção/assert). O V2 deve validar `0..8` antes de chamar.
7. **`global_eq_para[0..7]`:** `SetGlobalEQPara` faz clamp silencioso para min/max (`audio.c:5124`) e chama DSP com retries/`Reset_ADSP`; o V2 deve validar a faixa (expor `GetParaMinValGlobalEQ/GetParaMaxValGlobalEQ` via função MCU) antes e rejeitar com `RANGE`, além de reenviar o valor confirmado.
8. **Persistência diferida:** `GlobalSave()` (`audio.c:83`) apenas seta `StructAudio.GlobalSavetime = 10`; a gravação real ocorre em `AlogParaPro_1ms` ~10 ms depois (`WriteGlobalData`). `SetUSBOut_Gain` (`audio.c:4856`), `SetNameNumSel` e `SetDreamLoopSync` **não chamam `GlobalSave()`** (outros como `SetUSB_INGain`, `SetInputGain`, `SetBPM...` chamam). Para o contrato “persistir antes do ACK”, o V2 deve:
   - validar e chamar o setter;
   - chamar/garantir gravação síncrona (`WriteGlobalData(&HardwareParamter.GlobalPara)` ou equivalente) ou forçar o flush do timer antes de responder; não confiar no `GlobalSave` diferido para um ACK imediato;
   - reler via getter e devolver `readback`/`HARDWARE_ERROR`.
9. **Campos voláteis/por sessão:** `ctrl2_fs_switch`/`ctrl3_fs_switch` (`CTRL2_FS`/`CTRL3_FS`) são `Reserve[18/19]` de sessão (não persistir; o `PRESET_STATE`/reset zera); o documento já marca volátil; o V2 não deve chamar `GlobalSave` para eles.
10. **Validação antes de `_assert_`:** praticamente todos os setters têm `_assert_` (ex.: `SetInputGain` ≤40, `SetUSB_INGain` ≤40, `SetUSBOut_Gain` ≤26, `SetLCDContrast` ≤100, `SetLCDBacklight` ≤1, `SetTunerRefFre` 432..447, `SetTunerMode` ≤2, `SetDrumVol` ≤255, `SetLoopPlayVol/RecVol` ≤255, `SetLoopPRE_POST/Speed/Order` ≤1, `SetNoCAB_Isolate` bytes ≤1, `SetBankPreSeleFlag` ≤1, `SetEXP2ConnectType` ≤2, `SetCTRL2/3_FS` ≤1, `SetEQOnOff` ≤1, `SetInput...`). O handler V2 **não pode** chamar setter antes de validar a faixa; deve ter uma tabela `field_id -> min, max, access, volatile, getter/setter` e retornar `RANGE`/`READ_ONLY`/`INVALID_ARG` sem tocar no estado. O documento já pede isso; a implementação precisa de metadados explícitos em `pc_link_v2.c`.
11. **Campos ausentes/ambíguos do documento:** incluir no contrato `drum_play_state`/`tuner_on`? São runtime e devem ir para `LIVE_STATUS`; `EXPCalibration` tem a particularidade do +3; `global_tap_ms` precisa setter; `SetTunerMode` é o modo do afinador (0..2), enquanto `TunerONOFF` (`HardwareParamter.TunerState`) é runtime e controlado pelo `TUNER_RESULT_GET`/tela; não confundir `tuner_mode` com `tuner_on`.
12. **`GLOBAL_GET_ALL`:** opcional; se implementado, paginar com CRC-32 e ordem de field ID; se não, o editor fará ~55 leituras; cada leitura deve ser barata (sem DSP call) para não travar a fila.

### 5.6 `BUNDLE APB1` (`0x00030021..24`, P1)

- Tamanho 2.472 B = 4 (`APB1`) + 920 (base wire) + 64 (ext) + 1.172 (snapshots) + 312 (moduladores) está correto aritmeticamente.
- **Bloqueador:** o `base_wire` proposto é o wire stock mascarado; ver §3 — precisa ser o wire real V2 ou incluir o `PresetPara_t` real separado. Sem isso, import/restore de presets com nativos/NAM/remap perde dados.
- **Validação:** precisa de uma função MCU `ValidateV2Bundle` que valide:
  - CRC-32 do bundle e 4 bytes mágicos;
  - `base_wire` (920 B) CRC soma/estrutura e **representação real** (modelos por categoria do ext-map, parâmetros dentro das faixas reais, sync-linked, `load_algor` real, seq permutação, assignments);
  - `ExtSlotsValidateStrict` + coerência do base com o ext map;
  - snapshots com os modelos/categorias reais do bundle (não os atuais do pedal);
  - moduladores strict;
  - regras de conflito (NAM×AMP, clone legado, orçamento CPU);
  - qualquer erro → nada muda (RAM/flash).
- **Aplicação `kind=1`:** precisa gravar `PresetPara_t` base no slot user (com a máscara stock apenas na cópia de flash, mantendo parâmetros reais no layout), `PresetExtSlots_t`, `PresetSnapshots_t`, `PresetModulators_t` no slot sem carregar o slot no corrente; se o slot for o corrente, aplicar em RAM/DSP; reler/conferir. `WriteUserBankData` existe, `WriteFlash...` precisam de validação prévia e sem sanitização; hoje não há escrita transacional em flash: uma falha entre as 4 gravações pode deixar slot parcial. Definir se o commit é “melhor esforço com verificação/rollback” ou gravar em staging e reconstruir; no mínimo relatar `HARDWARE_ERROR` e nunca alterar o preset corrente antes de todas as validações.
- **Aplicação `kind=0`:** aplicar base real + containers na RAM corrente (DSP via `ADSP_SetPresetPara`/`ADSP_ApplySnapshot`, snapshots, moduladores, ext map) sem gravar flash; se algo falhar no DSP, tentar restaurar o estado anterior ou reportar erro; `generation` incrementa.
- **Compatibilidade:** manter o caminho `CURRENT_*` legado intacto para o PC Editor stock; o `BUNDLE` é o caminho novo do Studio.

### 5.7 `LIVE_STATUS_GET` / `TUNER_RESULT_GET` (P1)

**`LIVE_STATUS_GET`:**

- Existem fontes para preset corrente (`GetBankNum`, `GetActiveSnapshot`, `SnapshotGetEditAll`), DSP load (`GetAudioProcessTime` → `ADSP_GetAudioProcessTime`, `DspLoadConsumeReportUs` no DSP), drum (`GetDrumONOFF`, `GetDrumType`, `GetDrumBpmVal`, `GetDrumVol`), looper (`GetLoopState`, `GetLoopPlaySpeed`, `GetLoopPlayOrder`, `GetLoopRecTime`, `GetLoopPlayProgress`), IR ativo (`GetIRWavNum`), moduladores (`ModulatorsAnyActive`), ext custom (`GetCurrentExtSlots`/flags).
- Lacunas:
  - `GetDrumPlayProgress` está **vazia** (`audio.c:4014-4016`); não há progresso de drum disponível sem implementar no DSP/estado.
  - `GetLoopState(..., is_from_dsp=1)`, `GetLoopRecTime`, `GetLoopPlayProgress` fazem chamadas SPI ao DSP com retries e, em falha, **`Reset_ADSP`** (`audio.c:4115-4260`). Um polling de `LIVE_STATUS` não pode chamar essas funções diretamente por risco de reset/bloqueio; é preciso cachear/atualizar em background ou criar getters não bloqueantes com timeout/`NOT_READY`.
  - `UndoRedo` é vazio e não há getter de `undo_available`; `progress`/`rec_time` precisam de unidade/arredondamento definidos.
  - `GetAudioProcessTime` chama `ADSP_GetAudioProcessTime` a cada chamada e retorna microssegundos (`process_time`); o documento pede `dsp_load_permille` 0..1000 e `overload`; é preciso converter/obter `_param.audio_process_time` (DSP load) e definir overload (ex.: `overload_cnt`/`DSP_LOAD_OVERLOAD_US`), preferencialmente via cache/telemetria já recebida.
  - `GetIRWavNum` retorna o IR global atual (`HardwareParamter.GlobalPara.IRWavNum`); confirmar se reflete o IR do slot CAB corrente quando CAB não está no slot 4/remap; pode precisar de `Grab` do modelo do slot CAB.
  - Layout binário fixo deve ser documentado em `pc_link_v2.h`/`Docs/PC_LINK_V2.md` e ter `schema_version`, `total_len` e CRC-32; paginação consistente com `ASSET_GET`.
- `TUNER_RESULT_GET`:
  - `TunerDspResult_t`/17 B existem (`tuner_dsp_protocol.h`), `TunerDspPackResult`/`UnpackResult` prontos.
  - `TunerClientStart/Stop/SetA4/Tick` (`MainMCU/Audio/tuner_dsp.c`) pertencem à tela do afinador (`tuner_screen.c:976/1136/1141`); `TunerClientTick()` só é chamado quando a tela do afinador está aberta; `TunerClientGetResult` retorna cache. `TunerClientStart` zera resultado e envia `ADSP_SetTunerConfig(1, freq)`; `TunerClientStop` desliga.
  - O V2 precisa de um serviço de polling/estado independente da tela ou de uma API que: (a) se a tela do pedal estiver ativa (`TunerClientIsActive()`), apenas devolva o último resultado sem desligar/alterar o tuner do pedal; (b) se o PC ativar (`enable=1`), ligue o tuner no DSP com a referência atual e faça polling periódico (ex.: no `1ms`/loop principal ou a cada chamada com rate-limit) chamando `TunerClientTick` ou equivalente; (c) `enable=0` só desligue se o pedido do PC era o dono (não desligar o tuner da tela do pedal). O `time.c` já usa `TunerClientIsActive()` para não interferir no modo tuner; preservar essa lógica.
  - `TunerDspGetResult`/`ADSP_GetTunerResult` retorna 17 B do DSP; `TunerClientTick` valida note <12/0xFF; o V2 deve devolver exatamente os 17 B nibble-paired (34 nibbles) e `status=NOT_READY` se o DSP não responder; não usar `Reset_ADSP` para leitura.

### 5.8 Atualização de firmware (`UPDATE_ENTER/STATUS`, P2)

- O repositório não documenta o protocolo do bootloader/`FRMW`/updater stock (o próprio documento reconhece). Sem fonte/README do bootloader, não é possível implementar com segurança `UPDATE_ENTER` nem validar assinatura/CRC/recuperação.
- Recomendação: **não implementar P2 nesta fase**; no máximo entregar documentação do caminho stock/updater (se o time tiver os detalhes do bootloader) ou deixar o update para o PC Editor oficial Hotone. Não expor comando que apague/escreva firmware sem protocolo de recuperação documentado.

---

## 6. Correções factuais e bugs encontrados no firmware atual

| Item | Documento/suposição | Realidade no Release 1.0 (Build 029) | Ação |
| :--- | :--- | :--- | :--- |
| Mapa de flash — Clones | `0x00640000` | **`0x00660000`** (128 KB; NAM ocupa `0x00620000..0x0065FFFF`) | Corrigir `pc_link_v2.h`/docs/testes |
| Mapa de flash — IR user | `0x006C0000` | **`0x006E0000`** (128 KB; IR fábrica `0x00680000..0x006DFFFF`; SysBank `0x00700000`) | Corrigir `pc_link_v2.h`/docs/testes |
| Demais endereços | NAM `0x00620000`, snapshots `0x00798000`, ext `0x007B8000`, moduladores `0x007C1000` | Conferem; Champs `0x007C0000`, Global `0x007F0000`, EXP cal `0x007FE000` | Manter; documentar mapa completo |
| `WriteFlashPresetModulators` | Grava sempre user mesmo com `BankNum > 98` | Confirmado: `FlashDataProcess.c:498-508` aceita `BankNum <= SYS_BANK_NUM_MAX(197)` e calcula `FLASH_USER_MODULATORS_START_ADDER + BankNum*312` | **Corrigir já** (rejeitar `BankNum > USER_BANK_NUM_MAX`), antes de qualquer V2 |
| Escritores de container | “Validar antes; sem sanitização” | `WriteFlashPresetSnapshots` altera `default_snap`/magic/version/CRC; `WriteFlashPresetExtSlots` chama `ExtSlotsRefreshFlagsAndCrc`; `WriteFlashPresetModulators` chama `ModulatorsRefreshCrc` | Criar escritores estritos ou validar antes e gravar sem refresh |
| `ExtSlotsValidate` | Citado no pedido | Não existe; `ExtSlotsIsValid` só valida magic/version/CRC + regra AMP/NAM | Implementar validador semântico strict em `ext_slots.h` |
| `ModulatorsValidate` | Pedido diz validar semântica sem sanitizar | `ModulatorsIsValid` só magic/version/CRC; `ModulatorsRefreshCrc` sanitiza | Implementar `ModulatorsValidateStrict` sem mutação |
| `SetGlobalTapTempoMs` | Não existe (o pedido reconhece) | Confirmado; `SetGlobalTapTempoMode` não aplica tempo imediatamente | Adicionar setter interno validado + aplicar/gravar |
| Calibração EXP | Getter/Setter + Save | `SetEXPCalibrationMinMax` grava `Min+3`; não valida nem salva; `Get...` retorna o valor armazenado | Definir semântica (lógico vs armazenado), corrigir offset/validação e salvar |
| FS (footswitches) | Tabela com FS1..FS4/ext hold/combos RW | Mini não tem FS3/FS4; `GetFS_Fun` só devolve 0,1,2,3,8,11,13; `SetFS_Fun` ignora 4-7,9-10,12,14,15; `SetLooperFS_Fun` não valida 0..9 | Reduzir tabela ou marcar não suportado; documentar enum interno vs PC |
| `lcd_brightness` | Nome sugere brilho | `SetLCDBacklight` só aceita 0/1; `SetLCDContrast` 0..100 | Renomear/limitar `lcd_backlight` 0/1 |
| `sleep_time` | Campo RW | `SetSleepTime` indexa `time[9]` sem bounds check; >8 é OOB | Validar 0..8 no V2 e corrigir setter |
| `skin` | RW | `SetSkin` clampa ≥ SKINCOLOR_NUM para 0 | Validar no V2; retornar `RANGE` |
| Persistência global | “Persistir em flash” | `GlobalSave()` só arma timer de 10 ms; alguns setters (`SetUSBOut_Gain`, `SetNameNumSel`, `SetDreamLoopSync`) não chamam `GlobalSave` | Validar, chamar setter e gravar sincronamente/forçar flush antes do ACK |
| `SetGlobalEQPara` | Validar antes | Clamp silencioso e DSP com retries/`Reset_ADSP` | Validar faixa antes; evitar clamp/assert; confirmar |
| ROM MCU | ~3,2 KB livres (B027) | **1.188 B livres** (Build 029, 99,64%) | Plano de ROM/flag/recuperação (§4) |
| Base wire/BUNDLE | wire de `MIDI_PRESENT_DATA`/`MIDI_RUNING_DATA` | Esses wires mascaram modelo/params de nativos/NAM/remap no Build 028/029/1.0 | Adicionar leitura V2 do preset real; ajustar bundle (§3) |
| `ReadFlashNamA2Data` / staging | Usar `MidiIRPatchDataBuff` (~17 KB) | NAM pode ter 32.768 B; staging tem 17 KB; existe `s_nam_a2_scratch` 32 KB mas compartilhado | Stream/cache ou usar scratch com exclusividade |
| `PRESET_STATE` | generation/dirty/flags | Não existem contador de geração nem tracking de dirty/from_flash | Adicionar hooks/estado no MCU |
| Afinador | `TUNER_RESULT_GET enable` | `TunerClient` é da tela; `TunerClientTick` só roda na tela; `TunerClientGetResult` em cache | API/arbitragem de dono + polling independente |
| Looper/Drum status | Get sources | `GetDrumPlayProgress` vazia; `UndoRedo` vazio; getters de looper chamam DSP e podem chamar `Reset_ADSP` | Implementar/definir campos; usar cache não bloqueante |
| Módulo `PC_LINK_V2` no editor | — | Allowlist/`protocol.py` só aceita endereços stock; demo é B027; README/ARCHITECTURE dizem “Build 028 não suportado” | Atualizar backend/demo/testes/documentação do editor junto com o firmware |

---

## 7. Plano recomendado para a próxima versão do firmware

### Fase 0 — Pré-requisitos (firmware hygiene, sem V2 ainda)

1. Corrigir `WriteFlashPresetModulators` para rejeitar `BankNum > USER_BANK_NUM_MAX` (bug crítico) e adicionar teste host.
2. Criar validadores strict sem mutação em headers compartilhados:
   - `ExtSlotsValidateStrict` (categoria/effect id, flags, reserved, conflitos legado/clone/NAM×AMP, CPU budget, container custom);
   - `ModulatorsValidateStrict` (todos os campos e padding/reserved/CRC-16);
   - `SnapshotsValidateStrict` (estrutura + CRC-16 + regras semânticas com modelos/categorias do ext-map).
3. Criar escritores/leitores MCU strict e APIs de estado:
   - snapshot current get/apply/save sem efeitos colaterais inesperados; ext-map apply; generation/dirty/from_flash;
   - `ModulatorsTriggerEx` com retorno; persistência síncrona de globais; setters faltantes/corrigidos (`SetGlobalTapTempoMs`, calibration raw, sleep validation etc.).
4. Definir a estratégia de ROM e criar `#define AMPERO_PC_LINK_V2` + esqueleto de `pc_link_v2.h` (endereços, status, IDs, tabela de fields e tamanhos) e testes de contrato; medir ROM.

### Fase 1 — P0 essencial (com flag)

1. `CAPS` + `PRESET_STATE_GET` + `PRESET_EXT_GET`.
2. `PRESET_EXT_WRITE_BEGIN/CHUNK/COMMIT/ABORT` para `SNAPSHOTS`, `EXT_SLOTS`, `MODULATORS` (current e user; factory read-only; 30 s timeout; token; CRC-32; validação strict).
3. **`PRESET_BASE_GET` real V2** (ou container `BASE`) + extensão do bundle; sem isso o P0 não cobre nativos/NAM/remap.
4. `ASSET_GET` (IR user/factory, Clone, NAM) com cache de CRC/tamanho e sem buffer de 32 KB desnecessário.
5. `GLOBAL_GET_FIELD/SET_FIELD` com tabela validada (apenas campos suportados; calibrar EXP com semântica correta; flush de persistência) + `GLOBAL_GET_ALL` se couber.

### Fase 2 — P1

1. `BUNDLE APB1` com base real V2, validação completa antes de mutação, `kind=0/1`, escrita user sem carregar corrente, verificação/erro e `generation`.
2. `MOD_TRIGGER` com status.
3. `LIVE_STATUS_GET` com snapshot cacheado/não bloqueante (sem `Reset_ADSP` em polling) e `TUNER_RESULT_GET` com dono/arbitragem do tuner.
4. Atualizar `Docs/PC_LINK_V2.md`, `pc_link_v2.h` e cliente Python de referência/vetores dourados.

### Fase 3 — P2

- Somente após documentar o bootloader/updater: documentação do caminho stock ou `UPDATE_*` seguro; não bloquear P0/P1 nisso.

---

## 8. Critérios de aceite adicionais que o firmware deve provar

Além dos critérios da §12 do pedido:

- **Preset real:** round-trip V2 de preset com nativo (ex.: Morning Glory/TS808), NAM (slots AMP 60..67) e remap Any-Effect preserva **todos** os parâmetros, assignments, ext-map, snapshots e moduladores byte a byte; `MIDI_PRESENT_DATA` continua stock-compatible (placeholder) para o editor oficial.
- **Flash seguro:** `WriteFlashPresetModulators` rejeita factory/user inválido; nenhum caminho V2 escreve em factory; validações ocorrem antes de qualquer `FlashAnyWrite`/`EraseSectorRT`; write de bundle/container não deixa slot parcial em caso de erro reportado.
- **Sem asserts:** teste de fuzz/valores fronteira para todos os field IDs e containers; nenhum valor V2 alcança `_assert_`/`hintProcess`/OOB (`SetSleepTime`, FS, calibração, etc.).
- **Persistência:** após ACK de `GLOBAL_SET_FIELD` (campos persistidos), calibration, containers/user e bundle, reboot mantém o valor lido de volta; `GlobalSave` diferido não pode perder alteração.
- **Status não invasivo:** `LIVE_STATUS_GET`/`TUNER_RESULT_GET` não bloqueiam a UI/DSP, não chamam `Reset_ADSP` e não desligam o tuner da tela do pedal.
- **ROM:** build oficial com V2 P0 (e P1 quando habilitado) com 0 warnings/0 erros e memória dentro dos limites; testes host atualizados + vetores dourados.
- **PC Editor:** backend/allowlist/demo/QA atualizados para `CAPS` e V2; modo legado continua funcionando quando o pedal não responde V2.

---

## 9. Decisões que precisam de alinhamento antes da implementação

1. **Preset base real:** aceitar `PRESET_BASE_GET` como novo endereço/container e mudar o bundle para base real V2? (Recomendado: sim.)
2. **ROM:** o release oficial sai com P0 apenas (P1 atrás de flag) ou vamos liberar ROM removendo/otimizando recursos existentes? Qual o orçamento mínimo aceitável?
3. **Escopo P1:** `BUNDLE`, `LIVE_STATUS` e `TUNER_RESULT` entram na mesma versão ou em versão seguinte? P2 fica fora?
4. **Globais não suportados no Mini:** remover da tabela ou expor como somente leitura/constante? (FS3/FS4/ext holds etc.)
5. **Semântica de `default_snap` x `active_snap`:** o save deve preservar `default_snap` escolhido pelo V2 ou continuar forçando `default_snap = active_snap`?
6. **Staging/atomicidade:** compartilhar `MidiIRDataBuff_t` com bloqueio `BUSY` (menos RAM) ou reservar buffer dedicado (~2,5 KB) para o V2? Como definir falha parcial de bundle em flash?
7. **PC Editor:** o Studio 1.0 atual só fala B027; a próxima versão do editor precisa entrar junto com o firmware V2 (ou o firmware precisa manter compatibilidade total com o Studio 1.0 em presets stock)? Definir matriz de compatibilidade e versão mínima.

---

*Documento de análise gerado a partir do código do firmware Release 1.0 (Build 029) e do PC Editor Ampero+ Studio 1.0. Sem alterações de código de firmware ou do editor nesta etapa.*
