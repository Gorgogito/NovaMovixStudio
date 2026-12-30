#pragma once

#include "ai/ToolEngine.h"

#include <vector>

namespace movix::ai {

struct SoundRequest {
    QString description;  // en inglés (o chino): el modelo no entiende otros idiomas
    double seconds = 5;   // kSoundMinSeconds..kSoundMaxSeconds
    int count = 1;        // propuestas distintas, 1..3
    int steps = 30;       // 10..100; con 30 suena casi igual que con 100 y tarda un tercio
    qint64 seed = -1;     // -1 = al azar
};

inline constexpr double kSoundMinSeconds = 1;
inline constexpr double kSoundMaxSeconds = 30;

// Deja el sonido listo para usar: quita los graves que no se oyen, iguala el pico a -3 dB (sin subir más
// de 18 dB) y suaviza los bordes, porque el modelo crea 30 s y se recorta lo pedido. False si no hay sonido.
bool polishSound(std::vector<float>& samples, int sampleRate);

// Crea efectos de sonido con MOSS-SoundEffect v2. Lo ejecuta un programa aparte (movix-sound, de
// audio.cpp), que libera la tarjeta gráfica al terminar.
class SoundEngine : public ToolEngine {
    Q_OBJECT
public:
    explicit SoundEngine(QObject* parent = nullptr);

    // Los sonidos (.wav, 48 kHz mono) quedan en `folder`. Termina con finished() o failed().
    void generate(const SoundRequest& request, const QString& folder);

protected:
    double read(const QString& line) override;
    QStringList results(const QTemporaryDir& work) const override;
    bool save(const QString& from, const QString& to) const override;
    QString message(bool started, bool noMemory) const override;

private:
    int m_count = 1;
    int m_done = 0; // propuestas acabadas
    double m_value = 0;
};

} // namespace movix::ai
