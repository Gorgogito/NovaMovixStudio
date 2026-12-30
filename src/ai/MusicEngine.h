#pragma once

#include "ai/ToolEngine.h"

#include <optional>

namespace movix::ai {

struct MusicRequest {
    QString description;  // en inglés: el modelo casi no entiende otros idiomas
    double seconds = 60;  // kMusicMinSeconds..kMusicMaxSeconds
    int count = 1;        // propuestas distintas, 1..3
    qint64 seed = -1;     // -1 = al azar
};

inline constexpr double kMusicMinSeconds = 10;
inline constexpr double kMusicMaxSeconds = 300;

// Avance (0..1) según lo que va contando el programa por su salida de diagnóstico.
class MusicProgress {
public:
    MusicProgress(double seconds, int count)
        : m_steps(seconds * 25.0), m_count(count)
    {
    }
    double read(const QString& line);

private:
    double m_steps;
    int m_count;
    int m_songs = 0;
    int m_audios = 0;
    double m_value = 0.0;
};

// Crea música instrumental con ACE Music v1 Flash. Lo ejecuta un programa aparte (movix-music, de
// acemusic.cpp), que carga los modelos de uno en uno y libera la tarjeta gráfica al terminar.
class MusicEngine : public ToolEngine {
    Q_OBJECT
public:
    explicit MusicEngine(QObject* parent = nullptr);

    // Las pistas (.wav) quedan en `folder`. Termina con finished() o failed().
    void generate(const MusicRequest& request, const QString& folder);

protected:
    double read(const QString& line) override { return m_progress->read(line); }
    QStringList results(const QTemporaryDir& work) const override;
    QString message(bool started, bool noMemory) const override;

private:
    std::optional<MusicProgress> m_progress;
};

} // namespace movix::ai
