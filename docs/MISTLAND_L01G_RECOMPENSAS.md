# MistLand L01G — Recompensas de consumiveis e presentes no modulo original

**Etapa 1 — codigo C++ do servidor; nada no MySQL nem na Unreal.** Commit na main, sem branch ou executavel extra.

## Fontes analisadas diretamente no Drive do servidor antigo

- `gameworld/item/expense/norexitem.hpp` + `norexitem.cpp`: codigos 1=experiencia, 2=moeda vinculada, 22=LingJing, 23=MoJing e 24=moeda livre fazem adicao direta; codigo 8 adiciona ouro vinculado e **nao foi liberado** aqui por exigir revisao da economia. Os demais tipos invocam sistemas como titulos, equipamentos, buffs, montarias, almas, upgrades etc. e permanecem bloqueados.
- `gameworld/item/gift/defgift.cpp`: entrega itens da lista, herda o vinculo da caixa (ou usa apenas o vinculo do premio quando is_box=SAME_AS_CONFIG), permite filtrar por profissao, cobra m_need_gold e credita m_gold/m_gold_bind/m_coin_bind.
- `gameworld/item/gift/randgift.cpp`: usa sorteio por peso `RandomNum(sum_rate)`, remove o premio sorteado da lista elegivel **dentro da mesma abertura** e recomeca em outra. Ajusta uso ao limite diario. Premiacao de itens e moedas segue DefGift.
- `gameworld/item/gift/selectgift.cpp`: exige `select_index` valido e concede apenas a entrada escolhida, com ligacao de vinculo e custos equivalentes.

## O que foi portado

- `ItemUsePlanner.cpp` aceita as familias de presentes no **mesmo preflight** de uso; ainda exige `ItemUseAuthority::HasEffectExecutor` verdadeiro no servidor e rejeita usuarios sem nivel, classe/sexo permitido, cooldown, limite diario e item de snapshot correto.
- `ItemLifecycle.h` ganhou os alvos de recurso tipados Coin, PremiumBound, PremiumFree e Experience, sem misturar fundos livres e vinculados.
- `ItemRewardPlanner.h/.cpp`: `GiftCatalog` guarda somente as tabelas de presentes aprovadas, verificando a coerencia com o `Catalog` principal. Nao e segundo inventario; nao ha dados de demonstracao ou importacao automatica.
- `Prepare` gera a proposta `RewardUsePlan`: candidato de inventario, cooldown/contagem diaria, itens emitidos com IDs de instancia exclusivos, creditos e debitos. **Nao concede nem consome recursos na base**.
- Norex simples 1/2/22/23/24 gera credito pelo valor original `param1 * quantidade realmente utilizada`, com verificacao de overflow e sem executar o efeito fora da transacao. Efeitos especiais desconhecidos retornam RequiresSubsystem.
- DefGift gera os premios definidos, SelectGift exige indice de opcao valido, RandGift sorteia por pesos sem reposicao na mesma abertura e reseta em cada uma; RNG e responsabilidade de um gerador confiavel do servidor (`TrustedRandom::NextBelow`). Condicoes por profissao delegadas ao `ItemUseAuthority` original (sem supor significado numerico de cada codigo legado).
- Vinculo dos premios pode ser herdado da caixa ou explicitamente do premio (correspondente ao modo especial do legado). Premios respeitam `maxStack` e novos IDs sao obtidos de `ItemIdAllocator` do servidor.
- O custo `m_need_gold` e comparado a saldo livre autenticado (`TrustedEconomyView`), e registrado como debito; `m_gold`, `m_gold_bind`, `m_coin_bind` viram creditos tipados. Nao sao alterados ate persistencia atomica futura.
- A caixa e consumida, e todos os premios concedidos, num **unico** candidato via `Domain::GrantBatch` com revisao unica. Falta de espaco, ID duplicado, item invalido, premio inelegivel ou resultado vazio sem moeda rejeitam a abertura inteira sem publicar mudanca.
- Equipamentos de presentes ainda retornam RequiresSubsystem ate a etapa L02 de atributos aleatorios e itens nao identificados; nao emitir equipamento incompleto. O limite tecnico de 64 aberturas e 128 entradas de premio por catalogo protege a validacao contra processamento excessivo.

## Critico para a segunda etapa (MySQL)

A transacao unica deve confirmar **todos** estes dados juntos: custo monetario, saldo, experiência/progressao, itens removidos, premios criados, contadores diarios, cooldown e ledger de operacao idempotente. O plano nao substitui um executor real nem autoriza requisicoes de cliente para Grant/Consume. O repositório SQL L01C continua OFF em CMake e sua tabela de catalogo ainda nao contem politicas UsePolicy/GiftCatalog, a serem mapeadas apos o modulo inteiro.

## Limites honestos

Este checkpoint e **codigo do modulo**, nao funcionalidade jogavel: na main nao ha executores autenticados, catalogo XML aprovado, RNG ligada, banco integrado nem UI Unreal. O arquivo foi inspecionado quanto a dependencias com InventoryDomain, mas **a compilacao completa no Windows/MSVC e testes de integracao contra a base real ainda sao pendentes**. Nao habilitar o uso de presentes nesta etapa.

## Continuacao da etapa 1

Portar regras de atributos e uso de equipamentos (`PutOn/TakeOff/ReCalcAttr`), identificacao e afixos, inclusive os premios de equipamento de presentes e reciclagem especial; em seguida construir os contratos tipados do personagem e economia. Somente com o modulo fechado: configurar MySQL e depois Unreal.
