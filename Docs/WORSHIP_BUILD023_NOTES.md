# WORSHIP Pack — Build 023 (integração com as otimizações de performance)

Base: `champs-lab-build013-rc` commit `d47bc0e` (B023: Morning Glory com rebuild incremental sem picos, TS808 otimizado, Detune nativo, Poly Whammy com FFT radix-4 própria em DTCM) + pacote WORSHIP (`Tools/worship/SysBank_Worship.bin`, P01–P16 com 4 cenas, ext-slots e moduladores no tail do SysBank).

## Validação
- Banco WORSHIP embutido no firmware: **idêntico byte a byte** ao `Tools/worship/SysBank_Worship.bin` (SHA-256 `ed15c9081b722841c3f2c29c7acadf8a74633d407bb56290b889e69db1329a7f`).
- Versão no firmware: **`V2.2 Ampero+ ChampsLab B023`**.
- Testes host: **67/67 OK** (inclui os 7 testes do WORSHIP).
- Build limpo: **0 warnings / 0 erros**.
- DSP `FIRMWARE_ROM`: 142.512 / 144.384 B (98,70%); `FIRMWARE_RAM`: 85.312 / 89.088 B (95,76%).
- MCU `FIRMWARE_ROM`: 322.780 / 325.888 B (99,05%); `FIRMWARE_RAM`: 104.308 / 110.592 B (94,32%).
- Presets: P01–P16 WORSHIP; P17–P99 stock intactos; U01–U99 livres.
- Global EQ padrão: ON com contorno worship (low shelf 110 Hz -4 dB, peak 320 Hz Q1.2 -3 dB, high shelf 4,5 kHz +2 dB, vol 50%); migração única só para aparelhos com EQ OFF + defaults antigos.

## Binário para gravar
- Arquivo: `Tools/Output/Ampero_Plus_Worship_Build023.bin`
- Cópia: `C:\Users\wilson.baiao\Downloads\Ampero_Plus_Worship_Build023.bin`
- Tamanho: **7.879.608 bytes**
- SHA-256: **`cd8f9542d12775ce5686ef14ab76aac3e23f3cdf28575495c1d2cf42cc3a37d5`**
- Build: `make clean && make -j4 pack PACK_ARGS="--bank Tools/worship/SysBank_Worship.bin --output Tools/Output/Ampero_Plus_Worship_Build023.bin"`

## Observação
Este binário reúne o WORSHIP Pack com as otimizações do B023 (em especial P11/P12/P14, que usam TS808/Poly Whammy/Morning Glory). O `Ampero_Plus_ChampsLab_Build023.bin` continua sendo o build sem o banco WORSHIP.
