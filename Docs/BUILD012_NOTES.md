# CHAMPS LAB // SIGNAL FORGE — Build 012 (splash animada)

**Substitui o Build 011** (inclui todos os fixes do 007/008/009/010/011).
Branch: `champs-lab-build012-rc` (base `champs-lab-build011-rc`). `main` intocada.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Mini_ChampsLab_Build012.bin`
- Tamanho: 7.819.744 bytes
- SHA-256: `e2967dfb5363962f1fc93ee040ded71d710f65d7b77a10408cc2cb6ef7bc1d5a`
- Identificação na pedal: **V2.2 ChampsLab B012**

## Splash animada (GIF delta, 48 frames)

A splash **CHAMPS LAB // SIGNAL FORGE** agora tem movimento:
- as duas ondas de sinal (ciano e âmbar) "fluem" da esquerda para a direita (48 frames, ~25 fps na pedal);
- 3 pacotes de energia (pontos brilhantes com glow) percorrem a onda ciano (2 voltas durante a animação);
- emblema, título, subtítulo, fileira de blocos FX1..RVB e rodapé ficam estáticos (só as linhas por onde o sinal passa mudam de frame em frame);
- duração na pedal: **1,92 s** (48 × 40 ms; delay 5 cs, hardware usa Delay×8 ms) + tempo de `AudioInit` (total ~2,5–3 s como antes), depois entra na Home normal.

### Recursos e limites (por que não pesa nem trava)
- **Flash/MCU:** capacidade do app MCU = **5.898.240 B**; depois deste build o app usa **4.911.320 B** (ROM 311.368 + SDRAM 4.599.920 + header 32) → ainda sobram **986.920 B**. O GIF atual tem **741.644 B**; o tamanho máximo de GIF que caberia hoje é **1.728.564 B** (o `splash_tool` alerta acima de 1.650.000 B e o `pack_usb.py` recusa acima da capacidade).
- **Tamanho do GIF:** 741.644 B (vs 1.728.564 B máximo, 42,9%; vs 608.827 B do stock original, +132.817 B; vs 85.757 B da splash estática do B011).
- **RAM:** inalterada — GIF é `const` em flash, o emWin decodifica frame a frame na hora; sem buffers novos (MCU FIRMWARE_RAM 102.432 B / OCRAM 62.124 B, idênticos ao B011).
- **Custo de decodificação por frame:** apenas a região que mudou — **800 × ~80 px** (faixa y≈111..190, ~50–57 mil pixels; ~13–14 KB comprimidos por frame), delay de 40 ms entre frames (bem acima do tempo de decode). Nada de frame 800×480 inteiro (seriam ~85 KB × 48 ≈ 4 MB, estouraria a flash).
- **Compatibilidade emWin:** GIF89a 800×480, paleta global de 256 cores, 1 frame completo (frame 0) + 47 frames delta (disposal=1 "keep", sem transparência), sem interlace, LZW 8 bits; rodapé (y=415..445) nunca é tocado pelos frames delta, então a versão `DISPLAY_VERSIONS` desenhada pelo MCU permanece.

## Arquivos alterados
- `Assets/Power_ON.gif`: novo GIF animado (48 frames, 741.644 B).
- `MainMCU/GUI/Assets/Images/Power_ON.c`: regenerado via `Tools/splash_tool.py build Assets/Power_ON.gif --pad-black --install`.
- `MainMCU/Config/config.h`: `DISPLAY_VERSIONS` = **V2.2 ChampsLab B012**.
- `MainMCU/GUI/Screens/power_on_screen.c`: já do B011 (desenha `DISPLAY_VERSIONS` no rodapé em `(400,417)`).

## Portões (2026-12-30)
- Build limpo DSP+MCU: **0 erros / 0 warnings**.
- Testes host: **45/45 OK** (inclui `test_assets_power_on_gif_and_generated_c_sync`: GIF 800×480, sem warnings, C embutido idêntico ao GIF).
- Memória: DSP FIRMWARE_RAM 78.272 B (87,9%), OCRAM 27.268 B (83,2%); MCU FIRMWARE_RAM 102.432 B (92,6%), OCRAM 62.124 B (94,8%).
- Empacotamento único: `Ampero_Mini_ChampsLab_Build012.bin` (7.819.744 bytes).

## Roteiro rápido na pedal
1. Gravar o B012 e ligar: splash **CHAMPS LAB // SIGNAL FORGE** com as ondas/pacotes em movimento por ~2–3 s, versão **V2.2 ChampsLab B012** no rodapé, depois Home normal com áudio.
2. GLOBAL › About: **V2.2 ChampsLab B012**.
3. Regressão rápida: NR abre/edita, ciclar categorias, Custom Trem com Sync nos snapshots, Global EQ, Global Tap/BPM, Quick Access/EXP, CAB IR, salvar/carregar preset.
4. Teste 14 (Factory Reset) só quando decidir fechar.
