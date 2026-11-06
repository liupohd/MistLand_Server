# MistLand Server — Backend C++ (C02)

**Checkpoint C02 — 2026-11-06: primeiros servicos de rede.**

## Arquitetura
- \`LoginServer\`: futuro login, contas, sessoes e coordenacao com persistencia.
- \`GatewayServer\`: futura entrada de jogadores e roteamento para mundos/instancias.
- \`GameWorld\`: gameplay autoritativo sera o **Dedicated Server da Unreal Engine 5.8**, compilado a partir do repositorio MistLand_Client, evitando simulacao duplicada no backend.
- \`DataAccess\`, \`ServerCommon\`, \`InstanceManager\`: responsabilidades preservadas como arquitetura; serao implementadas quando integradas a fluxos reais.
- \`CrossServer\` legado nao sera portado como servico: suas responsabilidades relevantes serao revistas para o novo \`InstanceManager\`.

## Implementado neste checkpoint
- Projeto CMake C++17 com executaveis \`MistLand_LoginServer\` e \`MistLand_GatewayServer\`.
- Camada comum TCP compatível com Windows (Winsock2) e Linux.
- LoginServer escuta **127.0.0.1:42010**; GatewayServer verifica o LoginServer ao iniciar e escuta **127.0.0.1:42020**.
- Protocolo interno inicial, texto ASCII com uma linha de ate 256 bytes: \`REGISTER_GATEWAY\` / \`LOGIN_ACK\`, \`PING\` / \`PONG\`, \`WORLD_HELLO <id>\` / \`WORLD_ACK\`.
- Conexoes sao respondidas e fechadas. O handshake WORLD_HELLO **nao** cria sessao de mundo persistente.

## Compilar no Visual Studio
Abra a pasta do repositório no Visual Studio 2022 com suporte a CMake e C++. Selecione a configuracao x64 e compile os targets \`MistLand_LoginServer\` e \`MistLand_GatewayServer\`. Inicie o LoginServer antes do GatewayServer.

Alternativamente, com CMake configurado:
\`\`\`powershell
cmake -S . -B build -A x64
cmake --build build --config Debug
\`\`\`
Em geradores como Ninja, omita \`-A x64\` e use o ambiente x64 do compilador.

## Limites de seguranca e progresso
- **Somente comunicacao interna em loopback**: ainda nao ha porta publica, autenticacao de usuarios, persistencia, TLS/mTLS, tokens entre servicos, reconexao automatica, heartbeats ou registro persistente de instancias.
- O handshake local **nao equivale a autenticacao**. Nao exponha as portas na Internet.
- O protocolo original nao foi copiado: a analise identificou o acoplamento LoginServer ↔ Gateway ↔ GameWorld e as dependencias antigas de rede/RMI/DB; os modulos novos nao dependem dessas bibliotecas.
- O codigo foi preparado como base definitiva, mas a compilacao no Visual Studio e o funcionamento nesta maquina ainda precisam ser confirmados pelo usuario.

## Fontes originais (referencia, nao importadas)
- [MistLand_Server no Google Drive](https://drive.google.com/drive/folders/1ijPrDOJjCa81KInbKTTZGwIhN5o1Xkzo), especialmente \`src/loginserver\`, \`src/gateway\`, \`src/gameworld\`, \`src/servercommon\`, \`src/dataaccess\` e \`src/crossserver\`.
- Cliente original Unity/Lua: [MistLand_client](https://drive.google.com/drive/folders/1MNH3b4CupIHGVauCfI_1LAyOssnd3T6d).
- Sistema web e SQL: [MistLand_site](https://drive.google.com/drive/folders/1lNZt5LVW_LCDcNGboiV5j082x1jZ7Y1n).

## Metodo
Desenvolvimento direto na \`main\`, commits como checkpoints, sem branches ou sistemas de teste paralelos. O proprio projeto sera usado para validacao. Cada checkpoint declara exatamente o que esta funcional e o que ainda e planejado.
