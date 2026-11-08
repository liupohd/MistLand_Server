# MistLand — C07: InstanceManager com lease renovável

O InstanceManager continua iniciando processos dedicados de Unreal com -port, -InstanceId e -InstanceToken. O GameMode do cliente C25 complementa o READY já existente com HEARTBEAT a cada 3 segundos (mensagem: `HEARTBEAT <id> <port> <token>`).

**Depois de READY_ACK**, o estado READY tem prazo de 10 segundos medido com `std::chrono::steady_clock`. Um HEARTBEAT só renova esse prazo quando o processo filho ainda está em execução e o id, a porta e o token correspondem ao processo iniciado pelo próprio InstanceManager. A resposta é HEARTBEAT_ACK.

Se o prazo expirar, a instância continua alocada mas muda para PENDING. `WHERE <id>` retorna PORT, portanto o Gateway retorna WORLD_PENDING — nunca WORLD_READY apenas porque o GameMode chamou StartPlay uma vez. Um HEARTBEAT isolado não reativa uma instância expirada; o Unreal GameMode tentará registrar READY de novo quando receber ERR_NOT_READY ou perder o Manager.

O manager registra uma única mensagem quando uma instância perde o heartbeat e preserva seu processo para permitir recuperação, sem inventar reinicialização automática ou migração de personagens. O resultado do STATUS continua sendo a contagem de processos gerenciados, não a contagem de mundos prontos.

## Rede e segurança

- Porta local: InstanceManager 127.0.0.1:42030; Gateway 42020; Login 42010.
- Prefixos conhecidos: READY -> READY_ACK; HEARTBEAT -> HEARTBEAT_ACK; WHERE -> READY/PORT; Gateway traduz READY em WORLD_READY e PORT em WORLD_PENDING.
- O token ainda é um segredo de inicialização passado na linha de comando e **não é credencial segura para produção**, TLS, autorização de usuário nem autenticação do cliente.
- Nenhuma API pública aberta, nenhuma alteração ao inventário e equipamento, nenhum servidor/processo novo, nenhum branch e nenhuma suíte paralela de testes.
- Requer que o GameMode C25 do `MistLand_Client` seja atualizado junto. Se só o server C07 for atualizado, instâncias dedicadas antigas deixarão de renovar READY e ficarão PENDING em 10s.

## Operação direta na máquina do desenvolvedor

1. Faça Pull do servidor e cliente na main; compile os serviços Visual Studio e o projeto C++ da Unreal.
2. O `MistLand_Launcher.exe` continua iniciando LoginServer, InstanceManager e GatewayServer. O InstanceManager só inicia o Unreal Dedicated Server se o executável empacotado estiver no caminho esperado ou informado em MISTLAND_UNREAL_SERVER_EXE.
3. Quando o mundo reportar READY, `WORLD_LOOKUP world` no Gateway deve retornar WORLD_READY <port>. Sem binário dedicado Unreal disponível, o InstanceManager não poderá efetuar esse teste integrado.
4. Interrompa o jogo/tráfego de heartbeat para observar expiração: o InstanceManager registra perda de heartbeat; o Gateway retorna WORLD_PENDING até novo READY válido.
5. A compilação C07 no Visual Studio e o comportamento integrado dependem de testes locais.

Este checkpoint não torna um servidor Unreal de produção seguro nem implementa login de jogador, admissão autenticada, transporte entre hosts ou teleporte entre instâncias.
