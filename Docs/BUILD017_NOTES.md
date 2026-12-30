# Champs Lab Build 017 — hotfix de boot (Timer2 do MainDSP)

Branch: `champs-lab-build013-rc` (base do B016, commit `5401c9a`). `main` intocada.

## O que aconteceu no B016

Ao gravar o B016, o MCU iniciava (splash nova aparecia), mas o MainDSP **não respondia** ao `ADSP_CheckRun()` no boot. Depois de 1 s, o `AudioInit` do MCU caía no `_assert_(0)` (linha 866 do `audio.c` original, exibida como `ErrorFile: ..\..\Drivers\audio\audio.c`, `ErrorLine: 866`, `error code: 0`) e mostrava a tela "Record the error and restart".

### Causa raiz

O motor do Polytune no MainDSP usa o **QTMR2 (Timer2)** para rodar as análises em background a 1 ms. O `Timer2TaskInit()` foi chamado no boot do DSP, mas o **clock gate do QTMR2 não estava habilitado** no `BOARD_BootClockGate()` do DSP (`CCM->CCGR6 = 0x00FC0F00U` deixa o CG14 do Timer2 desligado). O primeiro acesso ao `TMR2` (`QTMR_Deinit`) acontecia com o periférico sem clock, derrubando/travando o DSP antes de ele entrar no loop `MIDI_parse()`; por isso o MCU nunca recebia resposta ao `ADSP_CheckRun()`.

No MCU isso não acontecia porque o `clock_config.c` do MCU reabilita `CCM->CCGR6 = 0xFFFFFFFF` depois da configuração de boot.

### Correção

- `MainDSP/Core/time.c`: `Timer2TaskInit()` agora executa `CLOCK_EnableClock(kCLOCK_Timer2);` antes de qualquer acesso ao `QTMR2`.
- Versão atualizada para **`V2.2 Ampero+ ChampsLab B017`**.
- Guarda de regressão adicionada em `Tools/tests/test_tuner_polytune.py` exigindo `CLOCK_EnableClock(kCLOCK_Timer2)` no `time.c` do DSP.

Todo o resto do B016 permanece: splash Ampero+ com "+" âmbar e subtítulo `MAX POWER. MINI SIZE.`, tema padrão Ampero+ (navy/ciano/âmbar), USB `Ampero+`, Polytune, Morning Glory e builds anteriores.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Plus_ChampsLab_Build017.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Plus_ChampsLab_Build017.bin`
- Tamanho: **7.895.416 bytes**
- SHA-256: **`513007e0365403eede7722057af0981095cdd32d5146d2b71d574d9f1b13c876`**
- Identificação na pedal: **V2.2 Ampero+ ChampsLab B017**
- Build limpo: **0 warnings / 0 erros**; testes host: **54/54 OK**.

## Checklist rápido
1. Se a pedal estiver na tela de erro do B016, desligue/religue (ou segure o botão de power) e grave o B017 pelo updater.
2. No boot deve aparecer a splash **AMPERO+ / MAX POWER. MINI SIZE.** e entrar na Home normalmente (sem tela de erro).
3. Conferir Global › About: `V2.2 Ampero+ ChampsLab B017`.
4. Abrir o afinador (Mute/Thru) e testar nota única + visão de 6 cordas: o Timer2 do DSP agora está ativo e o Polytune deve funcionar.
5. Regressão rápida: Morning Glory, presets/snapshots e tema novo.
