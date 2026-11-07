# MistLand L02C — Fortalecimento por slot, conjuntos e reciclagem de equipamentos

**Data:** 07/11/2026. **Etapa 1: portar todo o módulo C++ original e adaptar as regras ao MistLand.** Diretamente na main do MistLand_Server, sem ramificação, sem executável paralelo, sem conectar MySQL ou Unreal.

## Evidências do servidor legado (fonte de verdade)

- `gameworld/equipment/equipmentmanager.cpp`: `EquipmentManager::AddEquiGridStrengthen` altera `m_equipment_grid_param.equi_grid_item_list[equip_index].strengthen_level`. Portanto o fortalecimento principal é **do slot**, sobrevive à troca de equipamento e não pode ser tratado apenas como propriedade da peça.
- `EquipmentManager::ReCalcAttr` inclui atributos-base, qualidade, fortalecimento por slot, bônus de conjunto/grade, efeitos de ShenZhu, estrela, eternidade, runas, talentos e outros sistemas. **Não** copiamos os multiplicadores VIP, premium ou o empilhamento excessivo de bônus. Por enquanto somente os sete atributos-base aprovados do L02A, afixos identificados do L02B, fortalecimento plano aprovado por slot e bônus planos aprovados de conjunto compõem os totais.
- `gameworld/item/knapsack.cpp`: `DiscardRecycleXuantie` e `DiscardRecycleMiyin` (tipos originais `RECYCL_XUANTIE=9`, `RECYCL_MIYIN=10`) geram itens de material usando a configuração de decomposição, respeitando vínculo e espaço disponível. No código novo não há recompensa genérica inventada; o material/quantidade para cada raridade precisa de política de reciclagem explicitamente aprovada.
- `gameworld/equipment/equipment.h` armazena também qualidade, fortalecimento e até três afixos na instância de equipamento. O MistLand preserva os campos existentes e separa o fortalecimento **do slot** do aprimoramento **da peça**, para não perder dados já portados.

## Implementado e integrado ao núcleo existente

1. `EquipmentDomain.h`: `EquipmentState.slotStrengthen[11]` persiste o progresso do **slot** independentemente da peça. `EquipmentDefinition.setId` liga peças do mesmo conjunto sem adicionar visual de arma. `EquipmentCatalog` registra políticas auditadas de fortalecimento e conjuntos; defaults são vazios (negação segura).
2. `EquipmentDomain.cpp`: **a mesma** função de recalcular do L02A soma atributos base + afixos + bônus do nível atual do slot ocupado + maior bônus aplicável de cada conjunto. Os tiers de conjunto representam bônus totais, portanto não são somados duas vezes. Verifica overflow e rejeita regra ou set desconhecidos.
3. `EquipmentAdvancement.h/.cpp`: `PrepareStrengthen` valida revisão, trava, ID do item vestido, identificação, vencimento, nível máximo, materiais da mochila e saldo de moeda vinculada confiável. Consome materiais apenas na **proposta**, aumenta uma vez o nível e retorna uma só revisão de estado e débito de moeda a aplicar na transação futura.
4. `EquipmentSalvageCatalog`: tabelas por `definitionId` e raridade aceitam somente tipos originais 9/10, saídas do tipo material, quantidades válidas e `approved=true`. Nada é concedido se faltar a regra auditada.
5. `PrepareSalvage`: somente equipamento **identificado na mochila**, com ID de instância e revisão esperados. Prepara remoção da peça e emissão de material com IDs novos; mantém o vínculo do item original. Falha de espaço/colisão/definição invalida o lote inteiro. **Equipamento vestido nunca é reciclado por esse comando**.
6. Operações usam `InventoryDomain::Consume`, `ConsumeByDefinition` e `GrantBatch` existentes. Não criamos outra mochila, outro sistema de stats nem servidor alternativo.

## Distinções explícitas entre legado e nova arquitetura

- **Legado:** bônus de conjunto e progressão interagiam com vários módulos externos e multiplicadores acumulados. **MistLand:** tiers/valores planos de fortalecimento e sets cadastrados somente quando balanceados e aprovados. Nenhuma chance/valor foi inventado.
- A tabela de reciclagem por raridade é uma decisão de design nova, não fórmula extraída de `GetEquipDecomposeCfg`. Somente aprovados poderão ser habilitados.
- O fortalecimento de slot **não altera** `Item::EquipmentData.upgradeLevel`: esse campo continua na peça para sua própria progressão, cujo algoritmo deve ser auditado separadamente.
- O limite técnico de 1 bilhão para cada bônus isolado impede dados corrompidos, **não** é parâmetro recomendado de poder.
- Sem rule aprovada, nenhum item ganha bônus, passa de nível ou é reciclado. Itens de classes diferentes podem compartilhar as mesmas regras comuns; skins seguem controlando os visuais.

## Transação obrigatória na futura etapa MySQL

O domínio retorna **planos imutáveis**, não grava recursos. Uma única transação autenticada, versionada e idempotente deve juntar: inventário, peças vestidas, fortalecimento por slot, custo em moeda, materiais consumidos, itens gerados, atributos derivados e ledger. Confirmação ao jogador só após COMMIT. O esquema L01B atual ainda NÃO tem persistência de slotStrengthen nem regras de conjunto/reciclagem; será expandido e migrado na Fase 2. O `MISTLAND_ENABLE_INVENTORY_DB` segue OFF por padrão.

## Verificação real e limitações

- O `EquipmentAdvancement.cpp` foi compilado com `g++ -std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Werror` usando um conjunto de interfaces equivalentes ao código atual. Casos executados localmente: política válida/inválida, evolução 1 nível, falta de moeda, revisão antiga, reciclagem de equipamento, ID incorreto e não mutação da entrada. **Não é compilação completa do servidor real no Windows/MSVC.**
- As alterações em `EquipmentDomain.h/.cpp` e a inclusão no `MistLandServerCommon` foram publicadas junto ao módulo; a confirmação do projeto compilado pelo usuário segue pendente.

## Próxima etapa, ainda sem SQL e Unreal

L02D: integração de **equipamentos gerados por presentes** (caixas do L01G devem emitir itens não identificados corretamente), fechar contratos de equipamento/reciclagem e revisar progressão específica da peça, efeitos especiais e limites. Reavaliar qualquer regra que dependa de módulos ainda não portados sem habilitar caminhos falsos. Só após o porte completo vamos aplicar e testar as migrations e depois integrar Unreal.
