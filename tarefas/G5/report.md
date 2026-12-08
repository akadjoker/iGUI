# G5 · Sintaxe C# e Java

Ramo `g5-sintaxe`, criado a partir de `main` (`68d5671`). O ramo não foi integrado em `main` nem enviado para o remoto.

![C# no editor retido](Sample.cs.png) · [Java](Sample.java.png)

Para gerar as duas imagens sem janela, através do SoftRaster, basta `G5_SHOTS=<pasta> ./build/igui_g5_syntax_tests`, seguido de `tools/ppm2png.py` sobre os `.ppm`.

## O que foi feito

### C#

`CSharpHighlighter` é uma classe própria para `.cs` e `.csx`, em `src/SyntaxManaged.cpp`. Reconhece:

- Palavras-chave contextuais, decididas pelo token anterior e pelo seguinte na mesma linha: `var`, `value`, `get`/`set`/`init`, `record`, `with`, `and`/`or`/`not`, `nameof`, `async`/`await`, `where` e as palavras de LINQ depois de `from … in`.
- Identificadores com `@`.
- Strings verbatim, interpoladas (`$"…"`, `$@"…"`, aninhadas, com formato depois de `:` e `{{` escapado), raw (`"""`) e raw interpolada (`$$"""`, que precisa de n chavetas).
- Caracteres e números com separadores e sufixos (`uUlLfFdDmM`, até 2).
- Atributos, genéricos (com os `<` `>` como `Bracket`), diretivas `#…` e tags de documentação `///` (o novo `TokenType::CommentTag`).

O estado multi-linha cabe num `int`:

- a folha: comentário, verbatim ou raw, com o número de aspas;
- até dois níveis de interpolação em aberto;
- o acessor em curso, para `value`;
- uma consulta LINQ aberta.

Dentro de uma linha, o lexer trata até 8 níveis de interpolação.

### Java

O `JavaHighlighter` antigo saiu de `src/Syntax.cpp`. O novo usa o mesmo esquema e reconhece:

- Javadoc com tags e text blocks (`"""`), com os estados 0 a 3.
- Anotações, genéricos e números (hex float, `_`, sufixos).
- Palavras contextuais: `record`, `sealed`/`permits`/`non-sealed`, `var`, `yield` e `module`.

### Passagem única

Cada lexer entrega os tokens a um `TokenSink`. As cores, o `foldDelta` e o outline usam esta mesma passagem.

`SyntaxHighlighter` ganhou o método virtual `endState()`. C# e Java respondem-lhe sem passar pela heap. O `LineHighlightCache`, `CodeEditor::reHighlight` e `CodeEditor::reHighlightStale` passaram a usá-lo.

No C#, `#region` e `#endregion` dobram.

### Outline

O `ManagedScanner` em `src/Symbols.cpp` trabalha sobre os tokens do lexer. Cobre:

- using/import;
- namespace normal e file-scoped, e o `package` de Java;
- class/struct/interface/enum/record;
- métodos, construtores, destrutores, operadores e funções locais;
- propriedades e indexadores;
- o construtor compacto de records Java.

Os símbolos novos são `SymbolSyntax::CSharp`, `SymbolSyntax::Java` e `SymbolKind::Property`, com o ícone "plus".

### Galeria

O palco do editor tem três separadores: o C++ original, `Player.cs` e `Shapes.java`.

## Ficheiros

| Ficheiro | Alteração |
|---|---|
| `src/SyntaxManaged.cpp` | Novo, cerca de 1450 linhas: os dois lexers e os dois highlighters |
| `src/Syntax.cpp` | Saiu o Java antigo; entraram a cor clara de `CommentTag` e a fábrica `cs`/`csx` |
| `include/igui/Syntax.hpp` | `CommentTag`, `endState`, `TokenSink`, as declarações das duas classes; `LineHighlightCache` usa `endState` |
| `src/Symbols.cpp`, `include/igui/Symbols.hpp` | `LexCollector`, `ManagedScanner`, `usesBraces()`, `Property` |
| `src/widgets/CodeEditor.cpp` | Estados por `endState` |
| `src/widgets/CodeEditorTools.cpp` | Usa `usesBraces` |
| `src/widgets/SymbolOutline.cpp` | Ícone das propriedades |
| `examples/sdl2_original_widgets/stage_advanced.cpp` | Separadores C++/C#/Java |
| `tests/test_g5_syntax.cpp` | Teste novo |
| `tests/data/g5/` | Amostras e máscaras `.kinds` |
| `tests/test_symbols.cpp` | O teste antigo de Java corre com `Braces` e com `Java` |
| `CMakeLists.txt` | Fonte nova e teste `igui_g5_syntax` (com SoftRaster para as imagens) |

`Sample.cs` tem 120 linhas.

- **Origem:** código de `zenc/tests`, lido sem alterar: `cs/forms_accepted.cs`, `verbatim.cs`, `arrow.cs`, `boxing.cs` e `games/physics.cs`.
- **Acrescentos:** as formas da tarefa que faltavam nesse código.
- **Java:** `Sample.java`, com 85 linhas, foi escrito de raiz.
- **Máscaras:** as `.kinds` têm um carácter por byte. Revi à mão cada linha do `--dump`.

## Testes

`igui_g5_syntax` tem as seguintes partes:

1. **Tipos:** o tipo de cada token das duas amostras.
2. **Formas:** as formas uma a uma, para cada linguagem.
3. **Edições:**
   - estados que sobrevivem a edições a meio, no `LineHighlightCache`;
   - o editor retido a acrescentar e a tirar linhas, verificado de baixo para cima, com a dobra de `#region`.
4. **Tempos:** linhas longas e ficheiros grandes.
5. **Robustez:** ficheiros partidos e estados inválidos.
6. **Alocações:** `AllocCounter`.
7. **Outline:** as árvores das duas amostras e de um namespace file-scoped.

### Tempos

Release, melhor de N execuções, metade e depois o tamanho completo:

| Caso | Metade | Completo | Razão |
|---|---|---|---|
| C#, linha de código (100 000 caracteres) | 0,69 ms | 1,38 ms | ×2,00 |
| C#, `a<a<a<…` (procura de genéricos) | 15,9 ms | 33,2 ms | ×2,09 |
| C#, `$"{$"{…` | 0,21 ms | 0,42 ms | ×1,99 |
| C#, `[[[[` | 0,65 ms | 1,39 ms | ×2,16 |
| C#, sequências de aspas | 0,25 ms | 0,50 ms | ×2,01 |
| C#, palavras | 0,46 ms | 0,96 ms | ×2,08 |
| Java, linha de código | 0,74 ms | 1,46 ms | ×1,98 |
| Java, `a<a<a<…` | 15,6 ms | 32,4 ms | ×2,07 |
| C#, ficheiro de 50 000 linhas | 9,6 ms | 18,6 ms | ×1,95 |
| Java, ficheiro de 50 000 linhas | 6,6 ms | 13,2 ms | ×2,01 |

- O teste falha se a razão passar de 3,2.
- O outline C# de 50 400 linhas levou 35,6 ms e encontrou 14 280 símbolos.
- O caso `a<a<` é o mais lento porque cada `<` olha até 512 caracteres à frente. O custo continua linear.
- Sob ASan, por exemplo, as 50 000 linhas de C# levaram 381 ms e o outline 622 ms.

### Alocações

Release, com `AllocCounter`:

| Caso | Alocações |
|---|---|
| Estados das linhas: 4 800 de C#, 3 400 de Java | 0 |
| `foldDelta` das mesmas linhas | 0 |
| `LineHighlightCache` a percorrer a amostra de novo | 0 |
| Editor retido com cada amostra: 10 frames parados e depois de um scroll | 0 |
| `highlightLine`, linha de 1 600 spans | 9 |
| `highlightLine`, linha de 211 spans com nomes longos | 6 |

Nas duas linhas de `highlightLine`, as alocações vêm de o vetor de spans crescer.

### Suites

| Corrida | Resultado |
|---|---|
| Referência em `main`, antes de mexer (Release, backend fake, opções de `tools/check.sh`) | 88/88 |
| Release no fim, com o teste novo | 89/89 |
| ASan e UBSan, Debug em `/tmp/igui-g5-asan`, só os alvos do editor e da sintaxe | 9/9, sem relatórios |

O ASan correu `g5`, `symbols`, `g3_syntax`, `code_outline`, `code_editor`, `code_editor_keys`, `retained_idle` e os dois `g3_monkey`. Nenhum teste falhava já em `main`.

### Mutações

Cada teste novo falhou quando introduzi o defeito correspondente. O código foi reposto com `git checkout` depois de cada mutação.

| Mutação | Verificação que falhou |
|---|---|
| tipo errado num token | ficheiro `.kinds` |
| `var` sempre palavra-chave | `var` como nome |
| cache sem `endState` correto | edições |
| procura sem limite | tempos: razões ×4,28 e ×4,04 |
| spans fora da linha | ficheiros partidos |
| `endState` a alocar | alocações nos estados e na cache |
| editor a re-lexar em repouso | editor parado |
| propriedades ignoradas | outline |
| `reHighlightStale` parado na primeira linha | editor |
| `#region` sem dobra | verificações da dobra |
| buraco de interpolação mal fechado | tipos e formas |

A mutação de `reHighlightStale` só passou a falhar quando a verificação do editor começou a percorrer as linhas de baixo para cima. De cima para baixo, o callback das cores reparava os estados velhos e escondia o defeito.

## O que ficou de fora e porquê

- **Dobra em strings multi-linha.** `foldDelta` não tem estado. As chavetas dentro de strings multi-linha contam como código, como nas outras linguagens. Mudar isto exigiria alterar a interface comum.
- **Limites do estado num `int`:**
  - dois níveis de interpolação podem atravessar linhas;
  - o número de aspas do raw fica limitado a 6;
  - a profundidade do acessor satura em 3.

  Para lá disto, as cores podem falhar, mas o lexer não bloqueia nem sai da linha.
- **Palavras contextuais.** São uma heurística de uma linha. As palavras de LINQ só contam depois de `from … in`.
- **Genéricos.** A deteção fica numa linha, com 512 caracteres de procura. Por isso `f(a < b, c > d)` é lido como genérico.
- **Atributos.** Têm de fechar na mesma linha.
- **Nome de record.** Seguido de `(`, é pintado como `Function`.
- **Símbolos que o outline não mostra:**
  - campos, eventos, delegates e membros de enum;
  - funções locais dentro de lambdas;
  - métodos de classes anónimas de Java.
- **Tipos no outline.** Construtores e operadores usam `Method`. Records usam `Class` ou `Struct`.
- **`package` de Java.** É um namespace file-scoped que contém os imports e os tipos.
- **Editor imediato.** `Context::drawHighlightedLine` chama `CodeEditorState::highlightSpans` (`src/CodeEditorImmediate.cpp:1364`). Volta a analisar cada linha visível em cada frame e aloca um vetor de spans. Isto já acontecia com todas as linguagens e não foi mexido.

## A rever

- **Alterações à API:**
  - `TokenTypeCount` passou de 14 para 15, por causa de `CommentTag`. Paletas e tabelas externas indexadas por tipo precisam da entrada nova.
  - `SyntaxHighlighter::endState()` é virtual. A implementação por omissão chama `highlightLine`, por isso os highlighters existentes continuam a funcionar.
  - `JavaHighlighter::symbolSyntax()` devolve agora `Java` em vez de `Braces`.
  - `SymbolKind::Property` é novo.
- **`src/SyntaxManaged.cpp`.** É longo. As partes mais delicadas são o empacotamento do estado (`CsState`), `genericEnd` e a deteção de atributos.
- **Galeria.** A mudança no palco do editor também altera o que o macaco da G3 percorre. O macaco passou em Release e em ASan.
