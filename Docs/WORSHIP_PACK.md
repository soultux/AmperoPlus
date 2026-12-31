# Ampero+ WORSHIP PACK — Build 027 (recomendado)

> **Build 027** = hotfix do PC Editor com presets remapeados (sync/export) +
> hotfix do assert `AlgorNumberToEncode` (B026) + WORSHIP Pack + performance do B023 (Morning Glory sem picos ao mexer nos
> knobs, TS808 otimizado, Poly Whammy com FFT radix-4 em DTCM, Detune nativo) + hotfix de
> save (`SavePara`/`SetSlotCategory`, assert `AlgorNumberToEncode`) + suporte NAM v0.7 /
> SlimmableContainer do B025 (re-envie os modelos NAM: formato `.nama2` v2).

Pacote de 16 presets de fábrica para **WORSHIP** (P01–P16) com 4 cenas zero-latency cada,
moduladores por preset, efeitos nativos avançados (FDN Shimmer, FDN Plate, Dual Tape,
Poly Whammy, Detune nativo, Stone Pha, Barber Pha, Zoom Lo-Fi Delay, Clean Octa, Native
PEQ, Native Gate, RackComp, Morning Glory, TS808), Any-Effect-in-Any-Block em slots
remapados e **Global EQ já ajustado para destacar a guitarra na mixagem**.

Os presets P17–P99 continuam sendo os 99 originais de fábrica (P17..P99 intactos).

---

## 1. Arquivos gerados

| Arquivo | Descrição |
| :--- | :--- |
| `Tools/Output/Ampero_Plus_Worship_Build027.bin` | **Firmware USB para gravar (recomendado)** (MainMCU + MainDSP + SysWavIR + SysBank Worship) |
| `Tools/Output/Ampero_Plus_ChampsLab_Build027.bin` | Alternativa B027 com o mesmo firmware, mas **SysBank stock** (sem P01–P16 WORSHIP) |
| `Tools/worship/SysBank_Worship.bin` | Banco de 480 KiB com P01–P16 Worship + containers de cenas/ext-slots/moduladores no final do arquivo |
| `Tools/worship/worship_bank.json` | Metadados completos (cadeia, parâmetros por cena, moduladores, rotas, BPM, estimativa de CPU) |
| `Tools/worship_presets.py` | Gerador reproduzível do banco (edite e rode `python3 Tools/worship_presets.py`) |
| `Tools/tests/test_worship_presets.py` | Testes de CRC/estrutura/cenas/modulações/Global EQ |

Build limpo em 2026-12-30 (WSL Ubuntu, `arm-none-eabi-gcc 14.2.1`):
`make -j4 pack PACK_ARGS="--bank Tools/worship/SysBank_Worship.bin --output Tools/Output/Ampero_Plus_Worship_Build027.bin"`.

- Firmware WORSHIP: `Tools/Output/Ampero_Plus_Worship_Build027.bin` — **7.880.224 bytes**
  — SHA-256 **`d5180b0baaa36d85cb6eb0bcf565773fb8bcaf2e411d62d12c871a1acea0a58b`**
- Firmware clean (stock bank): `Tools/Output/Ampero_Plus_ChampsLab_Build027.bin` — **7.880.224 bytes**
  — SHA-256 **`effbdc9615f58d70e92ff11a37559d1f28e1ede0b14a4dca5990ad62ef4190e9`**
- `SysBank_Worship.bin` — **491.520 bytes** — SHA-256 `ed15c9081b722841c3f2c29c7acadf8a74633d407bb56290b889e69db1329a7f`
- Release: `https://github.com/soultux/AmperoPlus/releases/tag/v2.2-b027-worship` (os dois binários anexados).

---

## 2. Como gravar e usar

1. Conecte o Ampero Mini ao PC pelo USB-C e abra o PC Editor / updater.
2. Escolha `Tools/Output/Ampero_Plus_Worship_Build027.bin` como firmware e atualize.
3. Ao ligar, os footswitches padrão continuam `PATCH -` / `PATCH +`; navegue até **P01–P16**.
4. Cada preset worship tem **4 cenas**:
   - toque nos botões **S1 / S2 / S3 / S4** na Home (abaixo do nome do preset);
   - ou **MIDI CC 92** valor `0..3` (S1..S4), `126/127` = anterior/próximo;
   - ou atribua `Snap 1..4` / `Snap -/+` aos footswitches externos em `Global > EXP/FS`.
5. As cenas trocam **bypass dos 9 blocos + todos os parâmetros + Patch Volume + Tap Tempo**
   atomicamente, sem gap e preservando caudas de delay/reverb (spillover).
6. Para editar e salvar: carregue o Pxx, ajuste o que quiser e pressione **Save** para um slot
   de usuário **U01–U99**. O `SavePara` grava também o mapa Any-Effect, as 4 cenas e os
   moduladores no slot de usuário (aí sim pode renomear, copiar cenas com long-press em S1..S4,
   usar EDIT ALL, etc.).
7. O modelo do bloco e o IR do CAB (slot do modelo) são travados por preset; as cenas podem
   mudar todos os outros parâmetros (inclusive os parâmetros 1..6 do CAB; o Mic Type do CAB
   fica fixo por cena, conforme o guard do snapshot).
8. **NAM A2**: os presets worship usam amps de fábrica para funcionarem sem upload de modelos.
   Os 8 slots NAM A2 continuam disponíveis para suas capturas (veja `Docs/NAM_A2.md`).

---

## 3. Global EQ — contorno "guitarra na mix" (já ativo)

O Build 022 muda o padrão do Global EQ para **ON** com o contorno abaixo. Em aparelhos que
atualizam de um firmware antigo, uma migração única detecta o Global EQ antigo (OFF + valores
de fábrica) e aplica este contorno automaticamente; se você já tinha Global EQ ligado ou
customizado, ele é preservado.

| Parâmetro | Valor exibido | Valor armazenado | Efeito na mix |
| :--- | ---: | ---: | :--- |
| Low Shelf Freq | **110 Hz** | `210` | ponto de corte do low shelf |
| Low Shelf Gain | **-4.0 dB** | `108` | corta subgrave/boom do braço e do mic |
| Peaking Freq | **320 Hz** | `420` | região de "lama" que embola a guitarra |
| Peaking Q | **1.2** | `111` | largura do corte (médio-baixo) |
| Peaking Gain | **-3.0 dB** | `109` | tira o boxy/mud sem afinar o corpo |
| High Shelf Freq | **4.5 kHz** | `1135` | brilho e presença para atravessar a mix |
| High Shelf Gain | **+2.0 dB** | `114` | abre o topo sem ficar áspero |
| Volume | **50 %** | `150` | unity gain (saída × 2×0.50) |

Resumo: **corta ~110 Hz para baixo (-4 dB), corta 320 Hz (-3 dB, Q 1.2) e levanta 4.5 kHz
(+2 dB)**. O canal 2 do EQ global (peaking) é o único paramétrico disponível, então o corte
de lama fica nele e o ar no high shelf.

- Ver/ajustar no aparelho: **Global > I/O > `>`** (páginas 1–3 do Global EQ).
- Para desligar: `Global EQ ON/OFF` em **OFF**.
- **Factory Reset** volta para este contorno (default do Build 022).
- Em `global_eq_parameters.c`, `Global_EQ_Def_Value[]` contém os valores armazenados
  (`210, 108, 420, 111, 109, 1135, 114, 150`).

Além do Global EQ, cada preset tem um **EQ Nativo (Native PEQ)** de 4 bandas na cadeia
(100 Hz / 400 Hz / 1.6 kHz / 4.8 kHz + Level) com pequenos cortes/realces por preset.

---

## 4. Os 16 presets WORSHIP (P01–P16)

Legenda: `*` = slot remapeado com **Any-Effect-in-Any-Block** (`PresetExtSlots_t`).
Todos usam 9 blocos (mesmo quando alguns estão bypassados em certas cenas), Native Gate /
Smart Gate / Fast Gate, CAB IR de fábrica com Low Cut / Hi Cut e Native PEQ.

| Preset | Nome | BPM | Cadeia principal | Cenas (S1 → S4) |
| :---: | :--- | ---: | :--- | :--- |
| P01 | WORSHIP SHIMMER | 72 | Detune + Morning → Jazz Clean → **FDN Shimmer no FX3\*** + Dual Tape + FDN Plate | PAD / CLEAN / BIG AMBI / LEAD |
| P02 | GLORY CLEAN | 80 | RackComp + Detune → Black Twin → Aozora Chorus + Dual Tape + FDN Plate | CLEAN / CHORUS / DOTTED 8 / AMBIENT |
| P03 | EDGE OF GLORY | 72 | RackComp + Morning → Voxy 30TB → Stone Pha + Dual Tape + FDN Plate | CLEAN / EDGE / LEAD / SWELL |
| P04 | DOTTED EIGHTH | 72 | RackComp + Morning → Match 30 Clean → **Pure Eko 1/8D no FX3\*** + Dual Tape + FDN Plate | DRY / DOTTED 1/8 / TAPE DUAL / STACKED |
| P05 | SHIMMER WASH | 72 | Detune + RackComp → Jazz Clean → Sweller + Dual Tape + FDN Shimmer | SWELL PAD / SOFT CLEAN / SHIMMER CLOUD / PICK BLOOM |
| P06 | GLORY DRIVE | 80 | Native OD + Morning → Soloist 100 Crunch → Barber Pha + Dual Tape + FDN Plate | CRUNCH / LEAD / SOAR / AMBIENT CR |
| P07 | LEAD GLORY | 80 | RackComp + Morning → Messe IV Lead 1 → Clean Octa + Dual Tape + FDN Plate | DRY LEAD / OCTAVE / ECHO LEAD / AMBIENT LD |
| P08 | ACOUSTIC WORSHIP | 80 | RackComp + Enhancer → Acoustic Preamp 1 → Dreadnought IR → Aozora Chorus + Dual Tape + FDN Plate | STRUM / FINGERPICK / LEAD / AMBIENT |
| P09 | MODERN PRAISE | 90 | RackComp + Native OD → Voxy 30TB → Barber Pha → Dual Tape + FDN Plate | CHIME / PRAISE / PHASE PAD / SOAR |
| P10 | LO-FI WORSHIP | 80 | RackComp + Z-Vibrato → Match 30 Clean → Stone Pha + Lo-Fi Delay + Cloud | VINYL CLEAN / LOOP JUNKY / DREAM PHASE / SWELL ROOM |
| P11 | BIG RIVER | 80 | RackComp + TS808 → Voxy 30TB → Detune + Dual Tape + FDN Plate | CLEAN / BREAKUP / LEAD / AMBIENT |
| P12 | HEAVENLY OCTAVE | 72 | Poly Whammy + RackComp → Match 30 Clean → Detune + Dual Tape + FDN Shimmer | DRY CLEAN / +12 SHIMMER / -12 SUB / OCTAVE PAD |
| P13 | OCEAN PAD | 72 | Sweller + RackComp → Emperor Clean → **FDN Shimmer no FX3\*** + Dual Tape + Cloud | SWELLS / CLEAN PAD / OCEAN / LEAD WASH |
| P14 | TOTAL WORSHIP | 72 | RackComp + Morning → Marshell 45 → **TS808 no FX3 (categoria FX2)\*** + Dual Tape + FDN Plate | CLEAN / PRAISE / LEAD / AMBIENT |
| P15 | AMBIENT SWELL | 72 | Sweller + RackComp → Black Twin → **FDN Shimmer no FX3\*** + Dual Tape + FDN Plate | SOFT SWELL / PAD CLEAN / BIG SHIMMER / SWELL LEAD |
| P16 | GLORY BALLAD | 80 | RackComp + Morning → Match 30 Clean → Detune + Dual Tape + FDN Plate | CLEAN / DRIVE / LEAD / AMBIENT |

### Destaques de engenharia de cada família

- **Ambient / Shimmer (P01, P05, P12, P13, P15)**: FDN Shimmer nativo (8 canais Hadamard FDN
  com pitch +12 st no tanque) em vez do shimmer legado; Dual Tape com wow/flutter e PingPong;
  em P01/P13/P15 o Shimmer roda no **FX3** via Any-Effect, liberando o bloco REVB para um
  segundo reverb (FDN Plate ou Cloud) — dois reverbs simultâneos em slots diferentes.
- **Delay worship (P02, P04, P09, P11, P16)**: Dual Tape com tempo calculado para 1/8 pontuado
  no BPM do preset (72/80/90 BPM) e, em P04, um segundo delay **Pure Eko sincronizado em
  1/8D** no FX3 (Any-Effect) — cenas DRY, DOTTED, TAPE e STACKED (os dois delays juntos).
- **Drive / Lead (P03, P06, P07, P11, P14, P16)**: Morning Glory (circuito DK, com o passe de
  performance do B22) e TS808 Ckt como boost; amps em edge/crunch/lead; Clean Octa no P07 para
  oitavas; Barber Phaser (Meris Polymoon-inspired) no P06/P09 com Rate sincronizado; no P14 o
  FX3 é remapeado para categoria **FX2** e roda um TS808 extra (drive empilhado no lead).
- **Acoustic (P08)**: Acoustic Preamp 1 + IR Dreadnought + Enhancer (+3 dB/Bright) + compressão
  RackComp + chorus Aozora + delay tape + FDN Plate, com cena de strum, fingerpick e lead.
- **Lo-Fi (P10)**: Zoom MS-70CDR Lo-Fi Delay (parâmetros do TODO: sample 1/8, 10 bits, blend,
  damp, filter, vinyl) + Z-Vibrato + Stone Pha + Cloud, com LFO lento no Filter do delay e no
  Mix do reverb.
- **Pitch (P12)**: Poly Whammy nativo (4096-pt STFT phase-locked) com cenas estáticas
  +12 st (Mix 65), -12 st (Mix 55) e pad em oitava (Mix 80) + FDN Shimmer; a cena DRY desliga
  o Whammy. O Whammy também responde a MIDI CC #93 / Pitch Bend se você quiser automação.

### Moduladores por preset

Todos os 16 presets têm 2 moduladores ativos (4 rotas cada, motor nativo do Build 013):
- **MOD1**: em geral **ADSR com trigger Pick** (dispara na palhetada) abrindo/fechando o
  Mix do reverb/delay (bloom de cauda), ou **LFO lento** (0.08–0.35 Hz) no Mix do reverb/delay
  (respiração ambiente). Em P10 o LFO Smooth 0.35 Hz modula o **Filter do Lo-Fi Delay**.
- **MOD2**: **LFO senoidal lento** no Mix do delay/reverb (movimento sutil) ou ADSR no delay.
- As rotas são aditivas sobre o valor base de cada cena (`valor = base + mod*depth%*max`),
  então as cenas continuam mandando no nível base. Ajuste/veja em **long-press no CTRL/EXP >
  Modulators**.

---

## 5. O que mudou no firmware (Build 022 + B023/B024/B025/B026/B027)

- `MainMCU/Config/FlashSpaceConfig.h`: novos offsets no tail do `SysBank.bin` (partição
  `FLASH_SYS_BANK_DATA`, 480 KiB):
  - `0x10000`: 99 × `PresetSnapshots_t` (1.172 B) — cenas dos presets de fábrica;
  - `0x30000`: 99 × `PresetExtSlots_t` (64 B) — mapas Any-Effect dos presets de fábrica;
  - `0x34000`: 99 × `PresetModulators_t` (312 B) — moduladores dos presets de fábrica.
- `Drivers/FlexSPI/FlashDataProcess.c`: `ReadFlashPresetSnapshots`, `ReadFlashPresetExtSlots`
  e `ReadFlashPresetModulators` passam a ler também a região de fábrica (BankNum 99..197,
  ou seja P01..P99); escrita continua restrita a U01–U99.
- `MainMCU/Audio/audio.c`: `snapshot_load_for_preset()` e `ReadParaSet()` não filtram mais
  snapshots/ext-slots apenas para banco de usuário; `DefaultGlobalPara` liga o Global EQ no
  contorno worship; `WorshipGlobalEQMigrate()` faz a migração única em aparelhos atualizados.
- `MainMCU/Audio/Algorithm/GlobalEQ/global_eq_parameters.c`: novos defaults do Global EQ.
- `Tools/worship_presets.py`, `Tools/tests/test_worship_presets.py`: gerador + testes.

### Orçamento / validação

- MainMCU ROM: **323.548 / 325.888 B (99,28%)**, ~2.340 B livres.
- MainDSP ROM: **142.464 / 144.384 B (98,67%)** (B023: TS808/Morning Glory -O3 + FFT própria do Poly Whammy; B025: NAM v0.7/SlimmableContainer; B026: encode bounds-safe; B027: PC Editor sync/export de presets remapeados).
- Testes host: **74/74 OK** (inclui 7 do Worship Pack + guarda B024 + 4 de NAM v2/SlimmableContainer/ring + guarda B026 do encode + guarda B027 do export remapeado).
- Estimativa estática de CPU dos novos presets (modelo `ext_slots.h`): ~43%–63% na cena base;
  pico com todos os blocos ativos em torno de ~75–77% (P12/P14) — abaixo do limite de 92%.
  Confira o medidor **DSP Load** na Home em uso real.

### Observações de segurança / teste na pedal

1. Grave o binário e confirme o boot normal na Home (versão `V2.2 Ampero+ ChampsLab B027`).
2. Selecione P01 e confirme as 4 cenas S1..S4 na Home; alterne e verifique que o som muda sem
   gap e que o medidor de DSP não passa de ~85–90%.
3. Confira em **Global > I/O > `>`** que o Global EQ está ON com 110 Hz/-4 dB, 320 Hz/Q1.2/-3 dB,
   4.5 kHz/+2 dB, vol 50%.
4. Teste P04 (dois delays: Pure Eko sincronizado no FX3 + Dual Tape), P14 (TS808 remapeado no
   FX3) e P12 (Poly Whammy +12/-12) para validar os slots remapeados/Any-Effect.
5. Teste long-press CTRL/EXP > Modulators em P01/P05/P10 para ver as rotas ativas.
6. Salve um Pxx em U01 para confirmar que cenas, ext-slots e moduladores persistem no banco
   de usuário; depois faça Factory Reset se quiser validar que o Global EQ volta ao padrão
   worship.
7. Se quiser apenas o pacote de presets sem trocar o firmware, o `SysBank_Worship.bin` só
   funciona com o MainMCU Build 022 ou superior (B027 recomendado, que lê o tail); em firmware anterior o tail é ignorado
   (presets P01–P16 tocariam sem cenas/ext-slots e com o mapa padrão de categorias).

### Regerar o pacote

```bash
cd /caminho/para/AmperoMini-build002
python3 Tools/worship_presets.py        # gera Tools/worship/SysBank_Worship.bin + JSON
make -j4 pack PACK_ARGS="--bank Tools/worship/SysBank_Worship.bin --output Tools/Output/Ampero_Plus_Worship_Build027.bin"
make test
```
