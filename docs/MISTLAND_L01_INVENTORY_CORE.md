# MistLand L01A — Inventário original: núcleo de regras no servidor

**07/11/2026.** Este checkpoint introduz código real C++17 para as operações de inventário, não UI falsa, itens fictícios, servidor substituto ou banco em memória.

## Origem verificada
Arquivos do servidor legado no Drive: gameworld/item/knapsack.h, knapsack.cpp, itemgriddata.h e gameworld/equipment/equipmentmanager.cpp. As rotinas Knapsack::Move, MoveHelper e Split conferem origem/destino, slots abertos, trava de inventário, armazenamento, pilhas, quantidade e prazo. EquipmentManager::TakeOff precisa de espaço na bolsa.

## Estrutura e responsabilidades
- src/inventory/InventoryDomain.h/.cpp: domínio autoritativo único do inventário e armazém.
- Definition/Catalog: ID de definição, tipo, limite de pilha e permissão de armazenamento; nenhum catálogo de exemplo foi criado.
- Item: ID persistente de instância independente do catálogo, quantidade, vínculo, vencimento, preço alocado e dados de equipamento/afixos reservados para L02.
- State: formato com versão, revisão, slots destravados e compartimentos separados. A identificação do dono virá de sessão autenticada, nunca do comando do cliente.
- Domain::Move: mover, trocar, juntar pilhas; impede inserir itens temporários no armazém (inclusive quando troca).
- Domain::Split: apenas mochila, nunca equipamento, cria ID emitido pelo backend, preserva metadados e divide preço inteiro.
- Domain::Grant e Consume: APIs **somente do servidor**; não expor esses métodos como requisições diretas do cliente.
- Domain::Validate: IDs duplicados/ilegais, estados e slots inválidos, catálogo inconsistente e regras de armazenamento.
- **Nenhuma alteração ocorre diretamente no State original.** Proposal é candidato; revisão cresce somente quando há mudança.

## Regra de persistência definitiva
O backend é a fonte durável de itens/economia. A Unreal Dedicated Server mantém simulação física e pede operações autorizadas; a UI mostra só snapshots confirmados. O serviço de persistência real deverá executar compare-and-swap por personagem/revisão e registrar operação idempotente na **mesma transação SQL**, retornando o estado apenas após COMMIT. Falha no banco = não publicar o candidato. Não serializar pacotes binários legados com memcpy nem manter dois inventários autoritativos.

## Diferenças conscientes em relação ao original
- Slots são {compartimento, índice}, em vez de índices contíguos da bolsa+depósito.
- Vinculado e não vinculado não se misturam silenciosamente (o legado podia misturar quando ignore_bind=true).
- Vencimento é preservado no split e bloqueia depósito; swap verifica também o item que entraria no depósito.
- 1024 slots por compartimento é cap defensivo de memória, não progressão definida.
- Raridade/identificação/afixos têm campos preparatórios, mas regras de rolagem e balanceamento serão auditadas no L02.

## Qualidade e limites
O núcleo C++17 foi validado fora do repositório, em compilação rigorosa e verificações pontuais de mover, juntar, dividir, expirar e trava; **nenhuma suíte ramificada ou projeto de teste foi adicionado ao Git**. Compilação pelo Visual Studio do criador ainda precisa ser confirmada.

**Ainda não funcional online:** faltam catálogo real, identidade de personagem, carga/salvamento MySQL, serialização, ledger de deduplicação, protocolo autenticado com Unreal e UI. Não criar item artificial só para declarar a tela concluída. Não liberar mutação de inventário ao jogador enquanto a gravação transacional não estiver pronta.

## Compilação no repositório atual
No diretório do MistLand_Server com Visual Studio 2022:

    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Debug

## Continuação em main: L01B
Auditar itempool/itemgriddata, handlers item/equipment, esquema SQL e dataaccess do jogo original; implementar catálogo real e armazenamento transacional versionado com identidade autenticada e deduplicação. Em seguida expor consultas/comandos pela conexão existente para Unreal. **Sem branches.**
