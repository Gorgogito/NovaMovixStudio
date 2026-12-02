#include "ai/Spelling.h"

#include <hunspell.hxx>

#include <QDir>
#include <QFileInfo>

namespace movix::ai {

struct Speller::Impl {
    std::unique_ptr<Hunspell> hunspell;
};

Speller::Speller() : m_impl(std::make_unique<Impl>()) {}

Speller::~Speller() = default;

bool Speller::load(const QString& affPath, const QString& dicPath, QString* error)
{
    m_impl->hunspell.reset();
    for (const QString& path : {affPath, dicPath})
        if (!QFileInfo::exists(path)) {
            if (error)
                *error = QStringLiteral("Falta el archivo del diccionario: ") + path;
            return false;
        }
    // En Windows, Hunspell solo abre rutas con caracteres no ASCII si llevan el prefijo de rutas largas.
    auto native = [](const QString& path) {
        QString p = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
#ifdef _WIN32
        if (!p.startsWith(QStringLiteral("\\\\?\\")))
            p = QStringLiteral("\\\\?\\") + p;
#endif
        return p.toUtf8().toStdString();
    };
    try {
        m_impl->hunspell = std::make_unique<Hunspell>(native(affPath).c_str(), native(dicPath).c_str());
    } catch (const std::exception& e) {
        if (error)
            *error = QString::fromUtf8(e.what());
        return false;
    }
    return true;
}

bool Speller::loaded() const
{
    return m_impl->hunspell != nullptr;
}

bool Speller::correct(const QString& word) const
{
    return !m_impl->hunspell || m_impl->hunspell->spell(word.toStdString());
}

QStringList Speller::suggest(const QString& word, int max) const
{
    QStringList out;
    if (!m_impl->hunspell)
        return out;
    for (const std::string& s : m_impl->hunspell->suggest(word.toStdString())) {
        const QString text = QString::fromUtf8(s.data(), qsizetype(s.size()));
        if (!text.contains(QLatin1Char(' ')) && text != word && !out.contains(text))
            out.append(text);
        if (out.size() >= max)
            break;
    }
    return out;
}

void Speller::addWord(const QString& word)
{
    if (m_impl->hunspell)
        m_impl->hunspell->add(word.toStdString());
}

std::vector<Misspelling> findMisspellings(const Speller& speller, const QString& text)
{
    std::vector<Misspelling> out;
    const qsizetype n = text.size();
    qsizetype i = 0;
    auto isLetter = [&](qsizetype k) { return text[k].isLetter() || text[k].category() == QChar::Mark_NonSpacing; };
    while (i < n) {
        if (!isLetter(i)) {
            ++i;
            continue;
        }
        qsizetype j = i;
        bool digits = false;
        // Una palabra: letras, con apóstrofos entre ellas (don't, l'amour).
        while (j < n && (isLetter(j) || ((text[j] == QLatin1Char('\'') || text[j] == QChar(0x2019)) && j + 1 < n && isLetter(j + 1) && j > i)))
            ++j;
        // Pegada a números (3D, mp4, 2a): no se revisa.
        if ((i > 0 && text[i - 1].isDigit()) || (j < n && text[j].isDigit()))
            digits = true;
        QString word = text.mid(i, j - i);
        word.replace(QChar(0x2019), QLatin1Char('\''));
        bool upper = true;
        for (const QChar c : word)
            if (c.isLetter() && !c.isUpper())
                upper = false;
        if (!digits && word.size() > 1 && !upper && !speller.correct(word))
            out.push_back({int(i), int(j - i), text.mid(i, j - i)});
        i = j;
    }
    return out;
}

} // namespace movix::ai
