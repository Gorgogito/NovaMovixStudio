# Propuesta de la F11 · IA generativa

30-12-2026 · Hechos el turno de la GPU, las imágenes, el asistente, las voces, la música y los efectos de sonido; su estado está en la
[hoja de ruta](ROADMAP.md). El resto es un borrador para decidir.

Reglas ya acordadas: solo modelos locales o servicios gratuitos, y avisar de las condiciones de uso
antes de añadir un modelo.

## 1. Con qué contamos

| | |
|---|---|
| Tarjeta | RTX 3050, 8 GB. Con Stable Diffusion en uso se midieron de 7,3 a 8,0 GB ocupados |
| Memoria | 24 GB |
| Stable Diffusion WebUI | Instalado, en marcha y **con la API activada** (`127.0.0.1:7860`). 17 modelos tipo SDXL, casi todos de anime |
| Ollama | Instalado y en marcha (`127.0.0.1:11434`): `qwen3-vl:8b-instruct`, `llama3.1`, `qwen2.5:3b` |
| El programa | Proceso de IA aparte, descarga de modelos con confirmación y scripts `movix` aislados (sin archivos ni red) que se aplican en un solo paso de deshacer |

Todo esto se comprobó en la computadora principal, no en la segunda.

## 2. Orden recomendado

| N.º | Entrega | Descarga | Condiciones | Tamaño | Riesgo |
|---|---|---|---|---|---|
| 1 | Imágenes con tu Stable Diffusion | Ninguna | Las de cada modelo que ya tienes | M | Bajo |
| 2 | Asistente que edita por órdenes escritas | Ninguna para empezar | Las de cada modelo de Ollama | M | Medio |
| 3 | Más voces y voz a partir de una muestra | 1,5 a 3 GB (estimado) | Apache 2.0 | M | Medio |
| 4 | Música | 5,5 a 7,7 GB | MIT | M | Medio |
| 5 | Efectos de sonido | 3,5 GB | **Restringidas** (ver 3.5) | M | Medio |
| 6 | Imagen o texto a video | Unos 8,5 GB | Apache 2.0 | L | **Alto** |
| 7 | Guion a video | Ninguna nueva | — | L | Medio |

Primero lo que no descarga nada y se usa a diario. El video va al final porque en esta tarjeta es lo más
incierto. «Guion a video» une las anteriores, así que las necesita hechas.

**Antes de la primera (tamaño S): turno para la GPU.** Mirar la memoria libre de la tarjeta antes de
empezar, avisar si otro programa la ocupa y no lanzar dos trabajos a la vez. Con la GPU ocupada ya se
han visto agotarse los 120 s de espera de una prueba de IA. Nunca se cerrará ni descargará otro programa
sin que lo pidas.

## 3. Detalle

### 3.1 Imágenes
- Panel con descripción, proporción del proyecto y variantes; el resultado entra en la biblioteca.
  Después: variar el fotograma actual y crear miniaturas de portada.
- Tus modelos son sobre todo de anime. Para fotos realistas haría falta otro.
- Límite: solo funciona donde esté Stable Diffusion abierto. Para la otra computadora, una segunda fase
  podría integrar **Z-Image-Turbo** o **FLUX.2 klein 4B** (ambos Apache 2.0) con `stable-diffusion.cpp`
  (MIT, admite Vulkan). La ficha de FLUX.2 klein pide unos 13 GB sin comprimir: habría que probarlos.

### 3.2 Asistente
- Escribes «quita los silencios y pon un título al inicio»; el modelo escribe un script `movix`, ves en
  palabras qué cambiará, y aceptas o no. Un solo paso de deshacer.
- Se empieza con lo que ya tienes. Si se queda corto: **Qwen3.5 9B** (5,7 GB) o **4B** (2,7 GB), Apache 2.0.
- Límites: hoy la API de scripts no cubre color, efectos ni transiciones, y habría que ampliarla. Un
  modelo de este tamaño se equivocará a veces; por eso la confirmación. El 9B no cabe junto a Stable
  Diffusion.
- Criterio: 30 órdenes de prueba en español. Si acierta menos de 24, se replantea antes de seguir.

### 3.3 Voces
- **Qwen3-TTS** (0,6B o 1,7B, Apache 2.0): español entre sus 10 idiomas y voz a partir de unos 3 segundos
  de muestra. Hay versiones GGUF y ONNX hechas por terceros. Falta comprobar el acento latinoamericano.
- Alternativa: **Chatterbox Multilingual** (MIT).
- Imitar una voz exige permiso de su dueño: el programa pedirá confirmarlo y no guardará la muestra sin
  avisar.

### 3.4 Música
- **ACE-Step 1.5** (MIT) con `acestep.cpp` (MIT, C++ y Vulkan, encaja con lo que ya usamos). Descripción,
  duración exacta del proyecto e instrumental o con letra.
- Caben las versiones normales, no las «XL», que piden 12 GB o más. Falta medir el tiempo.

### 3.5 Efectos de sonido: aquí hay condiciones
| Modelo | Condiciones |
|---|---|
| **Stable Audio 3 Small SFX** (el candidato; hasta 2 minutos) | Licencia de la comunidad de Stability: gratis para uso personal, y comercial con ingresos menores a 1 millón de dólares al año. Exige cuenta y aceptar los términos en Hugging Face, así que lo descargarías tú |
| Woosh (Sony), MMAudio, AudioGen | Pesos **solo para uso no comercial** (CC-BY-NC) |

**Actualizado el 30-12-2026:** hay dos opciones más, con Apache 2.0. Ver
[ELECCION_EFECTOS_DE_SONIDO.md](ELECCION_EFECTOS_DE_SONIDO.md).

Alternativa sin modelo: buscar en bibliotecas libres (Freesound); sus condiciones están sin confirmar.

### 3.6 Video
- **Wan 2.2 TI2V-5B** (Apache 2.0): texto o imagen a video, unos 5 segundos y sin sonido. Comprimido, unos
  3,4 GB más 3,7 GB del codificador de texto y el decodificador.
- Expectativa: su ficha oficial pide 24 GB. En una RTX 3060 de 12 GB, un análisis midió **unos 16 minutos**
  por clip de 5 segundos en 1280 × 704; la RTX 3050 es más lenta, y ese autor no pudo confirmar que quepa en
  8 GB. Existe una versión «Turbo» de menos pasos, sin probar.
- Por eso, **primero una prueba suelta fuera del programa**. Se integra solo si un clip de 5 segundos a unas
  480 líneas sale en menos de 15 minutos, sin errores de memoria y con calidad que usarías.
- Descartados: LTX-2.3 y 2.5 (licencia propia y pensados para más memoria) y HunyuanVideo 1.5 (licencia
  propia).

### 3.7 Guion a video
Un tema o texto se convierte en guion, voz, imágenes o material propio, subtítulos y música, montado en una
línea de tiempo editable. Pixabay da clave gratuita para buscar material; Pexels tiene pausada la entrega de
claves nuevas. Buscar ahí envía las palabras de búsqueda a esos servicios, así que sería opcional.

## 4. Decisiones pendientes

1. ¿Este orden, empezando por el turno de la GPU y las imágenes?
2. Efectos de sonido: ¿aceptas la licencia de Stability, o los dejamos fuera?
3. ¿Usarás los videos para ganar dinero? Si es así, se descartan los modelos CC-BY-NC.
4. ¿La segunda computadora también debe generar? Decide si hace falta el motor integrado de 3.1.

## 5. Qué está comprobado y qué no

- **Comprobado:** programas y modelos instalados, API activas, licencias y tamaños en las fichas oficiales
  o en los repositorios de los archivos.
- **De terceros:** tiempos y memoria de Wan 2.2.
- **Sin comprobar:** ningún modelo se ha ejecutado aquí. Velocidad, calidad y uso de memoria en la RTX 3050
  se miden al empezar cada entrega.

## 6. Fuentes

- Imágenes: <https://github.com/leejet/stable-diffusion.cpp> · <https://huggingface.co/Tongyi-MAI/Z-Image-Turbo>
  · <https://huggingface.co/black-forest-labs/FLUX.2-klein-4B>
  · <https://www.github.com/AUTOMATIC1111/stable-diffusion-webui/wiki/API>
- Asistente: <https://huggingface.co/Qwen/Qwen3.5-9B> · <https://huggingface.co/Qwen/Qwen3.5-4B>
- Voces: <https://huggingface.co/Qwen/Qwen3-TTS-12Hz-1.7B-Base> · <https://github.com/resemble-ai/chatterbox>
- Música: <https://github.com/ServeurpersoCom/acestep.cpp> · <https://github.com/ACE-Step/ACE-Step-1.5>
  · <https://huggingface.co/Serveurperso/ACE-Step-1.5-GGUF>
- Sonido: <https://stability.ai/license> · <https://huggingface.co/stabilityai/stable-audio-3-small-sfx>
  · <https://github.com/SonyResearch/Woosh> · <https://huggingface.co/hkchengrex/MMAudio>
  · <https://huggingface.co/facebook/audiogen-medium>
- Video: <https://huggingface.co/Wan-AI/Wan2.2-TI2V-5B> · <https://huggingface.co/QuantStack/Wan2.2-TI2V-5B-GGUF>
  · <https://insiderllm.com/guides/local-ai-video-rtx-3060-vs-3090/>
- Material: <https://pixabay.com/api/docs/> · <https://www.pexels.com/api/>
