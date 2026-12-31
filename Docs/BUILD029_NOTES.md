# Release 1.0 (Build 029) — correção do travamento do DSP na troca de preset

## Sintoma reportado
No Build 028, ir de **P01-1** (`WelcomeToAmpero`) → `preset--` → **F33-3**
(`Deluxe Organ`) → `preset--` → **F33-2** (`Dr. W's Grunger`) mostrava a tela preta
de diagnóstico (`hintProcess(NULL)` a partir de `Reset_ADSP`) e um barulho alto/corrompido.
Outros caminhos até F33-2/F33-3 funcionavam.

## Causa raiz
- **DSP (causa principal):** no F33-3 o slot FX2 está com o efeito legado **Harmony**
  (modelo 30), cujos parâmetros de pitch válidos são 0..24 (`kPitchRatioTable[24+pitch]`
  e `harmony_wrap_delay()` com laços `while`). Durante o `ADSP_SetPresetPara` do F33-2,
  os parâmetros novos são primeiro guardados em `algorithm_list[].tmp_param_val`
  (buffer de staging). Porém `app_modulators_process()` copiava `tmp_param_val` para
  `param_val` (parâmetros ativos) de **todos** os slots a cada bloco de áudio, mesmo sem
  moduladores ativos, e `native_fx_poll_all()` também entregava `tmp_param_val` aos polls.
  Assim o Harmony ainda ativo recebeu os parâmetros do slot FX2 do F33-2
  (`knob[0]=100`, `knob[1]=72`), saiu da tabela de proporções e entrou em laço longo/ilegal
  no wrap de delay, travando o loop principal do DSP. Por isso o MCU estourava o timeout
  de 50 ms esperando o flag de SPI no pacote 10 do preset.
- **MCU (agravante):** ao falhar o `SendData` do pacote 10, `ADSP_SetPresetPara` fazia
  `goto _exit` mantendo `ack=1` do pacote anterior (falso sucesso), deixando o preset
  parcialmente transmitido (som corrompido). Além disso `SPI_StartRxData` sempre retornava 0,
  escondendo erros de recepção. Mais tarde outra falha disparava `Reset_ADSP` → tela preta.

## Correções
- `MainDSP/Audio/app_modulators.c`: criado `s_mod_base[9][15]` com a cópia base dos
  parâmetros **ativos** (`param_val`). Os moduladores agora montam o bloco a partir de
  `s_mod_base` e escrevem apenas em `param_val` (nunca em `tmp_param_val`, que continua
  sendo exclusivamente o staging do preset/modelo novo). Novos helpers:
  `app_modulators_sync_all()` e `app_modulators_sync_param(slot, param, value)`.
- `MainDSP/Audio/app_algorithm.c`: `native_fx_poll_all()` passa `param_val` (ativo) ao poll;
  `algorithm_list_load()` chama `app_modulators_sync_all()` ao final, depois de aplicar
  `tmp_param_val` → `param_val` e religar os efeitos do preset novo.
- `MainDSP/Audio/app_msg_process.c`: sincroniza a base em `ADDR_SNAPSHOT_COMMIT`
  (cada delta aplicado) e em `ADDR_SET_PARA` (edição ao vivo não-CAB).
- `MainMCU/Audio/dsp_realtime_control.c`: `SPI_StartRxData` propaga o erro de
  `ReceiveData`; `ADSP_SetPresetPara` zera `ack` em qualquer falha de envio/recepção
  nos 5 blocos de pacotes (sem falso sucesso); `ADSP_LoadIRData`,
  `ADSP_LoadCloneData`, `ADSP_ReadIRData` e `ADSP_ReadCloneData` também limpam `ack`
  em falha de transferência.
- `Drivers/SPI/MainMCU/lpspi1_dma_master.c`: `ReceiveData` retorna erro imediatamente
  no timeout do flag do slave (sem iniciar transferência com o DSP fora de fase) e
  timeouts de DMA em `SendData`/`ReceiveData` desabilitam DMA/LPSPI e sobem o CS.
- Sem mudanças de formato de preset, banco de fábrica, SysEx ou compatibilidade stock.
- Build 028 preservado integralmente (PC Editor stock-compatible, remoção WORSHIP,
  B021–B027, snapshots/ext-slots/moduladores, NAM A2, etc.).

## Validação
- Reprodução em hardware do caminho P01-1 → `preset--` → F33-3 → `preset--` → F33-2
  confirmada como **corrigida** pelo usuário (sem tela preta, sem barulho; presets
  carregam normal). O build final difere do build de validação apenas no bump de versão
  para B029 e nos resets defensivos de `ack` em caminhos de leitura não usados no fluxo.
- Revisão independente (segundo agente): **OK**.
- Testes host: **69/69 OK** (`python3 -m unittest discover -s Tools/tests`).
- Build limpo: **0 warnings / 0 erros**.
- DSP `FIRMWARE_ROM`: 142.544 / 144.384 B (98,73%); RAM 85.576 / 89.088 B (96,06%).
- MCU `FIRMWARE_ROM`: 324.700 / 325.888 B (99,64%); RAM 104.308 / 110.592 B (94,32%).
- **`V2.2 Ampero+ ChampsLab B029`**.
- `Ampero_Plus_ChampsLab_Build029.bin` — 7.881.472 bytes — SHA-256
  `a4b440e469aa2ec64a9a14513e0cbbb09baf444282ecb413f7e20c5896262bf4`
- **Release 1.0**: único release publicado, tag `v1.0` (`Ampero_Plus_ChampsLab_1.0.bin`, mesmo binário/hash do Build 029). As releases antigas (B023–B028) foram removidas do GitHub; o histórico permanece no git.
