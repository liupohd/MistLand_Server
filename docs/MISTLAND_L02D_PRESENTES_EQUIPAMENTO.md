# MistLand L02D — Equipamentos não identificados nas caixas originais

**Fase 1, somente servidor C++17.** Este checkpoint integra L01G (caixas) e L02B (equipamentos não identificados) sem criar outro inventário, outro serviço, outra branch ou mexer no MySQL/Unreal.

## Auditoria do legado e decisão explícita

- `src/gameworld/item/gift/defgift.cpp`, `randgift.cpp`, `selectgift.cpp`: cada caixa gera itens por lista fixa, sorteio ponderado ou escolha. Após a concessão o servidor original chama `EquipmentManager::GetFixSpecialAttr(..., EQUIPMENT_FIX_GETWAY_DEFAULT_GIFT, m_item_id)` para equipamentos; o ID da caixa pode influenciar atributos especiais.
- **Não presumir equivalência** entre esse mecanismo antigo e o sorteio novo de L02B. No MistLand, a configuração de cada prêmio de equipamento precisa declarar `EquipmentGiftMode::IssueUnidentified` de maneira consciente. `Unapproved` é o default e bloqueia a configuração da caixa contendo equipamento.
- A família de presente, taxas, pesos, vínculo, restrição de profissão e custos seguem o contrato único de L01G. Regras de atributos especiais fixos do legado só serão aceitas após auditoria e adaptação ao balanceamento, nunca aplicadas silenciosamente.

## Código publicado

1. `EquipmentRollDomain::MakeUnidentified(...)`, em `EquipmentRolls.h/.cpp`: constrói uma instância de equipamento **sem raridade e sem afixos**, após conferir catálogo genérico, definição aprovada de equipamento, tabela aprovada de identificação e ID hex de 128 bits gerado pelo servidor. Não atribui item a nenhum personagem, não rola atributos e não grava no banco.
2. `EquipmentRollDomain::IssueUnidentified(...)` chama a mesma função de criação, depois `Domain::Grant` e valida estado de mochila, depósito e slots vestidos. Drops e caixas agora compartilham a **mesma construção do objeto**.
3. `GiftPrize.equipmentMode`: para prêmios que sejam equipamento, a aprovação explícita de emissão não identificada é obrigatória; para itens comuns a política de equipamento deve estar ausente. `GiftCatalog::Register` exige `EquipmentCatalog` e `EquipmentRollCatalog` e rejeita prêmios de equipamento sem os dois registros aprovados.
4. `ItemRewardPlanner::Prepare` recebe o contexto do equipamento vestido e seus dois catálogos. Reutiliza `ItemUsePlanner` para autorizar e consumir a caixa, usa a função de criação do L02B para cada equipamento e concede todos os prêmios pelo mesmo `Domain::GrantBatch` do L01, mantendo **uma única revisão**.
5. A verificação de IDs inclui o conjunto vestido **antes das mesclagens de pilhas**, além de uma validação final com `EquipmentDomain::Validate` para impedir IDs duplicados ou estados inválidos. Falta de espaço, ID repetido, definição não aprovada e prêmio inconsistente rejeitam o **plano completo**; o estado de entrada não muda.
6. `RewardUsePlan.rewardSourceGiftId` guarda a origem lógica da caixa para que a futura operação/ledger no banco registre essa procedência. `issuedItems` lista as instâncias propostas, sem publicar nem confirmar recompensas.

## O que permanece bloqueado

- Nenhum item do catálogo original foi aprovado ou inserido automaticamente. Não existe executor online de caixas nem serviço de autenticação de personagens ligado a esse domínio.
- **Identificação** continua exclusivamente no L02B: a abertura não define raridade, não roda afixos, não dá acesso a reroll, não concede upgrades.
- Efeitos especiais de equipamentos dados por algumas caixas do legado (`GetFixSpecialAttr`) exigem exame por tipo e ID da caixa antes de configurar sua política. Até lá, o default bloqueia a emissão como equipamento.
- Módulo de item/equipamento ainda não está declarado concluído: persistência de todos os estados (equipado, fortalecimento por slot, cooldown, economia, sourceGiftId), operações idempotentes e validações do servidor real precisam ser consolidadas na **segunda fase MySQL**, e UI somente na terceira fase Unreal.

## Verificação e limites

- A função de criação compartilhada foi compilada com g++ C++17 (`-Wall -Wextra -Wpedantic -Wconversion -Werror`) em harness local efêmero, usando cabeçalhos equivalentes aos atuais. Emissão e identificação básica passaram.
- A integração de `ItemRewardPlanner` e as assinaturas foram verificadas por leitura dos blobs do GitHub; **não afirmamos compilação completa do CMake nem execução end-to-end**. O Visual Studio/MSVC, banco e Unreal seguem pendentes.
- Nenhum teste ramificado/projeto paralelo foi gravado. O módulo continua sendo o existente `MistLandServerCommon`, e `MISTLAND_ENABLE_INVENTORY_DB` segue OFF.

## Próxima inspeção técnica

Conferir os equipamentos com atributos especiais fixos por origem no legado e fechar os contratos de premiação, reciclagem, progressão e serialização por personagem antes de levar o módulo concluído à fase MySQL. Nenhum bônus pago/VIP ou probabilidades não auditadas serão inventados.
