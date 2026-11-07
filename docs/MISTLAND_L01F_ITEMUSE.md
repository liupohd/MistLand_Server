# MistLand — L01F: regras do ItemPool, uso e auditoria XML

**Ordem decidida:** (1) portar todo o modulo no C++ existente, (2) integrar MySQL real, (3) integrar Unreal. Este checkpoint pertence SOMENTE a fase 1. Nenhum item foi colocado no banco, nenhum endpoint novo foi aberto e nenhuma classe de Unreal foi alterada. Commit direto na main.

## Fonte original realmente inspecionada

- src/gameworld/item/knapsack.cpp: Knapsack::UseItem e Knapsack::Use conferem slot da bolsa, trava, quantidade, restricoes de estado, nivel, profissao e sexo; somente apos ItemBase::Use ter exito removem a quantidade real usada e atualizam o slot.
- src/gameworld/item/expense/norexitem.cpp + norexitem.hpp: NorexItem::Use gerencia grupo de cooldown, limite diario por ID e quais efeitos permitem uso multiplo. Quando limite diario e menor que o solicitado, reduz a quantidade efetiva de uso. Os IDs de efeito sao especificos do legado (por exemplo: 1 experiencia, 2 moeda vinculada, 8 gold vinculado, 22 lingjing, 23 mojing, 24 moeda livre). Eles nao sao liberados automaticamente no MistLand.
- src/gameworld/item/gift/{defgift,randgift,selectgift}.cpp: presentes podem gerar varios itens, moedas e custos, com verificacao de capacidade. A logica de presente requer transacao atomica conjunta com inventario/economia. Nenhuma concessao falsa aqui.
- src/gameworld/item/other/otheritem.cpp: OtherItem::Use proibe uso direto.
- src/gameworld/item/itempool.cpp: catalogo e construido do indice config/gameworld/itemmanager.xml e milhares de arquivos item/{categoria}/{id}.xml. O catalogo legado tinha mais categorias e tipos de efeito que o novo balanceamento aceitara.

## Alteracoes no C++ real

- InventoryDomain.h: UseFamily e UsePolicy passam a fazer parte de Definition no UNICO Catalog existente. O default e UseFamily::None, que proibe uso ate existir importacao e executor real. Com a mudanca da Definition, o carregador SQL L01C atual ainda devolve politica None ate atualizacao de schema; o banco continua OFF por padrao no CMake.
- InventoryDomain.cpp: Catalog::Register rejeita familia de uso incoerente com Kind, Norex sem ID de efeito e cooldown sem grupo.
- ItemUsePlanner.h/.cpp: gera proposta com candidateInventory, candidateTracking (cooldown + contagem por item/dia) e ItemEffectIntent. Aceita somente uso de Norex com executor declarado por ItemUseAuthority. Gestores de presente, equipamentos e demais tipos falham com RequiresSubsystem.
- Preflight verifica revisao, lock, snapshot ID+quantidade, bolsa, expiracao, nivel, status, restricao de profissao/sexo **delegada para autoridade real** (sem supor semantica dos codigos legados), cooldown por grupo, limite diario, e multiplo apenas se explicitamente liberado. Replica o ajuste do Norex ao numero efetivo de usos disponiveis no dia.
- O plano chama a UNICA Domain::Consume e nao executa efeitos no planejamento. **Nao usar candidateInventory sem executar e gravar o efeito, custos, contadores diarios e cooldowns NA MESMA transacao**. Nao existe executor de itens instalado ainda, portanto nao existe uso real jogavel.
- A forma de persistir UseTrackingState e as politicas completas do catalogo serao definidas antes da etapa 2 do MySQL, como parte do fechamento do modulo. As novas enums Error acrescentam casos explicitos de restricao/cooldown/limite diario.

## Ferramenta definitiva de inventario de dados do legado

tools/audit_legacy_item_catalog.py, Python 3.9+. Usa biblioteca padrao xml.etree; recebe pasta que contem itemmanager.xml e item/, percorre os caminhos do indice, verifica ID vs nome do XML, entradas repetidas, pilha maxima, flags e valores numericos; rejeita caminhos indevidos, entidades/DTD e XML com valores invalidos. Produz um JSON deterministico com SHA-256 por XML, parametros brutos e estado PENDING_DESIGN_REVIEW. Retorna erro se houver arquivo ausente/invalido. **Nao escreve no MySQL, nao aprova itens e nao gera seed automatico**.

Exemplo usando a pasta de configuracao ORIGINAL disponivel no Windows:

    py -3 tools/audit_legacy_item_catalog.py --root "C:\CAMINHO\PARA\config\gameworld" --output "C:\MistLand\auditoria_itens.json"

O manifesto serve para revisar inclusao/exclusao e rebalancear antes do catalogo ser registrado no servidor.

## Validacao feita e pendencias

- Compilacao isolada C++17 de ItemUsePlanner.cpp com interface espelhada: g++ -Wall -Wextra -Wpedantic -Wconversion -Werror, sem diagnosticos; verificacoes locais de consumo na quantidade reduzida ao limite, bloqueio por cooldown, reset diario e snapshot antigo.
- A ferramenta Python foi executada sobre tres XMLs reais do legado (expense/22555, other/50105 e equipment/65300): 3 arquivos indexados/3 validos/0 erros; sem cadastrar nenhum.
- **Nao testado no Visual Studio do criador, no MySQL real nem na Unreal.** Nem todos os XMLs foram importados e nenhuma classe de efeito externo foi portado por este checkpoint.

## Continuacao L01G — ainda fase 1

Portar a tabela de efeito de uso e a preparacao real de recompensa: Norex simples, itens de presente (DefGift/RandGift/SelectGift), os gestores de moeda/experiencia, checagem de capacidade e custos, mantendo inventario e efeitos em um plano unico. Depois portar equipamento como parte do fechamento do modulo de itens. Somente apos esse ciclo completo configurar e povoar o MySQL; depois a Unreal.
