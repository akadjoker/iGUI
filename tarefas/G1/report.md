# G1 — Painéis recolhíveis

O `Splitter` retido, as divisões do `DockPanel` e o `Context::splitter` imediato partilham a geometria, o desenho dos três pontos, a deteção da pega e a regra de recolha abaixo de metade do mínimo. A barra mantém a espessura à margem quando o painel ocupa zero píxeis. Um clique nos pontos ou um duplo clique na barra alterna o estado. Depois de recolher, toda a barra aceita o clique de reabertura e pode ser arrastada para fora da margem.

## API e persistência

- No `Splitter` retido, `setCollapsible(index, true)` ativa a função por filho. Se ambos estiverem ativos, o clique nos pontos escolhe o lado com a menor proporção e dá prioridade ao primeiro em caso de empate. `collapsedChanged(index, bool)` comunica a alteração. O `WidgetSerializer` guarda a opção, o lado recolhido e a medida a repor.
- No `DockPanel`, `setCollapsible("Tools", true)` escolhe, a partir do separador indicado, a divisão mais próxima cujo lado exterior o contém. `collapsedChanged(index, bool)` usa o índice do lado nessa divisão. `saveLayout()` e `restoreLayout()` guardam a opção, o lado exterior, o estado e a medida a repor. Os layouts antigos continuam a carregar. Numa divisão antiga, o lado exterior é deduzido pela proporção guardada.
- No modo imediato, a sobrecarga recebe `bool& collapsed` a seguir a `float& value` e usa `SplitterSide::First` por omissão. O `Context` guarda o estado por ID. A primeira chamada recebe os valores iniciais e as seguintes devolvem a posição visível e o estado pretendido. `isItemToggledOpen()` identifica o fotograma em que o estado mudou.
- A abertura e o fecho por clique animam durante 120 ms. Para aplicar a posição imediatamente, definir `theme.layout.splitAnimationSeconds = 0` no modo retido ou `theme.splitAnimationSeconds = 0` no imediato. O arrasto acompanha a posição do rato. Os pontos usam as cores normal e de passagem do rato do tema.

## Exemplo

A cena **Collapsible Panels** da galeria inclui Tools à esquerda, Canvas ao centro e Timeline em baixo. Tools e Timeline estão configurados para recolher. Com a galeria SDL2 compilada, a cena abre diretamente com `./build/igui_sdl2_original_widgets_demo collapsible`.

## Verificação

- A compilação Release com SDL2 e Raylib e os 56 testes CTest passaram. O teste `igui_splitters` passou também com AddressSanitizer e UndefinedBehaviorSanitizer.
- O teste cobre clique e duplo clique, arrasto de ambos os lados do limiar, reabertura a partir de zero, teclado no painel retido, divisões aninhadas, animação e persistência. Verifica a reposição da medida em píxeis mesmo quando a área mudou de tamanho enquanto o painel estava fechado.
- O `AllocCounter` registou zero alocações por fotograma em repouso e durante o arrasto nos três divisores, depois de aquecer os buffers. A rasterização confirma três pontos e distingue o estado de passagem do rato nos cinco temas retidos e nos quatro imediatos.
- A galeria SDL2 foi verificada sob Xvfb com cliques nos dois puxadores e comparação das posições das barras antes e depois de reabrir.
- Foi usado o checkout vizinho de `containers` no commit `5aed7c2` referenciado por `main`. A alteração local que já existia no submódulo não entrou nos commits.

A atualização do animator fica no passo separado previsto na tarefa.
