# G6

- Criei o ramo `g6-zenapp` a partir de `main` e confirmei o mínimo `de50186` de zen_plataform. Reutilizei `build-bench` para Release com o backend fake e `build` para X11 com ASan, UBSan e LSan.
- Na primeira execução de referência, o teste antigo `igui_zen_idle` passou a proteção de ecrã em modo fake e enviou um movimento de rato por XTEST para o `DISPLAY` herdado. Retirei os testes XTEST da configuração fake e removi as variáveis da sessão gráfica das execuções seguintes.
- Fiz passar o driver de entrada manual, edição retida e imediata, divisores, largadas, diálogos e popups no backend fake e no Xvfb. A composição de teste entra pelo mesmo handler que recebe os eventos de zen_plataform.
- A galeria revelou uma fuga de uma textura no rasterizador de software. O ZenApp passou a libertar as texturas carregadas pelo serviço do WidgetApp ainda vivas no fecho. A nova captura da galeria em software terminou sem relatório do sanitizador.
- Acrescentei o teste de escrita em campo longo e reduzi o trabalho de medição por frame em `TextInput` e `TextEdit`. O macaco passou a repetir os três casos de alocação da G3 com reproduções de um evento.
- Criei o alvo `igui_zen_text_input` com os controlos de escrita retidos e um modo imediato. Executei os dois modos em fake e em Xvfb com os rasterizadores de software e OpenGL.
- Voltei a configurar `build-bench` para Release X11 para medir o percurso nativo sem sanitizadores. Os oito testes Zen focados passaram. A pedido do utilizador, abri a aplicação Release na sessão gráfica para ensaio manual.
