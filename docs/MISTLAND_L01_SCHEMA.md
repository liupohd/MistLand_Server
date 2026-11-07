# MistLand L01B — Persistência auditada e esquema versionado

Status em 07/11/2026: migração SQL criada mas NAO executada no banco. Nenhum serviço de itens foi liberado; a única lógica de regras é InventoryDomain do L01A.

## Origem real
O legado possui a tabela itemlist com iditemlist, role_id, itemlist_index, FOR_INDEX, item_id, is_bind, num, invalid_time, gold_price e param VARBINARY(1024). O handler gameworld/scene/msguserhandlerItem.cpp recebe CSMoveItem (from_index/to_index), CSSplitItem (index/num), CSUseItem e ações de armazenamento; o código original encaminha a Knapsack. O handler msguserhandlerEquip.cpp delega equipamento ao EquipmentManager. Não copiar dados binários do legado com memcpy: precisam de decodificação e auditoria por tipo antes de migrar.

## Tabelas novas
- mistland_item_definition: catálogo real e propriedades de pilhas; sem itens de demonstração.
- mistland_inventory_owner: estado por personagem, versão, revisão e slots permitidos.
- mistland_item_instance: identidade imutável global, localização, definição, quantidade, vínculo e validade; UNIQUE(role_id,container_type,slot_index) impede dois itens no mesmo slot; PK(instance_id) impede duplicação do mesmo item entre personagens.
- mistland_equipment_instance / mistland_equipment_affix: dados identificados e rolls tipados para futuro L02.
- mistland_inventory_operation: deduplicação persistente por (role_id, operation_id) e SHA-256 do pedido, na mesma transação dos itens.

## Uma única transação real
1. Resolver role_id a partir da sessão autenticada; nunca confiar em role_id escolhido pelo cliente.
2. BEGIN, verificar operation_id existente; SELECT inventário do personagem FOR UPDATE.
3. Ler State e Catálogo do banco; conferir expectedRevision; chamar InventoryDomain::Move, Split etc.
4. Se inválido, ROLLBACK; caso válido, gravar o estado candidato por revisão comparada, salvar operação e confirmar COMMIT.
5. Somente após COMMIT publicar atualização a Unreal ou UMG. Falha de SQL ou duplicação de operação nunca confirma o item.

Usar prepared statements e chaves exclusivas; serializar dados por versão. O catálogo ainda não foi extraído completamente, logo está vazio. A migration não cria personagem nem inventa dados de conta; role_id será fornecido pelo módulo de identidade real. A migração não substitui a integração MySQL nem o servidor dedicado Unreal.

## Implantação
Arquivo sql/migrations/001_inventory_core.sql para MySQL/MariaDB com InnoDB. Não executar automaticamente, nem rodar arquivos antigos que contenham DROP TABLE. Antes da primeira execução: confirmar versão MySQL/MariaDB, backup e acesso ao banco correto do MistLand. O binário do servidor C06 ainda não possui conexão MySQL; isso será implementado no L01C.

Próximo bloco: ler itempool, handlers, dataaccess e demais definições SQL; construir o adaptador MySQL transacional e fluxo de personagem autenticado até o Unreal. Tudo diretamente na main, sem branches e sem adicionar novos executáveis.
