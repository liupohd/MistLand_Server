# MistLand L02H — Equipamentos por patamar e reencarnação com endgame obrigatório

**Decisão de design aprovada em 07/11/2026:** ciclos de 100 níveis; reencarnação somente após concluir o endgame do ciclo atual; conjuntos principais de equipamentos nos marcos de nível 100, 200, 300, etc. Fase 1 (código C++): **nenhuma alteração no MySQL ou Unreal, nem branch ou servidor paralelo**.

## O que existe realmente no legado

- `config/gameworld/item/equipment/<id>.xml` usa `limit_level` e `order`. `EquipmentManager::AttachAttr` verifica `GetPutOnLevel()` versus `GetLimitLevel()`, e `EquipmentManager::PutOn` relaciona tipo e slot.
- `src/gameworld/equipment/equipment.h` contém tipos especializados `E_TYPE_ZHUANSHENG_1` até `E_TYPE_ZHUANSHENG_8`. Essa enum é **evidência da presença de equipamento de reencarnação no jogo antigo**, mas não comprova o limite de personagem nem um ciclo obrigatório exato de 100 níveis.
- **Mudança nova do MistLand, não cópia literal**: níveis absolutos, ciclos de 100, requisitos de endgame e mapeamento de equipamento por século.

## Regras aprovadas para a primeira versão

| Reencarnações concluídas | Nível permitido | Equipamento de endgame do ciclo |
|---:|---:|---:|
| 0 | 1–100 | 100 |
| 1 | 100–200 | 200 |
| 2 | 200–300 | 300 |
| 3 | 300–400 | 400 |
| 4 | 400–500 | 500 |
| 5 | 500–600 | 600 |
| 6 | 600–700 | 700 |
| 7 | 700–800 | 800 |
| 8 | 800–900 | 900 |

- **Nível não reseta**: ao concluir a primeira reencarnação no nível 100, o personagem fica nível 100, ganha reencarnação I e desbloqueia evoluir até 200. Sem perda de itens, aprimoramento +10 ou fortalecimento dos slots.
- Oitava reencarnação e nível 900 são **limites técnicos iniciais de design**, não confirmação dos máximos do legado. Podem ser ampliados futuramente por revisão de balanceamento e persistência.
- Experiência/level-up não pode elevar o nível além do teto do ciclo, mesmo que o personagem já tenha feito todos os requisitos. Somente a operação autorizada de reencarnação aumenta o teto.
- A reencarnação exige nível EXATAMENTE no teto atual e três conquistas **daquele mesmo ciclo**: missão final, masmorra final e chefe do ciclo. As conquistas só podem ser registradas nos últimos dez níveis do ciclo (91–100, 191–200, etc.). Reencarnar apaga os três marcadores de conclusão e exige novas conquistas no próximo ciclo.
- As conquistas exigem IDs reais, não-fictícios, do catálogo da campanha/instâncias/mundo: `EndgameGateCatalog::Register` falha se a definição não é aprovada ou qualquer ID é zero. Evento só conta se o tipo, ID e ciclo coincidirem. Nenhuma permissão de marcar conquistas vem do cliente.
- **Equipamentos principais:** o `EquipmentBalance::BuildStandard` ajusta o requisito mínimo dos itens APROVADOS para o próximo marco (exceto nível 1: equipamento inicial). Ex.: nível legado 43 vira um item de patamar 100; nível 143 vira patamar 200. Itens sem aprovação continuam bloqueados. Drops não são emitidos automaticamente aqui.
- Equipar exige progressão confiável: `EquipmentDomain::PutOn` agora recebe `CharacterProgression` em lugar do antigo `trustedCharacterLevel` escalar. Rejeita progressão inválida, equipamento de ciclo ainda não alcançado ou nível insuficiente. Uma peça 200 exige reencarnação I e nível 200; uma peça 100 exige nível 100 sem reencarnação.
- O orçamento de atributos por nível `EquipmentBudgetForLevel` do L02G foi estendido de 200 para 900, mantendo teto por atributo, 150% combinado, cinco raridades, +10 individual e fortalecimento por slot. Não multiplicar poder pela quantidade de reencarnações; evitar P2W e power creep.

## Código publicado — mesmo núcleo de inventário

- `src/progression/ProgressionDomain.h/.cpp` adiciona `CharacterProgression`, `EndgameGateCatalog`, `TrustedEndgameEvent`, consulta `CanEquip`, `PrepareLevelUp`, `PrepareEndgameCompletion` e `PrepareReincarnation`. Todos os resultados são **propostas**, sem mutar memória persistente nem pagar recompensas.
- As operações compartilham **a mesma revisão `inventory::State.revision`** e a verificação de lock/versão/catálogo. Level up, marca de endgame e reencarnação incrementam a revisão UMA vez apenas em sucesso. O banco precisará persistir nível, contagem de reencarnação, ciclo e três flags na mesma transação de personagem/inventário.
- `EquipmentDomain.h/.cpp`: `PutOn` valida o estado de progressão completo e usa o nível + número de reencarnações reais. Não aumenta a quantidade de slots e não reinventa IDs de item.
- `EquipmentBalance.h/.cpp`: máximo inicial 900 e `MilestoneRequiredLevel` aplicados apenas aos presets construídos de definições XML auditadas, não como uma transformação automática de todos os IDs existentes.
- `CMakeLists.txt` adiciona `src/progression/ProgressionDomain.cpp` à mesma `MistLandServerCommon` C++17. O parâmetro `MISTLAND_ENABLE_INVENTORY_DB` permanece OFF.
- **Não há um segundo banco, segundo inventário, duplicação de personagem, cliente Unreal, automação de reencarnação no jogo nem conceder conquistas artificiais.**

## Limites de integração e segurança

- Ainda não estão conectados os eventos reais de chefes, masmorras ou quests. O evento `TrustedEndgameEvent` é uma estrutura **exclusivamente de código de servidor**, que deverá ser criada somente pelo sistema autenticado de missões, instâncias e combate depois de confirmar a vitória/conclusão. **Não expor um endpoint que aceite o ID do evento enviado pelo jogador.**
- `EndgameGateCatalog` está vazio por padrão; por segurança **reencarnar falha** até a campanha ter IDs reais e regras aprovadas em cada ciclo. Valores usados em verificações locais não fazem parte do repositório.
- A verificação de XP real, progressão de quests/monstros, missões de final de ciclo, equipamentos por região e entrega de recompensas virão com os módulos próprios. `PrepareLevelUp` é SOMENTE para o executor interno já autorizado após verificar XP, jamais RPC público.
- Antes da fase 2, versionar o agregado de personagem para suportar nível, reencarnações, flags, revisões, catálogo de milestones, itens equipados e ledger de idempotência. Na fase 2 persistir tudo numa **única transação no MySQL**; Unreal por último.

## Validação

- O domínio de progressão foi compilado em `g++ -std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Werror` contra interfaces equivalentes da Domain atual, com verificação local de cap 100/200, equipamento 100/101/200/201, ausência de provas, provas de tipo e ID, ciclo incorreto, três provas válidas, incremento único de revisão e preservação de nível. **Isso não é compilação integral do projeto nem execução de teste no banco/Unreal.**
- `EquipmentDomain`, `EquipmentBalance` e CMake foram conferidos por leitura dos blobs do GitHub. O workflow GitHub Actions existente tem apresentado `startup_failure` antes de executar os jobs, portanto é prematuro chamar o código de totalmente compilado em Windows.
