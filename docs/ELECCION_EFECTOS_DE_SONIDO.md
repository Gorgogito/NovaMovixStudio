# Elección del modelo de efectos de sonido (F11)

Revisado el 30-12-2026 con las fichas y licencias oficiales.

**Resultado:** en la escucha a ciegas se eligió **MOSS-SoundEffect v2.0**.

## Medido en la RTX 3050 (8 GB)
Ocho sonidos con dos intentos por modelo, órdenes en inglés.

| | Sound Edge | Stable Audio 3 Small SFX (F16) | MOSS-SoundEffect v2.0 (Q8) |
|---|---|---|---|
| Tiempo por sonido | 0,5 a 2,7 s, solo con el procesador | menos de 1 s (el primero, unos 13 s) | 35 a 80 s con 30 pasos; 2 min o más con 100 |
| Memoria de la tarjeta | ninguna | 1,8 GB | 5,4 GB |

Lo aprendido con MOSS, que decide cómo se integra:
- **Con la extensión `cooperative matrix 2` de NVIDIA solo da ruido** (audio.cpp 0.9.5 y 0.9.9): el
  programa la desactiva. Stable Audio sale igual con ella y sin ella.
- **30 pasos en vez de 100:** el espectro se parece entre 0,985 y 0,999 al de 100 pasos con la misma
  semilla; entre dos intentos distintos, de 0,61 a 0,86. Por eso 30 es la calidad normal.
- **A ratos va más lento, sin causa conocida:** los pasos pasan de 1,2 a entre 6 y 9 s durante medio minuto,
  también con el motor original. La tarjeta sigue al 100 % y a su frecuencia, sin límite de temperatura, sin
  otros programas usándola y sin sacar memoria a la RAM. La prioridad de memoria de Vulkan no lo evita. Por
  eso un sonido de 30 pasos tarda entre 35 y 80 s.
- Algunos sonidos traen graves que no se oyen y llegan al tope de volumen: el programa los limpia y los iguala.
- No se pudo medir si se cuelan voces: el transcriptor inventa frases cuando oye ruido.

Uso previsto: escribir «puerta de madera que cruje y se cierra» o «lluvia con truenos» y obtener un sonido
corto para la línea de tiempo.

## Comparación previa

| | Sound Edge (OptimAI) | Stable Audio 3 Small SFX | MOSS-SoundEffect v2.0 |
|---|---|---|---|
| Condiciones | **Apache 2.0** | Licencia de Stability, ver abajo | **Apache 2.0** |
| Descarga | **0,12 GB** | 1,7 GB (F16) | 4 GB (Q8) |
| Duración | 1 a 10 s | hasta 2 min | hasta 30 s |
| Sonido | 48 kHz, mono | estéreo, 44,1 kHz | 48 kHz, mono |
| Tarjeta gráfica | **No la necesita** | Poca; sin cifra publicada | 8,9 GB medidos por el motor en una RTX 5090 |
| Velocidad publicada | 5 s de sonido en 4 a 6 s con un hilo del procesador | 12 s de sonido en 1,7 s (RTX 5070 portátil) | 10 s de sonido en 8,5 s (RTX 5090) |
| Idioma | 17 idiomas; medido sobre todo en inglés | Inglés | Inglés y chino |
| Motor | ONNX Runtime, **que el programa ya incluye** | `sa3.cpp` (MIT) o `audio.cpp` (Apache 2.0), con Vulkan | `audio.cpp` u `openmoss`, con Vulkan |

Cifras publicadas por sus autores, anteriores a la prueba.

- **Sound Edge** es una versión muy reducida de MOSS. Sus autores avisan de que en 10 de cada 100 sonidos
  se cuela una voz que nadie pidió (uno de cada tres en los de animales), y de que campanas, pitidos y
  silbatos salen peor. Sus notas las puso otro modelo, no personas.
- **MOSS** es el más pesado: según la cifra publicada no cabría en 8 GB (al medirlo, sí cabe).

## Condiciones de Stable Audio 3
Texto de la licencia de la comunidad (5-7-2024), que acompaña al modelo:
- Gratis para uso personal. También comercial con ingresos anuales menores a 1 millón de dólares, pero
  entonces **hay que registrarse** en la web de Stability. Al superar esa cifra la licencia termina.
- Los sonidos creados son tuyos, y no pide citarlos en los videos.
- Un programa que lo use y se entregue a otros (el instalador publicado cuenta) debe incluir la licencia y
  su aviso, y mostrar «Powered by Stability AI».
- No se puede usar el modelo ni sus sonidos para crear o mejorar otros modelos de IA generativa de base.
- Si se incumple, pueden terminarla, y hay que borrar el modelo.
- Usa además un codificador de texto de Google, con las condiciones de Gemma.
- La descarga oficial exige cuenta y aceptar los términos. Hay conversiones de terceros sin cuenta, pero
  **las condiciones son las mismas**.

## Descartados
- **Woosh (Sony), MMAudio y AudioGen:** modelos solo para uso no comercial.
- **TangoFlux:** incluye también la licencia de Stability y es anterior (2025).
- **SFX Forge** (MIT): sonidos de videojuego, a 24 kHz y de 4 s como máximo.
- **Freesound:** es una biblioteca, no un modelo. Su API es gratis solo para uso no comercial, necesita
  clave e internet, y cada sonido tiene su propia licencia.

## Prueba propuesta
1. Descargar los tres, unos 5,8 GB, con SHA-256 y fuera del proyecto.
2. Compilar los motores con Vulkan, también fuera. Si MOSS no cabe en la tarjeta, queda fuera.
3. Crear los mismos ocho sonidos con cada uno: puerta, pasos en grava, lluvia con truenos, multitud,
   auto que pasa, ladrido, transición «whoosh» y notificación. Dos intentos por sonido.
4. Medir tiempo, memoria, volumen, silencios y voces que no se pidieron. En Sound Edge, además, comparar
   las órdenes en español con las mismas en inglés.
5. Escucha a ciegas. Se integra solo el elegido y se borra el resto.

## Cómo quedaría en el programa
«IA → Voz y sonido → Crear efecto de sonido…»: descripción en español (traducida si hace falta), duración y
varias propuestas para escuchar antes de añadirlas, con la misma ventana y escucha previa que la música.

## Fuentes
- <https://huggingface.co/optimainetwork/OptimAI-Sound-Edge>
- <https://huggingface.co/stabilityai/stable-audio-3-small-sfx> · <https://stability.ai/license> ·
  <https://huggingface.co/thepatch/stable-audio-3-small-sfx-GGUF> ·
  <https://github.com/betweentwomidnights/sa3.cpp>
- <https://huggingface.co/OpenMOSS-Team/MOSS-SoundEffect-v2.0> ·
  <https://huggingface.co/audio-cpp/audio.cpp-gguf> · <https://github.com/0xShug0/audio.cpp>
- <https://github.com/SonyResearch/Woosh> · <https://huggingface.co/declare-lab/TangoFlux> ·
  <https://huggingface.co/aretaic/SFX-Forge-78M-DiT> · <https://freesound.org/docs/api/terms_of_use.html>
