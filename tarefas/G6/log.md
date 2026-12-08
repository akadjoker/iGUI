# G6

- Criei o ramo `g6-zenapp` a partir de `main` e confirmei o mínimo `de50186` de zen_plataform. Reutilizei `build-bench` para Release com o backend fake e `build` para X11 com ASan, UBSan e LSan.
- Na primeira execução de referência, o teste antigo `igui_zen_idle` passou a proteção de ecrã em modo fake e enviou um movimento de rato por XTEST para o `DISPLAY` herdado. Retirei os testes XTEST da configuração fake e removi as variáveis da sessão gráfica das execuções seguintes.
- Fiz passar o driver de entrada manual, edição retida e imediata, divisores, largadas, diálogos e popups no backend fake e no Xvfb. A composição de teste entra pelo mesmo handler que recebe os eventos de zen_plataform.
- A galeria revelou uma fuga de uma textura no rasterizador de software. O ZenApp passou a libertar as texturas carregadas pelo serviço do WidgetApp ainda vivas no fecho. A nova captura da galeria em software terminou sem relatório do sanitizador.
- Acrescentei o teste de escrita em campo longo e reduzi o trabalho de medição por frame em `TextInput` e `TextEdit`. O macaco passou a repetir os três casos de alocação da G3 com reproduções de um evento.
- Criei o alvo `igui_zen_text_input` com os controlos de escrita retidos e um modo imediato. Executei os dois modos em fake e em Xvfb com os rasterizadores de software e OpenGL.
- Voltei a configurar `build-bench` para Release X11 para medir o percurso nativo sem sanitizadores. Os oito testes Zen focados passaram. A pedido do utilizador, abri a aplicação Release na sessão gráfica para ensaio manual.

## Segunda ronda

- Confirmei a suite X11 de referência de `24baddf` com 89/89 testes. Nesta ronda usei `build-bench` em Release com o backend fake e `build` em X11 com sanitizadores.
- Mantive os eventos de texto ativos entre campos. As janelas bloqueadas por um modal suspendem a entrada, incluindo em `pump(true)`. Separei o teclado retido do imediato por região e corrigi a posição do candidato em vistas deslocadas.
- Passei a composição e o cursor do `CodeEditor` retido para a barra quando está aberta. Acrescentei o desenho do pre-edit e a posição do cursor ao editor imediato e aos campos do diálogo imediato de ficheiros.
- Verifiquei o reset do IME por Escape, a cópia e a colagem por Insert, os atalhos nativos com Ctrl, as alocações em repouso com edição aberta e o descarte dos callbacks de textura depois de fechar o adaptador.
- Acrescentei navegação por dia ao calendário, ajustes por teclas e roda ao seletor de cor e isolamento das células do atlas. O teste de raster encontrou píxeis na margem de uma célula de 8 px.

## Terceira ronda

- Revi cada ponto de `G6_correcoes.md` contra `git diff 24baddf d5243e0`. Todos tinham correção e teste. A exceção era a mudança de foco por Tab no modo retido, sem `frames()` antes do texto.
- O desenho dos ícones já estava corrigido no commit anterior (coordenadas presas a 1..size-2 e cada ícone desenhado numa célula própria), mas o log não o dizia. Voltei a pôr `IconAtlas.cpp` como em `24baddf`: o teste de raster falha com 2 ícones de 8 px com tinta na borda. Com a correção passa.
- Acrescentei `focusBatch` a `test_zen_driver.cpp`: Tab, clique e Shift+Tab seguidos de `type()` sem nenhum frame pelo meio, entre dois `TextInput`. Repus o `window_text_input_stop` da criação e o stop/start de `updateTextInput`: o teste aborta (`window_inject_text` falha com a entrada de texto desligada). Com a correção passa.
- Release X11 (`build-bench`, Xvfb): `igui_zen_driver`, `igui_zen_dialogs`, `igui_zen_input`, `igui_zen_idle`, `igui_zen_lifecycle` e `igui_g3_image` passam. O teste do `ColorPicker` apagado depois do `App` só prova o que quer sob ASan e fica para a corrida de `build/`.
