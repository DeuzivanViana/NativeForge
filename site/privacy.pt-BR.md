# Privacidade

O NativeForge não tem anúncios, estatísticas de uso, rastreadores nem contas. O autor não recebe nada sobre você ou os seus projetos, e não existe um servidor do NativeForge.

## O que fica no seu celular

Projetos, configurações, chaves de assinatura e relatórios de falha ficam no armazenamento privado do app, ou nas pastas que você escolhe para os projetos. As senhas de assinatura e os tokens do git que você manda salvar são criptografados com uma chave guardada pelo próprio aparelho. O backup do Android não copia os dados do app. Desinstalar o app apaga tudo o que está no armazenamento privado dele.

Um relatório de falha só sai do celular quando você mesmo o compartilha, com o app que escolher.

## Quando o app usa a internet

- Download de pacotes: quando você instala o compilador ou uma biblioteca, ou atualiza as listas de pacotes, o app se conecta aos servidores de pacotes do Termux (packages-cf.termux.dev e packages.termux.dev) e aos repositórios de pacotes que você adicionou nas configurações. Como qualquer servidor web, eles veem o seu endereço IP e quais arquivos são pedidos, e o app informa o próprio nome e versão.
- Git: clonar, buscar, puxar e enviar se conectam ao servidor do endereço que você informa, com o usuário e o token que você digita para ele.
- Acesso remoto: enquanto está ligado, o celular responde aos navegadores da sua rede local que você pareou com um código. Nada passa por outro servidor.
- Os seus programas: programas que você escreve ou executa, e comandos no terminal, podem usar a rede por conta própria.

Esses servidores têm as próprias políticas de privacidade.

## Permissões

- Arquivos: para abrir e criar projetos em pastas fora do app. O app só lê as pastas que você abre.
- Instalar pacotes: para instalar um app que você exportou, depois da sua confirmação.
- Notificações, serviço em primeiro plano e bateria: para manter compilações e o acesso remoto funcionando.
- Câmera, localização, Bluetooth, NFC e biometria: só para programas que você executa e que pedem isso, como alguns dos exemplos. O NativeForge em si não usa nada disso.

## Apps que você exporta

Os apps exportados pelo NativeForge não enviam nada ao NativeForge nem ao autor dele. O que eles fazem com os dados de quem os usa é responsabilidade de quem os publica, que precisa de uma política de privacidade própria quando a loja ou a lei exigir.

## Mudanças e contato

O histórico deste texto é público no repositório do código-fonte. Para perguntas, abra uma issue em https://github.com/DeuzivanViana/NativeForge/issues
