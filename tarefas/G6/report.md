# G6 · ZenApp

## Aplicação de diagnóstico de texto

O executável de Release fica em `build-bench/igui_zen_text_input` nesta sessão. O modo retido tem separadores para os campos, os editores, as células, a consola e os diálogos. O botão **Load long sample** coloca um texto comprido no campo e posiciona o cursor no fim. O rodapé mostra o tempo entre o início do processamento da janela e a apresentação de um frame que recebeu texto. **Reset timings** reinicia a contagem.

```sh
./build-bench/igui_zen_text_input
./build-bench/igui_zen_text_input --immediate
./build-bench/igui_zen_text_input --software
```

`--immediate` abre `inputText`, `inputTextMultiline` e o editor de código imediato, com a mesma medição no rodapé. `--software` também pode ser combinado com `--immediate`. Os dois modos abriram e fecharam com sucesso no fake em software e no Xvfb em software e OpenGL. [Modo retido](text-input-retained-x11-gl.png) · [Modo imediato](text-input-immediate-x11-gl.png)

A fonte de origem mostra alguns caracteres japoneses do exemplo como pontos de interrogação. O teste verifica o UTF-8 no valor do campo, independentemente dos glifos disponíveis.

## Correções e testes

- `ZenDriver` usa a fila de `window_inject_*` para verificar cliques, clique duplo, roda, teclas, texto entre frames e largadas com vários caminhos UTF-8. O teste confirma as ações partilhadas, os âmbitos de janela e de foco e a precedência do texto sobre um atalho de uma tecla imprimível num campo de edição.
- O driver confirma edição por grafema, undo e redo nos três campos, Tab nos três tipos de divisor, ordem de Tab personalizada no modo retido e restauro de painéis escondidos.
- O adaptador inicia e termina a entrada de texto por janela. `TextInput`, `TextEdit`, `inputText` e `inputTextMultiline` fornecem a posição do cursor. Os testes cobrem composição sublinhada, confirmação, cancelamento e mudança de foco. O teste de `TextEdit` posiciona o cursor numa linha quebrada e verifica o efeito do scroll.
- O driver passa pelos diálogos de abrir, guardar, substituir, escolher pasta, cancelar e fechar, usando um diretório temporário. Testa a roda, as teclas e o rato no calendário e no combo da grelha de propriedades, a seleção de cor pelo rato e o fecho por Escape e por clique fora.
- O `DockPanel` foi exercitado com largadas nos quatro lados e no centro, alternância entre os separadores resultantes e restauro do layout de cada caso.
- O atlas antigo desenha os sete ícones de `MarkIn` a `Eyedropper`. O teste de raster verifica cada célula em vários tamanhos. O macaco repete as reproduções de um evento para o editor, a timeline e a grelha de propriedades junto das sementes anteriores.
- Os exemplos de widgets, janelas e gráficos têm capturas em fake/software e Xvfb/software e OpenGL neste diretório. A libertação de texturas no ZenApp resolveu a fuga encontrada na galeria em software.

## Validação e limites

- O Release fake passou a suite completa com 74 testes executados e três testes OpenGL saltados. A referência inicial tinha uma falha no antigo `igui_zen_idle` em modo fake, que tentava usar XTEST. O teste passou a ficar disponível apenas com o backend X11 e a proteção de Xvfb.
- No Release fake, os 64 frames de escrita em `TextInput` com 4 224 bytes no fim renderizaram o carácter no primeiro frame. A execução com a suite em paralelo registou 2,49 ms de média e 5,09 ms de máximo. O `AllocCounter` também confirma zero pedidos ao heap em 32 frames em repouso. As medições comparam execuções locais e variam com o backend e a carga da máquina.
- A configuração Release X11 passou os oito testes do driver, diálogos, entrada XTEST, repouso e proteção de ecrã. O mesmo caso de escrita registou 2,88 ms de média e 5,29 ms de máximo no Xvfb em software. No build Debug com ASan/UBSan, o driver registou 21,91 ms de média e 28,13 ms de máximo.
- A composição de teste atravessa o handler de ZenApp com um `EVENT_TEXT_EDIT` construído pelo teste. Para a injetar pela fila de zen_plataform seria necessária uma operação de injeção de pre-edit nessa biblioteca. O teste não verifica a janela de candidatos de um IME externo. O backend raylib continua sem eventos de composição.
- Os editores de célula, `SearchBar` e `ConsoleWidget` ativam a entrada de texto mas ainda usam o retângulo do próprio widget para a posição do candidato. Os modos auxiliares, como a procura do editor de código, ainda precisam de verificação específica.
- O `DockPanel` atual procura o destino na sua própria árvore de painéis. A transferência para uma janela nativa diferente e a largada diretamente na barra de separadores carecem de um caminho próprio.
- Os casos do [inventário de cobertura da G3](../G3/uncovered_after.txt) fora dos percursos acima continuam por verificar neste adaptador. A G6 verifica o comportamento pelo loop da aplicação e não recalculou as percentagens por função.
