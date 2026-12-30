#pragma once

#include <QString>
#include <QStringList>

// Preparar un texto en español para leerlo en voz alta con una voz imitada y comprobar, con lo que
// oye Whisper, que se leyó entero.
namespace movix::ai {

// Un entero en palabras ("3850" → "tres mil ochocientos cincuenta"), hasta 999 999 999 999.
QString spanishNumber(qint64 n);
// Cambia los números del texto por palabras: miles con punto o coma ("3.850"), decimales, "%" y
// el sol peruano ("S/ 120"). Los de más de 12 cifras o con ceros delante se leen cifra a cifra.
QString spellNumbers(const QString& text);
// Trozos que se generan por separado: por frases, juntando las muy cortas y cortando las largas por
// comas (o por palabras) para que ninguno pase de `maxChars` si se puede evitar.
QStringList splitForSpeech(const QString& text, int maxChars = 120);
// Diferencia entre lo que había que leer y lo que se oyó: 0 = igual, 1 = nada que ver. No cuentan
// mayúsculas, tildes, puntuación, espacios ni si los números van en cifras o en letras.
double speechDifference(const QString& expected, const QString& heard);

} // namespace movix::ai
