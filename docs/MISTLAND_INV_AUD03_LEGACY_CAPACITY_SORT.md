# INV-AUD03 — Regras reais de expansão e proteção de organização

Base: commit `1f3b4d5`; apenas inventário no backend C++ atual. Sem branch, serviço ou projeto paralelo.

## Auditoria do legado no Google Drive
Fonte verificada: `globalconfig/otherconfig.xml`, com os contratos em `globalconfig.h` e `otherglobalconfig.h`.

- Organizar mochila (`bag_sortinorder_interval`): **2 segundos**.
- Material de expansão de mochila: **26914**; armazém: **26915** (IDs de catálogo legado; não garantidos no novo catálogo).
- Custo por índice de novo slot da mochila: **0–119: 1; 120–139: 2; 140–159: 3; 160–179: 4; >=180: 5**.
- Custo por índice de novo slot do armazém: **0–39: 1; 40–59: 2; 60–79: 3; 80–99: 4; >=100: 5**.
- Faixas explícitas 100 e 400 (mochila), 20 e 150 (armazém) repetem o custo anterior; foram consolidadas.
- O XML consultado **não define teto de gameplay**. 1024 é o limite técnico do C++, não o valor escolhido de capacidade.

## Implementação
`CapacityExpansionCatalog::LegacyReference` produz política com IDs e custos reais para intervalo informado explicitamente. Ela nasce com `approved=false`; somente o servidor pode aprovar, verificar se o material existe como item válido no **catálogo novo**, e registrar a política. Nenhum desbloqueio automático, VIP ou compra premium foi ativado.

`Domain::Sort` exige `nowUnix`, `lastSortAtUnix` e `cooldownSeconds` positivos/confiáveis. Retorna `CooldownActive` antes do processamento se a janela mínima não terminou. Relógio invertido e intervalo zero são recusados; a assinatura antiga sem proteção foi substituída. O algoritmo de organização e a revisão do inventário continuam os mesmos.

A suíte opcional **já existente** em `tests/inventory/InventoryRegression.cpp` recebeu cobertura de limites de faixa, política não aprovada, catálogo ausente, cooldown e relógio.

## Dependências reais para o próximo bloco
A interface de rede ainda não chama o inventário. O futuro executor **autenticado** deve obter horário e última organização por recipiente de fonte confiável; nunca do cliente. Deve registrar o momento da última requisição aceita inclusive quando a organização não altera slots, e serializar com a revisão do inventário. Esses timestamps **não são persistidos no MySQL atual**, portanto a defesa contra reconexão ainda depende da futura integração do executor durável.

`PutOrMail` / `PutListOrMail` **não foram ativados**: sem correio real e transação atômica, um `NoSpace` deve falhar sem apagar a recompensa ou debitar recurso. Não criar caixa postal improvisada.

O banco permanece OFF no CMake, Unreal e site não foram alterados. **Compilação MSVC e execução das regressões ainda dependem da máquina real**; não apresentar como validadas antes disso.

Ordem de entrega: concluir contratos de inventário e o executor → MySQL real → Unreal.
