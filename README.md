# MistLand Server — C05

Backend do MistLand em C++17, baseado na separacao do servidor original, com Unreal Engine 5.8 como gameplay dedicado.

## Modulos executaveis
- MistLand_Launcher: gerencia a inicializacao e o encerramento dos servicos.
- MistLand_LoginServer: porta local 42010.
- MistLand_InstanceManager: porta local 42030, com gerenciamento de processos dedicados da Unreal.
- MistLand_GatewayServer: porta local 42020. Agora consulta o InstanceManager diretamente.

## Ordem de inicializacao
O launcher inicia LoginServer, **InstanceManager** e, por ultimo, GatewayServer. Todos os tres agora sao obrigatorios. O gateway so inicia apos confirmar PING/PONG do InstanceManager e registrar-se no LoginServer. Uma falha de qualquer servico faz o launcher encerrar o conjunto.

## Contratos internos (somente 127.0.0.1)
O Gateway aceita comandos ASCII com uma linha terminada por LF:
- PING -> PONG
- INSTANCE_STATUS -> INSTANCES N (consultado diretamente no InstanceManager)
- WORLD_LOOKUP nome -> WORLD_PENDING porta, WORLD_NOT_FOUND ou erro
- WORLD_HELLO nome -> WORLD_ACK **somente** se o InstanceManager ja conhece o processo, ou retorna erro.

WORLD_PENDING significa que existe um processo associado a uma porta, **nao** que a Unreal ja carregou mapa e aceita jogadores. WORLD_ACK apenas reconhece a existencia do processo; nao valida identidade nem confirma disponibilidade para entrar no mundo.

O InstanceManager continua oferecendo PING, STATUS, START nome, WHERE nome e STOP nome no loopback. Ate 16 processos de mundo, com portas de 7800 a 7815. O primeiro mundo pode iniciar automaticamente quando o binario dedicado da Unreal estiver empacotado.

## Compilacao
Abra C:\MistLand\MistLand_Server no Visual Studio 2022 como pasta CMake e compile o projeto completo, ou use Developer Command Prompt x64:

    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Debug
    build\MistLand\Debug\MistLand_Launcher.exe

Compile **todos os executaveis**, nao apenas o launcher, para evitar binarios antigos com ordem de inicializacao diferente. Os logs esperados incluem "InstanceManager ouvindo 127.0.0.1:42030" e "Gateway conectado ao InstanceManager". Sem um servidor Unreal empacotado, INSTANCES 0 e "World Unreal ainda nao instalado" sao esperados.

## Limitacoes
- A comunicacao entre Gateway e InstanceManager existe no codigo, mas ainda precisa ser validada no Visual Studio apos o pull.
- Ainda nao ha um mundo Unreal efetivamente rodando, registro seguro de instancia, mapa pronto, transferencia de jogador, sessoes autenticadas ou roteamento externo para PC/mobile.
- Comandos de administracao ainda dependem apenas do isolamento em loopback. Nao exponha as portas ao publico; antes de producao sera necessario autenticacao entre servicos, permissao, limites e protocolo endurecido.
- Nao adicionar projetos paralelos de testes. Validar diretamente na maquina de desenvolvimento e fazer commits como checkpoints na main.

## Fontes originais
- [Servidor original](https://drive.google.com/drive/folders/1ijPrDOJjCa81KInbKTTZGwIhN5o1Xkzo)
- [Cliente original](https://drive.google.com/drive/folders/1MNH3b4CupIHGVauCfI_1LAyOssnd3T6d)
- [Site e SQL originais](https://drive.google.com/drive/folders/1lNZt5LVW_LCDcNGboiV5j082x1jZ7Y1n)
