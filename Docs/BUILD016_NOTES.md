# Champs Lab Build 016 — Ampero+ (identidade, splash e tema padrão)

Branch: `champs-lab-build013-rc` (base do B015, commit `7b1164c`). `main` intocada.

## O que mudou neste build

### Identidade pública: **Ampero+**
- **Splash screen** (`Assets/Power_ON.gif` + `Power_ON.c`):
  - Topo mantido: **`AMPERO MINI // CUSTOM FIRMWARE`**.
  - Título central: **`AMPERO+`** em cinza-claro (mesma fonte/peso do antigo CHAMPS LAB), com o **“+” em âmbar** e glow suave.
  - Subtítulo (onde era `SIGNAL FORGE`): **`MAX POWER. MINI SIZE.`** em âmbar, com as linhas laterais e diamantes originais, agora com espaço confortável dos dois lados.
  - Animação preservada: 48 frames, 1,92 s na pedal (delay 5 cs → 40 ms/frame), apenas a faixa y=111..190 muda; tamanho do GIF: 743.094 B.
- **Versão/rodapé/About**: **`V2.2 Ampero+ ChampsLab B016`** (`DISPLAY_VERSIONS`), exibida no rodapé da splash, em Global › About e na tela de teste de hardware (buffer `VersionString` ampliado de 40 para 64 bytes para caber a string maior).
- **USB** (`usb_device_descriptor.c`): o PC passa a ver `Ampero+`, `Ampero+ HS Config`, `Ampero+ Audio` e `Ampero+ MIDI` (VID/PID e driver continuam os mesmos; o nome da porta MIDI pode mudar no DAW).
- **Arquivo/empacotamento**: binário `Ampero_Plus_ChampsLab_Build016.bin`; nome padrão do `pack_usb.py` agora é `Ampero_Plus_firmware_<versão>_<data>.bin`. O campo técnico `model` do header `FRMW` permanece `"Ampero Mini"` de propósito, para compatibilidade com o updater stock.
- Morning Glory, Polytune e todo o restante do B014/B015 continuam intactos.

### Novo tema de display padrão: **Ampero+** (skin 0)
O esquema de cores padrão (skin 0, anteriormente “Gold”) foi substituído por uma paleta baseada na splash; como o padrão de fábrica já é o índice 0, ele vale automaticamente após gravar (e em factory reset) sem precisar trocar nada:
- Fundo azul-marinho profundo (`#0B101B`), painéis azul-ardósia (`#11202D` / `#182B3C`).
- **Ciano/teal** (da onda/anel da splash) como cor principal de botões, barras de progresso, pinos de slider e linhas de seleção.
- **Âmbar** (do “+” e do subtítulo) em botões de ação pressionados, itens de lista selecionados/foco e textos especiais.
- Textos em cinza-claro frio (`#EDEAE8`) e secundário azul-acinzentado (`#B8AA9C`).
- O seletor em Global › Display mostra a primeira opção como **“Ampero+”**; as outras 7 skins (Red, Blue, Purple, Cyan, Green, Orange, Burg. Mist) seguem disponíveis.

## Firmware para gravar

- Arquivo: `Tools/Output/Ampero_Plus_ChampsLab_Build016.bin`
- Cópia para gravar: `C:\Users\wilson.baiao\Downloads\Ampero_Plus_ChampsLab_Build016.bin`
- Tamanho: **7.895.400 bytes**
- SHA-256: **`d11ee4cfac847aaea21bf6bf47a3241342ef592229339882adb7b90204a80982`**
- Identificação na pedal: **V2.2 Ampero+ ChampsLab B016**
- Build limpo: **0 warnings / 0 erros**; testes host: **54/54 OK**.

### Orçamento de memória
| Região | Usado | Limite | Uso |
|---|---:|---:|---:|
| MainDSP `FIRMWARE_ROM` | 157.296 B | 195.584 B | 80,42% |
| MainDSP `FIRMWARE_RAM` | 85.304 B | 89.088 B | 95,75% |
| MainMCU ROM | 322.660 B | 325.888 B | 99,01% |
| MainMCU RAM | 104.444 B | 110.592 B | 94,44% |
| MainMCU `VOIDEO_SDRAM` | 12.991.552 B | 29.360.128 B | 44,25% |

## Checklist rápido na pedal
1. Gravar B016 e ligar: splash com `AMPERO MINI // CUSTOM FIRMWARE` no topo, `AMPERO+` com “+” âmbar, subtítulo `MAX POWER. MINI SIZE.` e rodapé `V2.2 Ampero+ ChampsLab B016`.
2. Conferir Global › About: versão nova.
3. Conferir o visual do display: fundo azul-marinho, botões/linhas em ciano, destaques em âmbar; em Global › Display › Color o primeiro item deve aparecer como **Ampero+** (se a pedal estiver com outra skin salva, selecione Ampero+; factory reset volta para ela).
4. Conectar ao PC: dispositivo deve aparecer como **Ampero+** (e portas `Ampero+ Audio`/`Ampero+ MIDI`). Se o DAW guardou a porta antiga “Ampero Mini MIDI”, remapeie para a nova porta.
5. Regressão rápida: Polytune (nota única + 6 cordas), Morning Glory (FX1/FX2/FX3), presets/snapshots e navegação pelas telas com o tema novo.

## Observações/riscos
- O nome da porta MIDI USB muda de “Ampero Mini MIDI” para “Ampero+ MIDI”; o VID/PID não muda, então drivers continuam os mesmos, mas mapeamentos antigos de DAW podem precisar ser refeitos.
- O header `FRMW` do pacote mantém `"Ampero Mini"` internamente; se quiser que o updater stock também mostre outro nome nesse campo, é uma mudança separada a validar no updater antes de aplicar.
- MCU ROM segue em 99,01% (~3,2 KB livres); o GIF novo é ~1,8 KB maior que o anterior, compensado pela folga do SDRAM.
