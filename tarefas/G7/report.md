# G7: completion e editor — relatório

Ramo `g7-completion`, criado a partir de `main` (`a93ab3b`). Não fiz merge nem push.

Commits:
- `a8b01e0`: LanguageService, completion, snippets, overloads, diagnósticos, navegação, rename, pares automáticos, seleção em coluna, sticky scroll, cores de parênteses, DiagnosticsList, `WidgetApp::post`; `tests/test_g7_editor.cpp`.
- `c60bd99`: `codeEditor()` imediato sobre o LanguageService; formatting pelo serviço; galeria com serviço lento numa thread e DiagnosticsList.
- `561754a`: completion com letras que chegam num só lote; teste ZenDriver.
- `29f0a28`: log e imagens.

O `tarefas/G7_completion_e_editor.md` tem uma alteração do utilizador por commitar (um bloco Z24 no topo). Ficou como estava: nunca foi staged, commitado nem revertido.

## Testes

- **Release**: 90/90. Os 89 de antes mais o `igui_g7_editor`. O `igui_code_editor` e o `igui_zen_driver` ganharam casos novos.
- **ASan/UBSan**: `tools/check.sh --skip release --skip web` deu nostd PASS e 90/90 com sanitizers, no primeiro commit. Depois dos commits seguintes refiz a árvore e corri os 12 testes do editor (g7, code_editor, code_outline, code_editor_keys, idle, g5, g3_monkey, g3_monkey_reduce, zen_driver, zen_idle e os dois refuses): 12/12.
- **Hash do desenho**: igual a `bench/retained/draw.hash`. O check.sh deu FAIL só porque, sem o stage release, não há bench para correr. Medi à mão no main e em cada commit da G7. Numa só execução a checksum dos charts saiu diferente; não se repetiu e não encontrei a causa.
- **Mutações**: 27, todas detetadas (21 no retido, 5 no imediato, 1 no formatting). Os quatro que escaparam na primeira volta estão em `log.md`.
- **Heap**: 0 alocações em 10 frames parados, tanto com o popup e a doc abertos como com diagnósticos visíveis.
- **50000 linhas**: o pior frame a escrever é 34–41 ms antes (tudo desligado) e 36–44 ms depois (sticky, 5000 diagnósticos e completion). A rolar fica entre 1 e 2 ms. O limite do teste é 250 ms em Release e 2 s com sanitizer.
- **Raster**: em todos os temas o teste confirma a faixa do sticky, a linha ondulada, o popup e a doc ao lado (`editor_dark.png`, `editor_light.png`; `G7_SHOTS=<dir>` grava as cinco).

## O que foi feito

- **LanguageService** (sem STL, em `igui_core`):
  - pedidos e respostas com id e versão;
  - registo de clientes por handle (`deliverReply`), em que uma resposta para um editor fechado não vai a lado nenhum;
  - respostas atrasadas, velhas ou canceladas são descartadas e contadas em `droppedReplies()`;
  - `WidgetApp::post` pode ser chamado de qualquer thread.
- **Fuzzy**: a primeira letra tem de abrir uma palavra. Há negrito nas letras encontradas, recência e `isIncomplete`.
- **WordsLanguageService** é o serviço por omissão:
  - palavras-chave, tipos e constantes;
  - outline com tipos, assinatura e doc;
  - palavras do texto e dos outros documentos abertos;
  - membros em `this.`/`self.`;
  - ficheiros em `#include "`;
  - snippets para C#, Java e C++ (class, prop, ctor, for, foreach, if, switch, try).
- **Triggers por linguagem**: `.` em todas; `::` e `->` em C++; `@` em Java; `#` no início da linha; `<` depois de um tipo em C#; `"` em `#include`.
- **Popup**:
  - ícone do tipo, detalhe e scroll bar;
  - abre por cima ou por baixo e a largura ajusta-se aos itens;
  - painel de doc com `**negrito**` e blocos de código;
  - rato e roda;
  - opções de atraso, mínimo de letras e abrir sozinho;
  - commit characters, replace range e edições adicionais, tudo num só undo.
- **Snippets**:
  - campos ligados, aninhados e com escolhas;
  - os mirrors recebem o texto do placeholder;
  - Tab e Shift+Tab mudam de campo; Escape termina;
  - um só passo de undo.
- **Assinaturas**: overloads com Up/Down e "n/m", parâmetro ativo a negrito, argumentos nomeados de C#.
- **Hover**: primeiro os diagnósticos, depois o serviço.
- **Diagnósticos**:
  - linha ondulada por severidade e hints esbatidos;
  - ícones no gutter e marcas na scroll bar e no minimapa;
  - F8 e Shift+F8;
  - as ranges acompanham as linhas;
  - widget `DiagnosticsList`.
- **Navegação**:
  - Ctrl+clique e F12, com sublinhado enquanto o Ctrl está carregado;
  - Alt+F12 para peek;
  - Shift+F12 para referências;
  - F2 para rename num só undo, com fallback por palavra;
  - sinal `openLocation`.
- **Edição**:
  - pares automáticos, nunca dentro de strings nem de comentários;
  - seleção em coluna com Alt+arrastar e Alt+Shift+setas, com escrita e colagem em todos os cursores;
  - sticky scroll;
  - cores de parênteses e linha de âmbito ativa mais forte.
- **Ctrl+Shift+F** pergunta primeiro ao serviço.
- **Imediato**: `CodeEditorOptions::languageService` mostra o tipo, o negrito, o detalhe e a doc. Respostas velhas são descartadas e as edições adicionais são um só undo.
- **Galeria**: o `SlowService` responde 300 ms depois, a partir de uma thread. Dá tipos e docs, overloads de `Draw` e diagnósticos para TODO, FIXME, goto, legacy e linhas compridas. Há um `DiagnosticsList` por baixo, com sticky e cores de parênteses.

## Alterações à API pública

Novo:
- **Cabeçalhos**: `igui/LanguageService.hpp`, `igui/widgets/DiagnosticsList.hpp`.
- **`WidgetApp`**: `post`.
- **`CodeEditor`, completion e serviço**: `selectCompletion`, `completionMatched`, `setCompletionDelay`/`completionDelay`, `setCompletionMinLetters`, `setCompletionAutoOpen`, `setLanguageService`, `languageService`, `wordsService`, `languageClient`, `documentVersion`, `setFileName`/`fileName`, `droppedReplies`, `completionPending`.
- **`CodeEditor`, snippets**: `insertSnippet`, `snippetActive`, `nextSnippetField`, `previousSnippetField`, `endSnippet`, `snippetFieldNumber`, `snippetFieldRange`, `snippetFieldCount`.
- **`CodeEditor`, assinaturas**: `signatureCount`, `signatureActive`, `setSignatureActive`.
- **`CodeEditor`, diagnósticos**: `setDiagnostics`, `diagnostics`, `clearDiagnostics`, `nextDiagnostic`, `previousDiagnostic`, `diagnosticsAt`, `diagnosticsChanged`.
- **`CodeEditor`, navegação**: `peekDefinition`, `peekVisible`, `peekLine`, `closePeek`, `findReferences`, `referencesVisible`, `references`, `referenceSelected`, `closeReferences`, `startRename`, `renameActive`, `renameText`, `commitRename`, `cancelRename`, `openLocation`.
- **`CodeEditor`, edição**: `setAutoClosingPairs`, `setColumnSelection`, `setStickyScroll`, `stickyLines`, `setBracketPairColors`.
- **`EditorColors`**: `diag*`, `kind*`, `stickyBg`, `stickyEdge`, `bracket1..3`, `scopeActive`, `completionMaxWidth`, `docMaxWidth`.
- **Imediato**:
  - `CodeEditorOptions::languageService`;
  - `CodeEditorCompletion::entries`, `matched`, `pendingId`, `prefix`, `docFor`, `docLines`;
  - `CodeEditorState::replaceInGroup`, `version`, `languageClient`, `completionModel`.

Mudado:
- `CodeEditor::CompletionItem`, `CompletionContext` e `CompletionKind` passaram a ser aliases dos tipos de `ig::syntax`. Os nomes dos campos antigos mantêm-se.
- **Teclas**: F2 é rename. Os bookmarks passaram para Ctrl+F2 (alternar) e Ctrl+Alt+F2 / Ctrl+Alt+Shift+F2 (seguinte e anterior). F8, F12, Alt+F12 e Shift+F12 são teclas novas.
- **Por omissão**:
  - os pares automáticos vêm ligados; `setAutoClosingPairs(false)` repõe o comportamento antigo;
  - a completion ordena por fuzzy com recência;
  - o Ctrl+Shift+F pergunta primeiro ao serviço.
- **Imediato**: o popup passou a fuzzy. Aceitar um item passou de dois passos de undo a um.

## O que ficou de fora

- **Snippets no imediato** entram sem campos. Hover, assinaturas, diagnósticos e navegação ficaram só no retido.
- **Diagnósticos** não acompanham o deslocamento de colunas dentro de uma linha editada.
- **Edições adicionais na mesma linha** antes da range principal só deslocam as linhas, não as colunas.

## Problemas em aberto

- **Escrever em ficheiros grandes** custa ~35 ms por frame em 50k linhas (rescan de símbolos e folding a cada edição). O custo é anterior à G7 e precisa de debounce.
- **Cores de parênteses** recalculam a profundidade a partir da linha editada, por isso vêm desligadas.
- **`paintScopeLines`** é O(n²) (anterior à G7).
- **Escrever com vários cursores** não tem undo (anterior à G7).
- **Popup e doc** ficam recortados ao retângulo do editor intersetado com a janela.
- **Diagnósticos lentos**: os de uma versão antiga são descartados, por isso um serviço lento só os mostra quando o utilizador pára de escrever.
