# G2 — Relatório

Ramo `g2-retida` (de `main` em 60926d2). As secções 1 e 2 foram feitas pelo Codex. A secção 3 foi começada pelo Codex e acabada por outro agente, que fez também as secções 4 e 5.

## 1. Modelos e vistas mantêm o item certo (ee6d642)
- **Bugs:**
  - a DataGrid saltava para outra linha depois de apagar, inserir ou ordenar;
  - a TreeView não via renomeações nem nós novos;
  - o SortFilterProxyModel deixava visíveis linhas que deixavam de passar o filtro.
- **Teste:** `tests/test_retained_g2_models.cpp`.
- **Correção:**
  - cada item tem uma identidade estável (`itemId`/`indexForId`);
  - há uma notificação única, `modelChanged`, para inserção, remoção, movimento, dados, layout e reset, tratada da mesma forma por todas as vistas;
  - o proxy volta a filtrar e a ordenar as linhas alteradas.
- O teste antigo `test_views_let_go_of_their_models` passou a verificar `modelChanged`.

## 2. Atalhos que correm (3a7276f)
- **Bug:** `MenuAction::setShortcut("Ctrl+S")` mostrava o atalho, mas a tecla não fazia nada.
- **Teste:** `tests/test_retained_g2_actions.cpp`.
- **Correção:** uma `Action` partilhada por menus, barras de ferramentas e botões, com texto, ícone, atalho, estado activo, marcável e marcado, e o sinal `triggered`.
  - O atalho vale para a janela, ou só quando um widget tem o foco.
  - Dois atalhos iguais no mesmo contexto dão um erro, reportado uma vez.

## 3. Foco do teclado (256c057)
- **Bug:** as pegas dos três divisores não entravam no Tab (o Splitter retido, as divisões do DockPanel e o `gui.splitter` imediato).
- **Testes:** `keyboardSplitters` e `customTabOrder` em `tests/test_splitters.cpp`.
- **Correção:**
  - as pegas são paragens do Tab;
  - Enter e Espaço recolhem e reabrem o painel;
  - as setas redimensionam 8 px, e uma seta para o lado fechado reabre-o;
  - a pega com foco é desenhada com a cor de foco;
  - `KeyCode::Space` foi ligado no SDL e no raylib.
- **`WidgetApp::setTabOrder(a, b)`:**
  - aceita cadeias em qualquer ordem e recusa ciclos;
  - tira da cadeia as paragens apagadas e salta as escondidas;
  - por omissão, a ordem segue o layout.

## 4. Edição de texto (ca36121)
- **Bugs:**
  - Backspace, Delete e as setas andavam por ponto de código, por isso um acento combinado, um emoji com modificador, uma bandeira ou uma família com ZWJ precisavam de várias teclas;
  - não havia Ctrl+Z;
  - a composição do método de entrada (IME) não aparecia.
- **Testes:**
  - `tests/test_retained_g2_text.cpp`: clusters, desfazer e refazer, fusão da digitação, colar, e a composição sublinhada medida em píxeis;
  - `test_graphemes_and_undo` e `test_pre_edit_is_drawn` em `tests/test_text_editing.cpp`.
- **Correção:**
  - `detail/Grapheme.hpp` tem os limites de cluster (UAX #29, sem as marcas de espaçamento indianas);
  - `utf8PrevOffset` e `utf8NextOffset` andam por cluster, o que corrige também os editores de células e a consola;
  - `detail/TextHistory.hpp` é o historial partilhado pelo TextInput, pelo TextEdit e pelo modo imediato;
  - o IME vai do `EVENT_TEXT_EDIT` do zen_plataform e do `SDL_TEXTEDITING` até `Widget::onPreEdit` e `Event::textEditing`.
- **Por fazer:**
  - o raylib não tem eventos de composição;
  - a composição não é desenhada no TextEdit nem no campo multilinha do modo imediato;
  - o ZenApp e a galeria web só foram compilados, não foram corridos.

## 5. O layout guardado mantém a visibilidade (fedf22e, b9d79bb)
- **Bugs:**
  - um painel escondido voltava visível depois de guardar e repor;
  - os painéis eram guardados pelo nome mostrado e perdiam o lugar ao renomear ou traduzir.
- **Teste:** `tests/test_retained_g2_layout.cpp`.
- **Correção:**
  - cada separador tem um `id`, por omissão o nome;
  - `saveLayout()` escreve os ids e um sufixo `;h{id,id}` com os painéis escondidos;
  - `restoreLayout()` volta a escondê-los;
  - o texto antigo continua a carregar, procurado pelo id e depois pelo nome.

## Portão final
- **Release:** `100% tests passed, 0 tests failed out of 60`.
- **ASan e UBSan:** os 7 testes novos e afectados passam.
- **Galeria SDL2 sob Xvfb** (menu, collapsible, video, dock, inputs): sai com 0 e sem relatório do LeakSanitizer.
- **Limite:** os testes das secções 4 e 5 foram escritos depois do código e não foram corridos contra o código antigo.
