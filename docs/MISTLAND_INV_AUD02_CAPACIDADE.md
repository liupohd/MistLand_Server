# MistLand — INV-AUD02: expansão da mochila e armazém

**Escopo exclusivo: inventário** (`InventoryDomain`, `InventoryBatch`, novo `InventoryCapacity` dentro da mesma biblioteca `MistLandServerCommon`). Sem mudanças nos sistemas de reencarnação, progressão, equipamentos, MySQL ou Unreal.

## Fonte verificada no legado

Em `gameworld/item/knapsack.cpp`, `Knapsack::ExtendValidNum` (linhas aproximadas 2324–2421), o jogo antigo:

- Seleciona mochila ou armazém; verifica lock e capacidade máxima.
- Para expansão manual, percorre **cada índice de slot** a desbloquear e soma `GetOtherConfig_KnapsackExtendNeedItemCount(extend_index, is_storage)`; se o custo de qualquer slot for inválido, bloqueia.
- Usa um material **distinto por recipiente**, obtido por `GetOtherConfig_KnapsackExtendBagItemID` ou `...StorageItemID`; `ItemExtern::ConsumeItem` cobra a lista inteira antes de alterar a capacidade.
- O fluxo antigo também possui `can_use_gold` (material comprável com moeda premium), expansão automática por tempo online (`CanAutoExtendKnapsack`) e expansão VIP. Essas três vias **não estão portadas/ativadas**: dependem de serviços econômicos, tempo online e permissões reais de personagem. Não é seguro copiá-las como métodos gratuitos.
- Quando a solicitação ultrapassava o máximo, o original reduzia `num` para o restante. O MistLand **rejeita** o pedido completo, sem debitá-lo, por clareza e segurança.

## Novo código efetivamente integrado

- `src/inventory/InventoryCapacity.h/.cpp`: `CapacityExpansionCatalog` guarda políticas **aprovadas** de mochila e armazém com material real existente (`Kind::Material`), quantidade positiva por cada slot, quantidade inicial e teto resultante. Apenas **uma política por recipiente**.
- Não foram criados IDs de materiais nem custos fictícios. `Register` falha sem material real, política aprovada, custos positivos ou se o teto exceder `MaxContainerSlots` de 1024, que continua sendo limite técnico, **não** tamanho padrão de gameplay.
- `InventoryCapacity::PrepareExpand` recebe estado, catálogo, políticas, recipiente, número de slots pedidos, revisão esperada e horário confiável do servidor. Limita a solicitação a **32 novos slots por comando**, sem permitir custo zero, slots inválidos ou capacidade além da regra.
- O total é a **soma dos custos de cada novo índice**, não uma tarifa única. Material é consumido **sempre da mochila**, inclusive para expandir o armazém, usando o `Domain::ConsumeByDefinition` do núcleo já portado. Ele prioriza itens vinculados, preservando recursos negociáveis.
- Se não houver todos os materiais ou o inventário estiver travado, a revisão for antiga ou a regra não tiver sido aprovada, nenhuma capacidade ou pilha é modificada. O estado de entrada é imutável.
- Após o consumo, expande o vetor correspondente **somente quando necessário** e altera `unlockedBagSlots` ou `unlockedStorageSlots` do **mesmo** `State`. Confere `Domain::Validate` de novo, antes de devolver a proposta.
- O resultado `CapacityExpansionPlan` contém estado candidato, quantidade antes/depois, material e total consumido. **Uma revisão** é incrementada por expansão completa; sem escrita no banco nem pagamento antecipado fora da proposta.

## Paridade, segurança e limitações

- O custo do legado vinha de `GLOBALCONFIG`; não há valores desse catálogo de configuração aprovados nesta fase. **Não carregar custos do XML por dedução** e não ativar nenhuma política até que existam IDs, custos e limites reais do MistLand.
- A operação deve ser chamada **apenas** por um executor que verifique a posse autenticada do personagem. Não expor registro de políticas nem expansão automática em RPC do usuário.
- Não cria armazém paralelo: a capacidade e as pilhas continuam no inventário existente e compartilharão a mesma transação MySQL quando a fase 2 for iniciada.
- `InventoryCapacity` não exige mudar o layout do `State` ou a versão de schema; já existiam `unlockedBagSlots` e `unlockedStorageSlots`. A persistência dessa diferença no banco ainda deve ser integrada/validada antes do jogo estar online.
- Nenhum item foi movido, perdido ou enviado por correio. A entrega por correio na falta de espaço continua bloqueada até existir serviço real transacional.

## Verificação

- Compilação **isolada** com `g++ -std=c++17 -Wall -Wextra -Wconversion -Wpedantic -Werror` sobre uma interface mínima equivalente a `InventoryDomain.h`. Cenários locais: custo total por slot, mochila/armazém, revisão antiga, inventário bloqueado, falta de material e limite de slots.
- `tests/inventory/InventoryRegression.cpp` agora inclui `VerifyInventoryCapacityExpansion`, cobrindo também consumo prioritário de materiais vinculados e preservação do estado original. Compila na **biblioteca real** quando a opção opcional for ativada, sem serviços falsos no repositório.
- **A compilação completa do servidor e a execução do teste integrado ainda não foram realizadas**. O GitHub Actions anterior retornou `startup_failure` sem jobs; não é aprovação de build nem erro comprovado da fonte C++.

Para executar no servidor real (quando o runner estiver habilitado):

```bash
cmake -S . -B build -DMISTLAND_ENABLE_INVENTORY_DB=OFF -DMISTLAND_BUILD_INVENTORY_REGRESSION_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Continuação: INV-AUD03, ainda SOMENTE inventário

- Fechar limites reais e custos aprovados de capacidade após consultar o arquivo de configuração legado ou o design escolhido.
- Organizar mochila/armazém com intervalo anti-spam de `InOrder`, usando horário confiável e persistência do estado de organização sem criar sistema novo.
- Contrato **real** de entrega por correio quando faltar espaço (`PutOrMail`/`PutListOrMail`), somente após haver executor autenticado e transação de correio, sem inventar mailbox ou apagar recompensas.
- Só depois da conclusão de inventário: MySQL real e posteriormente Unreal.
