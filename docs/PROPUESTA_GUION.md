# Propuesta · Guion a video

31-12-2026 · Hechas las entregas 1 y 2; lo medido está en la [hoja de ruta](ROADMAP.md). El resto es la propuesta
original. Es la última parte de la [F11](PROPUESTA_F11.md).

## 1. Qué haría

Escribes un tema o pegas tu propio texto y obtienes un **montaje editable**: narración, una imagen o un
video por escena, subtítulos y música, cada cosa en su pista. No sale un video cerrado, sino un punto de
partida que se termina a mano.

## 2. Cómo se usaría

«IA → Montaje → Guion a video…», en tres pasos:

1. **Guion.** Un tema con su duración (30 a 180 s), o tu texto ya escrito, que se reparte en escenas sin
   cambiar ni una palabra.
2. **Revisión.** Una lista de escenas: narración y lo que se verá. Se corrige, ordena, añade o quita, y se ve
   la duración estimada. **Nada pesado empieza hasta aceptar este paso.**
3. **Creación.** Se elige voz, música, subtítulos y de dónde sale la imagen. Muestra el avance por escena y se
   puede cancelar sin perder lo ya creado.

El resultado va a la línea de tiempo si está vacía o, si no, a un clip compuesto al final, y entra en un solo paso de deshacer: nunca toca lo que ya tenías montado.

**De dónde sale la imagen de cada escena:**

| Origen | Cuándo conviene |
|---|---|
| Tus medios | Propone los de la biblioteca cuyo nombre o etiquetas coinciden; tú confirmas o cambias |
| Imagen creada | Con tu Stable Diffusion, si está abierto |
| Solo texto | Un título sobre fondo, para no quedarse sin imagen |
| Clip creado con LTX-2.5 | Solo en la rama local `local/ltx-video` |

Las fotos llevan un acercamiento o desplazamiento lento.

## 3. Lo que se midió hoy

Tres guiones con `qwen3-vl:8b-instruct`, el modelo que ya usa el asistente. Es una muestra pequeña:

| Tema | Tiempo | Palabras (pedidas) | Escenas (pedidas) |
|---|---|---|---|
| Café peruano, 45 s | 24 s | 72 (108) | 6 (6) |
| Dormir mejor, 30 s | 11 s | 51 (72) | 4 (4) |
| Machu Picchu, 60 s | 24 s | 152 (144) | 9 (9) |

Lo bueno: español natural y siempre el formato pedido. Los fallos, y cómo se tratarían:

| Fallo visto | Solución propuesta |
|---|---|
| **Datos dudosos** aunque se le pidió no inventar: «ajusta tu temperatura a 18 °C», o que Hiram Bingham «descubrió» Machu Picchu | No se arregla con otra orden. La revisión lo advierte y marca las frases con cifras, fechas y nombres propios |
| Dos de tres guiones, un 30 % más cortos | Contar las palabras y pedir una ampliación; la duración real la fija la voz |
| Pidió «tres consejos» y dio cuatro | Se corrige en la revisión |
| En un guion, describió las imágenes en español y no en inglés | Traducirlas con el modelo de traducción que ya está integrado |

Por eso **pegar tu propio texto es el camino más fiable**, y el tema suelto sirve como borrador.

## 4. Cuánto tardaría un video de 60 s y 9 escenas

| Parte | Tiempo | De dónde sale |
|---|---|---|
| Guion | 24 s | Medido hoy |
| Voz imitada | unos 40 s | Estimado: 45 s de voz tardaron 29 s |
| Música | unos 50 s | Medido |
| 9 imágenes | **unos 14 min** | Estimado: 92 s por imagen de 1024 × 576 |
| 9 clips con LTX-2.5, en vez de imágenes | **unos 30 min** | Estimado: 3 min 30 s por clip de 5 s |

Con tus propios medios serían unos 2 o 3 minutos. Con imágenes, algo más de un cuarto de hora. Todo va de uno
en uno, porque la tarjeta no admite dos modelos a la vez.

## 5. Entregas

| N.º | Entrega | Tamaño | Riesgo |
|---|---|---|---|
| 1 | Guion, revisión, voz, subtítulos, música y tus medios o títulos | L | Medio |
| 2 | Imágenes creadas por escena, con un estilo común, y rehacer solo una | M | Medio |
| 3 | Clips con LTX-2.5, solo en la rama local | S | Bajo |

Las entregas 1 y 2 irían en `main`, porque no dependen de LTX-2.5. La primera ya es útil por sí sola.

**Se reutiliza:** Ollama, voces, música, traducción, imágenes, etiquetas de la biblioteca, subtítulos y el
volumen automático de la música bajo la voz.
**Hay que hacer:** pedir a Ollama respuestas con un formato fijo, encadenar varias tareas de IA (hoy se lanza
una cada vez), la ventana, el montaje por escenas y guardar el borrador del guion con el proyecto.

**No se descarga nada nuevo** ni se envía nada a internet. La búsqueda en Pixabay queda fuera: enviaría tus
palabras a ese servicio y se puede añadir después.

## 6. Límites

- El modelo no comprueba datos: hay que leer el guion antes de publicarlo.
- Las imágenes no mantienen al mismo personaje entre escenas.
- Tus modelos de Stable Diffusion son casi todos de anime. Para fotos realistas haría falta otro, y antes de
  añadirlo se verían sus condiciones.
- Los medios propios se buscan por nombre y etiquetas, no por el sentido de la frase. Sin etiquetas acertará poco;
  «Etiquetar los medios por su contenido» ayuda.
- La música creada con ACE Music pide mostrar su nombre con enlace. LTX-2.5 pide avisar de que es IA.

## 7. Cuándo se da por buena la primera entrega

- Diez guiones de prueba (cinco temas y cinco textos propios) llegan a la línea de tiempo sin errores.
- El texto propio se conserva **palabra por palabra**.
- La imagen cambia con cada escena y los subtítulos siguen a la voz.
- Cancelar en cualquier momento no cambia el proyecto, y deshacer una vez lo quita todo.
- Si menos de 7 de los 10 sirven como punto de partida, a tu juicio, se replantea antes de la segunda.

## 8. Decisiones pendientes

1. **¿Por dónde empezar?** Recomendado: la entrega 1, con tus medios.
2. **¿Qué usarás más, temas sueltos o textos tuyos?** Decide qué se ve primero en la ventana. Recomendado: que
   ambos estén a la vista.
3. **¿Formato?** Recomendado: el del proyecto abierto, sea horizontal o vertical.
