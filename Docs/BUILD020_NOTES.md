# Champs Lab Build 020 — LEDs invertidos (padrão azul, tap tempo ciano)

Branch: `champs-lab-build013-rc` (base do B019, commit `4dd6a8a`). `main` intocada.

## Ajuste de LEDs
- **Padrão (FsMode 0)**: FS1 e FS2 agora acendem em **azul** (`FS_LED_Blue`) em vez de ciano.
- **Tap tempo (FsMode 1 do FS2)**: o LED do FS2 agora **pisca em ciano/verde** (`FS_LED_Cyan`), no ritmo do BPM.
- Demais LEDs (CTRL verde/vermelho, looper, teste de hardware) não foram alterados.
- Guarda de regressão adicionada em `Tools/tests/test_config_guards.py`.
- Versão: **`V2.2 Ampero+ ChampsLab B020`**.

Inclui todas as correções e identidade dos builds anteriores (B018 layout ITCM stock/boot OK, B019 snapshots em ciano, tema Ampero+, Polytune, Morning Glory).

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Plus_ChampsLab_Build020.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Plus_ChampsLab_Build020.bin`
- Tamanho: **7.881.828 bytes**
- SHA-256: **`6c43972c3a9525e92139fb15010781e6a057dea1ebeae35571eb6e25241fccb0`**
- Build limpo: **0 warnings / 0 erros**; testes host: **56/56 OK**.

## Checklist rápido
1. Gravar o B020 e ligar: os dois LEDs dos footswitches devem ficar em **azul** por padrão.
2. Pressionar o tap tempo (FS2): o LED do FS2 deve **piscar em ciano/verde** no BPM atual.
3. Conferir que snapshots em ciano (B019), tema Ampero+, boot normal, Polytune e Morning Glory seguem OK.
