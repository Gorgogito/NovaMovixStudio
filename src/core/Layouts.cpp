#include "core/Layouts.h"

#include <algorithm>

namespace movix::core {

namespace {

// `columns` × `rows` celdas iguales, por filas.
std::vector<LayoutCell> grid(int columns, int rows)
{
    std::vector<LayoutCell> cells;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < columns; ++c)
            cells.push_back({double(c) / columns, double(r) / rows, 1.0 / columns, 1.0 / rows});
    return cells;
}

std::vector<SplitLayout> build()
{
    const double third = 1.0 / 3.0;
    const char *even = "Iguales", *main = "Una principal", *inset = "Imagen sobre imagen";
    std::vector<SplitLayout> list{
        {"columnas2", "Dos columnas", even, grid(2, 1)},
        {"filas2", "Dos filas", even, grid(1, 2)},
        {"columnas3", "Tres columnas", even, grid(3, 1)},
        {"filas3", "Tres filas", even, grid(1, 3)},
        {"cuadricula4", "Cuadrícula 2 × 2", even, grid(2, 2)},
        {"cuadricula6", "Cuadrícula 3 × 2", even, grid(3, 2)},
        {"cuadricula9", "Cuadrícula 3 × 3", even, grid(3, 3)},
        {"ancha-izquierda", "Ancha a la izquierda", main, {{0, 0, 2 * third, 1}, {2 * third, 0, third, 1}}},
        {"ancha-derecha", "Ancha a la derecha", main, {{third, 0, 2 * third, 1}, {0, 0, third, 1}}},
        {"principal-izquierda", "Principal y dos a la derecha", main,
         {{0, 0, 2 * third, 1}, {2 * third, 0, third, 0.5}, {2 * third, 0.5, third, 0.5}}},
        {"principal-derecha", "Principal y dos a la izquierda", main,
         {{third, 0, 2 * third, 1}, {0, 0, third, 0.5}, {0, 0.5, third, 0.5}}},
        {"principal-arriba", "Principal y tres debajo", main,
         {{0, 0, 1, 2 * third}, {0, 2 * third, third, third}, {third, 2 * third, third, third},
          {2 * third, 2 * third, third, third}}},
        {"principal-abajo", "Dos arriba y principal", main, {{0, 0.5, 1, 0.5}, {0, 0, 0.5, 0.5}, {0.5, 0, 0.5, 0.5}}},
        {"pip-abajo-derecha", "Recuadro abajo a la derecha", inset, {{0, 0, 1, 1}, {0.66, 0.64, 0.3, 0.3}}},
        {"pip-abajo-izquierda", "Recuadro abajo a la izquierda", inset, {{0, 0, 1, 1}, {0.04, 0.64, 0.3, 0.3}}},
        {"pip-arriba-derecha", "Recuadro arriba a la derecha", inset, {{0, 0, 1, 1}, {0.66, 0.06, 0.3, 0.3}}},
        {"pip-arriba-izquierda", "Recuadro arriba a la izquierda", inset, {{0, 0, 1, 1}, {0.04, 0.06, 0.3, 0.3}}},
        {"pip-doble", "Dos recuadros", inset, {{0, 0, 1, 1}, {0.04, 0.64, 0.3, 0.3}, {0.66, 0.64, 0.3, 0.3}}},
    };
    return list;
}

} // namespace

const std::vector<SplitLayout>& splitLayouts()
{
    static const std::vector<SplitLayout> list = build();
    return list;
}

const SplitLayout* findSplitLayout(const std::string& id)
{
    const auto& list = splitLayouts();
    const auto it = std::find_if(list.begin(), list.end(), [&](const SplitLayout& l) { return l.id == id; });
    return it == list.end() ? nullptr : &*it;
}

} // namespace movix::core
