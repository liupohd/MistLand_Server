# MistLand Server — backend C++

**Checkpoint C01 — 2026-11-06: arquitetura modular e referencia legada.**

Servicos planejados, inspirados na separacao do servidor original:
- `LoginServer`: contas, autenticacao e sessao.
- `GatewayServer`: ingresso e roteamento de conexoes.
- `GameWorld`: coordenacao de mundo e estado persistente, integrado aos processos dedicados Unreal.
- `DataAccess`: leitura e gravacao de dados persistentes.
- `ServerCommon`: contratos compartilhados e configuracao.
- `InstanceManager`: substitui a funcao pretendida do `CrossServer`; aloca e acompanha instancias de mapas, masmorras e PvP.
- Atualizacao automatica: responsabilidade a confirmar ao analisar o servidor original.

**Importante:** simulacao, movimento, combate e replicacao autoritativa do jogo residem no servidor dedicado compilado a partir do projeto Unreal, nao em uma segunda implementacao duplicada no backend.

Referencia original (somente leitura): [MistLand_Server no Drive](https://drive.google.com/drive/folders/1ijPrDOJjCa81KInbKTTZGwIhN5o1Xkzo), com `src/loginserver`, `gateway`, `gameworld`, `dataaccess`, `servercommon` e `crossserver`. Consultar protocolos e regras antes de portar cada modulo.

## Regras de desenvolvimento
- Trabalhar diretamente na branch `main` com commits usados como checkpoints.
- Implementar no projeto definitivo; nao criar projetos, branches ou sistemas de teste paralelos.
- Compilar e testar na maquina de desenvolvimento antes de declarar um sistema funcional.
- Preservar os projetos originais apenas como referencia, evitando importar dependencias Unity/Lua diretamente para Unreal sem adaptacao.
- Checkpoint documental: nao significa que integracao, compilacao ou gameplay estejam validados.

## Estado deste checkpoint
Repositorio C++ preparado para iniciar a implementacao. Os servicos acima sao decisoes de arquitetura, **nao** codigo ja implementado ou compilado.
