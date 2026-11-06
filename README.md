# MistLand Server — C03 (Launcher)

Checkpoint C03, 2026-11-06. Projeto C++17, compilado via CMake no Visual Studio 2022 x64.

## Executaveis
- MistLand_Launcher: inicia e supervisiona os outros executaveis.
- MistLand_LoginServer: escuta somente 127.0.0.1:42010 e responde PING.
- MistLand_GatewayServer: valida LoginServer ao iniciar; escuta somente 127.0.0.1:42020 e responde PING.

Os tres executaveis sao produzidos na mesma pasta de build.

## Compilacao (Developer Command Prompt do VS 2022, x64)
    cmake -S . -B build -A x64
    cmake --build build --config Debug
    build\MistLand\Debug\MistLand_Launcher.exe

Com gerador Ninja, nao use "-A x64" e procure o launcher em build/MistLand.

## Servicos reconhecidos, na ordem
1. MistLand_DataAccess — opcional, ainda nao implementado
2. MistLand_LoginServer — obrigatorio, implementado em C02
3. MistLand_GatewayServer — obrigatorio, implementado em C02
4. MistLand_InstanceManager — opcional, previsto para substituir CrossServer
5. MistLand_AutoServer — opcional, a analisar no original
6. MistLand_ClientServer — opcional, futuro servidor dedicado Unreal 5.8

Os binarios opcionais so sao iniciados se estiverem na mesma pasta do launcher. Quando houver InstanceManager, ele sera responsavel por iniciar os mundos Unreal, portanto o launcher nao iniciara o WorldServer automaticamente. O empacotamento de Unreal precisa incluir seus recursos e dependencias; um arquivo .exe isolado pode nao bastar.

## Comportamento e limites
- O launcher checa portas em uso e aguarda PING/PONG de LoginServer e GatewayServer antes de seguir.
- Se algum processo terminar, o launcher encerra o conjunto. Nao ha reinicio automatico.
- Ctrl+C interrompe os filhos; no Windows, o Job Object provoca encerramento forcado, portanto ainda NAO ha parada graciosa adequada para processos com gravacao em banco.
- Os servicos atuais sao locais e basicos; nao implementar autenticacao ou portas publicas antes de adicionar seguranca e contratos.
- A compilacao e o funcionamento no Visual Studio Windows ainda precisam ser confirmados nesta maquina.

## Projeto original como referencia
- [Servidor antigo: LoginServer, Gateway, GameWorld, DataAccess e CrossServer](https://drive.google.com/drive/folders/1ijPrDOJjCa81KInbKTTZGwIhN5o1Xkzo)
- [Cliente Unity e Lua](https://drive.google.com/drive/folders/1MNH3b4CupIHGVauCfI_1LAyOssnd3T6d)
- [Site/API/SQL](https://drive.google.com/drive/folders/1lNZt5LVW_LCDcNGboiV5j082x1jZ7Y1n)

## Metodo
Trabalhar na main, com commits como checkpoints. Sem branches extras nem suites ou projetos paralelos de teste. Os executaveis de mundo e instancias ainda serao integrados a partir da Unreal Engine 5.8.
