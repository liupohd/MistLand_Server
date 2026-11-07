# MistLand — L02F: descarte de equipamentos e validação integrada

**Fase 1, código do módulo C++:** concluímos este bloco na `main` do repositório existente. MySQL e Unreal não foram alterados; `MISTLAND_ENABLE_INVENTORY_DB` continua OFF. Não criamos serviços, scripts de banco, dados fictícios nem branches.

## Fonte exata no servidor legado

- `src/gameworld/item/knapsack.cpp`, `Knapsack::CheckCanDiscard`: verifica quantidade, índice, trava, identificação do item informado pelo cliente e `ItemBase::CanDiscard` com o `ItemParam` real. O código novo exige snapshot por ID de instância e quantidade, revisão do inventário e catálogo aprovado.
- `Knapsack::DiscardSell`: chama `itemimp->CanSell(nullptr)` e `itemimp->GetSellPrice(nullptr)`, e **credita moeda vinculada**. O método não fornece o `ItemParam` do equipamento ao cálculo de venda.
- `src/gameworld/equipment/equipment.cpp`, `Equipment::GetSellPrice`: quando recebe um `ItemParam` **não nulo**, aumenta o preço-base conforme `strengthen_level / 10`. Como `DiscardSell` chama a função com `nullptr`, o fluxo de venda comum utiliza o preço-base. **Não se deve aplicar automaticamente o bônus de upgrade na venda comum.**
- `Knapsack::DiscardRecycleXuantie` e `DiscardRecycleMiyin` são ações DIFERENTES da venda: geram materiais de decomposição. Elas já têm um preparador específico em `EquipmentAdvancement::PrepareSalvage` (L02C), e não podem ser trocadas por créditos genéricos.
- `Equipment::CanDiscard` requer `ItemParam` presente e delega restrições a `ItemBase`. Parte das restrições de inlay/gemas no legado pertence a módulos não portados; portanto não aceitamos tipos especiais desconhecidos como se fossem equipamento comum.

## Código publicado

1. `EquipmentDomain::ValidateLooseItem` valida metadados de equipamento **na bolsa/armazém**, não somente vestido. Confere catálogo comum aprovado, identidade, tipo, pilha unitária e atributos/raridade/afixos contra os mesmos limites do slot. Itens **não identificados** são permitidos na bolsa apenas se não tiverem raridade, upgrade ou afixos ocultos. Ainda não podem ser vestidos.
2. `EquipmentDomain::Validate` agora verifica as instâncias de equipamento da **bolsa e armazém** antes de verificar os 11 slots vestidos. Impede conceder, vender ou trocar peças fora do catálogo aprovado em fluxos que usam o agregado completo.
3. `ItemLifecycle::PrepareDisposition` recebe o `EquipmentState` e o `EquipmentCatalog` do mesmo personagem. Reutiliza a transação lógica original do L01E: valida lote, ID de cada item, quantidade, lock e revisão; gera **uma única** `DispositionPlan` com itens removidos e créditos de moeda, sem pagar antes do commit.
4. Equipamentos comuns podem entrar em `Disposition::Sell` **somente** quando a definição aprovada permite descarte e venda. O valor é `Definition.sellPrice` — preço-base no catálogo do servidor, como `GetSellPrice(nullptr)` no legado. Alterações de raridade, afixo e `upgradeLevel` **não** inventam multiplicadores de venda. Equipamentos não identificados poderão ser vendidos apenas quando uma regra de catálogo permitir; a decisão é do backend, não do cliente.
5. A tentativa de `Disposition::Recycle` com equipamento segue retornando `RequiresSubsystem`. Ela deve ser atendida pelo `EquipmentAdvancement::PrepareSalvage`, que concede materiais por regras aprovadas, mantendo a mesma revisão do inventário.
6. `ItemLifecycle::ConsumeSlots` também recebeu o contexto de equipamento, prevenindo operar num inventário com IDs repetidos entre vestido e bolsa. Continua recusando consumir equipamento como material comum.
7. Ao fim de cada lote, o candidato passa novamente por `EquipmentDomain::Validate`. Erro significa **nenhuma mutação** e nenhum crédito publicado. A mesma regra deve ser aplicada no futuro serviço autenticado e idempotente.

## Proteção de compilação permanente

Adicionamos **somente um workflow de build**, `.github/workflows/server-build.yml`, disparado por commits na `main`. Ele compila via CMake os **mesmos quatro executáveis atuais** em Linux e Windows, com persistência SQL explicitamente OFF. Não cria repositórios, branches, executáveis extras, arquivos de dados do jogo nem ambiente de banco.
**A presença do workflow não significa que ele já concluiu com sucesso**: consultar GitHub Actions após este commit. Compilação local isolada e teste MySQL/UE não substituem o build integral.

## O que falta antes de declarar o sistema inteiro pronto

- Auditoria completa das restrições especiais de peças com gemas/inlays. Até haver dados e gestores correspondentes, não habilitar definições especiais que os exijam como equipamentos comuns.
- A progressão **individual** da peça no legado possui `EquipmentParam::strengthen_level` e outras variáveis especializadas, mas **não é igual ao fortalecimento por slot** e não há fórmula única auditada que autorize inventar um upgrader genérico. `EquipmentData.upgradeLevel` segue preservado, não modificado por esta etapa.
- Revisar contratos definitivos de geração de loot e economia/cooldown por personagem, catálogo real com aprovação das políticas, serialização versionada e interfaces autenticadas antes de começar a fase MySQL. A versão SQL preparada anteriormente ainda não cobre todos os campos agregados; será expandida durante a fase de banco.
- Só depois configurar **MySQL real**, confirmar operações em transações e, por último, integrar as telas e ações na **Unreal**.
