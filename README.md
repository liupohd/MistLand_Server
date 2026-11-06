# MistLand Server — C04

Servidor modular C++17 para MistLand, inspirado na estrutura do jogo original, sem importar o protocolo legado.

## Servicos incluidos
- MistLand_LoginServer: rede interna em 127.0.0.1:42010.
- MistLand_GatewayServer: registra-se no LoginServer e escuta 127.0.0.1:42020.
- MistLand_InstanceManager: controla processos de mundos Unreal em 127.0.0.1:42030.
- MistLand_Launcher: inicia e supervisiona os servicos existentes na ordem correta; encerra o conjunto se um processo essencial falhar.

## Como compilar no Visual Studio 2022
Abra a pasta do repositorio como projeto CMake ou, no Developer Command Prompt x64:

    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Debug
    build\MistLand\Debug\MistLand_Launcher.exe

LoginServer e GatewayServer continuam disponiveis no mesmo diretorio. Agora o InstanceManager tambem e compilado, e o launcher verifica sua resposta PING/PONG antes de continuar.

## Instancias de mundos Unreal
O InstanceManager inicia automaticamente uma instancia chamada "world" na porta 7800 **somente se** encontrar um servidor Unreal dedicado empacotado. Ele procura primeiro a variavel de ambiente MISTLAND_UNREAL_SERVER_EXE (caminho absoluto) e, se nao definida, o arquivo MistLand_ClientServer.exe na mesma pasta dos demais executaveis.

Os comandos locais do gerenciador sao uma linha de texto ASCII terminada com LF:
- PING: PONG
- STATUS: INSTANCES N
- START nome: SPAWNED porta ou ERR_...
- WHERE nome: PORT porta ou ERR_NOT_FOUND
- STOP nome: STOPPED ou ERR_NOT_FOUND

Nomes permitem apenas letras, numeros, sublinhado ou hifen (1 a 32 caracteres). O limite inicial e 16 instancias, nas portas 7800 a 7815, por processo. START significa que o processo foi criado, **nao** que o mapa ja carregou. Ainda nao ha reserva de jogadores, identidade do mundo, heartbeats do gameplay, associacao por grupo, replicacao, persistencia ou transferencia de sessao. Nenhuma dessas funcionalidades sera considerada pronta antes da integracao real com a Unreal.

## Seguranca e operacao
- Todas as portas administrativas estao ligadas somente a 127.0.0.1. NAO exponha esse protocolo em rede publica.
- Sem autenticacao de servico e sem controle de permissao de operador. Restrinja a maquina a processos confiaveis ate isso estar pronto.
- Parada forcada dos mundos no Windows ainda e provisoria; nao execute mundos com dados persistentes sem implementar parada graciosa.
- Nao copie somente o .exe Unreal: use o pacote dedicado completo, com conteudo preparado (cook) e dependencias.
- O servidor dedicado Unreal pode exigir uma compilacao da Unreal Engine 5.8 a partir de codigo-fonte para build de servidor dedicado.
- A compilacao desta alteracao e o funcionamento com o executavel Unreal ainda precisam ser confirmados na maquina do desenvolvedor.

## Referencias originais
- [Servidor original (Drive)](https://drive.google.com/drive/folders/1ijPrDOJjCa81KInbKTTZGwIhN5o1Xkzo): loginserver, gateway, gameworld, dataaccess, crossserver e servercommon.
- [Cliente Unity/Lua](https://drive.google.com/drive/folders/1MNH3b4CupIHGVauCfI_1LAyOssnd3T6d).
- [Site e banco](https://drive.google.com/drive/folders/1lNZt5LVW_LCDcNGboiV5j082x1jZ7Y1n).

## Metodo
Somente main. Um checkpoint por etapa, sem branches, sistemas paralelos de teste ou projetos temporarios no repositorio.
