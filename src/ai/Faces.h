#pragma once

#include "ai/Speech.h"
#include "core/Faces.h"
#include "media/VideoFrame.h"

#include <string>
#include <vector>

// Detección de caras con YuNet (OpenCV Zoo, licencia MIT) y su seguimiento a lo largo del video.
namespace movix::ai {

struct DetectedFace {
    float x = 0, y = 0, width = 0, height = 0; // centro y tamaño en fracciones de la imagen
    float score = 0;                           // confianza (0..1)
};

// Caras de un fotograma con al menos `threshold` de confianza. La imagen se analiza con su lado
// mayor en 960 píxeles como mucho.
bool detectFaces(const std::string& modelPath, const media::VideoFrame& frame, float threshold, std::vector<DetectedFace>& faces,
                 std::string* error = nullptr);

// Une las detecciones de fotogramas sucesivos en recorridos. Una detección dudosa solo cuenta si
// continúa una cara vista con claridad (`sure`) en algún momento.
class FaceTracker {
public:
    explicit FaceTracker(float sure = 0.6f) : m_sure(sure) {}
    void add(TimeUs time, const std::vector<DetectedFace>& faces); // en orden
    std::vector<core::FaceTrack> tracks() const;                   // por orden de aparición

private:
    struct Track {
        core::FaceTrack path;
        float best = 0;
    };
    float m_sure;
    std::vector<Track> m_tracks;
};

// Analiza el tramo [from, to) del medio (to <= from: hasta el final).
bool analyzeFaces(const std::string& modelPath, const std::string& mediaPath, TimeUs from, TimeUs to, core::FaceData& out,
                  std::string* error = nullptr, const ProgressFn& progress = {}, const CancelFn& cancel = {});
// Las caras de una imagen fija (cada una, un recorrido de una sola clave en el instante 0).
bool analyzeStillFaces(const std::string& modelPath, const std::string& imagePath, core::FaceData& out, std::string* error = nullptr);

} // namespace movix::ai
