# Champs Lab Build 007 — notas de release (candidato a teste)

Branch: `champs-lab-build007-rc` (integrado de `champs-lab-build006` + branches A1, hardening, A2, A3).
`main` permanece intocada.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Mini_ChampsLab_Build007.bin`
- Tamanho: 7.686.216 bytes
- SHA-256: `b12d1f1930b479cda086f4d16b3f2b6613c61d796652c5fe9b1e9d9168c8a284`
- Identificação na pedal: **V2.2 ChampsLab B007** (Global > About / Hardware test)

## O que entrou

### A1 — Correção CTRL 2/3 × Global EQ + proteção do EQ
- `GlobalPara_t.Reserve`: `GLOBAL_CTRL2_FS`/`GLOBAL_CTRL3_FS` movidos de `Reserve[10]/[11]` (que colidiam com Low Gain e Mid Freq do EQ) para `Reserve[18]/[19]`, com trava de compilação contra sobreposição.
- CTRL 2/3 zerados no boot e a cada carregamento de preset; valores > 1 saneados.
- Antes de ligar o Global EQ (`SetEQOnOff`), qualquer parâmetro fora de faixa é substituído pelo default; `SetGlobalEQPara` clampa em [min,max] e valida o índice.

### Hardening (2 fixes críticos)
- **NAM A2 × AMP**: NAM A2 usa a arena AMP fixa e um único engine global; agora conflita com qualquer outro slot de categoria AMP (legado, clone ou outro NAM — inclusive mesmo modelo). `ExtSlotsIsValid` rejeita mapas salvos com essa combinação; o MainDSP também descarta defensivamente qualquer segundo slot AMP.
- **Snapshots × troca de modelo**: ao trocar o modelo de um slot (`SetAlgor`/`AlgorOFFON`), os 4 snapshots são ressincronizados para o novo modelo; `RecallSnapshot` clampa os parâmetros de destino ao count/max do modelo atual antes de montar os deltas e aplicar no preset vivo.

### A2 — Tela Global EQ (GLOBAL › I/O, páginas 1–3)
- Página 0 continua o I/O stock (Input Gain, No CAB L/R). `>`/`<` navegam para:
  - Página 1: GLOBAL EQ (ON/OFF), LOW FREQ, LOW GAIN
  - Página 2: MID FREQ, MID Q, MID GAIN
  - Página 3: HIGH FREQ, HIGH GAIN, EQ VOLUME
- Toque nas metades esquerda/direita ajusta em passos (5/25/100/500 Hz conforme faixa; 1 unidade em ganho/Q/volume); arraste mapeia 0–100%.
- Textos de valor via `GetParaValDisplayGlobalEQ`; mudanças redesenham sem resetar a página.
- ⚠️ **Deixe GLOBAL EQ = OFF antes de gravar qualquer firmware anterior** (Build 006/stock não têm a tela para desligar).

### A3 — Global Tap Tempo + botão BPM na Home
- Novo bloco `ChampsSettings_t` (16 B, magic/versão/tap_mode/global_tap_ms/CRC-16) em setor dedicado de 4 KB em `0x007C0000` (cauda livre de `FLASH_RSER_BANK_DATA`; apagado pelo Factory Reset).
- `GLOBAL › Display` página 2: **TAP TEMPO = PRESET / GLOBAL** (default PRESET).
- Modo GLOBAL: tempo único persistido (240–1500 ms), mantido entre presets/reboot; salvar preset grava o tempo global; recall de snapshot não altera o tempo; MIDI clock/tap/knob atualizam o tempo global; primeiro toque não força 500 ms.
- **Botão BPM na Home**: retângulo do texto BPM (642..776 × 98..138 — livre de todos os outros widgets) detectado em `NormalWorking1ms`; injeta um tap no mesmo estado do footswitch TAP via `TapTempoTap()`; feedback visual de 150 ms. Não interfere em S1–S4, pills, quick-peek, HOLD, setas nem slider.

## Portões de qualidade (executados em 2026-12-30)

| Portão | Resultado |
|---|---|
| Build limpo `make clean && make -j4 dsp mcu` | ✅ 0 erros / 0 warnings |
| Suíte host `python3 -m unittest discover -s Tools/tests` | ✅ **41/41** (novos: config guards, champs settings, NAM/AMP conflict) |
| Memória DSP | FIRMWARE_RAM 78.272 B (87,9%), OCRAM 27.268 B (83,2%), VOIDEO_SDRAM 64,8% |
| Memória MCU | FIRMWARE_RAM 102.424 B (92,6%), OCRAM 62.124 B (94,8%) |
| Análise estática (`cppcheck`/`clang-tidy`) | ⚠️ ferramentas não instaladas no ambiente; compensado por build -Wall 0 warnings, testes de lógica no host e revisão manual do diff |
| Revisão do diff | ✅ (corrigido no RC um bug de passo de frequência na fronteira de 1 kHz encontrado na revisão) |
| Empacotamento único | ✅ `Ampero_Mini_ChampsLab_Build007.bin` |

## O que NÃO dá para testar fora da pedal
Toque real na tela/emWin, áudio real, LEDs/footswitch, gravação do flash pelo PC Editor. Use o roteiro abaixo (10–15 min).

## Roteiro rápido na pedal

1. **Boot/versão**: ligar, confirmar áudio passando e versão **V2.2 ChampsLab B007** em Global > About (ou Hardware test).
2. **Global EQ (baixo volume!)**: Global > I/O > `>`; ver páginas 1–3; testar GLOBAL EQ ON/OFF, mexer LOW/MID/HIGH/volume (tap e arraste); ouvir o efeito com EQ ON; reiniciar e conferir persistência. **Voltar GLOBAL EQ para OFF antes de gravar outro firmware.**
3. **CTRL2/3 × EQ**: alterar CTRL2/CTRL3 (FS externo/MIDI) e conferir que os valores do EQ não mudam; trocar preset → CTRL2/3 voltam a OFF.
4. **Global Tap**: Display página 2 → TAP TEMPO GLOBAL; tocar BPM na Home, trocar presets (tempo mantém), reiniciar (tempo mantém), recall S1–S4 (tempo mantém); salvar preset e conferir; voltar para PRESET e ver o tempo seguindo o preset.
5. **Botão BPM na Home**: tocar algumas vezes no BPM → muda BPM e pisca o destaque; em GLOBAL o 1º toque não pula para 120 BPM; conferir que S1–S4, toque no nome do preset (quick-peek), HOLD, setas e slider continuam funcionando.
6. **NAM × AMP**: tentar colocar NAM A2 num segundo slot de categoria AMP (ou junto de amp legado) → deve ser recusado/convertido; preset com NAM existente continua carregando.
7. **Snapshots × modelo**: no mesmo preset, trocar o modelo de um slot (ex.: AMP legado → NAM), então chamar S1..S4 — sem sons/valores inválidos; salvar e recarregar.
8. **Factory reset**: confere que TAP TEMPO volta para PRESET.
