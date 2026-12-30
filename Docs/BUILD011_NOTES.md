# Champs Lab // SIGNAL FORGE — Build 011 (nova splash screen)

**Substitui o Build 010** (inclui todos os fixes do 007/008/009/010).
Branch: `champs-lab-build011-rc` (base `champs-lab-build010-rc`). `main` intocada.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Mini_ChampsLab_Build011.bin`
- Tamanho: 7.163.856 bytes (**-523 KiB** vs Build 010, porque a splash nova é bem menor que a original)
- SHA-256: `a9f94b865b58fbbecefbc6e3c604b60d0ab9ac913d4ecb08d291b3504b01a6c1`
- Identificação na pedal: **V2.2 ChampsLab B011**

## Novo nome / identidade: **CHAMPS LAB // SIGNAL FORGE**

Splash screen customizada, 800×480, GIF estático (1 frame, 2,4 s na pedal + init de áudio), 85.757 bytes (antes: 608.827 bytes stock). Design:
- fundo azul-noite com grade técnica e brilho ambiente âmbar/ciano;
- emblema central: anel duplo de "reator" com pulso de sinal (onda tipo osciloscópio);
- título **CHAMPS LAB** em branco com glow ciano;
- subtítulo **SIGNAL FORGE** em âmbar com linhas/diamantes laterais;
- fileira com os 9 blocos do signal chain (FX1 FX2 AMP NR CAB EQ FX3 DLY RVB), destacando AMP e CAB;
- rodapé escuro com a versão do firmware desenhada pelo MCU (`DISPLAY_VERSIONS` → **V2.2 ChampsLab B011**) em cinza-azulado, sem sobrepor o desenho.

Alterações:
- `Assets/Power_ON.gif`: novo GIF (800×480, 256 cores, sem interlace, 1 frame, delay 300 cs → 2,4 s na pedal).
- `MainMCU/GUI/Assets/Images/Power_ON.c`: regenerado via `Tools/splash_tool.py build Assets/Power_ON.gif --pad-black --install` (Bin2C, 85.757 B + NUL).
- `MainMCU/GUI/Screens/power_on_screen.c`: `DrawCustomSplashLabel()` agora desenha `DISPLAY_VERSIONS` (versão completa do build) em `(400, 417)` cor `0xA9B8CC` em vez de `"Custom Firmware V2.2"`.
- `MainMCU/Config/config.h`: `DISPLAY_VERSIONS` = **V2.2 ChampsLab B011**.

## Inclui tudo do Build 010
Fix do freeze do NR (emWin SWIPELIST), restauração de toque em erros SPI, guards do NR; correção genérica de parâmetros dependentes de **Sync** em snapshots/preset/slots remapeados (Custom Trem Rate, Chorus/Jetter/Pulser/Vibrato, Delay Time) e envio imediato ao DSP ao trocar Sync; A1/Global EQ/Global Tap/BPM/Quick Access-EXP/CAB IR/NAM×AMP/snapshots×modelo.

## Portões (2026-12-30)
- Build limpo DSP+MCU: **0 erros / 0 warnings**.
- Testes host: **45/45 OK** (inclui `test_assets_power_on_gif_and_generated_c_sync`: GIF 800×480, sem warnings, C embutido idêntico ao GIF).
- Memória: DSP FIRMWARE_RAM 78.272 B (87,9%), OCRAM 27.268 B (83,2%); MCU FIRMWARE_RAM 102.432 B (92,6%), OCRAM 62.124 B (94,8%).
- Empacotamento único: `Ampero_Mini_ChampsLab_Build011.bin` (7.163.856 bytes).

## Roteiro rápido na pedal
1. Gravar o B011 e ligar: deve aparecer a splash **CHAMPS LAB // SIGNAL FORGE** por ~2,5–3 s, com **V2.2 ChampsLab B011** no rodapé, e entrar na Home normalmente (áudio e tela).
2. Conferir GLOBAL › About: **V2.2 ChampsLab B011**.
3. Regressão rápida: NR abre/edita, ciclar categorias, Custom Trem com Sync em snapshots (S1↔S2↔S3↔S4), Global EQ, Global Tap/BPM, Quick Access/EXP, CAB IR, salvar/carregar preset.
4. Teste 14 (Factory Reset) só quando decidir fechar.
