# MistLand L01D — Porte do modulo original, codigo primeiro

Checkpoint de 07/11/2026. O criador definiu a ordem: **(1) porta o modulo inteiro no servidor, (2) configura e integra MySQL real, (3) integra Unreal**. Tudo na main, sem branch, sem replicar interfaces nem adicionar itens falsos. A camada MySQL escrita no L01C continua no repositório, mas nao sera ligada/implantada nesta fase.

## Fonte original auditada
- GameWorld/item/knapsack.cpp: Move, Split, InOrder, TakeOutAllItemFromStorage, PutList, ConsumeItem, GetItemNum, regras de armazenamento e protecao contra lock.
- Server GameWorld/equipment/equipmentmanager.cpp: PutOn, TakeOff e ReCalcAttr. Esses efeitos nao estao portados neste checkpoint.
- GameWorld/item/itempool.cpp e config/gameworld/itemmanager.xml: catalogo indexado por XML; os efeitos de Use/DiscardSell/Recycle dependem de handlers de item/economia e nao devem ser substituidos por simples exclusao de slots.

## Codigo entregue no mesmo modulo
Novo InventoryBatch.cpp compilado no MistLandServerCommon junto ao InventoryDomain existente. A cabecalho InventoryDomain.h ganhou 5 operacoes:
- Sort: organiza bolsa ou deposito, combina apenas pilhas sem metadados e com mesmo vinculo, nunca mescla bound com unbound; preserva instancias quando so muda a posicao.
- TakeAllFromStorage: retira tudo atomicamente, mesclando pilhas compativeis ou retornando NoSpace sem alterar estado original (o antigo parava na metade).
- GrantBatch: concede uma lista de instancias legitimamente emitidas pelo servidor como uma unica proposta, valida IDs duplicados e reverte tudo em falta de espaco.
- ConsumeByDefinition: consome itens do mesmo tipo em multiplos slots da bolsa, dando preferencia aos vinculados, sem consumir equipamentos implicitamente.
- Count: consulta numero de itens nao expirados por container e definicao.

Todas as mutacoes seguem os invariantes de L01A: verificacao de revisao, lock, validacao do estado, proposta em copia, uma revisao por operacao. O chamador so pode publicar o estado depois de gravacao duravel na fase do banco; Grant/ConsumeByDefinition nao sao comandos de cliente.

## Integracao e validacao
As operacoes foram compiladas localmente com g++ C++17 -Wall -Wextra -Wconversion -Wpedantic -Werror, usando o InventoryDomain existente; verificacoes locais cobriram merge e organizacao, withdraw, consumo vinculado, conflito de revisao, id duplicado, falha por espaco insuficiente e nenhum efeito parcial. A compilacao no Windows/MSVC e toda validacao de banco ainda sao pendentes; nenhuma suite de teste foi adicionada ao repositorio.

## Portar antes de passar para o banco
- ItemPool / catalogo de classes com as definicoes XML originais (sem copiar bonus P2W): metadados de uso, descarte, vinculacao, capacidade e restricoes.
- UseItem/Use com executores reais de efeitos e regras de cooldown, nao remover item sem conceder efeito.
- DiscardSell, Recycle e operacoes de identificacao/parametrizacao de equipamento ligadas aos subsistemas de moeda/atributos; nao conceder recompensa sem transacao.
- Equipamentos PutOn/TakeOff/ReCalcAttr e dependencia com inventario, slots, atributos (L02 pode ser integrado ao escopo de fechamento do modulo de itens para evitar duplicar estruturas).
- Fluxo de eventos e mensagens para troca, drop/loot, protecao contra duplicacao e representacao serializada versionada.

**So depois de concluir estas dependencias** aplicar migrations versionadas no MySQL existente e ligar o backend ao Unreal. A UI chega por ultimo, ja ligada ao servidor real.
