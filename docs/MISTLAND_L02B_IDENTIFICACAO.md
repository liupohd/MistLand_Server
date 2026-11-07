# MistLand L02B — Equipamentos não identificados, raridade e afixos

**Fase 1 — somente código C++ no servidor existente.** Publicado direto na `main`, sem projeto ou branch paralelo; sem integração de MySQL e Unreal.

## Fonte real do legado

Arquivos auditados de `src/gameworld/equipment` no Drive: `equipment.h`, `equipment.cpp` e `equipmentmanager.cpp`.

O `EquipmentParam` antigo possui `quality`, `strengthen_level` e os campos `rand_attr_type_1/2/3`, `rand_attr_val_1/2/3`. `EquipmentManager::GetRandomSpeicalAttr` trata **equipamentos especiais** (por exemplo, equipamentos de profissões específicas e anel), não fornece diretamente as probabilidades de raridade de equipamentos comuns. Assim, **os pesos de raridade e limites do MistLand são decisões novas a aprovar, e não valores extraídos desse método legado**.

## Código entregue (L02B)

- `src/inventory/EquipmentRolls.h/.cpp`, integrado ao mesmo `MistLandServerCommon` e `EquipmentDomain` do L02A; sem segundo inventário ou catálogo de itens duplicado.
- `EquipmentRollCatalog`: regras por `definitionId` existente, liberadas apenas se `approved=true`, com pesos positivos de raridade, quantidade por raridade e pool de tipos de afixo. Confere peso sem overflow, tipos únicos e valores inteiros positivos, até três afixos, `maxRarity` e limites de `affixCap` do catálogo aprovado.
- **`IssueUnidentified` (somente servidor):** recebe uma origem de loot já autenticada/autorizada por quem chama, cria um `Item` com ID único emitido por `ItemIdAllocator`, quantidade 1, `EquipmentData` não identificado, raridade 0, upgrade 0 e nenhum afixo. Passa pela mesma `Domain::Grant` e revisão do inventário; valida espaço e duplicação.
- **`Identify`:** só na mochila, exige ID de instância esperado, revisão corrente, existência de política aprovada e item ainda não identificado. Sorteia **uma vez** o nível de raridade por peso e em seguida os tipos de afixo **sem reposição**, cada valor em limites próprios de stat. Identificar novamente devolve `AlreadyIdentified`.
- O RNG reutiliza o contrato já existente `TrustedRandom::NextBelow(bound)` de `ItemRewardPlanner`; a fonte concreta deverá ser geradora imprevisível administrada pelo servidor, jamais escolha do cliente.
- `EquipmentProposal` reaproveitado, inclusive `candidateInventory` e `candidateEquipment`; o resultado é proposta de uma mutação com somente uma nova revisão. `EquipmentDomain::Recalculate` é chamado para conferir invariantes antes de devolver a proposta.
- `EquipmentDomain.h` passa a reconhecer `AlreadyIdentified`. `InventoryDomain.cpp` reforça o invariante: um item `identified=false` não pode conter afixos, upgrades ou raridade escondida.
- **Não existe rolagem novamente** por abrir a janela ou trocar slot. Raridade/afixos passam a fazer parte da instância permanente após o commit do servidor.

## Balanceamento sem valores inventados

Não foi cadastrada **nenhuma** raridade com chance fixa, nem gerada lista fictícia de equipamentos. Pesos e intervalos são dados da regra aprovada e precisam ser revisados quando migrarmos o catálogo do `ItemPool`. A diferença entre raridades pode alterar o **número** de afixos, além de suas escolhas e valores aleatórios; bônus de upgrade e conjuntos continuam pendentes de revisão no L02C. Todas as classes poderão equipar itens aprovados; aparência de armas permanece independente, por skins.

## Segurança, persistência e estado

- O domínio não implementa loot/drop de monstros; `IssueUnidentified` é **API interna**, nunca RPC de jogador. Quem chama terá de validar fonte do drop, anti-farm, dono, limites, recompensas e repetição.
- Não há custo de identificação definido ou cobrando moeda no momento; **antes da fase MySQL** o contrato de custo, se existir na configuração aprovada, deverá ser unido à identificação na mesma transação. Não remover recursos separadamente.
- O esquema MySQL preparado em L01B precisa ser estendido para equipamentos vestidos, catálogo de raridades/afixos, regras aprovadas, custos e ledger. **Nenhuma migration foi executada aqui**, e `MISTLAND_ENABLE_INVENTORY_DB` permanece `OFF`.
- Uma identificação confirmada no banco deve ser idempotente e persistente. Em reconexão/retry, recuperar a instância já identificada, não chamar o RNG de novo. O resultado nunca é apresentado ao cliente antes de `COMMIT`.

## Validação e pendências

O arquivo de regras foi compilado isoladamente com `g++ -std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Werror` contra interfaces equivalentes às do servidor; um harness local não versionado verificou: emissão, identificação, dois tipos distintos de afixos, revisão desatualizada e bloqueio à identificação repetida. **Não foi compilado o projeto CMake completo nem testado com MSVC/Windows**, nem servidor real/SQL.

Próximo bloco L02C: atributos de aprimoramento/sets, reciclagem e identificação com custo caso definido; integração de drop e recompensas de caixas sem emitir equipamento incompleto. Só após encerrar o módulo: MySQL real; por último Unreal.
