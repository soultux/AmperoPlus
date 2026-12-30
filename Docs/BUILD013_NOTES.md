# Champs Lab Build 013 — notas de release (candidato a teste)

Branch: `champs-lab-build013-rc` (base `champs-lab-build012-rc`). `main` intocada.

## Correção B013b (freeze ao selecionar TS808 / drives waveod)

- **Causa raiz confirmada**: ao inserir os 5 drives waveod em FX1/FX2/FX3, as tabelas de metadados foram sobrescritas em vez de acrescidas: `SyncTab.c` (`FX1/FX2/FX3_SyncTab` e `FX1/FX2/FX3_Max`) ficou com 67/67/35 entradas, sem os 5 novos modelos; os arrays de nomes/contagens/defaults também tinham perdido `Z_RackComp` (FX1/FX2) e `Z_Vibrato` (FX3). Ao selecionar TS808 (índice 67 em FX1/FX2 ou 35 em FX3), `SetAlgor()` chamava `ReturnPara()` → `JudgeSyncProc()`, que lia `SyncTab[cat][67/35]` fora do array e desreferenciava ponteiro inválido (hardfault/freeze do MCU). O mesmo valia para Muff/Treble/RAT/Fuzz.
- **Correção**: entradas `Z_RackComp`/`Z_Vibrato` repostas e os 5 drives acrescentados ao final de nomes, contagens, defaults, `SyncTab` e `Max`; contagens de modelos no `MidiMapping.h` atualizadas (FX1/FX2=72, FX3=40); `snapshot_resync_slot_params()` e `snapshot_apply_slot_to_live()` com guarda de modelo/categoria inválidos; `s_cur_snapshots` alinhado a 4 bytes.
- **Teste de regressão**: `test_fx_metadata_tables_aligned_with_enum` compara comprimento e posição das entradas em todas as tabelas.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Mini_ChampsLab_Build013b.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Mini_ChampsLab_Build013b.bin`
- Tamanho: 7.874.688 bytes
- SHA-256: `ff99eb5ad54d7052235a3eb88e4011f02f33621190358b5943451375fa90ec0c`
- Identificação na pedal: **V2.2 ChampsLab B013b** (splash + Global > About)
- Build limpo: 0 warnings / 0 erros; testes host: 50/50 OK.
- Build B013 original (substituído): 7.874.280 bytes, SHA-256 `e23bbcb0edbfb3110206f3f197530dd64f0a026ca5aa62c7b3e20476357390f1`.

## O que entrou (top 3 do estudo do waveod)

### 1) Snapshots 2.0 (S1–S4 por preset)
- **Menu de snapshot**: segure (long-press ~0,65 s) um dos botões S1..S4 na Home.
  - **COPY S[n] -> S1..S4**: copia bypass, volume, tempo e todos os parâmetros do snapshot de origem para o destino (mantém o nome/identidade do destino). Se o destino for o snapshot ativo, o som muda na hora.
  - **REVERT ACTIVE S[n]**: descarta edições não salvas do snapshot ativo, restaurando-o dos snapshots salvos no flash e reenviando as diferenças ao DSP.
  - **EDIT ALL: OFF/ON**: quando ON, alterações de parâmetro, bypass, volume do patch e tap tempo são aplicadas a **todos os 4 snapshots** do preset (em vez de somente ao ativo). O modo volta para OFF ao carregar um preset.
- **Trocar o modelo de um bloco preserva os valores por snapshot**: cada S1..S4 mantém seus próprios valores para o novo modelo, com clamp no máximo/quantidade de parâmetros do modelo novo (em vez de redefinir os 4 iguais aos defaults). O snapshot ativo já recebe os valores preservados na hora. (No AMP, os valores são preservados na faixa do novo modelo; confira os ajustes antes de tocar.)
- Dados continuam nos mesmos 128 KB do flash (formato SnapshotSlot_t/PresetSnapshots_t inalterado, CRC preservado).

### 2) Drives de circuito (portados do waveod, licença MIT — crédito nos arquivos)
Aparecem no fim da lista de modelos de **FX1, FX2 e FX3** (podem ser usados em qualquer bloco com Any-Effect):
- **TS808 Ckt** (Green Drive / TS808): Drive, Tone, Level
- **Muff Lite** (Dark Muff Lite / Big Muff Ram's Head 1973): Sustain, Tone, Volume
- **Treble Ckt** (Treble Boost / Rangemaster OC44): Boost
- **RAT Ckt** (Rodent Dist / RAT): Distortion, Filter, Volume, Quality (2x/4x)
- **Fuzz Ckt** (Round Fuzz / Fuzz Face AC128): Fuzz, Volume, Quality (2x/4x)
- São efeitos nativos multi-instância no MainDSP (estado no arena DTCM; workspace de matrizes no SDRAM). O `waveod` reconstrói as matrizes do circuito quando um pot gira; adicionei o hook `poll` no framework nativo e um limite de reconstrução (1 a cada 4 blocos) para não estourar o bloco de áudio. As matrizes são publicadas de forma atômica.
- **Nota de orçamento**: para caber no `FIRMWARE_ROM` do DSP (limite 141 KB), os 5 drives são compilados com `-Os`. O medidor de carga DSP na pedal continua sendo a referência: se RAT/Fuzz + NAM + delay + reverb passar de ~95%, desligue algum efeito ou avise para eu ajustar o orçamento.

### 3) Moduladores por preset (4 moduladores, 4 rotas cada)
- **Como abrir**: segure (long-press ~0,65 s) o botão **CTRL/EXP** (canto superior esquerdo da Home). Toque curto continua abrindo CTRL/EXP. **EXIT** (ou pise em um footswitch) volta para a Home.
- **MOD 1..4**: cada modulador pode ser OFF, LFO, ENV, SEQ ou ADSR.
  - **LFO**: Shape (Sine/Triangle/Square/Saw Up/Saw Down/Random/Smooth), Rate (0,05–20,00 Hz), Sync (Off ou divisões 1/1..1/16 do tap tempo), Phase (0–99%).
  - **ENV**: Sens (-20..+40 dB), Attack, Release (segue o nível da guitarra na entrada).
  - **SEQ**: Steps (1–16), Step # (seleciona o passo), Step Val (0–100%), Rate, Sync, Glide (%).
  - **ADSR**: Trigger (Hold, Latch, One Shot, **Pick**), Attack, Decay, Sustain, Release, Hold, Pick Lvl (-60..0 dB). O modo **Pick** dispara sozinho a cada palhetada acima do nível — é o modo padrão. O botão **TRIG** dispara um toque/one-shot do modulador selecionado (útil para testar Hold/Latch/One Shot; no Latch, cada TRIG alterna abrir/fechar).
- **Rotas (R1..R4 por modulador)**: cada rota escolhe um parâmetro de qualquer bloco (`<`/`>` no alvo; `OFF` desativa) e uma profundidade 0–100% (`<`/`>` na profundidade). A modulação é **aditiva** sobre o valor base do parâmetro: `valor = clamp(base + mod(0..1) * depth% * max, 0..max)`. O valor salvo no preset/snapshot não é alterado (a modulação só age no áudio ao vivo). Várias rotas no mesmo parâmetro somam.
- **Persistência**: os moduladores ficam gravados por preset em uma região nova de 64 KB no flash (`0x7C1000..0x7D0FFF`, comporta os 198 presets), com magic/versão/CRC-16; são salvos junto com o preset (Save) e recarregados ao trocar preset. Presets sem dados carregam todos os moduladores OFF.
- **Custo no DSP**: ~0,1k instruções por rota/bloco; o motor roda antes da cadeia de efeitos. O estado dos moduladores é pequeno e o código coube no orçamento do DSP.
- **Limitação desta v1**: o gatilho externo de ADSR por footswitch/MIDI ainda **não** foi ligado; use **Pick** (automático) ou o botão **TRIG** na tela. Renomear snapshots também não entrou (nomes continuam SNAP 1..4).

## Arquivos principais alterados/adicionados

- Snapshots 2.0: `MainMCU/Audio/audio.c/.h`, `MainMCU/GUI/Screens/snapshot_menu.c/.h`, `MainMCU/GUI/Screens/preset_home_screen.c`.
- Drives: `Components/Effects/Custom/waveod/` (novo: `waveod_dk.h`, `waveod_os.h`, `waveod_drive.h`, 5 blocos `.c`, `circuits/*.h`), `Components/Effects/NativeFX/native_fx_registry.c/.h`, `Components/Effects/ext_slots.h`, metadata em `MainMCU/Audio/fx*_parameters.c`, `effect_parameter_defaults.c`, `algorithm_id_map.*`, `config.h`; hook `poll` em `MainDSP/Audio/app_algorithm.c`, `app_msg_process.c`.
- Moduladores: `Components/Effects/modulators.h` (modelo/CRC 312 B), `Components/Effects/modulators_engine.c` (motor), `MainDSP/Audio/app_modulators.c`, `MainMCU/Audio/modulators_ctrl.c/.h`, `MainMCU/GUI/Screens/modulator_screen.c/.h`, `Drivers/FlexSPI/FlashDataProcess.c/.h`, `MainMCU/Config/FlashSpaceConfig.h`, `MainMCU/Audio/dsp_realtime_control.c/.h`, `MainDSP/Audio/app.h`, `app_msg_process.c`, `app.h`, `app_state_machine.c`, `config.h`.
- Testes: `Tools/tests/test_waveod_mods.py` (novo), `test_config_guards.py` (guards B013), `test_ext_slots.py`.

## Checklist de teste na pedal

1. **Instalação/identidade**: gravar B013, ligar, conferir splash com **V2.2 ChampsLab B013** no rodapé e áudio normal; conferir em GLOBAL > About.
2. **Snapshots 2.0**:
   - Segurar S2 na Home: abre o menu SNAPSHOT S2 (sem tocar/recalçar S2 ao soltar).
   - Copiar S2->S3; ir em S3 e conferir que o som/parâmetros são os de S2.
   - Fazer uma edição não salva em S1 e usar REVERT ACTIVE S1: deve voltar ao último estado salvo do preset.
   - Ligar EDIT ALL: ON, mudar um parâmetro (ex.: Gain de um drive) e alternar S1..S4: o valor novo deve estar nos 4. Desligar EDIT ALL e confirmar que volta a editar só o ativo.
   - Trocar o modelo de um bloco (ex.: AMP) com valores diferentes em S1/S2: os valores devem ser preservados (limitados ao máximo do novo modelo) em cada S e não resetados iguais.
   - Salvar preset, trocar de preset e voltar: snapshots persistem.
3. **Drives de circuito**:
   - Inserir cada um dos 5 modelos novos em FX1/FX2/FX3 e tocar: devem aparecer no fim da lista de modelos (TS808 Ckt, Muff Lite, Treble Ckt, RAT Ckt, Fuzz Ckt).
   - Girar Drive/Tone/Level/Sustain/Boost/Fuzz/Filter/Volume e confirmar que o som muda de forma audível (reconstrução em até ~4 blocos após parar de girar).
   - Testar bypass ON/OFF (fade sem clique) e Quality 2x/4x no RAT/Fuzz.
   - Observar o medidor de DSP na Home com drives (sozinho, com NAM e com NAM+CAB+delay+reverb). Reportar se houver aviso de overload ou som cortado; nesse caso anotar qual combinação.
4. **Moduladores**:
   - Long-press no CTRL/EXP (canto superior esquerdo): abre a tela MOD 1..4; toque curto continua abrindo CTRL/EXP.
   - MOD1 = LFO (Sine, 1 Hz), rota R1 para um parâmetro audível (ex.: FX2 Volume/Tone), profundidade ~50%: o parâmetro deve oscilar; mudar Shape/Rate/Depth e ver o efeito.
   - MOD2 = ENV rota para outro parâmetro: tocar forte/baixo e ver a resposta; sens/attack/release.
   - MOD3 = SEQ com Steps e Step Val editando passos: a modulação deve percorrer os passos.
   - MOD4 = ADSR (Pick): palhetar e ouvir o envelope; ajustar Pick Lvl; testar TRIG nos modos Hold/One Shot/Latch.
   - Salvar preset, trocar de preset e voltar: moduladores e rotas persistem. Trocar modelo de bloco alvo de uma rota e confirmar que continua funcionando/limitado corretamente.
5. **Regressão**: carregar presets antigos (com snapshots e Any-Effect), trocar snapshots, editar parâmetros sincronizados (Delay Time/Sync, Custom Trem Rate/Sync, etc.), conferir NR/Edit1 e splash animado; teste 14 (Factory Reset/regressão) só no finale, se desejado.

## Observações de risco

- Se algum drive ou combinação de moduladores causar overload no DSP, o aviso de carga já existente aparece na Home. O RAT/Fuzz em 4x são os mais pesados; comece testando os 3 drives leves (TS808/Muff/Treble).
- O modo **Pick** depende do nível de entrada da guitarra; se não disparar, aumente o nível de Pick (mais perto de 0 dB) no MOD ADSR e/ou aumente o volume da guitarra.
- O menu de snapshots e a tela de moduladores são overlays/telas novas no emWin; se tocar algo e a tela parecer lenta, saia para a Home e reporte o passo exato.
