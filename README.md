# CubeGL-ICG — Engine Voxel 3D em C++ e OpenGL 3.3

## 1. O que o código faz

O **CubeGL-ICG** é uma engine interativa de mundo voxel tridimensional desenvolvida em **C++17**, **OpenGL 3.3 Core** e **GLSL 330 core**, como projeto final da disciplina de Introdução à Computação Gráfica (ICG).

O usuário explora um mundo procedural composto por blocos de `1×1×1` unidade organizados em *chunks* de `32×32×32` voxels (altura total de `0` a `383`, ou `12` chunks na vertical), com navegação livre em primeira pessoa (*noclip*), ciclo de dia e noite, iluminação dinâmica, sombras alinhadas aos texels, reflexão especular e Fresnel na água, partículas de quebra de blocos, múltiplos biomas configuráveis por JSON e persistência em disco por arquivos de região.

### Arquitetura multithread desacoplada

Para evitar travamentos na taxa de quadros durante a geração procedural de terreno e construção de malhas, o processo é dividido em três camadas e duas *threads* independentes:

| Camada | Diretório | Thread | Responsabilidades |
|---|---|---|---|
| **Common** | `src/common/` | Compartilhada | Registro somente-leitura de blocos (`BlockFactory` em `blocks.h`/`.cpp`), leitor tolerante de configuração (`config.h`/`.cpp`), formato compacto de vértice (`5` bytes em `messages.h`), tipos e coordenadas (`types.h`, `chunk.h`) e fila thread-safe (`queue.h`). |
| **Backend** | `src/backend/` | Secundária (~60 ticks/s) | Gerencia o `World`, movimentação do `Player`, relógio do dia, geração procedural (`Generator`, `NoiseField`, `BiomeLoader`, `Caves`, `FeaturePlacement`, `BiomeFeatures`), cálculo de malhas (`Mesher`), `raycast_dda()` e persistência em regiões (`SaveSystem`). |
| **Client** | `src/client/` | Principal (Contexto OpenGL) | Gerencia janela e entrada via GLFW (`window.cpp`, `app.cpp`), `Camera`, `ChunkRenderer`, `ShadowMap`, `Heightmap`, `Skybox`, `ParticleSystem`, `BlockOutline`, `Hud` e carregamento do `GL_TEXTURE_2D_ARRAY` (`textures.cpp`). |

A comunicação entre `Backend` e `Client` ocorre exclusivamente por filas *thread-safe* (`InputState`, `ChunkMeshUpdate`, `ChunkUnload`, `HeightmapUpdate`, `BlockBrokenEvent`) e por *snapshot* protegido por `std::mutex` (`PlayerSnapshot`), com orçamento de geração (`GEN_BUDGET_PER_TICK = 2`), *meshing* (`MESH_BUDGET_PER_TICK = 4`), gravação (`SAVE_BUDGET_PER_TICK = 4`) e *upload* para GPU (`UPLOAD_BUDGET_PER_FRAME = 4`).

### Principais funcionalidades

- **Geração procedural de mundo e biomas (JSON):** utiliza quatro mapas de ruído 2D (`FastNoiseLite` com Perlin + FBM) — continentalidade, erosão, temperatura e relevo — combinados a curvas lineares por partes definidas em `config.json` para formar oceanos, planícies, florestas, desertos e regiões nevadas (com congelamento da água superficial em gelo nos biomas configurados com `"congela_agua": true`). Os biomas (`biomas/*.json`) são selecionados por faixas climáticas e prioridade.
- **Cavernas 3D e estruturas de bioma:** escavação subterrânea (`caves.cpp`) em grade 3D interpolada trilinearmente (`CHUNK_SIZE / 4`), combinando cavernas amplas (limiar de campo 3D) e túneis formados pela interseção de dois campos de ruído 3D independentes, respeitando margem de superfície e oceanos. Estruturas de superfície e subaquáticas (`biome_features.cpp`, `feature_placement.cpp`, `features/**/*.json`) geram carvalhos, pinheiros, cactos, arbustos secos, grama alta e grama marinha com avaliação entre bordas de chunks.
- **Sistema *Block Factory* e atlas dinâmico em `GL_TEXTURE_2D_ARRAY`:** os 23 tipos de blocos (`blocos/*.json`) definem modelo (`cubo`, `cruz` ou `nenhum`), transparência (`opaco`, `recortada` ou `translucida`), emissão de luz, cor de luz pontual, bloqueio ao quebrar, substituibilidade e mapeamento de tecla. Na inicialização, `textures.cpp` carrega os tiles `16×16` de `assets/textures/blocks/*.png` diretamente para um `GL_TEXTURE_2D_ARRAY` com `GL_NEAREST_MIPMAP_NEAREST`, evitando *texture bleeding* entre tiles.
- **Construção de malhas (*Mesher*) com culling entre chunks:** separa a geometria de cada chunk em três malhas — **opaca**, **recortada** (*alpha test* para vegetação e folhas) e **translúcida** (água, vidro e gelo) — consultando os 6 chunks vizinhos nas bordas, realizando *face culling* interno e emitindo os dois enrolamentos para modelos em cruz dupla-face mantendo o *backface culling* ativo. Cada vértice ocupa apenas `5` bytes (`pos_x`, `pos_y`, `pos_z`, `face_uv` empacotado com bit de `semSombra` e `layer`), lidos com `glVertexAttribIPointer`.
- **Raycast DDA e interação com blocos:** algoritmo DDA 3D de Amanatides & Woo (`raycast.cpp`) executado no backend a cada tick, ignorando Ar e blocos substituíveis sem colisão sólida (como Água), retornando a posição e a face atingida para quebrar ou colocar blocos (teclas `1`–`9`), com remesh prioritário na fila (`push_front`) e destaque do alvo por um cubo *wireframe* (`outline.cpp`).
- **Iluminação local por fragmento e *Pixel-Lock*:** implementada em `assets/shaders/chunk.frag`, combina luz ambiente ponderada por direção da face (modulada pelo `Heightmap` toroidal em `GL_R16UI` para escurecer cavernas e áreas cobertas), luz difusa direcional de Lambert para o Sol (órbita quantizada e inclinada em `25°`), saída antecipada (*early exit*) mantendo blocos emissivos/lanternas totalmente claros, e soma de até `8` luzes pontuais por chunk coletadas dos `27` chunks vizinhos com atenuação quadrática de janela finita `(1 - (d/r)²)²`. O modo **Pixel-Lock** (`F6`) alinha a posição 3D de amostragem da iluminação ao centro do texel `1/16` no espaço local do chunk.
- **Reflexão especular de Blinn-Phong e Fresnel:** água, vidro e gelo recebem brilho especular de Blinn-Phong tanto do Sol quanto das lanternas coloridas, enquanto a água aplica aproximação de Schlick para o efeito Fresnel (`F0 = 0.04`), aumentando a opacidade e o reflexo da cor do horizonte em ângulos rasantes.
- **Sombras dinâmicas (*Shadow Mapping* *pixel-locked*):** `ShadowMap` (`shadow.cpp`) renderiza malhas opacas e recortadas em um FBO de profundidade `2048×2048` (`GL_DEPTH_COMPONENT24`, `GL_NEAREST`, `sampler2DShadow`, sem PCF) com projeção ortográfica estabilizada em múltiplos de `1/16` de bloco no espaço da luz. O redesenho é orientado a eventos (mudança do passo solar, deslocamento acima da histerese de `8` blocos ou alteração de chunk dentro do volume da luz), com transição suave nos últimos `8` blocos da borda para o *fallback* do heightmap.
- **Partículas instanciadas em *billboard*:** ao quebrar blocos, `ParticleSystem` (`particles.cpp`) gera `24` partículas com recortes aleatórios `4×4` da textura do bloco quebrado, simulando gravidade, arrasto do ar e encolhimento no fim da vida, renderizadas em um único `glDrawArraysInstanced`.
- **Skybox procedural, neblina cilíndrica, *Frustum Culling* e HUD:** `Skybox` (`skybox.cpp`) desenha um gradiente vertical entre horizonte e zênite variando com a elevação solar; `chunk.frag` aplica neblina atmosférica cilíndrica (`length(v_world_rel.xz)`); `frustum.h` realiza o teste Gribb-Hartmann de AABB tanto para a câmera quanto para o volume da luz; e `Hud` (`hud.cpp`) exibe a mira central com *blending* de inversão de cor e os dados de depuração via `stb_easy_font` (`F3`).
- **Persistência em arquivos de região:** `SaveSystem` (`save.cpp`) salva chunks gerados em arquivos binários de região (`mundos/<nome>/regioes/r_<rx>_<rz>.bin`) comprimidos com RLE e mantém metadados do mundo (`mundo.json`), incluindo tabela de remapeamento de IDs de blocos por nome interno.

---

## 2. Imagens do programa

> As capturas de tela e gravações demonstrativas devem ser armazenadas no diretório `examples/`.

### Vista geral do mundo procedural e biomas

![Vista geral do mundo voxel](examples/vista-geral.png)

### Sombras do Sol alinhadas aos texels (*Shadow Mapping* *pixel-locked*)

![Sombras pixel-locked no terreno](examples/sombras-terreno.png)

### Água transparente com Fresnel e reflexão especular de Blinn-Phong

![Reflexão especular e Fresnel na água, vidro e gelo](examples/reflexao-especular.png)
![Demonstração em Video na água e gelo no ciclo dia-noite](examples/reflexao-especular.gif)

### Lanternas coloridas, emissão e luzes pontuais por chunk

![Lanternas emissivas e luzes pontuais RGB](examples/lanternas-iluminacao.png)

### Interação com blocos, partículas instanciadas e HUD de debug

![Raycast DDA, contorno do bloco, partículas e HUD](examples/interacao-hud.gif)

### Skybox procedural, neblina cilíndrica e cavernas

![Skybox, fog atmosférico e cavernas](examples/biomas-skybox.png)

### Demonstração em movimento

![Navegação e ciclo solar em movimento](examples/demo-movimento.gif)

---

## 3. Instruções de compilação e execução

O projeto utiliza **CMake (≥ 3.20)** e **C++17**, sendo compatível com **Linux** e **Windows**.

### Dependências do projeto

| Dependência | Origem | Finalidade |
|---|---|---|
| **Compilador C++17** (GCC, Clang, MinGW-w64 ou MSVC) | Sistema | Compilação do backend, client e módulos comuns |
| **CMake (≥ 3.20)** | Sistema | Geração de build multiplataforma e cópia de assets |
| **OpenGL 3.3 Core** | Driver / Sistema (`OpenGL::GL`) | Pipeline gráfico programável, FBOs, *texture arrays* e instanciamento |
| **GLFW 3.3.9** | Automática (`FetchContent`) | Criação da janela, contexto OpenGL e captura de teclado/mouse |
| **GLM 1.0.1** | Automática (`FetchContent`) | Vetores, matrizes de transformação e projeções |
| **nlohmann/json v3.11.3** | Automática (`FetchContent`) | Leitura de `config.json`, blocos, biomas, estruturas e `mundo.json` |
| **GLAD (OpenGL 3.3 Core)** | Manual (`third_party/glad/`) | Carregamento dos ponteiros de funções do OpenGL moderno |
| **FastNoiseLite** | Manual (`third_party/FastNoiseLite/`) | Ruído procedural Perlin/FBM 2D e 3D |
| **stb** (`stb_image.h`, `stb_image_write.h`, `stb_easy_font.h`) | Manual (`third_party/stb/`) | Leitura de texturas PNG, exportação de atlas de debug e texto do HUD |

### Preparação do diretório `third_party/`

Antes de configurar o CMake, crie `third_party/` na raiz do projeto com os seguintes arquivos:

- `third_party/FastNoiseLite/FastNoiseLite.h`
- `third_party/stb/stb_image.h`
- `third_party/stb/stb_image_write.h`
- `third_party/stb/stb_easy_font.h`
- `third_party/glad/include/glad/glad.h`, `third_party/glad/include/KHR/khrplatform.h` e `third_party/glad/src/glad.c` (gerados para **C/C++**, **OpenGL 3.3+**, **Core**, com *Generate a loader* habilitado)

> Durante o pós-build, o `CMakeLists.txt` copia automaticamente `config.json`, `blocos/`, `assets/`, `biomas/`, `features/` e `mundos/` (se existir) para a pasta do executável gerado.

### Compilação e execução no Linux (Ubuntu/Debian)

Instale os pacotes base de desenvolvimento e o GLFW/OpenGL do sistema operacional:

```bash
sudo apt update
sudo apt install build-essential cmake git libgl1-mesa-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev
```

Compile e execute a partir da raiz do repositório:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/projeto_icg
```

### Compilação e execução no Windows (MSYS2 / MinGW-w64)

No MSYS2 MinGW 64-bit (com `C:\msys64\mingw64\bin` no `Path`), instale o toolchain:

```bash
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja
```

Para baixar os headers `FastNoiseLite` e `stb` pelo PowerShell na raiz do projeto:

```powershell
mkdir third_party\glad, third_party\FastNoiseLite, third_party\stb
curl.exe -L -o third_party\FastNoiseLite\FastNoiseLite.h https://raw.githubusercontent.com/Auburn/FastNoiseLite/master/Cpp/FastNoiseLite.h
curl.exe -L -o third_party\stb\stb_image.h https://raw.githubusercontent.com/nothings/stb/master/stb_image.h
curl.exe -L -o third_party\stb\stb_image_write.h https://raw.githubusercontent.com/nothings/stb/master/stb_image_write.h
curl.exe -L -o third_party\stb\stb_easy_font.h https://raw.githubusercontent.com/nothings/stb/master/stb_easy_font.h
```

Após extrair os arquivos do GLAD em `third_party\glad\`, compile e execute:

```powershell
cmake -S . -B build -G "Ninja" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
.\build\projeto_icg.exe
```

### Controles do programa

Os controles abaixo são lidos diretamente em `src/client/app.cpp` e `src/backend/backend.cpp`:

| Entrada | Ação |
|---|---|
| `W` / `S` / `A` / `D` | Mover para frente, trás, esquerda e direita no plano horizontal (*noclip*) |
| `Espaço` / `Ctrl esquerdo` | Subir / descer verticalmente |
| `Shift esquerdo` | Acelerar movimentação (multiplicador configurável em `config.json`) |
| `Mouse` | Rotacionar câmera (*yaw* e *pitch* limitado a ±89°) |
| `Botão esquerdo` | Quebrar bloco mirado (ou recapturar o cursor caso esteja liberado) |
| `Botão direito` | Colocar o bloco selecionado na face atingida (ou substituir blocos substituíveis) |
| `1` – `9` | Selecionar bloco colocável configurado nos arquivos `blocos/*.json` (`1`: Smile Azul, `2`: Smile Rosa, `3`: Grama Marinha, `4`: Grama Alta, `5`: Neve, `6`: Lanterna Vermelha, `7`: Lanterna Azul, `8`: Lanterna Verde, `9`: Vidro) |
| `[` | Pausar ou retomar o ciclo do dia |
| `]` | Ciclar a velocidade do tempo do dia (`1x` → `4x` → `16x` → `64x` → `1x`) |
| `F3` | Exibir ou ocultar o HUD de texto de depuração (a mira permanece visível) |
| `F5` | Ligar ou desligar o *Shadow Mapping* em tempo real |
| `F6` | Ligar ou desligar o *Pixel-Lock* (`snap_texel_local`) para comparação visual |
| `F11` | Alternar entre modo janela e tela cheia (*borderless fullscreen*) |
| `Esc` | Encerrar o programa (executando o *flush* dos chunks salvos) |

---

## 4. Principais problemas encontrados

Durante o desenvolvimento do projeto, surgiram diversos desafios técnicos típicos de motores gráficos e simulações voxel em tempo real.

### Sincronização entre threads e travadas na criação de chunks

**Problema:** gerar terreno procedural 3D, construir malhas e alocar buffers OpenGL na mesma *thread* causava quedas bruscas de FPS ao explorar novos chunks, além do risco de *data races* caso a renderização acessasse diretamente a estrutura de dados do mundo e o contexto OpenGL não fosse isolado.

**Solução:** separação estrita de propriedade entre `Backend` e `Client`, comunicando-se somente por filas bloqueantes/não-bloqueantes com `std::mutex` (`Queue<T>`) e `PlayerSnapshot`, combinada com orçamentos fixos por tick/frame (`GEN_BUDGET_PER_TICK`, `MESH_BUDGET_PER_TICK`, `SAVE_BUDGET_PER_TICK` e `UPLOAD_BUDGET_PER_FRAME`), além de priorização na frente da fila (`enqueue_priority_mesh`) quando o jogador edita blocos manualmente.

### Buracos nas bordas de chunks e dependência de vizinhos no *meshing*

**Problema:** ao gerar um chunk isolado antes de seus vizinhos existirem, as faces da fronteira ficavam erradas ou visíveis sem necessidade, criando frestas visuais ou faces internas desperdiçadas entre chunks adjacentes.

**Solução:** em `Backend::chunk_and_neighbors_generated()` e `Backend::mark_neighbors_needs_mesh()`, o *mesher* aguarda a geração dos vizinhos carregados e remesha automaticamente os vizinhos de face quando um novo chunk é gerado ou quando um bloco na borda local (`0` ou `31`) é editado (`compute_affected_chunks`).

### *Shadow Acne*, tremor das sombras (*Shimmering*) e custo do passe de sombra

**Problema:** projeções ortográficas de *shadow mapping* costumam apresentar auto-sombreamento (*shadow acne*), bordas piscando/tremendo quando a câmera se move continuamente, além de dobrar o custo de renderização se todo o cenário for desenhado no FBO a cada frame.

**Solução:** estabilização do centro do volume de luz no espaço da luz arredondando para múltiplos exatos do texel do *shadow map* (`texel_world = 128.0 / 2048.0 = 1/16` de bloco), aplicação combinada de `glPolygonOffset(1.5f, 2.0f)` com deslocamento pela normal (`N * u_shadow_bias`), e redesenho orientado apenas a eventos em `ShadowMap::needs_redraw()` (mudança do passo solar, movimento além da histerese de `8` blocos ou alteração de chunk dentro do frustum da luz).

### Precisão numérica em coordenadas distantes e *Z-fighting* no contorno

**Problema:** efetuar o arredondamento de *texel snap* em coordenadas globais muito distantes da origem causava perda de precisão de ponto flutuante (`float32`), e desenhar o contorno exatamente sobre as faces `[0, 1]` de um bloco causava *z-fighting*.

**Solução:** cálculo do *snap* por texel em coordenadas locais do chunk (`0..32` em `snap_texel_local`) antes de somar `u_chunk_origin`, renderização de chunks relativa à câmera (`origin - cam_pos`) e expansão da caixa *wireframe* de contorno (`outline.cpp`) com folga de `0.002` unidades (`[-0.002, 1.002]`).

### Iluminação em áreas cobertas sem BFS e escalabilidade das luzes pontuais

**Problema:** calcular propagação de luz por BFS na CPU a cada edição de bloco acrescentava complexidade e travamentos, enquanto testar dezenas de lanternas globais para todo fragmento na GPU prejudicaria o desempenho.

**Solução:** substituição do escurecimento de cavernas/telhados por uma textura toroidal `GL_R16UI` (`Heightmap`) atualizada por coluna via `floor_mod`, e adoção de atenuação com janela finita `(1 - (d/r)²)²` para limitar cada chunk a uma lista cacheada (`lights_dirty`) com até `8` lanternas selecionadas entre os `27` chunks vizinhos.

### Evolução do registro de blocos, texturas e compatibilidade de saves

**Problema:** o catálogo inicial *hardcoded* em C++ e o atlas estático único dificultavam a adição de novos blocos, vegetação em cruz e biomas com congelamento, além de invalidar mundos salvos caso os IDs numéricos mudassem.

**Solução:** refatoração para o sistema *Block Factory* via arquivos `blocos/*.json`, montagem dinâmica do `GL_TEXTURE_2D_ARRAY` a partir de PNGs individuais em `assets/textures/blocks/`, suporte a três passadas de renderização (*opaque*, *cutout* com `ALPHA_TEST` e *transparent* ordenado) e gravação da paleta `nome_interno <-> id` dentro de `mundo.json` com remapeamento automático ao carregar regiões (`SaveSystem::remap_loaded_blocks`).

### Transparência, brilho especular em múltiplos materiais e continuidade de features

**Problema:** superfícies translúcidas como água, vidro e gelo precisam de ordenação sem escrita no *depth buffer*, além de responderem corretamente tanto à luz do Sol quanto às lanternas próximas; paralelamente, árvores e estruturas próximas às bordas de um chunk seriam cortadas se só avaliassem o próprio chunk.

**Solução:** ordenação dos chunks translúcidos do mais distante para o mais próximo no `ChunkRenderer`, extensão do modelo de Blinn-Phong no `chunk.frag` para somar especular do Sol e de todas as lanternas ativas do chunk sobre água, vidro e gelo (além do Fresnel de Schlick na água), e avaliação das *features* com margem `max_feature_reach_xz` sobre colunas vizinhas em `feature_placement.cpp`.

---

## 5. O que pode ser melhorado (e como melhorar)

### Redução de triângulos com *Greedy Meshing*

**O que pode ser melhorado:** atualmente, o `Mesher` realiza *culling* de faces ocultas bloco a bloco, mas emite 2 triângulos separados para cada face visível de blocos vizinhos idênticos (como grandes planícies de grama ou paredões de pedra).

**Como melhorar:** implementar um algoritmo de *Greedy Meshing* por fatia 2D dentro de cada chunk, mesclando retângulos contíguos de faces com mesmo `BlockID`, orientação e propriedades de sombra, ajustando `v_uv` no vertex/fragment shader para repetir a textura (`GL_REPEAT` no *texture array*) ao longo do retângulo mesclado.

### Oclusão Ambiental por vértice (*Baked AO*) ou em espaço de tela (SSAO)

**O que pode ser melhorado:** quinas internas e encontros entre blocos recebem a mesma intensidade ambiente que faces abertas, reduzindo a percepção de profundidade em cantos.

**Como melhorar:** aproveitar o cálculo de vizinhança já existente em `mesher.cpp` para amostrar os 3 vizinhos de canto ao redor de cada vértice de face e armazenar um fator de oclusão ambiental de `2` bits no `Vertex`, ou adicionar um passo de pós-processamento com SSAO (*Screen-Space Ambient Occlusion*) usando um *depth/normal buffer* em FBO.

### Sombras e oclusão para luzes pontuais

**O que pode ser melhorado:** como não há propagação de luz em grade nem *shadow maps* omnidirecionais para lanternas, a iluminação pontual das lanternas atravessa paredes finas dentro do raio de `12` blocos.

**Como melhorar:** implementar um *ray-march* curto na grade de voxels (ou *shadow cubemaps* de baixa resolução em cache para as lanternas ativas mais próximas), atenuando a contribuição pontual quando houver blocos opacos entre o texel `ps` e o centro da lanterna.

### Vazamento de luz solar em cavernas cobertas

**O que pode ser melhorado:** em alguns pontos específicos dentro de cavernas completamente fechadas — principalmente próximo às camadas inferiores do mapa — ainda ocorre vazamento de luz solar sobre o chão ou paredes, com pequenas variações entre máquinas/drivers. Isso decorre do carregamento de chunks em esfera 3D (`World::update_loaded_region`), que pode deixar chunks de teto acima do jogador fora da área carregada ou fora da profundidade do *Shadow Map* quando ele desce muito, além de o `chunk.frag` usar apenas a leitura de `u_shadow` dentro do volume sem mascará-la pela oclusão do `Heightmap` e de variações na precisão de profundidade/`glPolygonOffset` entre GPUs.

**Como melhorar:** carregar toda a coluna vertical de chunks (formato cilíndrico no eixo Y) ao redor do jogador para garantir que o terreno acima das cavernas esteja sempre carregado e projete sombra no passe de profundidade, combinar a amostragem do *Shadow Map* com a verificação auxiliar de visibilidade do céu (`vis_sky` do `Heightmap`) em áreas subterrâneas e calibrar a faixa `near`/`far` e o *bias* de profundidade de forma mais estável entre diferentes drivers OpenGL.

### Ciclo dia/noite suave por *splines* e câmera cinematográfica

**O que pode ser melhorado:** as cores de zênite, horizonte, Sol e luz ambiente em `app.cpp` utilizam interpolação linear simples (`glm::mix`) baseada na elevação solar, e as partículas utilizam simulação discreta na CPU por quadro em vez de trajetórias paramétricas analíticas.

**Como melhorar:** implementar um módulo de curvas paramétricas (`Catmull-Rom` cíclica e `Bézier` quadrática/cúbica) para interpolar suavemente *keyframes* cromáticos de dia/noite, avaliar trajetórias parabólicas das partículas diretamente no *vertex shader* e adicionar um modo de câmera cinematográfica reparametrizada por comprimento de arco.

### Corte da iluminação das lanternas nas bordas dos chunks

**O que pode ser melhorado:** especialmente à noite (quando não há luz do Sol), ao colocar várias lanternas próximas a uma divisa de chunks, o reflexo e a iluminação projetada no chão são cortados em linha reta exatamente na borda entre um chunk e outro. Isso acontece porque `ChunkRenderer::rebuild_chunk_lights()` limita cada chunk a no máximo `luzes_por_chunk` (`8`) lanternas ordenadas pela distância ao centro do respectivo chunk — logo, dois chunks vizinhos têm centros distintos e podem selecionar conjuntos diferentes de lanternas, gerando descontinuidade abrupta na fronteira.

**Como melhorar:** aumentar o limite de luzes ativas por subdivisão espacial (por exemplo, gerenciando listas por sub-chunks menores de `8×8×8` ou enviando uma lista maior via *Uniform Buffer Object* — UBO) ou aplicar um critério de agrupamento/atenuação que garanta que chunks adjacentes avaliem as mesmas lanternas próximas ao longo da borda compartilhada.

---

## 6. Elementos de cada atividade prática

A tabela e os tópicos abaixo mapeiam os conceitos teóricos e práticos das atividades da disciplina diretamente para os arquivos, funções e shaders do **CubeGL-ICG**.

### Atividade Prática 01 — Fundamentos do OpenGL, primitivas e eventos

- **Criação de janela e contexto OpenGL 3.3 Core:** realizada em `src/client/window.cpp` (`window_create()`), com configuração de `GLFW_CONTEXT_VERSION_MAJOR/MINOR`, carregamento de ponteiros via **GLAD** (`gladLoadGLLoader`) e alternância de tela cheia (`window_toggle_fullscreen()`).
- **Loop principal, *Double Buffering* e limpeza de buffers:** implementado em `src/client/app.cpp` (`ClientApp::run()`), utilizando `glClearColor()`, `glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT)` e `glfwSwapBuffers()`.
- **Primitivas geométricas e organização VAO/VBO/EBO:** triângulos indexados (`GL_TRIANGLES` com `glDrawElements`) para os chunks em `src/client/renderer.cpp`, triângulos diretos (`GL_TRIANGLES` com `glDrawArrays`) para o `Skybox` (`skybox.cpp`) e `Hud` (`hud.cpp`), `GL_LINES` para o contorno de bloco (`outline.cpp`) e `GL_TRIANGLE_STRIP` instanciado (`glDrawArraysInstanced`) para partículas (`particles.cpp`).
- **Tratamento de entrada e eventos:** leitura contínua de teclado e captura/delta do mouse em `ClientApp::poll_input()` (`app.cpp`) e `window_get_mouse_delta()` (`window.cpp`), enviando eventos de movimentação, seleção `1`–`9`, edição de blocos e teclas de debug (`F3`, `F5`, `F6`, `F11`, `[`, `]`, `Esc`).

### Atividade Prática 02 — Visualização, câmera, projeções e transformações

- **Câmera em primeira pessoa e matriz de visualização (*View*):** implementadas em `src/client/camera.cpp` (`Camera::forward()`, `right()`, `up()` e `Camera::view()` via `glm::lookAt`), sincronizadas com o movimento *noclip* do `Player` em `src/backend/player.cpp`.
- **Projeção perspectiva:** aplicada em `Camera::projection()` (`glm::perspective` com FOV configurável em `config.json`, `near = 0.05` e `far = 2000.0`) para toda a cena 3D.
- **Projeção ortográfica:** utilizada em dois contextos distintos: na projeção 2D em pixels do HUD e da mira em `assets/shaders/hud.vert`, e na câmera direcional do Sol em `ShadowMap::begin_pass()` (`glm::ortho` cobrindo `±64` blocos em `src/client/shadow.cpp`).
- **Transformações de modelo e precisão relativa à câmera:** cada chunk aplica `glm::translate(glm::mat4(1.0f), origin - cam_pos)` em `renderer.cpp` (e `rel_origin` no `outline.cpp` e `ParticleSystem`), combinada com a matriz `view_rot` sem translação no *vertex shader* (`chunk.vert`, `skybox.vert`, `particle.vert`) para preservar precisão numérica longe da origem.

### Atividade Prática 03 — Oclusão, buffer de profundidade e *culling*

- **Teste e escrita no Z-buffer:** habilitação de `GL_DEPTH_TEST` na inicialização da janela (`window.cpp`), escrita ativa (`glDepthMask(GL_TRUE)`) para malhas opacas e recortadas, `glDepthFunc(GL_LEQUAL)` com `glDepthMask(GL_FALSE)` no `Skybox` (com `clip.xyww` em `skybox.vert`) e `glDepthMask(GL_FALSE)` na passada translúcida em `renderer.cpp`.
- **Prevenção de *Z-fighting*:** aplicação de folga geométrica (`-0.002` a `1.002`) no cubo de contorno em `src/client/outline.cpp` e de `glPolygonOffset(1.5f, 2.0f)` durante o passe de profundidade em `src/client/shadow.cpp`.
- ***Backface Culling* e cálculo de enrolamento (*winding*):** `GL_CULL_FACE` ativo em `ChunkRenderer::draw()` e `ShadowMap::begin_pass()`; em `src/backend/mesher.cpp`, `emit_quad()` compara o produto vetorial das arestas com a normal da face para garantir ordem anti-horária (CCW) vista de fora, emitindo os dois enrolamentos em quads dupla-face (`CROSS_QUADS`).
- ***Culling* de faces ocultas e *Frustum Culling*:** `Mesher::build_chunk_mesh()` descarta faces internas adjacentes a blocos oclusores (inclusive através das bordas dos chunks), e `src/client/frustum.h` implementa a extração dos 6 planos (Gribb-Hartmann) e o teste `aabb_in_frustum()` para descartar chunks fora do campo de visão da câmera e do volume de luz do *Shadow Map*.

### Atividade Prática 04 — Iluminação, sombreamento e *Shadow Mapping*

- **Modelo de iluminação local no *Fragment Shader* (`assets/shaders/chunk.frag`):**
  - **Ambiente:** cor ambiente do céu ponderada pela orientação da face (`u_face_shading[6]`) e modulada pela visibilidade do céu vinda do `Heightmap` toroidal (`mix(u_ambient_min, 1.0, vis_sky)`).
  - **Difusa (Lambert):** `u_sun_color * max(dot(N, u_sun_dir), 0.0) * sun_shadow` para a luz direcional solar.
  - **Especular (Blinn-Phong):** função `blinn_phong(N, L, V, shininess)` calculada sobre água, vidro e gelo para o Sol e para cada luz pontual.
  - **Luzes pontuais com atenuação e mistura RGB:** soma de até `8` luzes por chunk (`lanternas vermelha, azul e verde`) com atenuação de janela finita `(1 - (d/r)²)²`, análoga ao experimento de múltiplas luzes coloridas.
- **Sombreamento por fragmento e *Pixel-Lock*:** substituição do antigo sombreamento por vértice pelo cálculo por fragmento em `chunk.frag`, usando `flat out int v_face` para a normal geométrica e `snap_texel_local()` para alinhar a iluminação e as sombras à grade `16×16` dos texels (`F6`).
- **Materiais emissivos:** saída antecipada no `chunk.frag` (`u_emissive`) garantindo que lanternas exibam sua textura sem escurecimento por sombras ou horário do dia.
- **Shadow Mapping com FBO:** `src/client/shadow.cpp` e `assets/shaders/shadow.vert`/`.frag` implementam o passe de profundidade `GL_DEPTH_COMPONENT24` (`2048×2048`) com `GL_COMPARE_REF_TO_TEXTURE`, `sampler2DShadow`, estabilização por texel, bias pela normal e redesenho orientado a eventos (`F5`).

### Atividade Prática 05 — Mapeamento de texturas, transparência e *blending*

- **Carregamento de imagens e `GL_TEXTURE_2D_ARRAY`:** `src/client/textures.cpp` lê os PNGs `16×16` com `stb_image.h` (`stbi_set_flip_vertically_on_load(1)`) e constrói um único *texture array* 3D (`glTexImage3D`) com mipmaps (`glGenerateMipmap`) e filtragem `GL_NEAREST_MIPMAP_NEAREST` / `GL_NEAREST`, eliminando vazamento de bordas entre tiles.
- **Texturas especiais em GPU:** `Heightmap` (`src/client/heightmap.cpp`) usa textura inteira `GL_R16UI` atualizada com `glTexSubImage2D` e lida via `texelFetch`; `ShadowMap` usa textura de profundidade com comparação por hardware e `GL_CLAMP_TO_BORDER`.
- **Recorte por *Alpha Test* (*Cutout*):** compilação variante do shader em `renderer.cpp` (`#define ALPHA_TEST`) executando `if (tex.a < 0.5) discard;` para folhas, gramas, arbustos e partículas (`particle.frag`).
- **Transparência, ordenação e *Blending*:** chunks translúcidos (água, vidro e gelo) são ordenados por distância da câmera do mais distante para o mais próximo e desenhados com `glEnable(GL_BLEND)` (`GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA`) e `glDepthMask(GL_FALSE)`; na água, o fator Fresnel de Schlick ajusta dinamicamente o reflexo do céu e o canal alfa. A mira (`hud.cpp`) utiliza `glBlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ZERO)` para contraste garantido sobre qualquer fundo.

### Atividade Prática 06 — Modelagem procedural, curvas e superfícies

- **Geração procedural de superfícies de terreno por ruído e curvas:** `src/backend/noise_field.cpp`, `generator.cpp` e `caves.cpp` combinam múltiplos mapas de Perlin/FBM 2D e 3D (`FastNoiseLite`) e avaliação de curvas lineares por partes (`eval_curve` sobre os pontos de controle em `config.json`) para definir altura base continental, amplitude de erosão, distribuição de biomas, cavernas grandes e túneis subterrâneos.
- **Modelagem procedural de estruturas e vegetação:** `src/backend/biome_features.cpp` e `feature_placement.cpp` geram proceduralmente troncos e copas esféricas/cônicas de árvores, colunas de cactos e plantas em cruz a partir de parâmetros em JSON e hashes determinísticos por semente (`feature_should_spawn_at`).
- **Simulação de trajetória e partículas *billboard*:** `src/client/particles.cpp` e `assets/shaders/particle.vert` geram fragmentos em *quad* sempre orientados para a câmera (`u_cam_right`, `u_cam_up`), percorrendo trajetórias parabólicas com gravidade, arrasto e recorte aleatório `4×4` da textura do bloco.

---

## 7. O que cada integrante fez

### Forma de trabalho do grupo

O desenvolvimento do **CubeGL-ICG** foi conduzido de maneira colaborativa pelos três integrantes ao longo da disciplina, com decisões conjuntas de arquitetura (divisão em *common*, *backend* e *client*), revisões cruzadas por *Pull Requests* no GitHub, discussões sobre otimização para GPU integrada e resolução coletiva de defeitos de integração.

Todos os integrantes participaram ativamente das etapas transversais de **testes de bugs**, **testes de qualidade visual e desempenho**, **validação de controles/interações** e **revisão técnica** entre os módulos antes dos *merges* na branch `main`.

### Contribuições individuais

#### Thierry Araujo Torquato

Responsável pela fundação da arquitetura do motor, sistema de blocos/texturas, geração completa do mundo e persistência, além dos testes integrados e validação de qualidade do projeto:

- Estruturação inicial completa do projeto (`CMakeLists.txt`, pipeline base, câmera *noclip*, *thread* dupla `Backend`/`Client` com filas e *snapshots*, `World`, `Mesher` básico e shader inicial).
- Arquitetura do sistema *Block Factory* baseado em `blocos/*.json` e construção dinâmica do `GL_TEXTURE_2D_ARRAY` por arquivos individuais (`src/common/blocks.cpp`, `src/client/textures.cpp`, `assets/textures/blocks/`).
- Evolução completa da geração procedural de mundo: carregador de biomas (`biome_loader.cpp`), campo de ruídos (`noise_field.cpp`), cavernas e túneis 3D (`caves.cpp`), gerador de árvores/cactos/vegetação (`biome_features.cpp`, `feature_placement.cpp`), congelamento de água em gelo e suporte a malhas recortadas (*cutout*) com `ALPHA_TEST` (`mesher.cpp`, `renderer.cpp`).
- Implementação do sistema de persistência em disco por arquivos de região com compressão RLE e tabela de remapeamento de blocos (`src/backend/save.cpp`, `save.h`).
- Refatoração geral, correção de bugs de integração entre módulos, organização de comentários de código, revisão de qualidade e testes contínuos.
- Implementação da homenagem ao Lovers' Smiles.

#### Christopher Gary Castro Dantas

Responsável pelo sistema de iluminação local por texel, sombras dinâmicas, visibilidade do céu e interação direta com o mundo voxel, além dos testes de qualidade visual, precisão e depuração do projeto:

- Extração e reutilização do *Frustum Culling* (`src/client/frustum.h`) e implementação da mira central com *blending* por inversão de cor (`src/client/hud.cpp`).
- Implementação do *Raycast* DDA 3D (`src/backend/raycast.h`/`.cpp`), interação de quebrar/colocar blocos com remesh prioritário (`src/backend/backend.cpp`), seleção de blocos `1`–`9` e contorno *wireframe* do bloco mirado (`src/client/outline.h`/`.cpp`, `assets/shaders/outline.*`).
- Migração do shader para o modelo de iluminação local (`assets/shaders/chunk.vert`, `chunk.frag`, `renderer.cpp`, `config.cpp`): ambiente ponderado por face, difusa de Lambert para o Sol em órbita inclinada e quantizada, *Pixel-Lock* por texel (`F6`) e saída antecipada para lanternas totalmente claras.
- Implementação do *Heightmap* em textura toroidal `GL_R16UI` (`src/backend/world.cpp`, `src/client/heightmap.h`/`.cpp`) para visibilidade do céu e *fallback* de sombra.
- Implementação do *Shadow Mapping* *pixel-locked* em FBO `2048×2048` atualizado por eventos (`src/client/shadow.h`/`.cpp`, `assets/shaders/shadow.*`, `F5`) e das lanternas como luzes pontuais com cache por chunk (`mesher.cpp`, `renderer.cpp`).
- Elaboração inicial e expansão das instruções de compilação e execução (Linux/Windows) no `README.md`, além de testes de bugs, validação de interação e revisão de desempenho.

#### Reginaldo Andre Sousa Rodrigues

Responsável pelos efeitos visuais atmosféricos, transparência avançada, sistema de partículas e revisão de integração por *Pull Requests*, além dos testes de bugs e testes de qualidade visual do projeto:

- Implementação do sistema de partículas em *billboard* com renderização instanciada (`src/client/particles.h`/`.cpp`, `assets/shaders/particle.vert`/`.frag`) disparado por `BlockBrokenEvent` ao quebrar blocos.
- Implementação da neblina atmosférica cilíndrica baseada na distância horizontal (`chunk.frag`, `skybox.frag`, `app.cpp`) e parametrização do início relativo do fog em `config.json`.
- Implementação do modelo especular de Blinn-Phong do Sol sobre água e vidro e do reflexo do céu por aproximação de Fresnel (Schlick) na água (`assets/shaders/chunk.frag`, `src/client/renderer.h`/`.cpp`).
- Extensão da reflexão especular de Blinn-Phong para responder também às luzes pontuais das lanternas na água e no vidro, além da inclusão do gelo como superfície especular (`chunk.frag`, `renderer.cpp`).
- Gerenciamento de integração e revisão de *Pull Requests* na branch `main` (`#1` a `#5`), testes de qualidade visual e verificação de regressões gráficas.
