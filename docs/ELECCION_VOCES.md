# Elección del modelo de voces (F11)

**Resultado (30-12-2026):** en la escucha a ciegas se eligieron **Chatterbox LatAm** para imitar una voz
(«se parece muchísimo») y **Piper «claude»** como voz adicional.

| | Chatterbox LatAm | Qwen3-TTS 1.7B | Piper |
|---|---|---|---|
| Memoria de la tarjeta | 5,4 GB | 3,7 GB | ninguna |
| Párrafo de 19 s, con la carga | 13,7 s | 9,9 s | 1,9 s |
| Párrafo largo completo | 2 de 4 veces; 3 de 4 dividido en trozos | 4 de 4 | sí |

Chatterbox pierde o añade palabras a veces; el programa lo compensa comprobando cada trozo con Whisper.
Qwen3-TTS fue más fiable y rápido, y queda como alternativa si eso no bastara.

Lo que sigue es la comparación previa a la prueba, hecha con las fichas oficiales.

Hasta entonces el programa usaba Kokoro 82M: tres voces en español y dos en inglés, sin voz a partir de una muestra.

| Modelo | Licencia | Descarga | Muestra | Acento | Motor |
|---|---|---|---|---|---|
| **Chatterbox Multilingual es-MX/LatAm** (Resemble AI, V3) | MIT | 3,2 GB, que se convierten a cerca de 1,1 GB | Sí | Afinado para Latinoamérica y México | `chatterbox.cpp` (MIT, Vulkan) |
| Chatterbox Multilingual V3 general | MIT | 1,1 GB, ya convertido | Sí | Español sin región | El mismo |
| **Qwen3-TTS 1.7B Base** (Q8) | Apache 2.0 | 2,4 GB | Sí, mejor con su texto | Sin control de región; seguiría a la muestra | `qwentts.cpp` (MIT, Vulkan) |
| Qwen3-TTS 0.6B Base (Q8) | Apache 2.0 | 1,3 GB | Sí | Igual | El mismo |
| Pocket TTS español, 24 capas (Kyutai) | CC BY 4.0 (hay que citar al autor) y lista de usos prohibidos | 0,4 GB, más 0,7 GB de voces | Sí | Sin datos | `pockettts.cpp`; pensado para el procesador |
| **Piper es-MX** «claude» y «ald» | Apache 2.0 y dominio público, según sus fichas | 0,06 GB cada una | No | Mexicano | ONNX Runtime y eSpeak, que ya usamos |

## Lo que inclina la elección
- **Chatterbox LatAm** es el único con muestra y afinado para español latinoamericano. En contra: hay que
  convertirlo (no se encontró una versión lista para Vulkan) y su motor es una bifurcación personal con
  poco uso, así que conviene compilarlo desde el código y fijar la versión.
- **Qwen3-TTS** tiene un motor más usado y con una interfaz en C fácil de integrar. En contra: nadie
  documenta su acento latinoamericano.
- **Piper** es lo más barato para tener más voces, pero no imita una voz. La ficha de «claude» remite a un
  tercero para el origen de las grabaciones. «daniela» (Argentina) es CC BY-SA 4.0 y queda fuera.
- La versión oficial de Chatterbox pone una marca inaudible en el audio; el motor en C++ no la menciona.

## Prueba propuesta
1. Bajar Chatterbox LatAm (3,2 GB), Qwen3-TTS 1.7B (2,4 GB) y las dos voces de Piper (0,13 GB): unos
   5,7 GB, fuera del proyecto. Convertir Chatterbox necesita además PyTorch en un entorno aparte.
2. Las mismas cinco frases con cada uno: narración, pregunta, cifras y fechas, nombres propios y un
   párrafo largo. Medir tiempo y memoria de la tarjeta, y transcribir con Whisper para contar errores.
3. La persona que usa el programa escucha los archivos sin saber de qué modelo es cada uno y elige.
4. Se integra solo el elegido y se borra lo demás.

Mínimo para aceptarlo: acento latinoamericano al oído, ninguna palabra cambiada en las cinco frases,
no tardar más que lo que dura el audio y caber en 6 GB de memoria de la tarjeta.

Imitar una voz pedirá confirmar que se tiene permiso de su dueño, y la muestra no se guardará sin avisar.

## Fuentes
<https://huggingface.co/ResembleAI/Chatterbox-Multilingual-es-mx-latam> ·
<https://github.com/vricosti/chatterbox.cpp> · <https://huggingface.co/vricosti/chatterbox-multilingual-gguf> ·
<https://huggingface.co/Qwen/Qwen3-TTS-12Hz-1.7B-Base> · <https://github.com/ServeurpersoCom/qwentts.cpp> ·
<https://huggingface.co/Serveurperso/Qwen3-TTS-GGUF> · <https://huggingface.co/kyutai/pocket-tts> ·
<https://huggingface.co/Serveurperso/pocket-tts-GGUF> · <https://huggingface.co/rhasspy/piper-voices>
