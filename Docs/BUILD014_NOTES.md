# Champs Lab Build 014 — notas de release

Branch: `champs-lab-build013-rc` (base do B013b, commit `6ac0830`). `main` intocada.

## Novidade: Morning Glory (drive de circuito nativo)

- Novo modelo **Morning Glory** no fim da lista de FX1, FX2 e FX3, com 4 parâmetros:
  - **Drive** (linear 0–100): pot 100kB; controla o ganho dos dois estágios de op-amp (ganho do 1º estágio e resistência de entrada do 2º).
  - **Tone** (linear 0–100): pot 25kB; filtro de agudos passivo após o estágio de clipping.
  - **Level** (0–100): pot 100kA (taper log); volume de saída.
  - **Hi Cut** (Off/On): chave que coloca 470 pF no laço de realimentação do estágio de clipping (corte de agudos); Off por padrão.
- **Circuito modelado** (método DK, waveod / MIT): entrada 47 nF / 1 M, estágio não-inversor com rede de ganho 4k7 || (3k3 + 10 nF) + 10 nF para VR, pot de Drive dividindo realimentação/série, segundo estágio inversor com 220 k de realimentação, 6k8 + dois pares de 1N4148 em série no laço de clipping, tone stack 1k + 25k + 10 nF + 6k8/10 nF e estágio de saída ganho ~2 (aproximação limpa do estágio JFET common-source do Morning Glory) + volume 100kA.
- **DSP**: 3 estágios DK; estágio 1 (ganho) e 3 (tom/saída) a 2×, estágio 2 (clipping) a 4×; estado ~6,3 KB no DTCM e workspace `dk_work` (~7,3 KB) no SDRAM, como os demais drives waveod. Estimativa de carga: 14% (mesma faixa do TS808/Muff).
- **Persistência/metadados**: modelos adicionados em FX1/FX2/FX3 (IDs 72/72/40), nomes, contagens, defaults `{35,50,50,0}`, encoders, `SyncTab`/`Max`, `MidiMapping`, `ext_slots` e registry nativo. Hi Cut é parâmetro de 2 estados (máx. 1), exibido como Off/On.
- **Orçamento de ROM do DSP**: o `FIRMWARE_ROM` estava em 98,1% (141 KB). Os blobs legados ocupam menos que as regiões fixas originalmente reservadas (máximo real por categoria conferido em `_acADSP_Algor`); reclaimamos o excedente e ampliamos `FIRMWARE_ROM` de 141 KB para **191 KB** (regiões legadas reduzidas com folga >1 KB sobre o maior blob de cada categoria). Build atual usa **147.432 / 195.584 B (75,4%)**, deixando ~48 KB livres para Polytune e NAM.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Mini_ChampsLab_Build014.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Mini_ChampsLab_Build014.bin`
- Tamanho: 7.881.688 bytes
- SHA-256: `5ac347e7607001acf73936e74aeac32a1c23014f370b75f3455d4e805a2f2b2d`
- Identificação na pedal: **V2.2 ChampsLab B014** (splash + Global > About)
- Build limpo: 0 warnings / 0 erros; testes host: 51/51 OK.

## Checklist rápido na pedal

1. Gravar B014 e conferir splash **V2.2 ChampsLab B014**.
2. Em FX1/FX2/FX3 escolher **Morning Glory** no fim da lista: não deve travar; parâmetros Drive, Tone, Level, Hi Cut.
3. Drive baixo + Level alto: som limpo/transparente com leve ganho; subir Drive: distorção macia e encorpada (Blues Breaker), sem cortar os graves como TS808.
4. Tone em 0/50/100: escuro → brilhante; Hi Cut Off/On: diferença sutil de agudos.
5. Salvar preset, trocar snapshot/preset e voltar: parâmetros do Morning Glory persistem.
6. Confirmar que os drives anteriores (TS808/Muff/Treble/RAT/Fuzz), RackComp, Z-Vibrato, NAM, snapshots e moduladores seguem funcionando (regressão).

## Riscos/observações

- O estágio de saída JFET do Morning Glory foi aproximado por um bloco de ganho limpo ~2× (o motor DK não tem modelo JFET); o comportamento de clipping vem dos dois op-amps. Se quiser mais sujeira/compressão no final, dá para aumentar o ganho ou adicionar saturação no próximo ajuste.
- Regiões legadas de ROM foram reduzidas para liberar espaço; os tamanhos ainda excedem o maior blob stock por mais de 1 KB em cada categoria. Testar efeitos legados (AMP, DLY, REVB, FX3 legado, etc.) na regressão para confirmar.
