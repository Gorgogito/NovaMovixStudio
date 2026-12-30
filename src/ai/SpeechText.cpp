#include "ai/SpeechText.h"

#include <QRegularExpression>

#include <algorithm>
#include <vector>

namespace movix::ai {

namespace {

// 0..999; `shortOne`: "un" en lugar de "uno" (delante de mil, millones).
QString hundreds(int n, bool shortOne)
{
    static const char* const units[] = {"cero", "uno", "dos", "tres", "cuatro", "cinco", "seis", "siete", "ocho", "nueve", "diez",
                                        "once", "doce", "trece", "catorce", "quince", "dieciséis", "diecisiete", "dieciocho",
                                        "diecinueve", "veinte", "veintiuno", "veintidós", "veintitrés", "veinticuatro", "veinticinco",
                                        "veintiséis", "veintisiete", "veintiocho", "veintinueve"};
    static const char* const tens[] = {"", "", "", "treinta", "cuarenta", "cincuenta", "sesenta", "setenta", "ochenta", "noventa"};
    static const char* const cents[] = {"", "ciento", "doscientos", "trescientos", "cuatrocientos", "quinientos", "seiscientos",
                                        "setecientos", "ochocientos", "novecientos"};
    if (n == 100)
        return QStringLiteral("cien");
    QStringList words;
    if (n >= 100)
        words << QString::fromUtf8(cents[n / 100]);
    const int rest = n % 100;
    if (rest == 0 && n > 0)
        return words.join(QLatin1Char(' '));
    if (shortOne && rest == 21)
        words << QStringLiteral("veintiún");
    else if (shortOne && rest % 10 == 1 && rest != 11)
        words << (rest > 1 ? QString::fromUtf8(tens[rest / 10]) + QStringLiteral(" y un") : QStringLiteral("un"));
    else if (rest < 30)
        words << QString::fromUtf8(units[rest]);
    else
        words << QString::fromUtf8(tens[rest / 10]) + (rest % 10 ? QStringLiteral(" y ") + QString::fromUtf8(units[rest % 10]) : QString());
    return words.join(QLatin1Char(' '));
}

QString digitByDigit(const QString& digits)
{
    QStringList words;
    for (const QChar c : digits)
        words << hundreds(c.digitValue(), false);
    return words.join(QLatin1Char(' '));
}

QString integerWords(const QString& digits)
{
    if (digits.size() > 12 || (digits.size() > 1 && digits[0] == QLatin1Char('0')))
        return digitByDigit(digits);
    return spanishNumber(digits.toLongLong());
}

// Solo letras sin tilde, en minúsculas.
QString bare(const QString& text)
{
    QString out;
    for (const QChar c : spellNumbers(text).toLower().normalized(QString::NormalizationForm_D))
        if (c.isLetter())
            out += c;
    return out;
}

// Corta `text` por el último separador que deje el trozo dentro del límite.
void splitLong(QString text, int maxChars, QStringList& out)
{
    while (text.size() > maxChars) {
        int cut = -1;
        for (const QString& marks : {QStringLiteral(";:"), QStringLiteral(","), QStringLiteral(" ")}) {
            for (int i = maxChars - 1; i >= maxChars / 3; --i)
                if (marks.contains(text[i]) && (i + 1 >= text.size() || text[i + 1].isSpace() || text[i].isSpace())) {
                    cut = i;
                    break;
                }
            if (cut > 0)
                break;
        }
        if (cut <= 0)
            break; // una sola palabra enorme
        out << text.left(cut + 1).trimmed();
        text = text.mid(cut + 1).trimmed();
    }
    if (!text.isEmpty())
        out << text;
}

} // namespace

QString spanishNumber(qint64 n)
{
    if (n < 0)
        return QStringLiteral("menos ") + spanishNumber(-n);
    if (n < 1000)
        return hundreds(int(n), false);
    // Grupos de seis cifras: millones y resto; cada uno, miles y unidades.
    auto thousands = [](qint64 v, bool shortOne) {
        QStringList words;
        if (v >= 1000)
            words << (v / 1000 == 1 ? QStringLiteral("mil") : hundreds(int(v / 1000), true) + QStringLiteral(" mil"));
        if (v % 1000)
            words << hundreds(int(v % 1000), shortOne);
        return words.join(QLatin1Char(' '));
    };
    QStringList words;
    const qint64 millions = n / 1'000'000;
    if (millions)
        words << (millions == 1 ? QStringLiteral("un millón") : thousands(millions, true) + QStringLiteral(" millones"));
    if (n % 1'000'000)
        words << thousands(n % 1'000'000, false);
    return words.join(QLatin1Char(' '));
}

QString spellNumbers(const QString& text)
{
    // moneda? · miles agrupados o cifras · decimales? · %?
    static const QRegularExpression number(QStringLiteral(
        R"((S/\.?\s*)?(?<![\p{L}\d])(\d{1,3}(?:([.,])\d{3})(?:\3\d{3})*(?!\d)|\d+)(?:([.,])(\d{1,4})(?!\d))?(\s*%)?)"));
    QString out;
    qsizetype last = 0;
    auto it = number.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out += text.mid(last, m.capturedStart() - last);
        QString digits = m.captured(2);
        digits.remove(QLatin1Char('.')).remove(QLatin1Char(','));
        QString words = integerWords(digits);
        if (const QString decimals = m.captured(5); !decimals.isEmpty())
            words += (m.captured(4) == QLatin1String(",") ? QStringLiteral(" coma ") : QStringLiteral(" punto ")) + integerWords(decimals);
        if (!m.captured(1).isEmpty())
            words += words == QLatin1String("uno") ? QStringLiteral(" sol") : QStringLiteral(" soles");
        if (!m.captured(6).isEmpty())
            words += QStringLiteral(" por ciento");
        out += words;
        last = m.capturedEnd();
        // "4K", "2x": la letra pegada se separa.
        if (last < text.size() && text[last].isLetter())
            out += QLatin1Char(' ');
    }
    return out + text.mid(last);
}

QStringList splitForSpeech(const QString& text, int maxChars)
{
    QStringList out;
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        QStringList sentences;
        QString current;
        for (int i = 0; i < line.size(); ++i) {
            current += line[i];
            const bool mark = QStringLiteral(".!?…").contains(line[i]);
            if (mark && (i + 1 == line.size() || line[i + 1].isSpace())) {
                sentences << current.trimmed();
                current.clear();
            }
        }
        if (!current.trimmed().isEmpty())
            sentences << current.trimmed();
        // Las frases cortas se juntan: el modelo se equivoca más con dos o tres palabras sueltas.
        QString joined;
        for (const QString& s : sentences) {
            if (!joined.isEmpty() && joined.size() + 1 + s.size() > maxChars) {
                splitLong(joined, maxChars, out);
                joined.clear();
            }
            joined += (joined.isEmpty() ? QString() : QStringLiteral(" ")) + s;
        }
        splitLong(joined, maxChars, out);
    }
    out.removeIf([](const QString& s) { return std::none_of(s.begin(), s.end(), [](QChar c) { return c.isLetterOrNumber(); }); });
    return out;
}

double speechDifference(const QString& expected, const QString& heard)
{
    const QString a = bare(expected), b = bare(heard);
    if (a.isEmpty())
        return b.isEmpty() ? 0.0 : 1.0;
    std::vector<int> row(size_t(b.size()) + 1);
    for (size_t j = 0; j < row.size(); ++j)
        row[j] = int(j);
    for (int i = 1; i <= a.size(); ++i) {
        int diagonal = row[0];
        row[0] = i;
        for (int j = 1; j <= b.size(); ++j) {
            const int up = row[size_t(j)];
            row[size_t(j)] = std::min({up + 1, row[size_t(j) - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diagonal = up;
        }
    }
    return std::min(1.0, double(row.back()) / double(a.size()));
}

} // namespace movix::ai
