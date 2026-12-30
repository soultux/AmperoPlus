# Champs Lab Build 019 — seleção de snapshots em ciano

Branch: `champs-lab-build013-rc` (base do B018, commit `adf9f49`). `main` intocada.

## Ajuste de UI
- A seleção de snapshots deixou de usar o **âmbar** (`COLOR_BTN2_PRESSED`) e passou a usar o **ciano principal** do tema Ampero+ (`COLOR_BTN1_PRESSED` = RGB 64,155,180; contorno `COLOR_SEL_LINE` ciano claro), combinando com o LED/realce ciano do tema:
  - **Home**: pílulas S1–S4 ativas (e o estado pressionado) agora ficam em ciano com texto branco.
  - **Menu de Snapshot** (long-press): botão da snapshot de origem selecionada, botão `S1 SRC`, `EDIT ALL: ON` e feedback de toque em ciano.
- O âmbar continua reservado para os detalhes de destaque da identidade (subtítulo da splash, `+` do logo, textos especiais), sem ficar esquisito nos snaps.
- Os LEDs físicos dos footswitches (FS1 ciano, FS2 azul para tap tempo, cores de looper) não mudaram; o destaque on-screen agora casa com eles.
- Versão: **`V2.2 Ampero+ ChampsLab B019`**.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Plus_ChampsLab_Build019.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Plus_ChampsLab_Build019.bin`
- Tamanho: **7.881.836 bytes**
- SHA-256: **`1fbf9bbdecc26142d7b4ebe39060c66cc8083f17d8dd7119b9d84f0c21e4e5d3`**
- Build limpo: **0 warnings / 0 erros**; testes host: **55/55 OK**.

## Checklist rápido
1. Gravar o B019 (inclui todas as correções do B018: layout ITCM stock, boot OK, splash/tema Ampero+).
2. Na Home, trocar S1→S2→S3→S4: a pílula ativa deve aparecer em **ciano**, não âmbar.
3. Segurar uma pílula de snapshot: no menu, a snapshot de origem, `EDIT ALL: ON` e botões pressionados em ciano.
4. Confirmar que boot, Polytune, Morning Glory e efeitos legados seguem normais.
