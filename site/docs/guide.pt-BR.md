# Como criar projetos para o NativeForge {#top}

O NativeForge é uma IDE para Android que compila C e C++ no próprio celular com o clang, roda o resultado no terminal ou em tela cheia e o exporta como APK, app bundle (AAB) ou página web. Este guia tem tudo o que uma pessoa ou uma IA precisa para escrever um projeto para ele. Ele descreve a versão em desenvolvimento, posterior à {{VERSION}}: se uma biblioteca ou um modelo citado aqui não existir no seu app, atualize o app.

## Resumo rápido {#quick-facts}

* Um projeto é uma pasta com um `nativeforge.json`, os fontes em `src/`, cabeçalhos opcionais em `include/` e arquivos opcionais em `assets/`.
* Linguagens: C (`c99` a `c23`) e C++ (`c++17` a `c++23`), compilados pelo clang para Android com a biblioteca C do próprio Android (Bionic) e a libc++.
* Não há Java, Kotlin, Gradle, `AndroidManifest.xml` nem Android SDK. Os recursos do Android que só existem em Java são funções C da biblioteca `android-bridge`.
* Um programa de console é um executável com `main()`. Um programa gráfico é uma biblioteca compartilhada carregada por uma activity pronta; com SDL, raylib, SFML, LVGL, Slint e Allegro você ainda escreve um `main()` normal.
* Bibliotecas são nomes de pacotes no `nativeforge.json`. As embutidas não precisam de internet e são ligadas sem nenhuma flag.
* Os programas rodam no Android 8 ou mais novo, no processador do celular que os compilou: em geral ARM de 64 bits (`arm64-v8a`), ou ARM de 32 bits (`armeabi-v7a`) com essa edição da IDE.

## Para assistentes de IA {#for-ai-assistants}

Para uma IA escrever um projeto, entregue a ela esta página, ou [o mesmo guia em um único arquivo de texto]({{MARKDOWN}}), junto com o que você quer. Uma IA que segue estas regras produz projetos que compilam de primeira:

1. Entregue todos os arquivos completos, com o caminho de cada um, começando pelo `nativeforge.json`. Não deixe `...` nem "o resto continua igual".
2. Escolha primeiro o runtime e depois os pacotes. Use as tabelas abaixo; não invente nomes de pacotes nem chaves do `nativeforge.json`.
3. Prefira `"buildSystem": "single"`. Ele compila tudo o que está em `src/`, então não há script de compilação para errar.
4. Use as versões exatas das bibliotecas da tabela abaixo. SDL3, SFML 3, Box2D 3 e EnTT 4 são diferentes do que a maioria dos tutoriais mostra.
5. Leia o tamanho da tela durante a execução e use escala. Projete para toque e trate o botão Voltar.
6. Leia arquivos como a seção [Arquivos, assets e dados salvos](#files) ensina. Esse é o motivo mais comum de um programa funcionar em um lugar e não no outro.
7. Não use X11, GLFW, GLUT, GTK, Qt, OpenGL de desktop (`GL/gl.h`), chamadas de `system()` a ferramentas de desktop nem caminhos absolutos de desktop.
8. Antes de responder, passe pela [lista de conferência](#checklist).

## Dos arquivos ao programa rodando {#from-files-to-a-running-program}

Há três maneiras de colocar um projeto no app:

* **New project**, na tela inicial, cria um a partir de um modelo. Depois troque ou acrescente arquivos no explorador.
* **Clone** baixa um repositório git por HTTPS. É o caminho mais fácil para um projeto escrito fora do app: envie para o GitHub, GitLab ou Codeberg e clone. Submódulos não são baixados.
* **Open folder** usa uma pasta do armazenamento do celular, como um `.zip` extraído. Precisa de acesso aos arquivos, que o app pede.

O compilador é baixado uma vez só (cerca de 170 MB) pela tela inicial. Depois, **Build and run** (F5 em um teclado) instala os pacotes que faltam, compila e inicia o programa. A primeira compilação de um projeto clonado ou aberto mostra o que será executado e pergunta se você confia nele.

Os erros aparecem no painel de saída, e a aba Problems leva até a linha. O que um programa gráfico escreve com `printf`, `std::cout`, `SDL_Log` ou `TraceLog`, e as falhas nativas, ficam em **Program log**, no menu.

## Estrutura do projeto {#project-layout}

```text
my_game/
├── nativeforge.json     configuração; necessária em um projeto escrito à mão
├── src/                 todo .c, .cpp, .cc, .cxx, .c++ e .s daqui é compilado, também em subpastas
│   ├── main.cpp         exatamente um main()
│   └── player.cpp
├── include/             cabeçalhos opcionais; está no caminho de inclusão, como src/
├── assets/              imagens, sons, fontes e dados opcionais; copiados para o app exportado
├── tests/               não é compilada pelo sistema embutido
├── .gitignore           deve conter build/
└── build/               escrita pela IDE; nunca entregue nem faça commit dela
```

Pastas chamadas `build`, `out`, `CMakeFiles` e `node_modules`, e as ocultas, são ignoradas na busca por fontes.

O nome do projeto tem letras sem acento, números, espaços, `.`, `_` e `-`, começa com letra ou número e tem no máximo 64 caracteres.

## nativeforge.json

Só `name` é obrigatório; o resto tem um valor padrão. Chaves desconhecidas são ignoradas, mas um valor errado (como `"runtime": "raylib"`) invalida o arquivo inteiro. Se o arquivo não existir quando uma pasta é aberta ou clonada, o NativeForge o deduz pelo script de compilação e pelas linhas de `#include`.

Um exemplo completo com as chaves mais usadas:

```json
{
    "name": "my_game",
    "language": "cpp",
    "standard": "c++20",
    "buildSystem": "single",
    "runtime": "sdl3",
    "packages": ["sdl3", "sdl3-image", "glm"],
    "export": {
        "appName": "My Game",
        "packageId": "com.example.mygame",
        "versionName": "1.0",
        "versionCode": 1,
        "orientation": "landscape",
        "permissions": ["android.permission.INTERNET"]
    }
}
```

| Chave | Valores | Padrão | Significado |
| --- | --- | --- | --- |
| `name` | texto | obrigatório | Nome do projeto. |
| `language` | `c`, `cpp` | `cpp` | Linguagem principal. Arquivos C e C++ podem ser misturados. |
| `standard` | `c99` `c11` `c17` `c23`, `c++17` `c++20` `c++23` | `c17` ou `c++20` | Padrão da linguagem principal. Arquivos da outra linguagem usam o padrão dela. |
| `buildSystem` | `single`, `cmake`, `make`, `ninja`, `meson` | `single` | Veja [Sistemas de compilação](#build). |
| `runtime` | `console`, `sdl3`, `sdl2`, `native_activity` | `console` | Veja [Runtimes](#runtimes). |
| `packages` | lista de nomes | `[]` | Bibliotecas, pelo [nome do pacote](#packages). As dependências vêm junto. |
| `sourceDir` | pasta | `src` | Onde o sistema embutido procura os fontes; `.` é a pasta do projeto. |
| `compilerFlags` | lista | `[]` | Flags extras, uma por item: `["-Wall", "-DDEBUG_DRAW=1"]`. |
| `linkerFlags` | lista | `[]` | Flags extras, por exemplo bibliotecas do Android: `["-landroid", "-llog"]`. |
| `precompiledHeader` | arquivo ou `null` | `null` | Cabeçalho com as inclusões grandes, compilado uma vez (`src/pch.h`). Só no sistema embutido. |
| `runArguments` | lista | `[]` | Argumentos para o `main()`. Programas com raylib e SFML não os recebem. |
| `buildJobs` | número ou `null` | `null` | Arquivos compilados ao mesmo tempo; `null` decide pelos núcleos e pela memória. |
| `compilerCache` | `true`, `false` | `true` | Usa o ccache quando está instalado. |
| `cmakeTarget` | alvo | `main` | Alvo do CMake a compilar; `""` compila todos. |
| `runTarget` | alvo | `""` | Alvo a executar, quando é outro (CMake, Meson). |
| `cmakeGenerator` | `ninja`, `makefiles` | `ninja` | Gerador do CMake. |
| `cmakeOptions` | objeto | `{}` | Opções `-D` do CMake: `{"BUILD_TESTS": "OFF"}`. |
| `cmakePreset`, `cmakeReleasePreset` | preset | `""` | Presets de configuração do `CMakePresets.json`; o segundo é para exportações. |
| `mesonOptions` | objeto | `{}` | Opções `-D` do `meson setup`. |
| `buildTarget` | alvo | `""` | Alvo do Make, Ninja ou Meson. |
| `buildArguments` | lista | `[]` | Argumentos extras para make, ninja ou `cmake --build`. |
| `artifactPath` | arquivo ou `null` | `null` | O programa que a compilação gera, quando não é achado sozinho (Make, Ninja). |
| `performanceOverlay` | `true`, `false` | `false` | Mostra FPS, CPU e memória sobre o programa na IDE. |
| `readOnly` | `true`, `false` | `false` | A IDE não altera os fontes. |
| `tabWidth` | 1 a 16 ou `null` | `null` | Espaços por nível de indentação; `null` segue as configurações. |
| `appearance` | `{"icon": "gamepad", "color": "blue"}` | `auto` | Ícone e cor na lista de projetos. |
| `widget` | `{"image": "widget-icon.png"}` | nenhuma | Imagem do widget da tela inicial. |
| `export` | objeto | feito a partir de `name` | Veja abaixo. |

Se `export` estiver presente, `appName` e `packageId` são obrigatórios nele:

| Chave em `export` | Valores | Padrão | Significado |
| --- | --- | --- | --- |
| `appName` | texto | obrigatório | Nome embaixo do ícone. |
| `packageId` | `com.example.game` | obrigatório | Identificador único; mantenha o mesmo nas atualizações. |
| `versionName`, `versionCode` | texto, número | `1.0`, `1` | Aumente `versionCode` a cada atualização. |
| `orientation` | `unspecified`, `portrait`, `landscape`, `sensor_portrait`, `sensor_landscape`, `full_sensor` | `unspecified` | Também vale ao rodar pela IDE. |
| `immersive` | `true`, `false` | `true` | Esconde as barras do sistema. Também vale na IDE. |
| `keepScreenOn` | `true`, `false` | `false` | Mantém a tela ligada. Também vale na IDE. |
| `iconPath` | imagem ou `null` | `null` | Ícone do app, relativo ao projeto. |
| `iconFill` | `true`, `false` | `true` | Preenche o formato do ícone, ou cabe dentro dele. |
| `bundleAssets` | `true`, `false` | `true` | Copia `assets/` para o app. |
| `releaseBuild` | `true`, `false` | `true` | Otimizado (`-O2`) em vez de debug. |
| `format` | `apk`, `aab` | `apk` | App bundle para o Google Play. |
| `permissions` | lista | `[]` | Nomes completos do Android; veja [Permissões](#permissions). |
| `targetSdk` | 28 a 36 | 36 | Versão do Android cujas regras o app segue. |
| `signingKeyId`, `abis` | | | Controladas pela IDE; não as escreva. |

## Runtimes

O runtime decide como o programa é iniciado. Ele precisa combinar com a biblioteca gráfica:

| `runtime` | Use para | Ponto de entrada |
| --- | --- | --- |
| `console` | programas de terminal, ncurses | `main()` em um executável |
| `sdl3` | SDL3 (também com Dear ImGui, OpenGL ES ou Vulkan) e Slint | `main()` com `#include <SDL3/SDL_main.h>` nesse arquivo |
| `sdl2` | SDL2, LVGL e Allegro 5 | `int main(int argc, char *argv[])` depois de `#include <SDL.h>` (Allegro: `<allegro5/allegro.h>`) |
| `native_activity` | raylib, SFML, ou OpenGL ES e Vulkan puros com `native-app-glue` | `main()` com raylib e SFML; `android_main(struct android_app *)` com `native-app-glue` (`extern "C"` em C++) |

Um programa gráfico não tem terminal: use o Program log em vez de `std::cin`. Quando `main()` retorna, o programa fecha. Cada execução começa em um processo novo, e uma falha não derruba a IDE.

## Bibliotecas (pacotes) {#packages}

Coloque em `packages` o nome da primeira coluna. As inclusões abaixo funcionam como estão, sem flags `-I`, `-L` ou `-l`.

{{PACKAGES}}

Vale saber:

* **SDL2 e SDL3 não podem ser misturadas** no mesmo programa. Os complementos acompanham: `sdl3-image` com `sdl3`, `sdl2-image` com `sdl2`.
* **Dear ImGui** precisa também da biblioteca do backend: `["sdl3", "imgui", "opengles"]`, com `imgui_impl_sdl3.h` e `imgui_impl_opengl3.h`, e `"#version 300 es"`.
* **SFML 3** precisa de C++17: `sf::Event` é lido com `getIf`, posições são `sf::Vector2f`, e `sf::Font` e `sf::Texture` são passados aos construtores.
* **Box2D 3** é uma API em C com ids (`b2CreateWorld`), não as classes da 2.4.
* **EnTT 4** precisa de C++20.
* **Lua** em C++ é `#include <lua.hpp>`.
* **Bibliotecas de um cabeçalho só** precisam da implementação em exatamente um `.cpp` ou `.c`: `#define RAYGUI_IMPLEMENTATION`, `#define STB_IMAGE_IMPLEMENTATION`, `#define MINIAUDIO_IMPLEMENTATION`.
* **OpenGL** é OpenGL ES: `#include <GLES3/gl3.h>` com `opengles`, shaders com `#version 300 es` e `precision mediump float;`. A raylib usa OpenGL ES 2, então os shaders dela são `#version 100`.
* **Slint** compila cada arquivo `.slint` de `src/`: `app.slint` gera `#include "app.h"`. Chame antes `slint_nativeforge::init()`, de `<slint_nativeforge.h>`.
* **LVGL** abre a tela com `lv_nativeforge_init(LV_NATIVEFORGE_SCALE_PIXELS)` e roda com `lv_nativeforge_run()`, de `lv_nativeforge.h`.

### NDK do Android {#the-android-ndk}

As bibliotecas C do NDK também estão disponíveis, com uma flag em `linkerFlags`: `-landroid` (sensores, assets), `-llog`, `-lcamera2ndk`, `-lmediandk`, `-lOpenSLES`. O código é compilado para o nível de API 24. Uma função de um nível mais novo precisa ser buscada com `dlsym()`.

### Pacotes do Termux {#termux-packages}

Qualquer pacote do repositório do [Termux](https://packages.termux.dev) também pode ser listado. Ele é baixado e precisa da flag em `linkerFlags`, como `"-lcurl"` para `libcurl`. Use esses pacotes só em programas que rodam dentro da IDE: eles não são copiados para os apps exportados.

### Outras bibliotecas {#other-libraries}

Copie o código-fonte da biblioteca para o projeto, por exemplo em `src/third_party/nome/`, se for C ou C++ puro e a licença permitir. Remova os testes e exemplos dela, porque todo fonte em `src/` é compilado.

## Arquivos, assets e dados salvos {#files}

Na IDE, o programa começa na pasta do projeto; depois de exportado, na pasta privada do app, para onde `assets/` foi copiada. Por isso `assets/level1.txt` está certo nos dois lugares, para funções que seguem a pasta atual. Nem todas seguem:

| Você usa | Para um arquivo em `assets/` |
| --- | --- |
| `fopen`, `std::ifstream`, `std::filesystem`, stb, Lua, Allegro | `"assets/x"` funciona |
| raylib (`LoadTexture`, `LoadSound`, `LoadModel`...) | `"assets/x"` funciona |
| SDL3 e SDL2 (`IMG_Load`, `TTF_OpenFont`, `SDL_LoadFile`...) | **Use o caminho completo.** Um relativo falha ao rodar pela IDE. Veja `assetPath` no [exemplo de SDL3](#example-sdl3) |
| SFML (`loadFromFile`, `openFromFile`) | **Leia o arquivo você mesmo** e use `loadFromMemory` ou `openFromMemory`. Veja o [exemplo de SFML](#example-sfml) |

Os nomes de arquivos diferenciam maiúsculas de minúsculas. Trate `assets/` como somente leitura: uma atualização do app a substitui.

**Dados salvos e configurações.** Use uma pasta privada:

* raylib: `SaveFileText("my-game-save.txt", ...)` e `LoadFileText` com o mesmo nome simples.
* SDL: uma pasta sua dentro de `SDL_GetPrefPath()`; veja `savePath` no exemplo de SDL3.
* Console: um nome relativo simples, como `save.txt`.

Programas que rodam pela IDE dividem a pasta privada da IDE, então dê aos arquivos um nome próprio.

**Fontes.** `/system/fonts/Roboto-Regular.ttf` existe em praticamente todo celular. Coloque uma fonte em `assets/` quando a aparência importar, e confira a licença dela.

**Documents, Download e outras pastas compartilhadas** usam caminhos como `/storage/emulated/0/Download/x.txt` e precisam de permissão. Para o usuário escolher ou salvar um arquivo, `nf_file_pick` e `nf_file_save`, da `android-bridge`, não precisam de nenhuma.

## Sistemas de compilação {#build}

**`single` (embutido)** compila todos os fontes de `src/` e liga os pacotes. Não precisa de script. Compilações de debug usam `-O0 -g`; exportações usam `-O2`.

**`cmake`** roda o seu `CMakeLists.txt` com o Ninja. O alvo indicado em `cmakeTarget` precisa ser um executável em `console` e uma biblioteca `SHARED` nos outros runtimes. O NativeForge define estas variáveis:

| Variável | Conteúdo |
| --- | --- |
| `NATIVEFORGE` | `ON` dentro do NativeForge |
| `NATIVEFORGE_RUNTIME` | `CONSOLE`, `SDL3`, `SDL2` ou `NATIVE_ACTIVITY` |
| `NATIVEFORGE_LIBRARIES` | as bibliotecas dos pacotes, para `target_link_libraries()` |
| `NATIVEFORGE_INCLUDE_DIRS` | as pastas de cabeçalhos dos pacotes |

O compilador, as flags e os pacotes já valem para todos os alvos, e `find_package()` também acha os pacotes que trazem arquivos do CMake. Não defina toolchain file, compilador nem arquitetura. Veja o [exemplo de CMake](#example-cmake). **Run tests**, no menu, roda o CTest.

**`make`** roda o `Makefile` com `CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS` e `LDLIBS` definidos para o Android e os pacotes. Use essas variáveis e acrescente com `+=`. Aponte `artifactPath` para o programa gerado.

**`meson`** roda o `meson.build`, e **`ninja`** roda um `build.ninja` seu. O Meson baixa o Python na primeira vez.

Em qualquer um, o código pode testar `#ifdef NATIVEFORGE`, e `NATIVEFORGE_RUNTIME_CONSOLE`, `NATIVEFORGE_RUNTIME_SDL3`, `NATIVEFORGE_RUNTIME_SDL2` ou `NATIVEFORGE_RUNTIME_NATIVE_ACTIVITY`. `__ANDROID__` também está definido.

## Tela, toque e ciclo de vida no celular {#phone-screens-touch-and-life-cycle}

* **Tamanho.** Pergunte à biblioteca o tamanho em pixels a cada quadro: o celular pode ser girado, e a tela dividida muda o tamanho. Trabalhe em uma unidade como `min(width, height) / 360`, não em pixels fixos.
* **Bordas.** Câmeras e cantos arredondados cobrem as bordas. Mantenha botões e textos a umas 24 a 40 unidades delas. A SDL3 informa a área exata com `SDL_GetWindowSafeArea()`.
* **Toque.** Um dedo também funciona como mouse na raylib e na SDL. Para vários dedos, use `GetTouchPointCount()` na raylib, `SDL_EVENT_FINGER_*` na SDL3 e `sf::Event::Touch*` na SFML. Não existe passar o mouse por cima nem botão direito. Faça áreas de toque com pelo menos 48 unidades.
* **Teclado.** Mostre o teclado do celular com `SDL_StartTextInput(window)`. Na raylib, peça o texto com `nf_dialog_input`, da `android-bridge`.
* **Voltar.** A raylib o entrega como `KEY_BACK` e não faz nada sozinha. A SDL o entrega como `SDLK_AC_BACK` depois de `SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1")`.
* **Ir para segundo plano.** O Android pode encerrar sem aviso um app que não está na tela. Salve quando algo mudar, ou em `SDL_EVENT_WILL_ENTER_BACKGROUND` (receba com `SDL_AddEventWatch`), e não só no fim do `main()`.
* **Tempo.** Mova as coisas pelo tempo do quadro (`GetFrameTime()`, `SDL_GetTicks()`): as telas rodam a 60, 90 ou 120 Hz.
* **Bateria e calor.** Use sincronização vertical ou um limite de quadros. Carregue arquivos e faça trabalhos longos em uma `std::thread`, mas chame a biblioteca gráfica só pela thread principal.

## Recursos do Android em C e C++ {#android}

O pacote `android-bridge` dá aos programas gráficos diálogos, seletor de arquivos, fala e ditado, notificações, localização, impressão digital, vibração, área de transferência, bateria, lanterna, compartilhamento, permissões, armazenamento compartilhado, apps instalados e segredos criptografados. Inclua `<nf/android.h>` em C ou `<nf/android.hpp>` em C++17.

O que demora nunca bloqueia: você dá um número ao pedido, e a resposta é um evento com o mesmo número, lido com `nf_poll_event` (`nf::poll`) uma vez por quadro. Em um programa de console, toda função responde `NF_UNAVAILABLE`. Todas as funções estão na [referência](#bridge); há um programa completo no [exemplo de Android](#example-android).

NFC e Bluetooth têm auxiliares mais antigos no hospedeiro do programa, chamados por JNI: veja os modelos `sdl3-nfc` e `raylib-bluetooth`. Para qualquer outra API do Java, `<nf/jni.h>` dá o `JNIEnv` e a activity.

## Permissões {#permissions}

São dois passos: declarar em `export.permissions` e perguntar ao usuário enquanto o programa roda, com `nf_permission_request` (ou `SDL_RequestAndroidPermission`). Os apps exportados também pedem as declaradas ao abrir. Ao rodar pela IDE, valem as declarações da própria IDE, mas a pergunta continua necessária. Uma permissão negada não pode encerrar o programa.

| Recurso | Nomes para `permissions` |
| --- | --- |
| Internet, sockets | `android.permission.INTERNET`, `android.permission.ACCESS_NETWORK_STATE` |
| Câmera | `android.permission.CAMERA` |
| Microfone | `android.permission.RECORD_AUDIO` |
| Localização | `android.permission.ACCESS_FINE_LOCATION`, `android.permission.ACCESS_COARSE_LOCATION` |
| Vibração | `android.permission.VIBRATE` |
| Sensores de movimento acima de 200 Hz | `android.permission.HIGH_SAMPLING_RATE_SENSORS` |
| Rodar com a tela desligada | `android.permission.WAKE_LOCK` |
| NFC | `android.permission.NFC` |
| Notificações | `android.permission.POST_NOTIFICATIONS` |
| Impressão digital e rosto | `android.permission.USE_BIOMETRIC` |
| Bluetooth (a busca também precisa de Localização) | `android.permission.BLUETOOTH`, `android.permission.BLUETOOTH_ADMIN`, `android.permission.BLUETOOTH_SCAN`, `android.permission.BLUETOOTH_CONNECT` |
| Armazenamento compartilhado até o Android 10 | `android.permission.READ_EXTERNAL_STORAGE`, `android.permission.WRITE_EXTERNAL_STORAGE` |
| Todos os arquivos, Android 11 ou mais novo | `android.permission.MANAGE_EXTERNAL_STORAGE` |
| Instalar APKs | `android.permission.REQUEST_INSTALL_PACKAGES` |
| Listar e desinstalar apps | `android.permission.QUERY_ALL_PACKAGES`, `android.permission.REQUEST_DELETE_PACKAGES` |

## Exportação {#exporting}

**Export**, no menu, faz o app final:

* **APK** instala direto. **AAB** é o que o Google Play pede. Os dois contêm o programa só para o processador deste celular. Guarde a chave de assinatura: as atualizações precisam da mesma.
* **Android Studio project** é um zip com um projeto Gradle que gera o mesmo app no computador, para arm64, ARM de 32 bits e x86_64: abra no Android Studio ou rode `./gradlew assembleRelease bundleRelease`. Ele baixa as bibliotecas sozinho. A chave de assinatura não vai junto (faça o backup dela em Export e preencha `keystore.properties`). Pacotes do Termux e Cython não vão, e projetos `make` e `ninja` precisam de Linux, macOS ou WSL.
* **Web page** transforma um programa de console em um arquivo HTML com WebAssembly. Ele pode usar as bibliotecas padrão de C e C++, pacotes só de cabeçalhos (`glm`, `nlohmann-json`, `stb`, `entt`) e ncurses. Não pode usar runtimes gráficos, pacotes compilados, threads nem sockets.

Os avisos de licença das bibliotecas vão para o app exportado. O projeto em si pode ter qualquer licença, desde que respeite as das bibliotecas: a Slint, por exemplo, é GPLv3 ou a licença gratuita própria dela.

## Exemplos completos {#complete-examples}

Cada um é um projeto inteiro: crie os arquivos com estes caminhos e compile. Os comentários no código estão em inglês.

### Programa de console com dois arquivos {#example-console}

{{PROJECT console}}

### raylib: um jogo pequeno {#example-raylib}

{{PROJECT raylib}}

### SDL3: dedos, imagem e texto {#example-sdl3}

{{PROJECT sdl3}}

### SFML 3: fonte e imagem {#example-sfml}

{{PROJECT sfml}}

### Android: diálogo, notificação e vibração {#example-android}

{{PROJECT android}}

### Projeto com CMake {#example-cmake}

Ele também compila em um computador que tenha a raylib instalada.

{{PROJECT cmake}}

## Modelos e exemplos maiores {#templates}

Todos estes estão em **New project**, e o código deles pode ser lido no repositório. São a melhor referência para cada biblioteca. As descrições estão em inglês.

{{TEMPLATES}}

## Erros comuns {#errors}

| Mensagem ou sintoma | Causa e solução |
| --- | --- |
| `No C/C++ source files found` | Os fontes não estão em `src/`. Mova-os ou ajuste `sourceDir`. |
| `Invalid nativeforge.json` | JSON quebrado (comentários e vírgulas finais não são aceitos), um valor errado, ou `export` sem `appName` e `packageId`. |
| `fatal error: 'x.h' file not found` | Falta o pacote em `packages`, ou a inclusão não é a da tabela. |
| `undefined symbol: SDL_main` ou a janela fecha na hora | Falta `#include <SDL3/SDL_main.h>` no arquivo com `main()`, ou `main` não recebe `(int, char *[])`. |
| `undefined symbol: main` ou `android_main` | O runtime não combina com a biblioteca, ou nenhum arquivo tem `main()`. |
| `duplicate symbol: main` | Dois arquivos em `src/` têm `main()`, muitas vezes um teste ou exemplo de uma biblioteca. |
| `duplicate symbol` de uma biblioteca de um cabeçalho só | O `..._IMPLEMENTATION` dela está definido em mais de um arquivo. |
| `undefined symbol: ASensor...` ou `__android_log_print` | Acrescente `-landroid` ou `-llog` a `linkerFlags`. |
| O CMake diz que o alvo é um executável, mas o runtime precisa de uma biblioteca compartilhada | Use `add_library(main SHARED ...)` quando `NATIVEFORGE` estiver definido. |
| Tela preta, ou uma imagem não carrega só na IDE | Caminho relativo com SDL ou SFML. Veja [Arquivos, assets e dados salvos](#files). |
| Funciona na IDE, mas o app exportado fecha | Um pacote do Termux, uma permissão não declarada, ou um arquivo fora de `assets/`. |
| Nada é impresso | Programas gráficos escrevem no **Program log**. No terminal, descarregue uma linha sem `\n`: `std::flush`. |

## Lista de conferência {#checklist}

* O `nativeforge.json` é um JSON válido só com as chaves acima, e `runtime` combina com a biblioteca.
* Toda biblioteca usada está em `packages`, com o nome exato, e a API usada é a da versão na tabela.
* Há exatamente um `main()`, em `src/`, na forma que o runtime pede.
* Todo arquivo incluído existe no projeto ou pertence a um pacote listado.
* Os assets são lidos como [Arquivos, assets e dados salvos](#files) ensina, e a falta de um não derruba o programa.
* Os tamanhos seguem a tela, o toque funciona sem teclado, e Voltar faz algo sensato.
* Os dados salvos usam uma pasta privada. As permissões são declaradas, pedidas e podem ser negadas.
* Não sobrou biblioteca, cabeçalho nem caminho que só exista no desktop.

## Referência da android-bridge {#bridge}

Estes são os cabeçalhos da própria biblioteca, sem alterações e com os comentários em inglês. `<nf/android.h>` inclui todos, menos `nf/jni.h`, e `<nf/android.hpp>` os embrulha em C++.

{{BRIDGE}}
