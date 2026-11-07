# MistLand — Inventário INV-AUD01: transferências e validade

**Escopo:** comparativo do servidor antigo (`gameworld/item/knapsack.cpp`) e dos módulos `InventoryDomain` / `InventoryBatch` atuais. Apenas inventário. Reencarnação, equipamentos, SQL e Unreal foram deixados intocados.

## Mapeamento do Knapsack original

| Método legado | Implementação atual | Observação |
|---|---|---|
| `Knapsack::Move` e `MoveHelper` | `Domain::Move` | Pilha completa, merge ou swap |
| `Knapsack::Split` | `Domain::Split` | Só mochila, como original |
| `Knapsack::InOrder` | `Domain::Sort` | Reorganiza/mescla; não mistura vínculos |
| `Knapsack::TakeOutAllItemFromStorage` | `Domain::TakeAllFromStorage` | Tudo-ou-nada |
| `Knapsack::Put/PutList` | `Domain::Grant/GrantBatch` | Plano sem persistência |
| `Knapsack::Count` | `Domain::Count` | Contagem no domínio |
| `Knapsack::ConsumeItem` e listas | `Consume`, `ConsumeByDefinition`, `ItemLifecycle::ConsumeSlots` | Portados no domínio |
| `Knapsack::DiscardSell/DiscardRecycle` | `ItemLifecycle` e reciclagem especializada | Sem carteira real |
| `Knapsack::ExtendValidNum` | Pendente | Expandir mochila/armazém com custo autorizado |
| `Knapsack::PutOrMail/PutListOrMail` | Pendente | Não inventar correio nem descartar recompensa |
| Intervalo anti-spam de `InOrder` | Pendente no executor de requisições | Sem UI/online ainda |

A combinação de pilhas no legado podia vincular itens durante merge com opções de ignorar vínculo. O novo domínio proíbe combinar instâncias vinculadas e não vinculadas, evitando mudar a condição comercial do item sem consentimento.

## Nova operação: `Domain::TransferAmount`

Usa `State` original; não cria sistema paralelo. Permite transferir quantidade parcial entre dois slots da mochila, dois slots do armazém ou entre ambos, desde que `allowSplit=true` e o destino comporte **exatamente** o solicitado.

- Exige revisão atual, inventário destravado, origem e destino desbloqueados, snapshot de ID e quantidade da origem, e snapshot do destino (ID esperado ou `nullopt` se vazio).
- Com destino vazio, cria uma nova instância pelo alocador de IDs do servidor, mantém o ID da origem e divide `allocatedPrice` proporcionalmente sem perder valor.
- Com destino ocupado, só mescla mesmo tipo e mesmo vínculo, sem preço alocado ou tempo de expiração. Não troca slots quando a intenção do jogador era transferir parte de uma pilha.
- Nunca transfere silenciosamente menos que o pedido. Rejeita transferência total; o método já existente `Move` é responsável por pilhas completas.
- Respeita a proibição de armazenar itens temporários, a capacidade máxima e a validação final do inventário. Sucesso = uma revisão. Falha = nenhum estado publicado.

## Nova operação: `Domain::PurgeExpired`

- Operação **somente do servidor**, para liberar espaço ocupado por itens já vencidos na mochila. O armazém já proíbe itens temporários.
- O manifesto `ExpiredRemoval` inclui ID, tipo, quantidade, vínculo, vencimento e preço alocado. Será usado na futura trilha de auditoria da transação.
- Rejeita inventário travado, revisão desatualizada e horário inválido. Sem itens vencidos retorna sucesso sem nova revisão; com um ou vários remove tudo em um único candidato com revisão +1.
- Não modifica equipamentos vestidos nem envia recompensas ou moedas.

## Testes de regressão no repositório principal

`tests/inventory/InventoryRegression.cpp` cobre: transferência parcial para slot vazio, merge, falta de espaço, fotografias obsoletas, vínculos, preços, validade, duplicação de IDs, cleanup idempotente, lock, além de Move, Split, Sort, GrantBatch e TakeAllFromStorage.

Os testes são opcionais, desligados por padrão. Para executá-los dentro do próprio servidor:

```bash
cmake -S . -B build -DMISTLAND_ENABLE_INVENTORY_DB=OFF -DMISTLAND_BUILD_INVENTORY_REGRESSION_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

**Limitação:** suíte foi adicionada, mas ainda não executada/confirmada em CMake ou MSVC. O GitHub Actions configurado anteriormente apresentou `startup_failure` antes de iniciar os jobs. Não interpretar isso como build aprovado.

## Dependências para o fechamento do inventário

- Expansão de slots (equipamentos de expansão e custos reais do legado), validação da capacidade e cooldown de organizar.
- Correio real na falta de espaço, com segurança contra duplicação e transações de inventário + correspondência.
- Contratos de ownership e de eventos pós-commit (por exemplo, avisos de entrada/saída de itens ao transferir para armazém). Os métodos atuais geram propostas; não enviam RPCs ao cliente.
- Futuro serviço deve validar também os IDs das peças vestidas e garantir que `ItemIdAllocator` nunca emita IDs usados por outras áreas do personagem.
- Só após completar o inventário: preparar e testar persistência **MySQL real** e, por último, interface da **Unreal**.
