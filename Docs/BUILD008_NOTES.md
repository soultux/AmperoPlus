# Champs Lab Build 008 — correção do crash de Quick Access/EXP (slot × categoria)

**Substitui o Build 007** (não usar o `.bin` do 007 — ele contém o bug abaixo).
Branch: `champs-lab-build008-rc` (base `champs-lab-build007-rc`). `main` intocada.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Mini_ChampsLab_Build008.bin`
- Tamanho: 7.686.552 bytes
- SHA-256: `9615cc093ae8c04a5eda099ea676d2c7a29d81fd096111c736839a525932633b`
- Identificação na pedal: **V2.2 ChampsLab B008**

## Bug corrigido (erro da foto)

Sintoma: tela vermelha `Record the error and restart` / `error code: ParaNum <= GetPareNum(cat, Effect)` / `ErrorFile: ..\Drivers\audio\audio.c` / `ErrorLine: 2393` (assert dentro de `GetPara()`).

Causa: com **Any Effect in Any Block**, o índice do slot (0..8) deixou de ser igual à categoria do efeito (0..8). Vários pontos do código original ainda passavam o **slot** como se fosse a **categoria** para `GetPareNum/GetParaMaxVal/GetParaMainVal/GetParaName/GetParaValDisplay/GetAlgorName`:

- `PresetParaCheck`: validação do **Quick Access** (3 knobs) e dos alvos de **EXP** usava `GetPareNum(Modo, Effect)` com Modo = slot → deixava `ParaNum` inválido para o modelo real; na Home, o desenho dos knobs chamava `GetPara()` e disparava o assert. Também não validava o slot 8 (REVB).
- `SetKnobControl`, `SetEXPControlAlgorTarget`, `set_pedal_algo_target`: asserts usavam `AudioAlgorCun[slot]`/`GetPareNum(slot, ...)`.
- `preset_home_screen.c` (quick settings, `KnobTextDisplayShow`, `DataChangeFunc`, loop da Home): consultas de parâmetro com slot em vez de categoria + sem re-sincronizar `ParaNum` quando o modelo/categoria do slot mudava.
- `ctrl_exp_settings.c` (telas GLOBAL › CTRL/EXP), `exp_target_control.c` (aplicação do pedal EXP) e `diagnostic_dialog.c`: mesma confusão slot × categoria.

### Correção
- Novo helper `GetAlgorCategory(slot_ou_categoria)` em `MainMCU/Audio/audio.c/.h` (resolve `0..8` via `GetSlotCategory`, demais valores passam direto).
- `PresetParaCheck` agora resolve a categoria pelo mapa de ext slots que está sendo carregado (`PresetCheckCategory(extSlots, slot)`), valida os 3 knobs de Quick Access (incluindo REVB) e os alvos de EXP com `ParaNum >= GetPareNum(cat, Effect)` → reseta para 0.
- Todos os call sites de consulta de parâmetro em Home, CTRL/EXP, EXP target, edição e diagnóstico passam a usar a categoria resolvida.
- `SetKnobControl` / `SetEXPControlAlgorTarget` / `set_pedal_algo_target`: asserts corrigidos para a categoria real.
- Home (`NormalWorking1ms`): antes de qualquer consulta, re-sincroniza o Quick Access se o modelo/categoria do slot mudou ou se `ParaNum` está fora da faixa do modelo vivo.
- Teste de regressão estático novo (`Tools/tests/test_config_guards.py::test_no_unresolved_slot_as_category_calls`) impede reincidência de slot cru nessas funções.

## Inclui tudo do Build 007
A1 (CTRL2/3 × Global EQ + guards), hardening (NAM×AMP, snapshot×modelo), A2 (tela Global EQ), A3 (Global Tap Tempo + botão BPM).

## Portões (2026-12-30)
- Build limpo DSP+MCU: **0 erros / 0 warnings**.
- Testes host: **42/42 OK** (inclui o novo scan de slot×categoria).
- Memória: DSP FIRMWARE_RAM 78.272 B (87,9%), OCRAM 27.268 B (83,2%); MCU FIRMWARE_RAM 102.424 B (92,6%), OCRAM 62.124 B (94,8%).
- `cppcheck`/`clang-tidy` indisponíveis no ambiente (compensado por `-Wall` 0 warnings + testes host + revisão).
- Empacotamento único: `Ampero_Mini_ChampsLab_Build008.bin`.

## Roteiro rápido na pedal
1. Gravar o B008 e conferir versão **V2.2 ChampsLab B008**.
2. **Regressão do crash**: carregar o preset que dava erro ("WB BASE") e navegar Home/Edit/CTRL-EXP vários minutos; abrir quick settings e tocar os knobs; trocar preset, usar S1–S4, EXP/CTRL.
3. Quick Access/EXP com slot remapeado: atribuir um knob rápido ou alvo EXP a um efeito num slot de categoria trocada (Any-Effect), trocar o modelo do slot e voltar — não pode travar.
4. Repetir o roteiro do Build 007 (Global EQ, CTRL2/3, Global Tap/BPM, NAM×AMP, snapshots×modelo). **Deixar GLOBAL EQ = OFF antes de gravar firmware anterior.**
