# MistLand — INV-AUD04: fronteira de operações e recompensas sem perda

**Base:** `9ea367b` (INV-AUD03). Trabalho dentro do inventário já existente, sem serviços, branches ou projetos de teste paralelos. MySQL/Unreal/site não foram ativados.

## Auditoria e erros corrigidos

- `ItemRewardPlanner::AppendPrize` usava o identificador inexistente `remainder` ao montar pilhas de prêmios não-equipamento; o contador declarado é `remaining`. Isso podia interromper a compilação de `MistLandServerCommon`. Corrigimos as duas ocorrências sem mudar as regras de itens.
- `MySqlInventoryRepository::SaveState` só persistia `revision` no registro do proprietário. Expansão de `InventoryCapacity` também altera `unlockedBagSlots`, `unlockedStorageSlots` e, quando necessário, o tamanho dos vetores. Agora `bag_capacity`, `bag_unlocked`, `storage_capacity`, `storage_unlocked` e `is_locked` são gravados **no mesmo UPDATE com revisão esperada**. A transação existente atualiza os itens e o ledger de operação; rollback em caso de erro.
- `MySqlInventoryRepository` tinha um único método público `Apply` que aceitava `Grant` e `Consume` (mesmo exigindo papel de personagem fornecido por um chamador confiável). Para evitar conectar acidentalmente um RPC genérico ao mecanismo de emissão de itens, a interface foi dividida:
  - `ApplyPlayerIntent(authenticatedRoleId, command)` só aceita `Move` e `Split`.
  - `ApplyTrustedMutation(trustedRoleId, command)` é **exclusiva de backend** e permite `Grant`/`Consume` após validações de regras no executor.
  - Ambas convergem para o mesmo `ApplyInternal` com a transação, revisão otimista e ledger idempotente já existentes. **Separação de método não substitui autenticação real.**

## Entrega de prêmios e falta de espaço

`Domain::GrantBatch`, usado pelo planejador de recompensas `ItemRewardPlanner`, continua tudo-ou-nada: se nenhum slot ou mesclagem suportar **todos** os itens, devolve `NoSpace`, sem mutar a origem e sem publicar um candidato parcial. O planner deve manter o item de origem, não debitar moedas nem liberar recompensas em caso de falha. Correio automático `PutOrMail/PutListOrMail` permanece desativado, pois não existe serviço de mailbox transacional ligado a personagem autenticado.

A suíte **já existente** `tests/inventory/InventoryRegression.cpp` recebeu regressões para (1) primeira recompensa encaixa, segunda não; (2) mistura de itens sem capacidade; (3) IDs repetidos; e (4) separação de intentos jogador/servidor. Nenhuma fake mailbox ou banco de testes novo foi criada.

## Limite de confiança ainda não entregue

Os binários `LoginServer`, `GatewayServer` e o `InstanceManager` ainda **não possuem sessão de personagem autenticada, inventário online ou controle de interação com NPC de armazém**. Por isso:

1. `authenticatedRoleId` deve vir de uma sessão verificada pelo backend, nunca de payload do jogador.
2. Antes de mover itens para/do depósito, o executor precisa validar acesso real ao depósito no mundo/instância (NPC ou contexto de permissão apropriado).
3. `ApplyTrustedMutation` **não pode ser exposta ao protocolo de rede do cliente**. Chamadores internos devem estar limitados a emissores de drops, missões, recompensas e ações autorizadas.
4. Operações econômicas complexas (caixas, moedas, uso de itens) ainda são **propostas** em `ItemRewardPlanner` e `ItemUsePlanner`: só podem ser executadas quando item, tracking, recursos e ledger participarem da mesma transação MySQL.
5. A versão SQL em `sql/migrations/001_inventory_core.sql` permanece sem migração aplicada. A correção de capacidades está apenas no adaptador C++ existente, hoje OFF por padrão.

## Verificação
Leitura do código do repositório principal e conferência das interfaces e da suíte; sem execução do compilador MSVC, da suíte integrada ou de migrations neste ambiente. Compilar o servidor e executar a suíte opcional **na própria solução**, sem ramificações, antes de afirmar que o bloco está funcional.

Próximo bloco: completar o executor autenticado e a validação de acesso ao armazém no backend existente; então ligar o MySQL real e, depois, a interface Unreal. Nenhum item, saldo, personagem ou tabela fictícia deve ser criado para simulação.
