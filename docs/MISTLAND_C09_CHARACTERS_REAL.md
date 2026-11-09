# MistLand Server — C09: personagens persistentes para voltar ao gameplay

O projeto MetaHuman está **congelado no C43/C44 do cliente**; não remover assets, arquivos nem contratos de aparência. O personagem jogável continua sendo o `AMistLandExplorerCharacter` com o Manny provisório e seus controles/animações já existentes.

## Banco

A migração `sql/migrations/002_characters.sql` cria `mistland.mistland_character_slots` e `mistland.mistland_character`. O banco `mistland_auth` continua exclusivo da identidade/login. O `account_id` corresponde ao ID persistente do registro em `mistland_auth.mistland_account`, mas **não há FK cross-database**. A API do site primeiro verifica uma sessão existente antes de manipular os personagens.

- 4 slots grátis: índices 0–3
- 3 slots VIP: índices 4–6, desbloqueados individualmente por `vip_slots_unlocked` (default 0)
- A unicidade de (account_id, slot_index) e name global é garantida pelo banco.
- `role_id` BIGINT será o identificador autoritativo usado pelas tabelas do inventário (mesmo banco).
- `appearance_json` reservado para MetaHuman. Não gerar dados falsos: inicialmente NULL e o cliente usa o Manny.
- `level` começa em 1; a progressão/inventário será ligada nos blocos posteriores.

## Operação local

1. Pull de `MistLand_Server` e do `htdocs` correspondente; phpMyAdmin do MySQL/MariaDB no XAMPP.
2. Importar uma vez `sql/migrations/002_characters.sql` (cria as tabelas sem apagar nenhuma).
3. Configurar a segunda conexão do PHP em `htdocs/api/mistland/characters.local.php`, apontando para **`mistland`**, não para `mistland_auth`.
4. Abrir o cliente Unreal, concluir updates e fazer login. A API de personagem usa o token web de sessão para autorizar criação e listagem.
5. A seleção permitirá entrar com o Manny em modo de desenvolvimento; ainda **não** será admissão de jogador pela autoridade nativa do LoginServer. Não habilitar isso em Shipping.

Nenhum serviço C++ recebeu autorização fake. A integração do `LoginServer` com sessões, WorldServer, inventário e equipamentos é a próxima etapa. A compilação e o SQL da máquina local dependem do desenvolvedor.
