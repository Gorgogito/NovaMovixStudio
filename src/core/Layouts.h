#pragma once

#include <string>
#include <vector>

namespace movix::core {

// Celda de una pantalla dividida, en fracciones del lienzo.
struct LayoutCell {
    double x = 0.0;
    double y = 0.0;
    double width = 1.0;
    double height = 1.0;
    bool operator==(const LayoutCell&) const = default;
};

// Disposición de varios videos a la vez. Las celdas van de abajo arriba: la primera queda en la
// pista más baja (la que se ve debajo cuando se solapan, como en imagen sobre imagen).
struct SplitLayout {
    std::string id;
    std::string name;
    std::string category;
    std::vector<LayoutCell> cells;
};

const std::vector<SplitLayout>& splitLayouts();
const SplitLayout* findSplitLayout(const std::string& id);

} // namespace movix::core
