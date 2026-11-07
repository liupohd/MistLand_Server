# MistLand — L01E: venda, reciclagem e consumo por slots (codigo de servidor)

07/11/2026. **Fase 1: portar o modulo inteiro**, depois configurar o MySQL, e somente depois integrar Unreal. Nao ha banco, UI, endpoint, seed ficticio ou branch novos neste checkpoint.

## Fontes do servidor original
- `src/gameworld/item/knapsack.cpp`: `Knapsack::CheckCanDiscard`, `Discard`, `BatchDiscard`, `DiscardSell`, `DiscardRecycleNone`, `DiscardRecycleLingjing`, `DiscardRecycleXiuwei`, `DiscardRecycleMojing`, `DiscardRecycleChuanshiFragment`, `DoneDiscard` e `ConsumeItemByIndexList`.
- `src/gameworld/item/knapsack.h`: `DiscardMethod` (SELL=0, RECYCL=1) e `RecyclType` (0..14, incluindo LingJing=3, XiuWei=5, MoJing=6, ChuanShiFragment=14).
- `config/gameworld/item/<categoria>/<id>.xml`: `candiscard`, `cansell`, `sellprice`, `recycltype`, `recyclget`, `pile_limit`. Somente depois da auditoria do catalogo esses valores alimentarao `Definition`.

## Implementacao C++17
- `src/inventory/ItemLifecycle.h/.cpp` usa o mesmo `InventoryDomain`, nao cria um segundo inventario ou autoridade.
- `Definition` foi extendida com `canDiscard`, `canSell`, `sellPrice`, `canRecycle`, `recycleType` e `recycleValue`. Defaults **negam** vendas/reciclagem enquanto nao houver catalogo auditado; `Catalog::Register` recusa combinacoes incoerentes.
- `ItemLifecycle::PrepareDisposition` recebe lista de itens a vender/reciclar com ID de instancia, tamanho esperado da pilha, indice, quantidade e metodo. Confere lock/revisao, origem, expiracao, snapshot, permissoes do catalogo, duplicacao de indice e limites. Retorna `DispositionPlan` com uma unica revisao, itens consumidos e creditos de recurso.
- Venda usa moeda vinculada (BoundCoin), conforme `DiscardSell` original; precos vem somente do catalogo do servidor. Recursos suportados genericamente: LingJing, XiuWei, MoJing de itens NAO equipamento e ChuanShiFragment. Reciclagem sem retorno so quando explicitamente habilitada.
- `RecycleType` especial que depende de inventario/equipamento, pet, casamento, gemas ou decomposicao e recusado com `RequiresSubsystem`; **nao inventar recompensas**. Todo equipamento tambem exige integracao do modulo de equipamento para venda/reciclagem.
- `ItemLifecycle::ConsumeSlots` porta consumo em varios indices de forma atomica: validacao por snapshot, lote inteiro aprovado ou recusado, mesma revisao, sem consumir equipamento fora do modulo de equipamentos.
- Saidas sao **propostas imutaveis**: nenhuma moeda e concedida automaticamente. A fase MySQL/economia precisara salvar item+carteira+ledger de idempotencia na MESMA transacao, jamais remover antes de creditar nem duplicar creditos.
- `MISTLAND_ENABLE_INVENTORY_DB` no CMake agora inicia `OFF`: o codigo L01C ja preparado permanece arquivado mas nao e compilado nem ativado acidentalmente antes da Fase 2. Na Fase 2, configurar Connector/C e habilitar explicitamente.

## Verificacoes e limites
`ItemLifecycle.cpp` foi compilado isoladamente com C++17, `-Wall -Wextra -Wpedantic -Wconversion -Werror`. Verificacoes locais com doubles de Dominio cobriram venda+reciclagem no mesmo lote, totais de creditos, snapshot stale, indice duplicado e consumo multiplos slots. **Essas verificacoes nao substituem a compilacao total do repositorio com MSVC, nem um teste de banco/Unreal.** Nenhum codigo de teste paralelo foi versionado.

## Proxima etapa ainda da Fase 1
1. Portar todas as definicoes relevantes de item do ItemPool XML e regras de permissao, uso/consumo, cooldown e limites do personagem.
2. Portar equipamento (PutOn, TakeOff, ReCalcAttr) e reciclagem dependente de atributos e sistemas especificos.
3. Fechar contrato de recompensa e inventario para craft/loot/loja, serializacao versionada e eventos do servidor.
4. **Somente entao** rodar as migrations no MySQL e fazer a integracao real do backend; Unreal fica para a Fase 3.

Nota: o parser SQL atual do L01C carrega apenas os cinco campos basicos da antiga tabela `mistland_item_definition`. Ate a Fase 2 importar/expandir schema e catalogo, os novos flags ficam false e vendas/reciclagem sao rejeitadas. Isso e intencional e seguro.
