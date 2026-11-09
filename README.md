# MistLand Server — C06

Checkpoint C06: registro de inicializacao do GameWorld Unreal.

## Servicos
O MistLand_Launcher inicia LoginServer (42010), InstanceManager (42030) e GatewayServer (42020), todos na interface local. O Gateway consulta o gerenciador para descobrir instancias; o gameplay sera autoritativo no Dedicated Server da Unreal Engine 5.8.

## Novo ciclo de vida
- O InstanceManager inicia processos Unreal com -port, -InstanceId e -InstanceToken.
- Cada processo fica pendente ate o GameMode do mundo informar READY <id> <port> <token>.
- O InstanceManager valida identidade da instancia, porta e token recebido no boot, e entao responde READY_ACK.
- WHERE <id> retorna PORT <port> quando pendente, ou READY <port> quando o mundo reportou StartPlay.
- O Gateway traduz isso em WORLD_PENDING <port> ou WORLD_READY <port>.
- WORLD_HELLO <id> retorna WORLD_ACK somente quando a instancia foi marcada pronta.

O registro READY significa que o GameMode do mapa alcancou StartPlay; nao prova conectividade publica ou garantia de que jogadores consigam ingressar. Ainda precisamos configurar mapa jogavel, empacotamento dedicado Unreal, autenticacao, controle de acesso, transporte seguro entre servidores e handoff de personagens.

## Compilar e iniciar no Visual Studio 2022
Use Fetch origin / Pull origin no GitHub Desktop. No Developer Command Prompt x64:

    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Debug
    build\MistLand\Debug\MistLand_Launcher.exe

Compile todos os alvos, nao apenas o launcher.

## GameWorld da Unreal
O GameMode nativo no repositorio MistLand_Client e usado somente pelo servidor dedicado. O InstanceManager procura MistLand_ClientServer.exe na pasta do launcher ou o caminho absoluto em MISTLAND_UNREAL_SERVER_EXE. Para build/cook de Dedicated Server com Unreal 5.8, siga o processo com engine compilada de fonte e pacote com conteudo necessario.

## Seguranca
Esta comunicacao e somente para uma maquina de desenvolvimento em loopback, e **nao esta pronta para hospedagem publica**. O token de inicializacao passado em argumentos de processo ajuda a correlacionar uma instancia, mas nao fornece autenticacao robusta entre hosts nem protege contra processos locais maliciosos. A seguranca final exigira um canal autenticado, autorizacao, segredos protegidos e supervisao real de processos.

## Fonte original
Consultar o [servidor original no Drive](https://drive.google.com/drive/folders/1ijPrDOJjCa81KInbKTTZGwIhN5o1Xkzo). O CrossServer antigo nao esta sendo portado: suas responsabilidades relevantes serao substituidas pelo InstanceManager.

## Checkpoints
Trabalhar direto na main. Nenhuma branch, suite ou projeto paralelo de testes. C05 foi validado no Visual Studio pela captura do usuario. C06 precisa de compilacao local e de um Dedicated Server Unreal empacotado antes de validar WORLD_READY.

## Rota de portabilidade do legado
A ordem técnica para portar mecanicas reais do cliente e servidor originais esta registrada em [docs/MISTLAND_PORTE_LEGADO.md](docs/MISTLAND_PORTE_LEGADO.md). Primeiro personagens/inventario/equipamentos, depois habilidades/mundo; sem copiar pacotes inseguros ou multiplicadores P2W. Este documento e um checkpoint de auditoria, nao gameplay novo.

## L01A — Inventario e armazem autoritativos
O nucleo real das operacoes de bolsa e deposito (validacao, mover, trocar, unir pilhas, dividir, consumir e registrar itens emitidos pelo servidor) agora compila dentro de MistLandServerCommon. Consulte [docs/MISTLAND_L01_INVENTORY_CORE.md](docs/MISTLAND_L01_INVENTORY_CORE.md). Ainda nao ha catalogo, banco ou cliente integrados: nao existe inventario jogavel ate o L01B e a persistencia real.

## L01B — Esquema persistente
A migration SQL MySQL/MariaDB para catalogo, inventario, itens, equipamentos e ledger de operacoes foi preparada em sql/migrations/001_inventory_core.sql; veja docs/MISTLAND_L01_SCHEMA.md. Nao foi aplicada no banco nem ligada ao servidor, e nao contem itens ficticios.

## L01C — Persistencia MySQL com transacoes
A classe src/inventory/MySqlInventoryRepository conecta a base SQL real (MariaDB Connector/C), reconstroi estado e catalogo, aplica o mesmo InventoryDomain do L01A com transacao e idempotencia e preserva IDs de itens. Conector faltante nao ativa inventario falso; os servicos existentes continuam compilando. Detalhes: docs/MISTLAND_L01C_PERSISTENCIA.md. Ainda nao ha login de personagem, catalogo migrado ou UI ligada; nao rodamos migrations no MySQL.

## L01D — Operacoes completas de mochila/armazem (fase de codigo)
Operacoes atomicas de organizacao, retirada total do armazem, contagem, concessao de lotes e consumo por tipo integradas ao InventoryDomain. Nenhum pacote de teste, branch, item ficticio, SQL ou Unreal foi criado. [Detalhes e escopo pendente](docs/MISTLAND_L01D_MODULO_ITENS.md). Por decisao do projeto, concluir todo o codigo do modulo de itens antes da configuracao do MySQL e integracao Unreal. O repositorio MySQL L01C permanece sem uso ate esta etapa.

## L01E — Ciclo de vida de itens (fase 1, sem MySQL/Unreal)
Implementadas propostas atomicas de venda/reciclagem e consumo multi-slot no mesmo nucleo, com creditos de recursos separados da remocao de itens para futura transacao unica. A catalogacao nega acoes nao auditadas e bloqueia decomposicao complexa ate portar equipamentos e outros modulos. A ativacao do repo SQL L01C foi explicitamente desligada por padrao no CMake, conforme a ordem modulo completo -> MySQL -> Unreal. [Escopo e fontes](docs/MISTLAND_L01E_LIFECYCLE.md).

## L01F — Politicas de uso e catalogo original
O unico InventoryDomain foi estendido com UsePolicy por definicao; ItemUsePlanner prepara uso com revisao, restricoes de personagem, limite diario, cooldown e executor obrigatorio (nao aplica efeitos sem transacao). A ferramenta read-only tools/audit_legacy_item_catalog.py verifica os XMLs do ItemPool e produz manifesto PENDING_DESIGN_REVIEW sem inserir itens. A fase MySQL continua desligada por padrao. Veja docs/MISTLAND_L01F_ITEMUSE.md. O modulo completo ainda nao esta concluido.

## L01G — Recompensas de consumiveis e presentes (fase codigo)
O mesmo ItemUsePlanner/InventoryDomain agora gera propostas conjuntas para efeitos simples do NorexItem e premios DefGift/RandGift/SelectGift em src/inventory/ItemRewardPlanner.{h,cpp}. O sorteio ponderado ocorre sem reposicao por abertura; todos os premios exigem definicoes auditadas do servidor e IDs proprios. Nem premio nem custo sao aplicados antes da futura transacao unica. Equipamentos/efeitos legados especiais permanecem bloqueados ate os respectivos modulos. MySQL OFF e Unreal intacta. Detalhes: docs/MISTLAND_L01G_RECOMPENSAS.md.

## L02A — Equipamentos originais
Equipamento comum com 11 slots, troca atomicamente com a mochila, atributos basicos e afixos validados no unico InventoryDomain. Codigo em src/inventory/EquipmentDomain.h/.cpp e docs/MISTLAND_L02A_EQUIPAMENTO_BASE.md. Sem classe por arma nem visual de arma; skins independentes. Identificacao, rolls e demais sistemas serao portados antes de usar MySQL ou Unreal. Ainda nao e gameplay ligado.

## L02B — Equipamentos não identificados e afixos
Implementado no mesmo núcleo `EquipmentRollDomain` com emissão de loot **não identificado** e identificação única por raridades/afixos ponderados, até três atributos distintos; probabilidades e valores exigem aprovação do catálogo. Zero itens fictícios, sem roladas escolhidas pelo cliente. A fase MySQL continua OFF; Unreal não foi alterada. Consulte docs/MISTLAND_L02B_IDENTIFICACAO.md.

## L02C — Fortalecimento por slot, conjuntos e reciclagem
Mesmo EquipmentDomain agora preserva fortalecimento do slot ao trocar a peça, calcula bonus planos de conjuntos aprovados e prepara upgrade com consumo de material/custo em moeda sem pagamento antecipado. EquipmentAdvancement prepara reciclagem de equipamento para materiais por raridade e tipos antigos Xuantie/Miyin (9/10). Sem regras de drop/raridade ficticias, sem MySQL ou Unreal; veja docs/MISTLAND_L02C_AVANCADO.md.

## L02D — Equipamentos de presentes pelo mesmo emissor de loot
O L01G agora aceita prêmios de equipamento **não identificados** exclusivamente quando a caixa declarar aprovação explícita e existir tabela de identificação/definição de equipamento aprovada. O L02B e as caixas usam a mesma fábrica; não há rolada na abertura. Operação inteira segue atômica e o ID da caixa é mantido no plano para auditoria futura. Consulte [docs/MISTLAND_L02D_PRESENTES_EQUIPAMENTO.md](docs/MISTLAND_L02D_PRESENTES_EQUIPAMENTO.md). Sem MySQL ou Unreal e ainda sem executor jogável.

## L02E — Qualidade de equipamentos e auditoria de especiais
O EquipmentDomain agora aplica escalonamento **aprovado por raridade** somente nos atributos-base, conforme o GetAttr original, com regra inteira em basis points e sem percentuais inventados. Perfis de sorteio não podem produzir raridade sem política de qualidade. Peças não identificadas são rejeitadas mesmo se indevidamente carregadas nos slots vestidos. GetFixSpecialAttr/GetRandomSpeicalAttr do legado pertencem a módulos especializados e não são copiados para os 11 slots comuns. [Auditoria e limites](docs/MISTLAND_L02E_QUALIDADE_ESPECIAIS.md). MySQL permanece OFF; Unreal intacta.

## L02F — Venda de equipamentos e validação integrada
A venda de equipamentos comuns usa o mesmo `ItemLifecycle::PrepareDisposition` do inventário, agora com `EquipmentState`/`EquipmentCatalog` e validação completa de IDs entre bolsa, armazém e slots vestidos; créditos de moeda vinculada são **propostas**, não pagamento imediato. O preço é o preço-base `Definition.sellPrice` (como o `GetSellPrice(nullptr)` utilizado no descarte do jogo original), sem aplicar bônus de upgrade indevido. Reciclagem segue em `EquipmentAdvancement`. Uma compilação permanente do servidor em Windows/Linux foi definida em `.github/workflows/server-build.yml` sem gerar branches ou projetos novos. Consulte [docs/MISTLAND_L02F_EQUIPAMENTO_VENDA.md](docs/MISTLAND_L02F_EQUIPAMENTO_VENDA.md). MySQL/Unreal continuam desligados.

## L02G — Preset equilibrado e aprimoramento individual
Com liberdade de balanceamento aprovada, o servidor passou a oferecer presets para os equipamentos comuns: 5 raridades (54/28/12/5/1%), 0–3 afixos e limite por nível; aprimoramento de peça de +0 a +10 (até +20% aditivo sobre base), fortalecimento de slot e conjuntos com bônus moderados. `EquipmentCatalog` aplica os limites mesmo quando uma definição ignora o preset. Cada ação continua sendo proposta de estado, sem moeda/itens pagos até transação confirmada no MySQL. Sem IDs inventados nem ativação no jogo, com fontes e taxas detalhadas em [docs/MISTLAND_L02G_BALANCEAMENTO.md](docs/MISTLAND_L02G_BALANCEAMENTO.md). Build real Windows/MySQL/Unreal pendentes.

## L02H — Reencarnação endgame e equipamentos em marcos de 100 níveis
Ciclos de 100 níveis (até 8 reencarnações e nível 900 inicialmente), com reencarnação condicionada à conclusão de missão, masmorra e chefe finais **do mesmo ciclo**. O nível não reseta e equipamentos/fortalecimento não são apagados. Equipamentos comuns revisados são agrupados em requisitos 1, 100, 200, 300... e `EquipmentDomain::PutOn` consulta `CharacterProgression` confiável para validar nível e reencarnação. Tudo no módulo C++ existente, com proposta/revisão única; sem IDs de campanha inventados, MySQL continua OFF, Unreal intocada. Veja [docs/MISTLAND_L02H_REENCARNACAO.md](docs/MISTLAND_L02H_REENCARNACAO.md).

## Inventário — INV-AUD01
Concluída a auditoria das operações principais do Knapsack legado. Adicionadas ao mesmo `InventoryDomain` a transferência parcial exata entre mochila/armazém (`TransferAmount`) e a limpeza interna de expirados (`PurgeExpired`) com manifesto de auditoria. Testes de regressão opcionais (desativados por padrão) cobrem os caminhos antigos e os novos. Expansão de slots, correio e integração online seguem pendentes. [Detalhes](docs/MISTLAND_INV_AUD01_ARMAZEM_E_EXPIRACAO.md).

## Inventário — INV-AUD02: capacidade da mochila e do armazém
Novo `InventoryCapacity` na mesma `MistLandServerCommon`: expansão por índices/slots, custo aprovado de material real para cada slot, consumo integral por proposta e revisão única. Política negada por padrão, sem moeda premium, VIP ou crescimento automático inventado; nenhuma mudança em equipamentos/reencarnação ou MySQL/Unreal. Testes de regressão de capacidade adicionados ao conjunto opcional existente. [Auditoria e instruções](docs/MISTLAND_INV_AUD02_CAPACIDADE.md).

## Inventario — INV-AUD03: referencias reais de expansao e organizacao
Conferimos o XML original no Drive. `CapacityExpansionCatalog::LegacyReference` agora produz custos por indice e IDs 26914/26915 sem ativar politica; o teto de gameplay precisa ser definido explicitamente. `Domain::Sort` exige timestamp confiavel do servidor e cooldown positivo (2 segundos na referencia original). Executor autenticado, persistencia do cooldown, correio e MySQL/Unreal continuam pendentes. Veja [docs/MISTLAND_INV_AUD03_LEGACY_CAPACITY_SORT.md](docs/MISTLAND_INV_AUD03_LEGACY_CAPACITY_SORT.md).

## Inventario — INV-AUD04: entrega atomica, fronteira de intencoes e capacidade persistente
Corrigida a variavel de quantidade da geracao de premios no `ItemRewardPlanner`. A regressao existente agora cobre recompensa que excede a mochila, sem concessao parcial, sem consumo do item de origem e sem correio inventado. O contrato do repositorio SQL foi separado em `ApplyPlayerIntent` (apenas Move/Split) e `ApplyTrustedMutation` (somente backend), deixando emissao de itens e consumo bruto fora das intencoes do cliente. `SaveState` agora inclui capacidades e slots desbloqueados na mesma atualizacao transacional/revisao. Isso **nao ativa** MySQL, login de personagens, correio nem RPCs; depende de executor autenticado e compilacao MSVC no PC. [Detalhes](docs/MISTLAND_INV_AUD04_ENTREGA_AUTORIDADE.md).

## C07 — Lease de instâncias Unreal com heartbeat
[C07 — expiração do estado READY](docs/MISTLAND_C07_INSTANCE_HEARTBEAT.md): InstanceManager exige HEARTBEAT a cada 3s do GameMode Unreal (cliente C25), com prazo de 10s. Se o heartbeat expirar, WHERE retorna PORT (Gateway: WORLD_PENDING) em vez de encaminhar para uma instância possivelmente parada. READY validado é obrigatório para a recuperação; identidade, porta, token e processo são conferidos. Desenvolvimento local loopback, sem autenticação pública ou handoff de personagens.

## C09 — Banco de personagens e retorno ao Manny
[C09 — personagens ligados à conta real](docs/MISTLAND_C09_CHARACTERS_REAL.md): migração de 4 slots grátis + 3 VIP bloqueados, personagens no banco mistland e papel do role_id; MetaHuman C43/C44 pausado no cliente. Requer instalar SQL no MySQL local, sem branches ou testes paralelos.
