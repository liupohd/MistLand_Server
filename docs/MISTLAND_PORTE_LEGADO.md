# MistLand — Roteiro de migração do servidor legado para Unreal 5.8 / backend C++17

> Auditoria inicial baseada nas fontes reais do servidor e cliente originais no Google Drive (07/11/2026). **Não é declaração de que os sistemas já foram portados.** Nomes de métodos e comportamentos abaixo foram conferidos nos arquivos legados, mas tabelas, structs, protocolos e integrações de persistência exigem validação adicional antes da implementação.

## Fontes de verdade e destino

- Cliente legado: Drive `u3d_xmad/Assets/Game/Lua`, `Game/Scripts`, `Game/UIs`. O código Lua representa apresentação/fluxos/requisições; não deve decidir resultado definitivo de loot, dano ou equipamento.
- Servidor legado: Drive `src/gameworld/gameworld` (C++ de gameplay), `src/scripts` (Lua de gestão/configuração/atividades), `src/dataaccess`, `sql_change` e `tabledefcreateor`.
- Servidor novo, neste repositório: **LoginServer, GatewayServer, InstanceManager e Launcher (C++17/CMake)**. No checkpoint C06 não há módulo de inventário, equipamento, skill ou persistência de personagem neste repositório. Não confundir a existência de `WORLD_READY` com gameplay pronto.
- Mundo autoritativo: Unreal Dedicated Server do `liupohd/MistLand_Client`. CharacterMovement, combate, interações de instância, validação de alcance e NPCs físicos ficam do lado Unreal; autenticação, contas, persistência/economia, roteamento e serviços externos ficam no backend. Ainda é preciso desenhar o canal seguro de estados/transações entre eles.

## Mecânicas comprovadas no legado

### 1. Inventário + armazém — `gameworld/item/knapsack.cpp`
Métodos conferidos: `Knapsack::Move`, `MoveHelper`, `Split`, `Put`, `PutList`, `ConsumeItem`, `Use`, `Discard`, `SendKnapsackInfoToRole` e `SendknapsackGridInfoToRole`.

- `Move`: confere índices e desbloqueio de slots de inventário/armazém; recusa quando está trancado; limita transferência de itens com prazo para depósito. Invoca `MoveHelper` e emite evento de alteração na passagem bolsa ↔ depósito.
- `Split`: valida quantidade, espaço e bloqueio; não divide equipamentos nem itens com parâmetros anexos.
- `Put` e `ConsumeItem`: verificam catálogo, quantidade e restrições do item; a remoção procura pilhas de item e pode atualizar dados/avisos.
- `SendKnapsackInfoToRole`: envia snapshot de slots e dados extras de item/equipamento, além do estado de moedas. **Não reutilizar structs/pacotes binários por cópia** sem versionamento e tratamento seguro de limites.

### 2. Equipamento — `gameworld/equipment/equipmentmanager.cpp`
Métodos conferidos: `PutOn`, `TakeOff`, `ReCalcAttr`, `AttachAttr`, `GetRandomSpeicalAttr`, `SendEquipmentInfoToRole`, `AddEquipmentSkill`, `DelEquipmentSkill`.

- `PutOn` valida item, tipo, atributos/parametrização e slot; ao substituir, chama `TakeOff`, atualiza slot e recalcula atributos.
- `TakeOff` depende de espaço real na bolsa; devolve item por `Knapsack::Put` e atualiza modificadores/habilidades.
- `ReCalcAttr` agrega atributos, upgrades, classificações e bônus de conjunto de múltiplos sistemas legados. **Não importar literalmente seus multiplicadores**, pois o design novo exige limite de poder/anti-P2W.
- `GetRandomSpeicalAttr` tem caminhos condicionais para equipamento especial; a raridade/atributos aleatórios e identificação de itens serão reespecificados no MistLand novo.
- No jogo novo: armas podem conceder stats sem trocar aparência; visual fica com skins. Todas as classes podem usar base de equipamento compartilhada, com afixos que favorecem builds diferentes. Essa é uma **diretriz de novo design**, não comportamento já existente no código original.

### 3. Skills/combate — `gameworld/skill/skillmanager.cpp`
Métodos conferidos: `CheckSkillCoolDown`, `CheckSkillTargetEnemy`, `PerformNextSkill`, `PerformSkillHelper`, `AddSkill`, `GetRoleActiveSkillList`, `StartCD`, `ClearAllCD`.

- O legado usa tempo de última execução, regras de alvo, estado de cena e inicialização por skill id/level. Há modificadores de redução de cooldown provenientes de sistemas legados.
- Novo objetivo: **4 habilidades + 1 ultimate por classe**, builds balanceadas, custos/cooldowns/alcance e efeitos validados pelo Dedicated Server, sem copiar escaladas absurdas.

### 4. Personagem, mundo e persistência
- `gameworld/scene`, `gameworld/role_module`, `gameworld/monster`, `gameworld/npc`, `gameworld/ai`, `gameworld/task` existem como módulos separados no legado.
- `src/scripts/manager` possui `rolemanager.lua`, `worldmanager.lua`, `scenemanager.lua`, `itemmanager.lua`, `monstermanager.lua`, `fbmanager.lua`, `dbmanager.lua` e gestores de atividades.
- `dataaccess`, `sql_change` e `tabledefcreateor` são fontes para investigar persistência/migração de schema; **não executar SQL legado no banco novo sem auditá-lo**.
- Cliente original `Game/Lua` possui `play.lua`, `main.lua`, estruturas de `game`, `gameui`, `gamenet`, `manager` e cenas/telas. O destino são componentes C++/Blueprint/UMG nativos, não execução de Lua dentro da Unreal.

## Ordem de implementação acordada (blocos grandes, commits em main)

| Bloco | Sistema a portar | Autoridade / dependências |
| --- | --- | --- |
| **L01** | Identidade do personagem, estado da sessão, inventário real e catálogo de itens | Contas/autenticação/persistência backend; acesso e alterações de item validados no servidor; inventário privado ao jogador; nenhum item inventado só para teste |
| **L02** | Equipamento, desequipar/trocar, stats e sistema de raridades/afixos/itens não identificados | Depende do modelo de L01; operações atômicas; limite de poder, armas sem visual e skins separadas |
| **L03** | Habilidades, dano, cooldown, recursos, morte e ressurgimento | Unreal Dedicated Server autoritativo; persistência backend quando necessária; servidor valida alvo e alcance |
| **L04** | NPCs, monstros, loot, quests, diálogo e progressão | Locais físicos no mundo; servidor controla drop e quest; relação com L01-L03 |
| **L05** | Armazém, comércio, guilda, forja, crafting e mercado | Transações e auditoria; sem duplicação de itens, sem venda de poder |
| **L06** | Chefes, masmorras, arenas, eventos globais, profissões e outros módulos legados | Acesso geográfico e instâncias por InstanceManager; persistência e capacidade real |

### Invariantes obrigatórias em todos os blocos

1. **Servidor é a fonte da verdade.** Cliente manda intenção (mover item, equipar, usar skill); nunca quantidade final, stats ou resultado de drop.
2. Cada alteração de inventário/economia é uma transação validada; definir identificador estável da operação, versionamento e proteção de repetição antes de permitir reconexões.
3. Persistência e serialização versionadas; nenhuma cópia direta de `reinterpret_cast` dos pacotes C++ do legado.
4. Não criar uma segunda implementação de cada sistema no backend e no Unreal. Definir o proprietário de cada estado e o protocolo entre serviços **antes** de implementar.
5. Não portar bônus VIP, recarga paga, multiplicadores e teleporte de menu sem reprojeto. Manter somente a profundidade do sistema coerente com o mundo novo.
6. Manter a branch `main`; portar códigos/contratos em blocos grandes; testes integrados no servidor real ao final do bloco, não vários projetos ou árvores alternativas.
7. Assets `.uasset` e pacote original não devem ser forçados ao LFS com a cota atual esgotada.

## Próxima inspeção técnica obrigatória para L01

- Extrair definições `ItemGridData`, `ItemDataWrapper`, `EquipmentParam`, índices e constantes de `knapsack.h`, `itemgriddata.h` e arquivos de protocolo legados.
- Investigar mensagens originais de bolsa/depósito/equipamento, como `SCKnapsackInfoAck`, `SCKnapsackInfoParam`, `SCEquipmentInfoAck`, e handlers no `gameworld/scene/msguserhandlerItem.cpp` e `msguserhandlerEquip.cpp`.
- Ler o fluxo original de criação/login/seleção de personagem e persistência de `dataaccess`.
- Depois construir a vertical do servidor de ponta a ponta: identidade do jogador → carregar inventário → mover/dividir com validação → persistir → atualizar apenas o cliente dono. **Só então ativar a UI de inventário**.

## Situação no momento

Este checkpoint **é auditoria real e contrato de porte**, não implementa gameplay novo. O código Unreal de movimentação/Manny segue intacto; agachamento fica pausado. O próximo commit funcional deve começar por L01 depois de completar as definições de dados e autoridade.
