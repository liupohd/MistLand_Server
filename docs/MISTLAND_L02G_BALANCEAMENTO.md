# MistLand L02G — Balanceamento inicial autorizado: equipamentos comuns

**Data:** 07/11/2026. O criador concedeu liberdade para ajustar o balanceamento. Fase 1: somente código C++ do MistLand_Server, direto na `main`, sem branch, sem servidor alternativo, sem MySQL e sem Unreal.

## Fontes e o que é decisão nova

- Fonte original: `gameworld/equipment/equipment.cpp`, `Equipment::GetAttr` aplica multiplicador de qualidade **somente sobre os atributos-base**. `EquipmentParam` guarda `strengthen_level`, qualidade e até três afixos individuais. `equipmentmanager.cpp` mantém fortalecimento separado por slot. O original NÃO fornece uma tabela única de probabilidade de raridades comum/épica/lendária que devamos copiar sem crítica.
- **Decisão de design nova, agora autorizada:** definimos chances, limites e custos balanceados para os 11 equipamentos comuns (legado 100..110). Isso não afirma que tais taxas vieram dos XMLs. Itens especiais, cosméticos, pets, montarias e bônus de assinatura/VIP não entram nesse preset.
- O preset precisa receber um `EquipmentDefinition` real previamente localizado no catálogo e um **ID de material real** com `Kind::Material`, não inventa IDs e não é autoaplicado a todo XML. A função `BuildStandard` retorna configurações prontas para registro auditável, não concede itens.

## Raridades e farm

| Código | Raridade | Probabilidade | Escala dos atributos-base | Afixos distintos |
|---:|---|---:|---:|---:|
| 0 | Comum | 54% | 100% | 0 |
| 1 | Incomum | 28% | 105% | 1 |
| 2 | Raro | 12% | 111% | 2 |
| 3 | Épico | 5% | 118% | 2 |
| 4 | Lendário | 1% | 126% | 3 |

Chances somam exatamente 100%. Sorteios preservam o mecanismo ponderado e sem repetição de tipos de afixo de `EquipmentRollDomain`. Emissão de drop/caixa ainda é NÃO IDENTIFICADA; a identificação única é a única operação que revela raridade e afixos. Não existe reroll gratuito.

## Atributos secundários

Pesos relativos entre sete tipos ao escolher cada afixo: **HP 26, Ataque 22, Defesa 20, Precisão 10, Esquiva 8, Crítico 8, Tenacidade 6** (soma 100). Todo equipamento comum tem acesso aos sete tipos; o perfil aleatório incentiva builds diferentes sem impor classes por arma. Para cada atributo, o valor sorteado fica entre um terço e o teto específico do nível. O teto de cada afixo é **1/6 do orçamento da mesma estatística por nível** (mínimo 1). Um atributo não se repete na mesma peça.

## Orçamento para normalizar atributos exagerados do legado

Para nível autorizado L de 1 a 200, os máximos de atributo-base por peça são:

| Atributo | Orçamento máximo |
|---|---|
| HP | 120 + 16 × L |
| Ataque / Defesa | 25 + 3 × L |
| Precisão / Esquiva | 8 + piso(L / 2) |
| Crítico / Tenacidade | 4 + piso(L / 3) |

- `EquipmentBalance::BuildStandard` limita cada stat à cota do nível. Se a soma de ocupação das sete cotas ultrapassa **150% do orçamento combinado**, normaliza proporcionalmente mantendo o perfil da peça. Itens antigos de evento que tinham centenas de milhares de HP NÃO passam para o combate com esses valores crus.
- O `EquipmentCatalog::Register` agora impõe esses tetos **mesmo para definições aprovadas que não tenham passado pelo helper de preset**: valida cada stat, custo combinado, limite de afixos e nível. A aprovação de catálogo sozinha não contorna o balanceamento.
- Esses números são um **primeiro modelo técnico**. Como ainda não portamos completamente a vida, dano e defesa dos personagens/monstros, não afirmamos que o TTK e o PvP já estejam calibrados. Refinamento posterior deverá manter os limites e evitar power creep.

## Aprimoramento individual da peça (+0 a +10)

- Novo `EquipmentDefinition.pieceUpgradeTiers` e `EquipmentAdvancement::PreparePieceUpgrade` reutilizam o MESMO estado/revisão `InventoryDomain` e `EquipmentState`. O alvo pode ser uma peça da mochila ou já vestida, exigindo ID de instância, revisão, identificação e material suficiente.
- **+2% dos atributos-base por nível**, chegando a **+20% no +10**. É bônus cumulativo ADITIVO do atributo-base original, não multiplica 126% × 120%, não melhora afixos e não cria chance de falha/quebra de equipamento.
- Custos de moedas vinculadas por nível de aprimoramento N: `max(100, 20 × nível mínimo da peça) × N²`. Materiais obrigatórios: `teto(N/3)` unidades do material real cadastrado. A moeda só é debitada quando o resultado for gravado atomicamente no futuro MySQL.
- Os campos individuais de upgrade não são confundidos com `EquipmentState.slotStrengthen`, que permanece na posição ao trocar equipamento. Candidatos de upgrade preservam o objeto, vínculos, ID, raridade e afixos; apenas `upgradeLevel` muda, com revisão +1.

## Fortalecimento de slot e conjuntos

- `BuildSlotStrengthen(slot, referenceLevel, materialId, items)` emite dez tiers, todos custeados, com **um único stat preferencial por slot**, bônus total de até **+15% do orçamento desse stat** e custos `max(60, 15 × referenceLevel) × N²`; materiais `teto(N/3)` unidades. O progresso fica no slot, independentemente da peça.
- `BuildSet(existingSetId, referenceLevel)` cria thresholds **2 / 4 / 6 peças** com bônus totais de **2% / 4% / 7%** dos orçamentos de nível para os sete atributos, respectivamente. O `EquipmentDomain::Recalculate` aplica apenas o maior threshold alcançado de cada conjunto, não soma 2% + 4% + 7%. O ID do conjunto deve vir de conteúdo revisado, não é fabricado pela função.
- Guardrails no registro: `RegisterStrengthen` exige referência de nível e **até 20% do orçamento por atributo**, com no máximo um stat afetado por slot. `RegisterSet` exige referência de nível e **até 10% por atributo**, acima do preset de 7% para permitir futuras alterações controladas.

## Alterações no repositório

- `EquipmentDomain.h/.cpp`: orçamento compartilhado por nível, tabelas de +níveis na peça, limite obrigatório de qualidade/afixos, cálculo de bônus de aprimoramento INDIVIDUAL e separação de fortalecimento por slot e bônus por conjunto. Os bônus adicionais são somados com limites/overflow.
- `EquipmentBalance.h/.cpp`: três builders puros com valores aprovados (raridades/afixos/economia, fortalecimento por slot, conjuntos). Não importam XML automaticamente nem emitem itens.
- `EquipmentAdvancement.h/.cpp`: `PreparePieceUpgrade` cria proposta inteira com materiais consumidos, revisão incrementada e débito de moedas a aplicar depois; `RegisterStrengthen/RegisterSet` validam os limites de combate. Nenhum side effect nem cobrança antecipada.
- `CMakeLists.txt`: `EquipmentBalance.cpp` incluído na MESMA biblioteca `MistLandServerCommon`; nenhuma branch, novo servidor ou outro inventário.

## Validação honesta

- O arquivo **exato** `EquipmentBalance.cpp` publicado foi reproduzido e comparado pelo SHA Git, compilado com `g++ -std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Werror` contra interfaces equivalentes. Um harness local não versionado validou normalização de stats altos, cinco raridades/pesos, dez upgrades, custos, materiais, conjuntos e ausência de ID válido.
- O arquivo **exato** `EquipmentAdvancement.cpp` foi reproduzido e comparado pelo SHA Git, compilado isoladamente com as interfaces equivalentes. O harness local validou upgrade de peça vestida e na mochila, revisão, preço insuficiente, consumo de material e imutabilidade da entrada. Não foram adicionados itens falsos ao repositório.
- **Compilação integral com o CMake real e MSVC/Windows ainda pendente**. O workflow criado no L02F havia apresentado `startup_failure` sem jobs; isso não comprova erro do código, tampouco sucesso do build. Acompanhar e resolver o GitHub Actions antes da fase 2.
- Nenhuma alteração no MySQL ou Unreal. `MISTLAND_ENABLE_INVENTORY_DB=OFF`. Ainda não houve migração do catálogo original completo nem integração online e testes em servidor autenticado.

## Próximos blocos antes do banco

Consolidar catálogo XML real e aprovação do tipo 100..110, associação dos materiais de upgrade e IDs de conjuntos; fechar operações de loot/venda/reciclagem com economia e estados de personagem; concluir serialização/versionamento do agregado. **Somente após isso** configurar, migrar e transacionar no MySQL real; Unreal será a última etapa.
