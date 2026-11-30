# Nova MovixStudio frente a Wondershare Filmora

Comparativa y plan de desarrollo · 30-11-2026 · **Software para uso personal**, inspirado en
Filmora como referencia funcional (sin copiar su código, marca ni recursos).

## 1. Alcance y fuentes

- **Filmora 16** para Windows (septiembre de 2026), según las páginas oficiales de Wondershare. Un
  sitio de terceros lista la compilación 16.0.16 del 10-11-2026; no está confirmada.
- **Nova MovixStudio 0.4.0** más los cambios posteriores de `main`, según el README, la hoja de ruta
  y búsquedas en el código.
- No se ha instalado ni probado Filmora: la comparación es de funciones anunciadas, no de calidad,
  velocidad ni estabilidad. Sus páginas son publicidad y algunas funciones dependen del plan.
- **†** = función de Filmora que no aparece en las páginas consultadas; es conocimiento general y
  conviene confirmarla.

Estado: **Sí** · **Parcial** · **No**.

## 2. Resumen

Nova MovixStudio tiene un **núcleo de edición, color y motor** sólido, con varias capacidades que no
aparecen en la información de Filmora, y una **IA local** que cubre buena parte de las funciones de
audio, texto y recorte. La distancia está en cinco frentes, por orden de impacto en el uso diario:

1. **Contenido listo para usar:** efectos, transiciones, títulos, stickers, música y plantillas.
2. **Interfaz de biblioteca:** miniaturas, vista previa al pasar el ratón, favoritos y búsqueda.
3. **Herramientas básicas** que faltan: estabilización, congelar fotograma, voz en off, mezcla de
   audio, más formatos de exportación.
4. **Grabación** de pantalla, cámara y audio: no existe.
5. **IA generativa** (texto o imagen a video, imágenes, música): no existe.

## 3. Donde Nova ya está por delante o es distinto

| Capacidad | Nova MovixStudio | Filmora |
|---|---|---|
| Coste y límites | Gratis, sin marca de agua ni créditos | Suscripción o licencia; marca de agua en la versión gratuita; créditos para parte de la IA |
| Privacidad | Toda la IA en el equipo, sin conexión (salvo descargar modelos) | Varias funciones de IA usan la nube |
| Plugins de terceros | Anfitrión OpenFX: efectos, generadores, transiciones e interfaz sobre el visor | Mocha y NewBlueFX integrados; OpenFX no mencionado |
| Gestión de color | OpenColorIO/ACES (28 espacios de cámara), composición en luz lineal | LUT y ruedas HDR; OCIO no mencionado |
| HDR | Proyectos HDR10/HLG, material y exportación de 10 bits, monitor HDR | Ruedas HDR; flujo HDR completo no mencionado |
| Instrumentos | Forma de onda, desfile RGB, vectorscopio, histograma | No mencionados |
| Intercambio | OpenTimelineIO (probado con Resolve y Kdenlive) | XML (Premiere, Resolve, Final Cut) |
| Automatización | Scripts en JavaScript con API propia | No mencionada |

## 4. Diferencias por área

### 4.1 Edición y línea de tiempo

| Función | Filmora | Nova | Nota sobre Nova |
|---|---|---|---|
| Multipista, recorte, división, imán, compuestos | Sí | Sí | |
| Keyframes | Sí, con editor de curvas | Parcial | Lineal, suave y mantener; sin editor Bézier |
| Rampas de velocidad y reversa | Sí | Sí | |
| Multicámara | Sí | Sí | Sincronía por audio con corrección de deriva |
| Proxies | Sí | Sí | |
| Croma | Sí | Sí | |
| Máscaras | Sí | Sí | Hasta 8, animables |
| Seguimiento de movimiento | Sí | Sí | Mueve máscaras y clips adjuntos |
| Seguimiento planar / Mocha | Sí | No | |
| Seguimiento de cámara (encuadre que sigue al sujeto) | Sí | Parcial | Reencuadre automático |
| Estabilización | Sí | No | |
| Congelar fotograma | Sí † | No | |
| Punto de anclaje | Sí | No | |
| Voltear (espejo) | Sí † | No | |
| Capas de ajuste | Sí | No | |
| Track matte | Sí | No | |
| Desenfoque de movimiento | Sí | No | |
| Animaciones de entrada, salida y combinadas en video | Sí | Parcial | Solo en títulos |
| Trazados, formas y dibujo (pluma) | Sí | No | |
| Pantalla dividida y plantillas multicuadro | Sí | No | Posible a mano con transformaciones |
| Corrección de lente | Sí | No | |
| Reencuadre de video 360° | Sí | No | |
| Monitor de origen y de secuencia a la vez | Sí | Parcial | Un visor que alterna |
| Espacios de trabajo | Sí | No | |
| Atajos de teclado | Sí, mapa visual y perfiles | Sí | Configurables, sin perfiles |

### 4.2 Color

| Función | Filmora | Nova |
|---|---|---|
| Corrección básica, curvas, HSL, ruedas | Sí | Sí |
| LUT `.cube` | Sí, más de 100 incluidos | Parcial: se cargan los propios |
| Exportar LUT | Sí | No |
| Corrección automática | Sí | No |
| Igualar color a una referencia | Sí (AI Color Palette) | No |
| Corrección local por máscara o IA | Sí (Color Mask) | Parcial: duplicando el clip |
| Cuentagotas HSL | Sí | No |
| Reducir parpadeo | Sí | No |
| Reducir ruido de video | Sí | No |

### 4.3 Audio

| Función | Filmora | Nova |
|---|---|---|
| Volumen animable, fundidos, separar audio | Sí | Sí |
| Reducir ruido | Sí | Sí (RNNoise) |
| Eliminar silencios | Sí | Sí |
| Separar voz y música | Sí | Sí (HTDemucs) |
| Texto a voz | Sí, muchas voces | Parcial: 5 voces, español e inglés |
| Detección de ritmo | Sí, con montaje automático | Parcial: solo marcadores |
| Medidores de nivel | Sí † | No |
| Ecualizador, compresor, mezclador | Sí † | No (solo volumen por pista) |
| Normalización de sonoridad (LUFS) | Sí | No |
| Atenuar la música bajo la voz (ducking) | Sí | No |
| Grabar voz en off | Sí † | No |
| Cambiar la voz, mejorar la voz | Sí | No |
| Ajustar la música a una duración | Sí | No |
| Generar música y efectos de sonido | Sí | No |

### 4.4 Títulos, texto y subtítulos

| Función | Filmora | Nova |
|---|---|---|
| Subtítulos automáticos y SRT | Sí | Sí (Whisper) |
| Edición por texto | Sí | Sí |
| Traducción | Sí, muchos idiomas | Parcial: español ↔ inglés |
| Corrección ortográfica de subtítulos | Sí | No |
| Subtítulos dinámicos (palabra resaltada, estilos) | Sí | No (ya hay tiempos por palabra) |
| Títulos prediseñados | Miles | 4 plantillas y las propias |
| Animaciones de texto | Muchas | Parcial: 7 de entrada y salida |
| Texto curvo o en trazado, textura, degradado, brillo, 3D | Sí | No |

### 4.5 Contenido y biblioteca

Cifras de la versión de pago de Filmora según su tabla de precios.

| Contenido | Filmora | Nova |
|---|---|---|
| Transiciones | Más de 11 000 | 7 propias y las OpenFX |
| Efectos y filtros | Más de 18 000 | Sin filtros propios; solo OpenFX |
| Títulos | Más de 52 000 | 4 |
| Música | Más de 45 000 | Ninguna |
| Efectos de sonido | Más de 19 000 | Ninguno |
| Video e imágenes de archivo | Más de 1,1 millones | Ninguno |
| Plantillas, stickers, gráficos animados | Sí | No (solo plantillas propias) |
| Biblioteca con miniaturas, favoritos y búsqueda | Sí | No (tarjetas con un símbolo) |

### 4.6 Grabación

Filmora graba pantalla, ventana, juego, cámara, micrófono y audio del sistema en pistas separadas,
con anotaciones, marcadores y teleprompter. **Nova no graba nada.**

### 4.7 IA visual y generativa

| Función | Filmora | Nova |
|---|---|---|
| Quitar el fondo y recortar objetos | Sí | Sí (MODNet, BiRefNet, SAM 2) |
| Reencuadre automático | Sí | Sí |
| Aumentar resolución e interpolar fotogramas | Sí | Sí (Real-ESRGAN, RIFE) |
| Detectar escenas | Sí | Sí |
| Borrar objetos | Sí | No |
| Pixelar caras | Sí | No |
| Retoque de piel, reiluminación, visión nocturna, contacto visual | Sí | No |
| Analizar, etiquetar y buscar en los medios | Sí | No |
| Clips cortos automáticos | Sí | No |
| Texto o imagen a video, extender clips, generar imágenes | Sí (nube) | No |
| Idea o guion a video, miniaturas, storyboard | Sí (nube) | No |
| Asistente conversacional (AI Mate) | Sí | No |

### 4.8 Importación y exportación

| Función | Filmora | Nova |
|---|---|---|
| MP4, MOV, WebM, MKV; H.264, HEVC, AV1, ProRes | Sí | Sí (además VP9), también por GPU |
| WMV, AVI, GIF, secuencias de imágenes, solo audio | Sí | No |
| Guardar un fotograma como imagen | Sí † | No |
| Ajustes predefinidos por dispositivo o red social | Sí | No (resolución, fps y calidad) |
| Publicar en YouTube, Vimeo, TikTok | Sí | No |
| Exportación por lotes | Sí | No |
| Fotos RAW y SVG | Sí | No comprobado |

## 5. Lo que no conviene copiar (uso personal)

| Descartado | Motivo |
|---|---|
| Cuentas, créditos, nube, sincronización entre dispositivos, marketplace | Sin sentido para un solo usuario |
| Publicación directa y analítica de redes | Mucho trabajo de autenticación; subir el archivo a mano basta |
| Grabar DVD, versiones móviles | Poco uso |
| **Linux y macOS** (pendiente en la hoja de ruta) | Solo se usa en Windows |
| Igualar el número de recursos | Imposible; se sustituye por efectos paramétricos y fuentes libres |
| Reencuadre 360° | Solo si hay cámara 360 (filtro `v360` disponible) |

## 6. Plan de desarrollo

Tamaño relativo: **S** pequeño · **M** medio · **L** grande · **XL** muy grande. Cada fase se cierra
como hasta ahora: pruebas automáticas, comprobación en la aplicación real y nada simulado presentado
como terminado. Los filtros de FFmpeg citados están en la compilación que usa el proyecto.

### Etapa A — Igualar lo que se usa a diario

#### F7 · Básicos de edición, audio y exportación ✅

Completada el 30-11-2026 (detalle y límites en la [hoja de ruta](ROADMAP.md)). Las tablas de la
sección 4 describen el estado anterior a esta fase.

| Entrega | Cómo | Tamaño |
|---|---|---|
| Voltear, punto de anclaje, congelar fotograma, guardar fotograma | Compositor y ediciones del núcleo | S |
| Exportar solo audio, GIF y secuencia de imágenes | FFmpeg | S |
| Ajustes predefinidos (YouTube, Shorts, TikTok…) y cola de exportación | Interfaz sobre el exportador | M |
| Medidores de nivel y mezclador de pistas con paneo | Mezclador de audio | M |
| Ecualizador, compresor y normalización LUFS | `equalizer`, `acompressor`, `loudnorm` | M |
| Atenuar la música bajo la voz | El VAD ya existente genera keyframes de volumen | S |
| Grabar voz en off sobre la línea de tiempo | Captura con miniaudio | M |
| Estabilización | `vidstabdetect` / `vidstabtransform` en dos pasadas | M |
| Reducir ruido y parpadeo de video, corregir lente | `hqdn3d`, `nlmeans`, `deflicker`, `lenscorrection` | M |

**Hecho cuando:** se puede montar un video con voz, música y exportación para redes sin otra
herramienta.

#### F8 · Efectos, transiciones, títulos y biblioteca (mayor salto visible)

| Entrega | Cómo | Tamaño |
|---|---|---|
| Sistema de efectos propios en GPU, apilables y con keyframes | Sombreadores en el compositor | L |
| 30–40 efectos y filtros (desenfoque, nitidez, viñeta, brillo, mosaico, grano, glitch…) | Sobre el sistema anterior | L |
| Decenas de transiciones | Adaptar la colección abierta *gl-transitions* (revisar la licencia de cada una) | M |
| Nueva biblioteca: pestañas, miniaturas animadas, favoritos y búsqueda | QML | L |
| Capas de ajuste y track matte | Compositor | M |
| Animaciones de entrada, salida y combinadas para cualquier clip | Keyframes predefinidos | M |
| Editor de curvas Bézier y desenfoque de movimiento | Núcleo e interfaz | M |
| Títulos con degradado, brillo, curva; 30 plantillas | Motor de títulos | L |
| Formas, trazados, pantalla dividida y stickers animados | Capas vectoriales; evaluar Lottie | L |
| Probar efectos OpenFX libres (p. ej. openfx-misc) como atajo | El anfitrión ya existe; sin probar con ese paquete | S |

**Hecho cuando:** un video corto con aspecto cuidado se hace solo arrastrando de la biblioteca.

#### F9 · Grabación

| Entrega | Cómo | Tamaño |
|---|---|---|
| Pantalla completa, ventana o región | `ddagrab` / Windows Graphics Capture con codificación NVENC | L |
| Cámara, micrófono y audio del sistema en pistas sincronizadas | DirectShow o Media Foundation y WASAPI *loopback* | L |
| Marcadores durante la grabación, teleprompter | Interfaz | S |
| Anotaciones en vivo | Ventana superpuesta | M |

**Hecho cuando:** una grabación de 30 minutos entra en la línea de tiempo sin desfase audible.

### Etapa B — Igualar la IA

#### F10 · IA de edición (local)

| Entrega | Candidato (verificar licencia, calidad y memoria antes de integrar) | Tamaño |
|---|---|---|
| Subtítulos dinámicos con estilos | Tiempos por palabra ya disponibles | M |
| Montaje automático al ritmo | Pulsos ya detectados | M |
| Traducción a más idiomas y corrección ortográfica | NLLB u Opus-MT adicionales | M |
| Mejorar la voz | DeepFilterNet | M |
| Pixelar caras | Detector de caras ONNX y seguimiento | M |
| Igualar color y corrección automática | Algoritmos estadísticos | M |
| Color local por máscara de IA | SAM 2 ya integrado | M |
| Buscar y etiquetar medios | CLIP | L |
| Borrar objetos | LaMa (imagen), ProPainter (video) | L |
| Retoque, reiluminación, visión nocturna | Evaluar modelos | L |
| Clips cortos automáticos | Transcripción, escenas y reencuadre existentes | L |
| Seguimiento planar | Homografía | L |

#### F11 · IA generativa

La referencia usa modelos en la nube. Con la **RTX 3050 de 8 GB**:

| Entrega | Vía propuesta | Tamaño |
|---|---|---|
| Generar imágenes y miniaturas | Conectar con la instalación local de Stable Diffusion por su API | M |
| Imagen o texto a video, extender clips | Local con modelos ligeros: clips cortos, baja resolución y lentos. APIs libres opcionales | L |
| Generar música y efectos de sonido | Modelos locales (evaluar) | L |
| Más voces y cambio de voz | Evaluar modelos | M |
| Asistente que edita por órdenes escritas | Modelo local o API que escribe scripts `movix` (con deshacer ya garantizado) | M |
| Guion a video | Asistente, texto a voz y material de archivo | L |

### Etapa C — Superar

| Mejora | Por qué supera a la referencia | Tamaño |
|---|---|---|
| Asistente local sobre toda la API de scripts | Sin créditos ni conexión, y cada acción se puede revisar y deshacer | L |
| Color secundario avanzado (curvas tono contra tono/saturación, varias etapas, exportar LUT) | Se acerca a un editor de color profesional | L |
| Automatizaciones por carpeta: transcribir, limpiar, subtitular y exportar por lotes | Flujo propio a medida | M |
| Material libre integrado (Pexels, Pixabay, Freesound con clave propia) y bibliotecas locales | Recursos sin suscripción | M |
| Suites CUDA/OpenCL de OpenFX | Más plugins con aceleración | L |
| Rendimiento: copia cero con efectos, caché de render | Fluidez con proyectos pesados | L |

### Orden y dependencias

`F7 → F8 → F9 → F10 → F11 → Etapa C`

- F7 va primero porque son entregas pequeñas de uso inmediato.
- F8 es la de mayor trabajo y la que más acerca el producto a Filmora; el sistema de efectos
  precede a las capas de ajuste y a la biblioteca.
- F9 es independiente y puede adelantarse si grabar es prioritario.
- Tareas menores pendientes: el texto de «Acerca de» aún habla de la fase F5 y el README cita 102
  pruebas (hoy son 192).

## 7. Decisiones tomadas (30-11-2026)

1. **Orden:** el propuesto; se empieza por F7.
2. **Publicación:** se siguen publicando los instaladores (se usa en dos computadoras).
3. **Idioma:** todo en español latino (Perú); no se mantiene la traducción al inglés.
4. **Licencias de modelos:** se aceptan los de uso no comercial, informando antes sus condiciones y
   esperando confirmación, tanto para usarlos como para instalarlos.
5. **IA generativa:** solo local o APIs libres; nada de pago.

## 8. Fuentes

- <https://filmora.wondershare.com/whats-new-in-filmora-video-editor.html>
- <https://support.wondershare.com/how-tos/filmora/whats-new-in-filmora-16.html>
- <https://filmora.wondershare.com/video-editor/>
- <https://filmora.wondershare.com/ai-features.html>
- <https://filmora.wondershare.com/filmora-features.html>
- <https://filmora.wondershare.com/tech-spec.html>
- <https://filmora.wondershare.com/pricing.html>
- <https://filmora.wondershare.com/guide/member-plan.html>
- <https://addremoveprograms.com/application/filmora/> (compilación 16.0.16, terceros)
