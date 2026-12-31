#pragma once

#include "core/Project.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Guion a video: un texto repartido en escenas que se convierte en un montaje editable (narración,
// una imagen por escena, subtítulos y música), cada cosa en su pista.
namespace movix::core::story {

struct Scene {
    std::string narration; // lo que se dice
    std::string visual;    // qué debería verse; sirve para buscar entre los medios
    std::string heading;   // texto en pantalla si la escena no tiene medio
    Id mediaId = kNoId;    // kNoId = solo texto
    std::string picture;   // archivo de la imagen creada para la escena; todavía no es un medio
    bool usePicture = false; // se ve esa imagen
    std::string prompt;    // la descripción en inglés con que se crea; vacía = por escribir
    bool operator==(const Scene&) const = default;
};

int countWords(std::string_view text);
// Lo que tarda en decirse, aproximado.
double secondsOf(std::string_view text);

// Reparte un texto en escenas de unos `secondsPerScene`, cortando entre frases (y las muy largas, tras
// una coma). Una línea en blanco empieza siempre otra. No cambia ni una palabra: unidas con espacios,
// las escenas son el texto.
std::vector<Scene> splitText(const std::string& text, double secondsPerScene = 7.0);

// Lo que conviene comprobar en un texto escrito por un modelo: cifras y nombres propios.
std::vector<std::string> claims(const std::string& text);

// Cuántas cosas pide un tema («Cinco ideas para ahorrar» → 5; de 2 a 12); 0 si no pide un número.
int itemsAsked(const std::string& topic);

// Texto corto para la pantalla: el principio de la frase, sin cortarla a mitad de palabra.
std::string headingFor(const std::string& narration);

// Pone en cada escena sin medio ni imagen creada el de la biblioteca que mejor coincide (por nombre y etiquetas) con lo
// que debería verse y lo que se dice. Los que no coinciden en nada no se usan, y ninguno sale dos veces
// seguidas ni más de dos en total. Devuelve cuántas cambió.
int suggestMedia(const Project& p, std::vector<Scene>& scenes);

// Da a las palabras de `text` los tiempos de las que se reconocieron en su audio. Lo que no se
// reconoció igual se reparte entre sus vecinas. Siempre devuelve todas las palabras del texto, en orden.
std::vector<TranscriptWord> alignWords(const std::string& text, const std::vector<TranscriptWord>& heard, TimeUs duration);

struct Build {
    std::string title;                 // nombre del clip compuesto
    std::vector<Scene> scenes;
    MediaItem voice;                   // la narración de todas las escenas, seguida
    std::vector<TranscriptWord> words; // de alignWords, con todas las palabras de las escenas
    MediaItem music;                   // sin ruta = sin música
    double voiceGainDb = 0, musicGainDb = 0; // para que suenen igual de fuerte sean cuales sean
    bool subtitles = true;
    std::string subtitleStyle;         // ver core/Subtitles.h
    std::string voiceTrack, musicTrack, subtitleTrack; // nombres de las pistas
};

// Monta las escenas. Con la línea de tiempo vacía, en ella; si ya hay algo, en un clip compuesto después
// del final, sin tocar lo que había. false (y `p` a medias) si no se pudo.
bool build(Project& p, const Build& b);

} // namespace movix::core::story
