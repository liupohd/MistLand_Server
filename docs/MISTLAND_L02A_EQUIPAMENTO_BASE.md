# MistLand L02A — Equipamentos do jogo original (Fase 1: código)

Checkpoint do código autoritativo, sem ativar MySQL ou Unreal, direto na main.

## Origem real inspecionada
- Drive do servidor legado: src/gameworld/equipment/equipmentmanager.cpp: PutOn, TakeOff, ReCalcAttr e AttachAttr.
- src/gameworld/equipment/equipment.h/cpp: Equipment::EQUIPMENT_INDEX tem 11 posições comuns: Helmet, Armor, Pants, Boots, Gloves, Necklace, Weapon, Ring, Belt, Pendant, Bracelet (índices 0–10).
- Equipment::IsMatchIndex confere tipos 100..110 com o respectivo slot. Itens especiais de mount, pet, casamento e asas eram de outros módulos e não são convertidos em item comum.
- EquipmentParam tinha qualidade, aprimoramento e três atributos aleatórios, mais sistemas especializados.

## Implementação no servidor novo
- src/inventory/EquipmentDomain.h/.cpp usa os mesmos Item/Definition/Catalog/State do InventoryDomain: NÃO existe segundo inventário, outro serviço ou novo executável.
- EquipmentState mantém somente 11 slots equipados com o MESMO Item que seria guardado na bolsa. A revisão autoritativa é a do State do inventário, compartilhada por toda operação.
- EquipmentCatalog é extensão de definições por itemId, como GiftCatalog: metadados de slot, nível, raridade, máximos de upgrade, bônus base e limites de afixos precisam ser explicitamente APPROVED. Sem definição aprovada, equipar é proibido.
- EquipmentDomain::PutOn valida instância da mochila, prazo, status de identificação, tipo/slot e nível confiável do personagem. Se o slot já tem item, troca sua instância com a posição da bolsa recém-esvaziada; não duplica nem gera IDs.
- EquipmentDomain::TakeOff exige espaço real na mochila, escolhe primeiro slot livre ou um destino específico, e devolve a mesma instância mantendo vínculo, qualidade, upgrade e atributos.
- Validate exige ausência de ID duplicado entre bolsa, armazém e equipado; rejeita afixos inconsistentes, item inválido, raridade/upgrade fora da definição aprovada, e índice de slot errado.
- Recalculate fornece sete atributos inteiros planos: MAXHP, ataque, defesa, precisão, esquiva, crítico e tenacidade, com prevenção de overflow. Nenhum multiplicador VIP/pago do original foi copiado.
- Alterações retornam EquipmentProposal com novo estado de inventário, posições equipadas e totais de atributos, para serem gravados JUNTOS futuramente na mesma transação MySQL. Nunca confirmar a troca sem COMMIT.

## Diferenças conscientes e segurança
- As armas conferem somente atributos; aparência pertence ao sistema separado de skins conforme design MistLand.
- Todas as classes podem usar qualquer equipamento comum aprovado, respeitando tipo/slot/nível; não reproduzimos barreira de profissão/sexo no EquipDomain.
- Itens não identificados não são equipáveis até o módulo L02B processar os afixos/identificação pelo servidor.
- Os upgrades e a raridade ficam preservados como dados. Bônus de upgrade, conjuntos e especiais NÃO são aplicados ainda, pois exigem balanceamento aprovado; não inventar multiplicadores.
- MaxRandomEquipmentAffixes=3 reflete os três campos rand_attr do antigo EquipmentParam; MaxApprovedStatPerPiece=1.000.000.000 é defesa técnica contra dados corrompidos, não balanceamento recomendado.
- O schema SQL L01B/L01C ainda não contém as posições equipadas; na Fase 2 será versionado para armazenar o equipamento junto ao inventário, mas não executar SQL agora.

## Limites e próximos blocos
Os dois arquivos estão no CMake para compilar com o servidor real. Ainda não foram compilados no Visual Studio do usuário nem conectados à Unreal/MySQL. Módulo L02 não está completo.
L02B: itens não identificados, rolagem autoritativa de raridade/afixos e loot de equipamentos/presentes; L02C: módulos de sets/aprimoramento/reciclagem especial, stats e integração com itens. Somente depois de fechar módulos e validar o C++: configurar MySQL e por último Unreal.
