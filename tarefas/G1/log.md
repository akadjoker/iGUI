# G1 — Registo

- Ramo `g1-recolher` criado a partir de `main` em `72092ad`.
- A cópia local de `third_party/containers` estava noutro commit. A compilação usa o checkout vizinho de `containers`, no commit referenciado por `main` (`5aed7c2`), sem alterar o submódulo local.
- Implementação dos três divisores no commit `47d8878`, publicado em `origin/g1-recolher`.
- Compilação Release e 56 testes CTest com sucesso. O teste G1 passou também com AddressSanitizer e UndefinedBehaviorSanitizer.
- Na galeria SDL2 sob Xvfb, os cliques nos dois puxadores recolheram Tools e Timeline até às respetivas margens e repuseram as dimensões medidas antes dos cliques.
