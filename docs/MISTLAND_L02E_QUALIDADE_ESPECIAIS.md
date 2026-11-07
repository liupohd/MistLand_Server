# MistLand L02E — Qualidade aprovada e delimitação dos equipamentos especiais

Data: 07/11/2026. **Fase 1 — regras do servidor original, antes do MySQL e Unreal.** Alterações diretamente na `main` do servidor existente, no mesmo `EquipmentDomain`, sem branches, serviços ou bancos paralelos.

## Fonte original conferida diretamente

- `src/gameworld/equipment/equipment.cpp`: `Equipment::GetAttr` usa `UpQualityConfig::attr_percent` para ajustar **os atributos-base** por qualidade: `rate = 1 + percent * EQUIP_ATTR_PER`. Atributos aleatórios, fortalecimento por slot e conjuntos são computados por outros caminhos.
- `src/gameworld/equipment/equipmentmanager.cpp`: `GetRandomSpeicalAttr` encaminha apenas equipamentos de profissão (`E_TYPE_ZHUANZHI_MIN..MAX`) e anel de casamento (`E_TYPE_SPECIAL_HUNJIE`) aos subsistemas próprios. O bloco comentado de Feixian não é considerado funcional.
- No mesmo arquivo, `GetFixSpecialAttr` faz inicialização de espírito (`E_TYPE_SPECIAL_JINGLING`), anel de casamento (`E_TYPE_SPECIAL_HUNJIE`) e equipamento especial de profissão (`E_TYPE_ZHUANZHI_MIN..MAX`) pelos gestores especializados. **Não é gerador universal de afixos para os onze slots comuns.**
- `Equipment::PutOn` envia espírito, casamento, ascensão, montaria, mascotes, asas e tipos especiais para gestores próprios, não todos ao `EquipmentManager` comum. A enum do legado identifica os onze tipos normais como `E_TYPE_... = 100..110`.
- `EquipmentParam` mantém qualidade, aprimoramento da peça, tipos/valores de até três afixos e muitos campos de sistemas legados. **Não copiar bytes** dos parâmetros nem atribuir efeitos especiais de outros subsistemas ao jogador comum.

## Código de qualidade — mesmo módulo existente

Arquivos alterados: `src/inventory/EquipmentDomain.h`, `EquipmentDomain.cpp` e `EquipmentRolls.cpp`. Não há nova classe de personagem, inventário, CMake target ou catálogo de itens.

1. `EquipmentQualityTier { rarity, baseMultiplierBps }` passa a integrar `EquipmentDefinition.qualityTiers`. O multiplicador é em basis points inteiros (10.000 = 100%), evitando ponto flutuante/deriva entre máquinas. **Nenhuma taxa foi criada ou cadastrada automaticamente**: o valor deve ser incluído manualmente em definição aprovada após revisar o catálogo e o balanceamento.
2. `EquipmentCatalog::Register` valida raridade não-zero, limite de raridade da definição, índices únicos e multiplicadores de 100% a 300% (teto **defensivo**, não uma sugestão de balanceamento). Regras ausentes não fabricam bônus.
3. `EquipmentDomain::Recalculate` aplica o multiplicador aprovado **somente sobre `baseFlat`** da peça identificada (divisão inteira com truncamento). Os afixos da peça, o fortalecimento do slot e bônus de conjunto continuam separados para não inflar o resultado por multiplicação acidental.
4. Uma peça identificada com `rarity > 0` não poderá ser vestida sem qualidade aprovada correspondente. A raridade zero usa 100% como base. `EquipmentRollCatalog::Register` também rejeita perfis de sorteio contendo raridade positiva sem o tier aprovado; ninguém poderá sortear uma qualidade que o servidor não sabe calcular.
5. `EquipmentDomain::Validate` rejeita explicitamente equipamento **não identificado no slot vestido**, inclusive ao ler um futuro estado persistido. Isso fecha uma lacuna: `PutOn` já proibia essa operação, mas a validação geral antes aceitava uma peça vestida não identificada.
6. Mantivemos as validações de IDs únicos, afixos, limites e revisão autoritativa. Sem pacote RPC de escolha de raridade e sem itens fictícios.

## Limites de escopo das habilidades especiais

Os tipos especiais legados listados acima **não** foram mapeados como equipamento comum, nem se criaram efeitos genéricos de espírito, anel de casamento ou profissão. O `EquipmentCatalog` atual admite apenas os tipos normais 100..110. Esses itens serão portados junto aos módulos proprietários quando o projeto chegar a eles; uma caixa que tente fornecê-los como equipamento comum continua bloqueada pelo catálogo aprovado de L02D.

**Separação preservada:** arma fornece atributos; aparência das armas/armaduras é responsabilidade de skins. Equipamento comum utilizável por todas as classes, conforme diretriz atual do MistLand; sem repetir restrições antigas de profissões no `PutOn`.

## Compatibilidade e operações

- Não foram alterados `Item::EquipmentData`, nem dados/IDs existentes: nenhuma migração SQL foi feita. A mudança é **política de catálogo e cálculo**, aplicada ao valor de raridade que já existia no L02B.
- A qualidade não altera os campos de `slotStrengthen`, nem os bônus de conjuntos de L02C; o nível de aprimoramento da peça continua como metadado até suas regras específicas serem auditadas.
- Catálogo, rolls, presentes e drop precisam referenciar a mesma definição aprovada. Não há segundo gerador de raridade: a identificação do L02B continua sendo a única.
- Todas as operações seguem a política de proposta imutável; o servidor só poderá publicar resultado após a futura transação autenticada, idempotente e com COMMIT na fase 2.

## Verificação realizada e pendências

- Conferência das alterações preparadas pelos blobs do GitHub: `EquipmentDomain.h/.cpp`, `EquipmentRolls.cpp` e validações cruzadas com `EquipmentAdvancement` e `ItemRewardPlanner`.
- Fórmula aritmética e validação dos tiers conferidas em um **harness local efêmero** compilado com `g++ -std=c++17 -Wall -Wextra -Wconversion -Wpedantic -Werror`. Incluiu duplicação, raridade fora do limite, fator indevido e base/afixos/fortalecimento/conjunto separados. O harness **não é a compilação do módulo completo**.
- Pendentes: compilação integral CMake + MSVC/Visual Studio, análise dos fluxos de `EquipmentParam` da peça além da qualidade, tabelas reais de balanceamento e contratos de persistência. MySQL segue `MISTLAND_ENABLE_INVENTORY_DB=OFF`. Unreal intacta.

## Continuação — L02F, ainda fase 1

Auditar a progressão individual da peça e venda/reciclagem de equipamento com preço derivado dos parâmetros; consolidar as invariantes dos agregados de personagem (inventário, slots vestidos, fortalecimento, recursos, cooldowns) e fechar o escopo comum do módulo. Só então revisar e aplicar migrations no MySQL real (fase 2) e conectar o cliente Unreal (fase 3).
