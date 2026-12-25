#pragma once

#include "Gallery.hpp"

// O lado do ImGui: o demo window verdadeiro, o mesmo que o botão "Demo Window" do
// imgui_demo.cpp mostra.
namespace imgui_gallery
{

// O ShowDemoWindow(), com o painel de números numa faixa fixa no topo do painel
// (o ImGui não desenha nada fora de uma janela, e assim os dois lados mostram os
// números no mesmo sítio). Devolve o que o demo submeteu.
gallery::FrameStats draw();

void reset();

// Abrem no demo as secções que o espelho abre (o --open-all, o --open e o --only):
// só o nível que o espelho também tem, os nós de dentro de cada uma ficam fechados.
void openAllSections();
void openSection(const char* name);

} // namespace imgui_gallery
