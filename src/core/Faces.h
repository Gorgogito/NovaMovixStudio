#pragma once

#include "media/Time.h"

#include <memory>
#include <string>
#include <vector>

// Caras que se ocultan con un mosaico: dónde está cada una en el medio, según un análisis, y cómo
// se pixelan en un clip.
namespace movix::core {

// Posición de una cara en un instante del medio: centro y tamaño en fracciones de la imagen.
struct FaceKey {
    TimeUs time = 0;
    float x = 0.5f, y = 0.5f, width = 0.1f, height = 0.1f;
    bool operator==(const FaceKey&) const = default;
};

// Una cara seguida a lo largo del tiempo (claves ordenadas).
struct FaceTrack {
    std::vector<FaceKey> keys;
    bool operator==(const FaceTrack&) const = default;
};

// Resultado del análisis de un tramo [from, to) del medio.
struct FaceData {
    TimeUs from = 0;
    TimeUs to = 0;
    std::vector<FaceTrack> tracks;
    bool operator==(const FaceData&) const = default;
};

// Compartido e inmutable, comparado por contenido (las instantáneas del historial no lo copian).
struct FaceDataRef : std::shared_ptr<const FaceData> {
    using std::shared_ptr<const FaceData>::shared_ptr;
    FaceDataRef(std::shared_ptr<const FaceData> p) : std::shared_ptr<const FaceData>(std::move(p)) {}
    bool operator==(const FaceDataRef& o) const { return get() == o.get() || (get() && o.get() && *get() == *o.get()); }
};

// Qué se hace con las caras detectadas: taparlas con un mosaico o retocar su piel.
enum class FaceMode { Pixelate, Retouch };

// Pixelado de caras de un clip (o su retoque: mismo análisis, otro tratamiento).
struct FaceBlur {
    FaceDataRef data;
    FaceMode mode = FaceMode::Pixelate;
    double smooth = 0.6; // retoque: suavizado de la piel (0..1)
    double shine = 0.5;  // retoque: reducción de brillos (0..1)
    // Mapa de piel (video en grises: la luma es cuánto es piel) hecho con IA; vacío = se adivina por el color.
    std::string skinPath;
    TimeUs skinStart = 0; // instante del medio del primer fotograma del mapa
    std::vector<int> excluded; // caras (índices de data->tracks) que no se tapan
    int blocks = 7;            // cuadros del mosaico a lo ancho de la cara (menos = más oculta)
    double margin = 0.3;       // cuánto más grande que la cara es la zona tapada
    bool enabled = true;
    // ¿Se analizó todo el tramo [from, to] del medio?
    bool covers(TimeUs from, TimeUs to) const;
    bool operator==(const FaceBlur&) const = default;
};

inline constexpr int kMinFaceBlocks = 3, kMaxFaceBlocks = 24;
// Una cara se tapa también un instante antes de detectarse y después de perderse.
inline constexpr TimeUs kFaceSlack = 200'000;

// Zona (óvalo) que se pixela: centro y tamaño en fracciones de la imagen.
struct FaceRegion {
    float x = 0.5f, y = 0.5f, width = 0.1f, height = 0.1f;
    bool operator==(const FaceRegion&) const = default;
};

// Las zonas que hay que tapar en el instante `time` del medio, ya con el margen.
std::vector<FaceRegion> facesAt(const FaceBlur& blur, TimeUs time);

} // namespace movix::core
