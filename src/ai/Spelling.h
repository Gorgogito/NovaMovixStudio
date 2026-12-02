#pragma once

#include <QString>
#include <QStringList>

#include <memory>
#include <string>
#include <vector>

// Corrección ortográfica con Hunspell y los diccionarios de LibreOffice (se descargan como los
// modelos). No usa IA: marca las palabras que no están en el diccionario y propone cambios.
namespace movix::ai {

class Speller {
public:
    Speller();
    ~Speller();
    Speller(const Speller&) = delete;
    Speller& operator=(const Speller&) = delete;

    // Carga el diccionario (`dic`) y sus reglas (`aff`), en UTF-8.
    bool load(const QString& affPath, const QString& dicPath, QString* error = nullptr);
    bool loaded() const;
    bool correct(const QString& word) const;
    // Hasta `max` propuestas de una sola palabra, de la más a la menos probable.
    QStringList suggest(const QString& word, int max = 5) const;
    // Palabras que la persona da por buenas (no se guardan: lo hace quien llama).
    void addWord(const QString& word);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

struct Misspelling {
    int start = 0;  // posición en el texto (unidades de QString)
    int length = 0;
    QString word;
};

// Palabras del texto que el diccionario no conoce. Se saltan las siglas (todo en mayúsculas), las
// letras sueltas y lo que lleva números.
std::vector<Misspelling> findMisspellings(const Speller& speller, const QString& text);

} // namespace movix::ai
