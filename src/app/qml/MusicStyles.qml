import QtQuick

// Estilos listos para crear música de fondo.
QtObject {
    // Las descripciones van en inglés porque el modelo casi no entiende otros idiomas.
    readonly property var list: [
        { name: qsTr("Viaje alegre"), prompt: "Upbeat happy travel vlog background music, bright acoustic guitar strumming, light percussion, claps, ukulele, warm bass, sunny and optimistic" },
        { name: qsTr("Fondo tranquilo para hablar encima"), prompt: "Calm soft background music for a voice-over, gentle piano, warm pads, subtle ambient textures, minimal, slow and unobtrusive, no drums" },
        { name: qsTr("Corporativa y optimista"), prompt: "Clean uplifting corporate background music, muted electric guitar, light piano, soft claps, steady beat, confident and positive" },
        { name: qsTr("Tutorial o tecnología"), prompt: "Modern minimal tech background music, soft synth plucks, light electronic beat, clean and focused, unobtrusive" },
        { name: qsTr("Lo-fi relajado"), prompt: "Relaxed lo-fi hip hop beat, mellow electric piano chords, vinyl texture, soft drums, warm bass, cozy and nostalgic" },
        { name: qsTr("Electrónica con energía"), prompt: "Energetic electronic dance music, punchy four-on-the-floor kick, driving synth bass, bright synth lead, build-up and drop" },
        { name: qsTr("Cinematográfica"), prompt: "Epic cinematic orchestral music, strings, brass, big percussion, emotional build-up to a powerful climax, film trailer" },
        { name: qsTr("Emotiva"), prompt: "Emotional heartfelt background music, intimate piano, warm strings, slow build, touching and hopeful" },
        { name: qsTr("Suspenso"), prompt: "Dark suspenseful background music, low drones, pulsing synth bass, sparse percussion, tense and mysterious" },
        { name: qsTr("Rock"), prompt: "Energetic rock music, distorted electric guitar riffs, driving drums, solid bass, powerful and confident" },
        { name: qsTr("Cumbia"), prompt: "Happy Peruvian cumbia, electric guitar melody, timbales, congas, güiro, lively bass, festive and danceable" },
        { name: qsTr("Andina"), prompt: "Andean folk music, quena flute melody, charango strumming, bombo drum, zampoña, warm and evocative" }
    ]
}
