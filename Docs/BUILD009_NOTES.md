# Champs Lab Build 009 — correção do congelamento ao abrir o NR (e do ciclo de categorias ao chegar no NR)

**Substitui o Build 008** (que continua válido para o crash de Quick Access/EXP; este build inclui tudo dele).
Branch: `champs-lab-build009-rc` (base `champs-lab-build008-rc`). `main` intocada.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Mini_ChampsLab_Build009.bin`
- Tamanho: 7.686.616 bytes
- SHA-256: `91398dcfbaf96ed0482ffd769df44a09d217d0df438fc3c685166f4f6b56a734`
- Identificação na pedal: **V2.2 ChampsLab B009**

## Bug corrigido (tela congelada no NR)

Sintoma: em EDIT, selecionar o bloco **NR** e tocar em EDIT → a tela congela na hora, sem mensagem de erro (em qualquer preset). O mesmo acontecia ao ciclar a categoria até **NR**.

Causa: **bug do SWIPELIST do emWin** provocado por uma chamada adicionada no commit `fb4cd98` ("Fix refresh bug"):

- `Edit1PopulateSwipeList()` em `MainMCU/GUI/Screens/preset_edit_screen.c` chamava `SWIPELIST_SetScrollPos(hItem, 0)` no ramo `else` (categorias com **menos de 4 modelos**).
- O **NR é a única categoria com menos de 4 modelos** (3 modelos: Smart Gate, Fast Gate e `[N] Native Gate` → 3 × 60 px = 180 px numa área de 233 px). Todas as outras têm 8 ou mais.
- O `SWIPELIST_SetScrollPos()` do emWin (confirmado desmontando `emWin_M4F.lib`) faz `Pos = max(-ScrollPos, view_height - content_height)`. Com conteúdo menor que a janela, `233 - 180 = 53` → **`Pos` fica POSITIVO (53)**.
- Em `_CalcVisibleItems()` / `_OnPaint()`, com `Pos > 0` e `FirstVisible == 0`, o laço `Pos + item_y > 0` nunca termina (não há item anterior para decrementar `FirstVisible`) → **loop infinito na CPU**, tela congelada sem erro e áudio seguindo no DSP.

Correção:
- `Edit1PopulateSwipeList()` agora só chama `SWIPELIST_SetScrollPos()` quando `algorCun[edit_cat] >= 4`; para listas curtas (NR) o `Pos` permanece 0. `WM_InvalidateWindow(hItem)` continua sendo chamado para redesenhar os itens recém-adicionados.
- Confirmado no ELF final: o branch `cmp r3, #3; bls` pula a chamada a `SWIPELIST_SetScrollPos`.

### Correções de robustez incluídas
- `MainMCU/Audio/dsp_realtime_control.c`: `ADSP_LoadIRData`, `ADSP_ReadIRData`, `ADSP_LoadCloneData`, `ADSP_ReadCloneData`, `ADSP_GetAlgorOFFON`, `ADSP_SetPresetPara` e `ADSP_GetPresetPara` tinham retornos antecipados em erro de SPI sem `StartTouchRead()` — se o SPI falhasse, o toque ficava desligado (tela "morta") até reiniciar. Agora todos usam `_exit:` e sempre restauram o toque.
- `MainMCU/Audio/noise_reduction_parameters.c`: `GetParaNameNR()` / `GetPareNumNR()` agora checam `algor < NR_ALGOR_AMOUNT` (e `ParaNum`) antes de indexar as tabelas.

## Inclui tudo do Build 007/008
A1 (CTRL2/3 × Global EQ + guards), hardening (NAM×AMP, snapshot×modelo), A2 (tela Global EQ), A3 (Global Tap Tempo + botão BPM), correção slot × categoria de Quick Access/EXP do Build 008.

## Portões (2026-12-30)
- Build limpo DSP+MCU: **0 erros / 0 warnings**.
- Testes host: **44/44 OK** (2 novos: `test_edit1_nr_swipelist_scroll_guard` e `test_spi_touch_restore_on_all_exit_paths`).
- Memória: DSP FIRMWARE_RAM 78.272 B (87,9%), OCRAM 27.268 B (83,2%); MCU FIRMWARE_RAM 102.424 B (92,6%), OCRAM 62.124 B (94,8%).
- Empacotamento único: `Ampero_Mini_ChampsLab_Build009.bin`.

## Roteiro rápido na pedal (o que validar)
1. Gravar o B009 e conferir em GLOBAL › About/Hardware a versão **V2.2 ChampsLab B009**.
2. **NR (foco do fix):** Home → EDIT → selecionar **NR** → EDIT. Deve abrir a tela do NR com a lista (Smart Gate / Fast Gate / `[N] Native Gate`) e os parâmetros editáveis; trocar modelo e ajustar Threshold/Release; ON/OFF do NR; voltar e entrar de novo.
3. **Ciclo de categorias:** em EDIT de qualquer bloco, ciclar `<` / `>` passando por **NR** (ida e volta) e por todas as categorias sem travar; escolher um efeito `[N]` e voltar.
4. **NR remapeado (Any-Effect):** colocar NR em outro bloco (ex.: FX1 → NR), editar, e depois usar o bloco NR original com outra categoria — os dois sentidos devem funcionar.
5. Confirmar que os itens já aprovados no B008 continuam OK: Global EQ (telas 1–3, ajuste e persistência), Global Tap (GLOBAL/PRESET, snapshots, reboot), botão BPM na Home, Quick Access/EXP em slot remapeado, CAB IR.
6. **Teste 10 pendente** (agora destravado): Snapshot × troca de modelo — trocar o modelo de um slot (ex.: AMP) e chamar S1..S4, sem valores/sons estranhos; salvar/carregar.
7. **Teste 14 (regressão destrutiva / Factory Reset)** só depois de tudo aprovado, pois apaga dados/conta.
