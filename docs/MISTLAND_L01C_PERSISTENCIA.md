# MistLand — L01C: repositorio MySQL transacional

Status: codigo C++17 publicado no ServerCommon. Ainda nao e um inventario online, pois o projeto novo nao tem autenticacao de personagem, seed do catalogo, nem endpoint integrado com a Unreal. O schema SQL da migration 001 nao foi executado no banco do desenvolvedor.

## Auditoria da origem
Servidor original no Drive: src/gameworld/item/itempool.cpp usa configuracoes XML (index + subarquivos path) para carregar as definicoes ItemBase. src/gameworld/item/knapsack.cpp implementa Move, Split e Put, e gameworld/scene/msguserhandlerItem.cpp encaminha pedidos ao Knapsack. O dump sql_change/table.sql contem itemlist com role_id, itemlist_index, item_id, num, is_bind, invalid_time, gold_price e param binario. O ultimo exige um decodificador por tipo; NAO importar os bytes antigos diretamente.

## Codigo criado
- MySqlInventoryRepository.h/.cpp em src/inventory: conecta via Connector/C MariaDB/MySQL e exige as tabelas da migration anterior; nao executa DDL automaticamente.
- Read: usa transacao + SELECT FOR UPDATE, carrega a definicao dos itens e o inventario do personagem, inclusive equipamentos e afixos, e valida tudo com InventoryDomain do L01A.
- Apply: Move/Split/Grant/Consume chamam a unica implementacao de regras do L01A, com identidade do personagem fornecida exclusivamente por um futuro backend autenticado.
- Operacoes com operationId idempotente: a tabela mistland_inventory_operation grava SHA-256 do pedido, tipo e revisoes; pedidos iguais repetidos retornam AlreadyApplied, IDs reutilizados com parametros diferentes sao recusados.
- Split usa identificador UUID de 128 bits emitido pela conexao SQL. A chave primaria do banco e o validador de dominio impedem colisao silenciosa.
- Ao salvar troca/movimentacao de slots, a rotina estaciona indices temporariamente fora da faixa real (1024-2047) na MESMA transacao, evitando conflito de UNIQUE(role_id,container_type,slot_index). Preserva ID de instancia em movimentos, e altera/exclui/inclui apenas o necessario.
- A atualizacao de revisao e ledger de idempotencia ocorre antes do COMMIT. Em erro, Rollback. Nenhum sucesso e devolvido antes do COMMIT.

## Sem banco de teste ou ramo alternativo
O CMake adiciona MySqlInventoryRepository.cpp ao MistLandServerCommon existente apenas se encontrar header mysql.h e biblioteca Connector/C. Sem eles, o servidor atual ainda compila, mas o inventario nao e ativado nem substituido por dados em memoria. No Windows o desenvolvedor pode configurar MISTLAND_SQL_INCLUDE_DIR e MISTLAND_SQL_LIBRARY no CMake, apos instalar o Connector/C. Este checkpoint nao cria outra aplicacao, outro usuario, nem seed de itens.

## Limites de uso e seguranca
- trustedRoleId deve vir de sessao autentica do backend. Nao aceitar role_id arbitrario em pacotes da Unreal; NUNCA expor Grant ou Consume diretamente a jogadores.
- Um worker por conexao. As operacoes sao transacionais mas o loop atual de Gateway/Login ainda nao chama esse repositorio, portanto nao existe acesso online ao inventario.
- SQL dinamico nesta implementacao recebe APENAS inteiros tipados e IDs estritamente validados como 32 caracteres hex minusculos; nenhuma string livre de usuario e concatenada. Em novas queries de texto, usar statements parametrizados.
- Nao guardar usuario/senha do MySQL em git. O arquivo SQL v1 ainda nao foi rodado. Sem testes ao vivo de banco: precisamos validar no MySQL do desenvolvedor e integrar autenticacao/characters antes de habilitar rotas.

## Proxima etapa obrigatoria
Portar login, selecao e criacao real do personagem do legado, migrar catalogo XML auditado para mistland_item_definition e conectar o Gateway/Unreal ao repositorio somente apos autorizacao de personagem. Isso e parte do mesmo L01, nao um novo sistema.
