# Champs Lab Build 010 — parâmetros com Sync em Snapshots (Custom Trem, Chorus, Delay etc.)

**Substitui o Build 009** (inclui o fix do freeze do NR e tudo do 007/008).
Branch: `champs-lab-build010-rc` (base `champs-lab-build009-rc`). `main` intocada.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Mini_ChampsLab_Build010.bin`
- Tamanho: 7.686.936 bytes
- SHA-256: `f2591d95c20e3e03cbbb994d9d01436e77e6b22a899229eb2c52a8e60f693ef0`
- Identificação na pedal: **V2.2 ChampsLab B010**

## Bug corrigido (Custom Trem "desconfigurava" nos snapshots)

Sintoma (teste 10): no **FX3 › Custom Trem**, se os parâmetros do efeito fossem diferentes entre os snapshots S1–S4 (ou o modo **Sync** fosse diferente), trocar de snapshot mudava/desconfigurava o efeito; o contorno era deixar o Custom Trem idêntico nos 4 snapshots e variar só o ON/OFF.

Causa: o Custom Trem tem o parâmetro **Rate** que depende do **Sync**:
- Sync = OFF → Rate tem faixa 0..100 (Hz livre) e é convertido para a faixa do DSP (0..255);
- Sync = ON → Rate tem faixa 0..10 (subdivisão de tap tempo) e NÃO é escalado.
O mesmo padrão existe em **todos os efeitos com Sync** (Rate/Time/Subdivision): Chorus/Jetter/Revolver/TremJet/Pulser/Vibrato/Phasers no FX1/FX2/FX3, e **Time** nos Delays.

No `RecallSnapshot()` (e na validação/geração de deltas), o máximo/conversão desses parâmetros era avaliado com o estado **do snapshot que estava saindo** (live) e não com o **snapshot de destino**, e os deltas comparavam o valor "cru" MCU em vez do valor convertido para o DSP:
- entrando num snapshot com Sync OFF vindo de um com Sync ON, o Rate era limitado a 10 (max do Sync ON) → efeito mudava de velocidade;
- valores crus iguais podiam converter para valores DSP diferentes (ou vice-versa) e ficar sem delta.
Além disso, ao alternar o **Sync** manualmente, o parâmetro vinculado (Rate/Time) era atualizado na tela/MCU mas **não era enviado ao DSP** até você mexer manualmente nele.

### Correção (genérica para todos os efeitos, não só Custom Trem)
- **`RecallSnapshot()`** (`MainMCU/Audio/audio.c`): sanitização (clamp) e conversão MCU→DSP agora rodam com os parâmetros do **snapshot de destino** carregados no contexto de trabalho; os deltas são gerados comparando os **valores já convertidos para o DSP** do snapshot de saída (contexto de saída) contra os do destino. Assim qualquer parâmetro dependente de Sync (Rate/Time/Subdivision) vai para o DSP com o valor e escala corretos em todas as transições S1↔S2↔S3↔S4.
- **`SetPara()`** (`MainMCU/Audio/audio.c`): ao mudar um parâmetro de Sync, o parâmetro vinculado (ex.: Rate do Custom Trem, Time do Delay) é convertido e **enviado imediatamente ao DSP** (`ADSP_SetPara`), junto com a atualização da UI.
- **`GetParaOfCategory()`** (`MainMCU/Audio/audio.c/.h`): os metadados de parâmetros (FX1/FX2/FX3/Delay/`MCUParaValToADSPParaVal`) recebem uma **categoria**, não um slot. Com Any-Effect o slot pode estar remapeado; a nova função procura o slot vivo por (categoria, modelo) em vez de tratar o número da categoria como slot. Substitui as 30 chamadas `GetPara(algorType, ...)` nos arquivos de parâmetros.
- **`PresetParaCheck()`**: a validação/clamp de parâmetros ao **carregar preset** agora avalia os parâmetros dependentes de Sync contra o preset/mapa de ext-slots que está sendo carregado (contexto `s_meta_preset_ctx`), não contra o preset anterior — evitando corromper Rate/Time ao trocar presets com Sync diferente.
- Teste de regressão estático novo: `test_sync_dependent_params_scope_and_snapshot_recall` (45 testes no total).

### Sobre o AMP (observação do teste 10)
Trocar o modelo de AMP é uma mudança de **preset** (vale para todos os snapshots). Ao trocar o modelo, os parâmetros do AMP são resetados para o padrão do novo modelo nos 4 snapshots — por isso é preciso reconfigurar o AMP em cada S depois da troca. O comportamento de cada snapshot ter seus próprios ajustes de AMP continua normal. Dual AMP/AMP em mais de um bloco segue descartado (limite natural da pedal).

## Inclui tudo do Build 007/008/009
A1, hardening, Global EQ, Global Tap + BPM, fix Quick Access/EXP (slot × categoria), **fix do freeze do NR** (SWIPELIST), restauração de toque em erros SPI, guards do NR.

## Portões (2026-12-30)
- Build limpo DSP+MCU: **0 erros / 0 warnings**.
- Testes host: **45/45 OK**.
- Memória: DSP FIRMWARE_RAM 78.272 B (87,9%), OCRAM 27.268 B (83,2%); MCU FIRMWARE_RAM 102.432 B (92,6%), OCRAM 62.124 B (94,8%).
- Empacotamento único: `Ampero_Mini_ChampsLab_Build010.bin`.

## Roteiro rápido na pedal (foco no fix)
1. Gravar o B010 e conferir versão **V2.2 ChampsLab B010** em GLOBAL › About.
2. **Custom Trem nos snapshots:** Home → FX3 = Custom Trem → em S1 deixe Sync OFF com Rate livre (ex.: 50), Depth 70, Shape Sine; em S2 ative Sync e escolha uma subdivisão (ex.: 1/8), mude Shape/Depth; em S3 deixe Sync OFF com outra velocidade; em S4 mude só ON/OFF ou o Bias. Alternar **S1↔S2↔S3↔S4** várias vezes: o Rate/Shape/Depth/Sync tem de voltar exatamente ao que foi configurado em cada S, sem "desconfigurar".
3. **Sync ao vivo:** no Custom Trem em S1, alternar Sync OFF→ON e ON→OFF sem mexer no Rate: o som deve mudar para a subdivisão (Sync ON) e voltar à velocidade livre (Sync OFF) na hora, batendo com o valor mostrado na tela.
4. **Outros efeitos com Sync:** repetir o teste 2 rapidamente com outro efeito sync (ex.: FX3 › Chorus/Jetter/Pulser com Rate livre vs Sync em snapshots diferentes; DLY › Delay Time livre vs Sync em snapshots diferentes) — deve restaurar igual.
5. **Preset com Sync:** salvar um preset com Sync ON (rate subdivisão) e outro com Sync OFF (rate livre) em FX3/DLY; trocar de um para o outro ida e volta: Rate/Time devem carregar iguais aos salvos.
6. **Slot remapeado com efeito sync:** colocar Custom Trem/Chorus/Delay num bloco remapeado (Any-Effect), ajustar Sync/Rate e trocar snapshots — deve funcionar igual (nova busca por categoria/modelo).
7. Reconfirmar rapidamente o que já estava OK: NR edita normal, ciclar categorias, Global EQ, Global Tap/BPM, Quick Access/EXP, CAB IR. Teste 14 (Factory Reset) só quando decidir fechar.
