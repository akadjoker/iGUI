# G2 — Registo

- Ramo `g2-retida` criado a partir de `main` em `60926d2`.
- Compilação em `build`, com o checkout vizinho de `containers` no commit `5aed7c2` indicado por `main`.
- Modelos e vistas: o primeiro teste reproduziu nove falhas no comportamento anterior. As verificações novas e a suite das grelhas passaram em Release depois da correção.
- Ações e atalhos: o teste falhou com o menu fechado. Passou depois da correção, incluindo a ação partilhada, a precedência do foco e o diagnóstico único de um conflito. As duas suites de menus passaram.
- Foco do teclado: as pegas dos três divisores (Splitter, DockPanel, gui.splitter) entram no Tab; Enter/Espaço recolhem e reabrem, as setas redimensionam 8 px, a pega com foco pinta com a cor de foco. `KeyCode::Space` adicionado e ligado no SDL e no raylib. `WidgetApp::setTabOrder(a, b)` com cadeias, rejeição de ciclos e limpeza ao apagar widgets. O teste `igui_original_widgets` (modelos) corrigido para olhar para `modelChanged`, que é a ligação que as vistas usam agora.
