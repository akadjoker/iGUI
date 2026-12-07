# G3: fugas e cantos — relatório final

Escrito por Claude a partir do texto do agente (a ferramenta de escrita do agente recusou o ficheiro). O registo cronológico está em `tarefas/G3/log.md`.

Ramo `g3-cantos`, repo `/media/projectos/projects/cpp/iGUI`: 20 commits desde o `main`, todos com push. O último é `1b361a8`. Não fiz merge para o `main`.

A pasta `build/` está reposta em Release com a cache original: flags vazias, clang, `IGUI_FAIL_ON_SANITIZER_REPORT=ON`. O diff das chaves contra `CMakeCache.orig.txt` dá igual. Apaguei o `default.profraw` perdido. Não criei pastas de build nem worktrees, e não toquei noutros repositórios.

## Cobertura (clang source-based, src/ e include/igui)

| | antes | depois |
|---|---|---|
| linhas | 77,55 % (58713/75708) | **88,62 % (68461/77248)** |
| ramos | 65,18 % (26347/40420) | **73,31 % (30321/41360)** |
| funções | 75,66 % (4181/5526) | **94,58 % (5308/5612)** |
| testes no ctest | 60 | 71 |
| classes `IG_WIDGET_CLASS` sem teste que as construa | 6 (ConfirmDialog, HistogramWidget, InfoTile, PlotWidget, StateMachineEditor, Range) | 1 (`Range`, abstracta) |

As tabelas estão em `tarefas/G3/`:
- `coverage_before_files.txt` e `coverage_after_files.txt`: linhas, ramos e funções por ficheiro.
- `uncovered_before.txt` e `uncovered_after.txt`: funções por cobrir.
- `classes_before.txt` e `classes_after.txt`: cada classe e os testes que a constroem.
- `calls_after.txt`: 531 chamadas do modo imediato `ig::Context::` e da API legada `GUI::`, cada uma com os testes que lhe chegam. Nenhuma ficou sem teste.

Exemplos por ficheiro:

| ficheiro | antes | depois |
|---|---|---|
| `BuImage.cpp` | 0 % | 88,6 % |
| `IconAtlas.cpp` | 0,3 % | 100 % |
| `Syntax.hpp` | 45 % | 100 % |
| `DirCache.cpp` | 61 % | 100 % |
| `ChartWidgets.cpp` | 39 % | 81 % |
| `AudioWidgets.cpp` | 84 % | 92 % |

A ferramenta é `tools/coverage.sh <build> <out> cmake|run|report` com `tools/coverage_report.py`, e agora também gera `calls.txt`. O `llvm-cov` avisa "functions have mismatched data" (dezenas de milhares de registos de funções inline com o mesmo nome em binários diferentes). Esses registos são ignorados, por isso os números reais podem ser um pouco mais altos.

## Resultados

- **Release, cache original:** ctest 71/71 (`100% tests passed, 0 tests failed out of 71`).
- **ASan + UBSan (com float-cast-overflow) + LSan, `IGUI_FAIL_ON_SANITIZER_REPORT=ON`:** ctest 71/71. Inclui sweep, lifetimes, edges, clip, props, holes, monkey curto e o auto-teste do redutor.
- **Galeria SDL2 sob Xvfb com os sanitizadores:** 21 de 21 palcos sem erro, e o ecrã muda com a entrada. O resultado está em `tarefas/G3/gallery_result.txt`.
- **Macaco completo, Release:** 20 sementes x 100000 frames, sem falhas, 5 sementes por processo. O pior frame foi 173,6 ms em tempo de CPU e a mediana ~2–5 ms, sem deriva do início ao fim.

## Testes novos (todos no ctest)

- **`igui_g3_sweep`**
  - As 100 classes de widgets são criadas, preenchidas, medidas, pintadas, usadas com rato e teclado, desactivadas, escondidas e destruídas 1000 vezes (120 no ctest).
  - Os blocos vivos e os bytes têm de voltar à base.
  - Confirma que as macros de classe (nome, ponteiro de classe, cast) concordam com o objecto.
  - Um auto-teste mostra que um bloco perdido por ronda é apanhado e que blocos que vêm e vão não são.
- **`igui_g3_lifetimes`**: 13 cenários de vida:
  - apagar no próprio sinal;
  - mudar de pai com o rato em cima ou a arrastar;
  - fechar a janela a meio de um arrasto ou de um popup;
  - trocar de palco a meio da transição;
  - sinais para objectos que já não existem;
  - animações, temporizadores e dicas ao sair;
  - modelos alterados enquanto uma vista edita uma célula;
  - aplicação a fechar com todos os popups abertos.
- **`igui_g3_edges`**
  - Textos: vazio, 1 MB numa linha, 100000 linhas, marcas combinadas, emoji, direita para a esquerda, UTF-8 inválido, NUL.
  - Números nos limites do int e do float, NaN e infinito, modelos com um milhão de linhas.
  - Entrada sem destino, 10 MB colados, tema a mudar a meio de um arrasto.
  - Frames em repouso sem pedidos ao heap, na linha temporal, no editor de código, na grelha de propriedades (inclui célula em edição) e na forma de onda.
- **`igui_g3_clip`**: 100 classes x 5 temas x 2 tamanhos dentro de uma `ScrollView`, com rasterizador por software. São 900 casos e nada foi desenhado fora do corte do pai.
- **`igui_g3_api`, `igui_g3_syntax`, `igui_g3_image`**: chamadas do modo imediato e da API legada que ninguém chamava, todos os realçadores sobre linhas hostis, e `BuImage` com `IconAtlas`.
- **`igui_g3_props`** (gerado a partir da lista de funções por cobrir): 86 classes, cerca de 560 setters, getters e comandos com argumentos simples.
- **`igui_g3_holes`**
  - Animações, cache de directórios e pesquisa, tamanhos e datas de ficheiros.
  - Máquinas de estados, âncoras e bordas, caminhos do draw list.
  - Tipos de matemática e cor, modelos de lista e árvore, widgets para ficheiro e de volta, palcos e etiquetas.
  - Arrastos entre todos os pares de 16 classes, todos os botões das 7 classes de diálogo, e os popups dos selectores com rato, roda e teclas.
- **`igui_g3_monkey`**
  - Rato aleatório com semente, um processo por semente, 100000 frames, com verificações a cada frame: popup e origem do arrasto vivos, dados de desenho bem formados, tecto de tempo por frame em tempo de CPU, e frame em repouso sem pedidos ao heap.
  - Uma semente que falha é reduzida à lista mais curta de eventos e guardada em `tests/monkey_seeds/*.events` (13 guardadas, repetidas primeiro).
  - No ctest corre curto, e a corrida completa fica atrás da opção `IGUI_G3_MONKEY_FULL`.
  - O macaco corre numa pasta temporária (`tests/ScratchDir.hpp`). O `FileDialog` com entrada aleatória criou pastas "New folder" reais no directório de trabalho.
- **`igui_g3_monkey_reduce`**: auto-teste do redutor.
- **`tarefas/G3/gallery_stages.py`**: a galeria nos 21 palcos sob Xvfb com entrada X real (XTest) e SIGTERM no fim.

## Bugs encontrados e corrigidos (cada um com teste que falha sem a correcção)

1. `Signal`: a atribuição por movimento escrevia por cima das ranhuras sem destruir os fechos (fuga de todos os fechos do destino), e o construtor por movimento partilhava estado.
2. `ColorPicker`: a textura era tão grande como o widget, e um widget de 100000 px pedia 160 GB.
3. NaN e infinito para int em `strokeArcBand`; overflow de int no pitch do `PianoRoll`; `HistogramWidget` com amostras, intervalo ou número de caixas não finitos escrevia fora das caixas; `PlotChart::setX` com intervalo enorme ou invertido rebentava a vista.
4. `SearchBar::clipPlaceCursor` media por prefixo: era quadrático, e um clique num texto de 100 KB não voltava em 20 minutos. Também podia pôr o cursor dentro de uma sequência UTF-8.
5. API legada: `GUI::SetNextWindowPos` sozinho perdia-se para uma janela ainda inexistente. Removidos três membros privados mortos.
6. `BuImage` sem verificações de tamanho:
   - tamanhos negativos ou com produto a rebentar o int;
   - recortes fora da origem;
   - coordenadas perto de INT_MAX;
   - uma linha de -2e9 a 2e9 que demorava milhares de milhões de passos;
   - desfoque com raio gigante.
7. `IconAtlas` com célula menor que 3 px (divisão por zero) e `srcRect` fora do atlas para `IconId::COUNT`.
8. `stb_image_write.h` (JPEG): deslocamento à esquerda de um int negativo.
9. `WaveformView::buildEnvelope`: construía o vector de `pw` entradas antes de testar `pw`. Uma largura negativa, NaN ou enorme dava abort. Apanhado pelo macaco.
10. `RichText`: o desenho avançava pelo comprimento anunciado pelo byte inicial, para lá do fim de um texto cortado a meio de uma sequência UTF-8. Era uma leitura fora do bloco, apanhada pelo ASan.
11. `AnchorLayout::setAnchors`, `anchors` e `hasAnchors` com widget nulo davam falha de segmentação.
12. `ListModel::rowCount(pai)` devolvia o total para qualquer pai, por isso cada célula de uma lista dizia ter filhos.
13. `DrawList::pathArcToFast`: o resto negativo era usado como índice da tabela de 12 pontos, e o intervalo de dois ints como número de pontos.
14. `Color::FromFloat`, `Lerp` e `FromHSV` convertiam float fora de 0..255 (e NaN) para byte, o que é indefinido. Um matiz negativo ou enorme escolhia um sector negativo.
15. Alocações por frame com o programa parado. O macaco falha se 8 frames em repouso pedirem algo ao heap. Apanhou, e ficaram corrigidas, em:
    - `Label` e `Button` (cópia do texto);
    - `NodeEditor` (vectores por nó e por desenho das ligações);
    - `Dialog` (mensagem partida em cadeias novas);
    - `PropertyGrid` (cópia da cache de linhas, textos de vectores, intervalos e cores, texto em edição);
    - `CodeEditor` (realçador chamado para todas as linhas visíveis, mapa de todas as linhas no minimapa, palavra do cursor);
    - `ChartWidget` (legenda, etiquetas das fatias, vectores de série);
    - `ConsoleWidget` (caixa de pesquisa);
    - o toast e o callback de overlay (pilha de cortes nova a cada frame);
    - `RichText` (cópia de cada pedaço e de cada ligação);
    - `Timeline::sortByStart` (buffer de fusão);
    - `WaveformView` (envelope);
    - `paintEditText` (prefixo medido por cópia).
16. O teste de fugas exigia blocos vivos iguais aos do aquecimento. Um widget com um cache que vai e vem (33/75 blocos no `TextEdit`) falhava no Release, porque as corridas com ASan não contam blocos. Agora compara o mínimo do último terço com o do primeiro, mais os bytes finais.

Os 60 testes que já existiam estavam limpos, tal como a pintura dentro do corte do pai e a galeria inteira.

## O que ficou por fazer, e porquê

- **304 funções (de 5612) sem chamada em nenhum teste** (`tarefas/G3/uncovered_after.txt`).
  - São sobretudo lambdas de botões dos diálogos cujo caminho "escolher e fechar" depende do sistema de ficheiros, os popups internos do selector de datas (`CalendarPopup_`), do selector de cor e do combo da grelha de propriedades, e o soltar no `DockPanel`.
  - Também: rotação e escala dos gizmos, ajudantes privados (`snap`, `toggleState`, `formatDate`), código de depuração do `WidgetApp`, e algumas funções do `StateMachineEditor`.
  - Cada uma precisa de um cenário de entrada próprio. O ritmo de fecho ficou em 304 de 5612, por isso parei aqui.
- **O `IconAtlas` legado não desenha os 7 ícones depois de `Magnet`** (`MarkIn` ... `Eyedropper`). O pintor desenha-os como caminhos vectoriais e o atlas legado não é usado pela biblioteca, por isso ficou como está.
- **Contadores sob ASan:** os testes de frames em repouso e de blocos vivos usam `--wrap=malloc` e não contam sob o ASan. Nessa configuração só os sanitizadores falam. As duas verificações correm no Release.
- **Reduções do macaco:** a redução de falhas com listas de eventos de 40 mil ou mais é lenta, e as de falhas de tempo por frame não são reduzidas. Para as falhas de alocações em repouso li a pilha na falha em vez de esperar pela redução, e guardei as sementes reduzidas das que reduziram. As sementes das últimas três falhas (editor, timeline e grelha de propriedades) não ficaram guardadas. Os testes `testIdleTimeline`, `testIdleCodeEditor`, `testIdlePropertyGrid`, `testIdleEditedCell` e `testIdleWaveform` em `tests/test_g3_edges.cpp` fazem esse papel.
- **Falhas de tempo do macaco que não eram da biblioteca:** as primeiras corridas deram frames de 3,5 s e 6,5 s por falta de CPU, porque o processo corre com `nice 19`. Passei a medir em tempo de CPU do processo e deixaram de aparecer.
- **Submódulo `third_party/containers`:** não mexi. O build usa `/media/projectos/projects/cpp/containers`.
