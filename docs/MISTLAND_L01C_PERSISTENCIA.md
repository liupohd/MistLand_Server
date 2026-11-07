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


## Auditoria aprofundada do catálogo XML original

Fonte: Google Drive do servidor antigo, src/config/gameworld/itemmanager.xml e src/gameworld/item/itempool.cpp. O índice XML contém **90 grupos e 16.710 elementos path**. Comparando com as chamadas ativas de LOADEQUIPMENT/LOADITEM em ItemPool::Init, **16.243 referências pertencem a grupos efetivamente carregados por essa rotina**. Há quatro grupos adicionais no índice: GouYu (41), ShiPin1 (3), ShiPin2 (3) e Virtual (420), não carregados por aquelas chamadas. Uma chamada flyHuTui está comentada no C++ antigo; não tratá-la como categoria ativa só por aparecer no código.

A classificação é feita pela implementação original:
- Classes Equipment por LOADEQUIPMENT (TouKui, YiFu, WuQi, equipamentos de montaria, wing, halo e outras variantes).
- ExpenseNorex por NorexItem; Other por OtherItem.
- DefGift, RandGift, SelectGift e SelectGift1 pelas classes próprias de presente.

Cada arquivo de item contém ID, pile_limit, restrições e vários parâmetros específicos; esses campos **não são equivalentes automaticamente** aos novos kind/maxStack/allowStorage/allowSplit. Por exemplo, item/equipment/65300.xml inclui hp=300000 e fangyu=15000 — valores originais que violariam o objetivo de rebalanceamento se copiados diretamente. item/other/50105.xml usa pile_limit=9999, o que confirma a existência de pilhas grandes no legado, mas NÃO autoriza todas as categorias a aceitar split, storage ou consumo.

**Decisão permanente:** importar primeiro o catálogo como dados auditados e aprovados, não copiar todos os 16.710 XMLs nem os bônus/limites cegamente. A migração deve rejeitar IDs duplicados, arquivos faltantes, grupos desconhecidos, pile_limit inválido e informações de equipamento inconsistentes; registrar a decisão de incluir/excluir cada categoria, preservando a referência ao XML original. Nenhum seed de item foi inserido no novo MySQL nesta etapa.
