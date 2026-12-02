#!/usr/bin/env python3
"""Genera los vectores de las etiquetas de contenido (src/ai/clip/labels.json y vectors.bin).

Se ejecuta a mano, una sola vez, cuando cambia la lista de etiquetas. La aplicación no necesita
Python: solo lee los dos archivos generados y el codificador de imagen de CLIP.

Uso (con Python 3.10+ y los paquetes onnxruntime, numpy y tokenizers):
    python tools/make_clip_labels.py <carpeta con text_model_quantized.onnx y tokenizer.json>

Modelo: CLIP ViT-B/32 de OpenAI (licencia MIT), con los pesos ONNX de
https://huggingface.co/Xenova/clip-vit-base-patch32 (revisión 6b7c523703ae26e39be4b03774966f8571c7f523).
text_model_quantized.onnx SHA-256 73baab855d406190da9faa498cfedf65f15cf309f4cc7385b7b032e6d08e5c3a
tokenizer.json SHA-256 f7f3b7af117d467b58374797691a6438d3e6b9e9cef800dfd5dced7f697a90cd

Cada etiqueta se describe en inglés (CLIP lo entiende mejor) con varias frases y se promedian sus
vectores; en la biblioteca se muestra el nombre en español.
"""
import json
import pathlib
import sys

import numpy as np
import onnxruntime as ort
from tokenizers import Tokenizer

# (nombre en español que se muestra, descripción en inglés)
LABELS = [
    # Lugares y paisajes
    ("playa", "a beach"), ("mar", "the sea"), ("océano", "the ocean with waves"), ("río", "a river"),
    ("lago", "a lake"), ("cascada", "a waterfall"), ("montaña", "a mountain"), ("bosque", "a forest"),
    ("selva", "a jungle"), ("desierto", "a desert"), ("campo", "countryside fields"), ("jardín", "a garden"),
    ("parque", "a park"), ("nieve", "snow"), ("cielo", "the sky"), ("atardecer", "a sunset"),
    ("amanecer", "a sunrise"), ("nubes", "clouds"), ("noche", "a night scene"), ("ciudad", "a city"),
    ("calle", "a street"), ("carretera", "a road"), ("puente", "a bridge"), ("edificio", "a building"),
    ("rascacielos", "skyscrapers"), ("casa", "a house"), ("sala", "a living room"), ("dormitorio", "a bedroom"),
    ("cocina", "a kitchen"), ("baño", "a bathroom"), ("oficina", "an office"), ("escuela", "a classroom"),
    ("iglesia", "a church"), ("mercado", "a market"), ("restaurante", "a restaurant"), ("café", "a cafe"),
    ("bar", "a bar"), ("tienda", "a store"), ("aeropuerto", "an airport"), ("estación", "a train station"),
    ("estadio", "a stadium"), ("gimnasio", "a gym"), ("piscina", "a swimming pool"), ("hospital", "a hospital"),
    ("museo", "a museum"), ("playa de arena", "a sandy beach with palm trees"), ("isla", "an island"),
    ("volcán", "a volcano"), ("ruinas", "ancient ruins"), ("granja", "a farm"), ("montaña nevada", "snowy mountains"),
    ("cueva", "a cave"), ("calle de noche", "a city street at night with lights"), ("vista aérea", "an aerial view from a drone"),
    ("paisaje", "a landscape"), ("interior", "an indoor scene"), ("exterior", "an outdoor scene"),
    # Personas y actividades
    ("persona", "a person"), ("personas", "a group of people"), ("multitud", "a crowd"), ("niño", "a child"),
    ("bebé", "a baby"), ("mujer", "a woman"), ("hombre", "a man"), ("familia", "a family"),
    ("pareja", "a couple"), ("selfi", "a selfie"), ("retrato", "a portrait of a person"),
    ("primer plano de una cara", "a close-up of a face"), ("bailando", "people dancing"), ("cantando", "a person singing"),
    ("corriendo", "a person running"), ("nadando", "a person swimming"), ("caminando", "a person walking"),
    ("cocinando", "a person cooking"), ("comiendo", "people eating"), ("hablando", "a person talking to the camera"),
    ("riendo", "people laughing"), ("jugando", "people playing"), ("trabajando", "a person working"),
    ("estudiando", "a person studying"), ("leyendo", "a person reading"), ("entrevista", "an interview"),
    ("reunión", "a meeting"), ("clase", "a lesson with a teacher"), ("presentación", "a presentation with slides"),
    ("deporte", "sports"), ("fútbol", "a soccer game"), ("baloncesto", "a basketball game"), ("tenis", "a tennis match"),
    ("ciclismo", "cycling"), ("surf", "surfing"), ("esquí", "skiing"), ("yoga", "yoga"), ("gimnasio y pesas", "weightlifting"),
    ("senderismo", "hiking"), ("acampada", "camping"), ("pesca", "fishing"), ("viaje", "travel"),
    ("boda", "a wedding"), ("cumpleaños", "a birthday party"), ("fiesta", "a party"), ("concierto", "a concert"),
    ("graduación", "a graduation ceremony"), ("navidad", "christmas decorations"), ("fuegos artificiales", "fireworks"),
    ("desfile", "a parade"), ("protesta", "a protest"), ("discurso", "a person giving a speech"),
    # Animales
    ("perro", "a dog"), ("gato", "a cat"), ("pájaro", "a bird"), ("caballo", "a horse"), ("vaca", "a cow"),
    ("oveja", "sheep"), ("pez", "fish"), ("mariposa", "a butterfly"), ("insecto", "an insect"),
    ("animal salvaje", "a wild animal"), ("elefante", "an elephant"), ("león", "a lion"), ("mascota", "a pet"),
    ("ave marina", "seagulls"), ("tortuga", "a turtle"), ("delfín", "a dolphin"), ("mono", "a monkey"),
    # Vehículos
    ("coche", "a car"), ("moto", "a motorcycle"), ("bicicleta", "a bicycle"), ("autobús", "a bus"), ("tren", "a train"),
    ("avión", "an airplane"), ("barco", "a boat"), ("camión", "a truck"), ("dron", "a drone"),
    ("tráfico", "traffic on a road"), ("conduciendo", "view from inside a car while driving"),
    # Objetos y tecnología
    ("computadora", "a computer"), ("teléfono", "a smartphone"), ("televisión", "a television"),
    ("captura de pantalla", "a screenshot of a computer screen"), ("texto", "text on a screen"),
    ("documento", "a document"), ("pizarra", "a whiteboard"), ("libro", "a book"), ("instrumento musical", "a musical instrument"),
    ("guitarra", "a guitar"), ("piano", "a piano"), ("micrófono", "a microphone"), ("escenario", "a stage"),
    ("cámara", "a camera"), ("videojuego", "a video game"), ("herramientas", "tools"), ("dinero", "money"),
    ("ropa", "clothes"), ("zapatos", "shoes"), ("joyas", "jewelry"), ("juguetes", "toys"), ("reloj", "a watch"),
    ("mapa", "a map"), ("gráfico", "a chart or graph"), ("logotipo", "a logo"),
    # Comida
    ("comida", "food"), ("pizza", "a pizza"), ("hamburguesa", "a hamburger"), ("postre", "a dessert"),
    ("pastel", "a cake"), ("bebida", "a drink"), ("café (bebida)", "a cup of coffee"), ("fruta", "fruit"),
    ("verduras", "vegetables"), ("pan", "bread"), ("carne", "grilled meat"), ("mariscos", "seafood"),
    ("ensalada", "a salad"), ("plato típico", "a plate of traditional food"),
    # Naturaleza y clima
    ("flores", "flowers"), ("árbol", "a tree"), ("plantas", "plants"), ("fuego", "fire"), ("agua", "water"),
    ("lluvia", "rain"), ("tormenta", "a storm with lightning"), ("humo", "smoke"), ("hojas de otoño", "autumn leaves"),
    ("niebla", "fog"), ("arcoíris", "a rainbow"), ("luna", "the moon"), ("estrellas", "stars in the night sky"),
    # Arte y estilo
    ("arte", "a painting"), ("dibujo", "a drawing"), ("animación", "a computer animation"),
    ("dibujos animados", "a cartoon"), ("arquitectura", "architecture"), ("moda", "fashion"),
    ("blanco y negro", "a black and white photo"), ("borroso", "a blurry photo"), ("oscuro", "a very dark photo"),
    ("primer plano", "a macro close-up"), ("fondo verde", "a person in front of a green screen"),
    ("pantalla negra", "a black screen"), ("pantalla blanca", "a white screen"),
    ("cohete", "a rocket"), ("astronauta", "an astronaut"), ("espacio", "outer space"), ("robot", "a robot"),
    ("dibujo de texto", "a page of handwritten text"), ("tabla o planilla", "a spreadsheet"),
]

PROMPTS = ["a photo of {}.", "a video frame of {}.", "a picture showing {}."]


def main() -> None:
    folder = pathlib.Path(sys.argv[1])
    out = pathlib.Path(__file__).resolve().parent.parent / "src" / "ai" / "clip"
    out.mkdir(parents=True, exist_ok=True)
    tokenizer = Tokenizer.from_file(str(folder / "tokenizer.json"))
    tokenizer.no_padding()
    tokenizer.enable_truncation(max_length=77)
    session = ort.InferenceSession(str(folder / "text_model_quantized.onnx"), providers=["CPUExecutionProvider"])
    vectors = []
    for _, english in LABELS:
        embeds = []
        for prompt in PROMPTS:
            ids = np.array([tokenizer.encode(prompt.format(english)).ids], dtype=np.int64)
            e = session.run(None, {"input_ids": ids})[0][0]
            embeds.append(e / np.linalg.norm(e))
        v = np.mean(embeds, axis=0)
        vectors.append((v / np.linalg.norm(v)).astype(np.float32))
    matrix = np.stack(vectors)
    (out / "vectors.bin").write_bytes(matrix.tobytes())
    names = [es for es, _ in LABELS]
    assert len(set(names)) == len(names), "etiquetas repetidas"
    (out / "labels.json").write_text(
        json.dumps({"dim": int(matrix.shape[1]), "labels": names}, ensure_ascii=False, indent=0) + "\n", encoding="utf-8")
    print(f"{len(names)} etiquetas, vectores de {matrix.shape[1]} (float32): {matrix.nbytes} bytes")


if __name__ == "__main__":
    main()
