# Decisão — Build 006 (Champs Lab)

**Pergunta:** liberar o Build 006 como está, ou segurar para corrigir?
**Resposta curta:** **NO-GO para release agora. GO condicional para teste em bancada** (após os 3 itens do checklist mínimo abaixo).

## Retrato em 1 linha

| Sinal | Valor |
|---|---|
| Build limpo (DSP + MCU) | ✅ 0 erros / 0 warnings |
| Testes host | ✅ 36/36 OK (mas **sem** teste do CAB IR) |
| Código do Build 006 | ⚠️ não commitado, só no working tree |
| Binário `ChampsLab_Build006_FULL.bin` | ⚠️ anterior ao código atual (não corresponde) |
| Maior risco | Transição AMP Clone↔NAM usa delays fixos (+200 ms) e não faz rollback |
| 2º maior risco | CAB IR: bypass não limpa histórico (vazamento ~22 ms) e init de RFFT a cada frame |

## Matriz de decisão

| Critério | Peso | Estado | Nota |
|---|---:|---|---|
| Compila e roda testes | 3 | OK | 3/3 |
| Binário rastreável ao código | 3 | Falha | 0/3 |
| Áudio sem regressão conhecida (CAB) | 3 | Corrigível rápido | 1/3 |
| Troca de preset Clone↔NAM segura | 3 | Frágil | 1/3 |
| Memória / stack folgada | 2 | Limite | 1/2 |
| Documentação / reprodutibilidade | 1 | OK | 1/1 |
| **Total** | **15** | | **7/15** |

## Caminhos possíveis

| Caminho | Esforço | Risco de campo | Veredito |
|---|---|---|---|
| **A.** Empacotar e liberar como está | ~5 min | Alto (preset pode travar, áudio stale no CAB) | ❌ Não fazer |
| **B.** Corrigir 3 itens críticos e liberar como “beta” | ~1–2 h | Médio-baixo | ✅ **Recomendado** |
| **C.** Redesenhar handshake NAM/clone + refatorar | 1–2 dias | Baixo | 📋 Próxima etapa (pós-006) |

## Checklist mínimo para virar GO (Caminho B)

- [ ] **CAB IR**: limpar ring/`ref_old`/`history_head` ao sair do bypass; tirar `arm_rfft_fast_init_f32` do loop por frame.
- [ ] **Transição AMP**: falha em `cl006_send_off` → rollback ou retry + tratar retorno em `ReadParaSet` (pelo menos logar e não dessincronizar o preset).
- [ ] **Release**: `make pack` a partir do código atual, **apagar os `.bin` velhos** de `Tools/Output/`, nome único com data/commit.
- [ ] (5 min) Reverter CRLF de `Tools/*.py` e mover os `.txt` de diagnóstico para fora da raiz.

## Regra de bolso

> **Só libera quando o binário em `Tools/Output/` tiver sido gerado depois da última edição de código, e o preset clone↔NAM + CAB liga/desliga passarem no ouvido.**

Se algum dos 3 primeiros itens do checklist não for feito → fica no caminho A (não libera).
