# Hoja de ruta de Nova MovixStudio

Decisiones de base: GPLv3 · Windows primero (Linux/macOS en F6) · interfaz en español de Perú ·
C++20 + Qt 6 (QML, RHI) + FFmpeg + miniaudio · IA local en un proceso separado (ONNX Runtime,
whisper.cpp) · cada módulo se entrega probado; nada simulado se presenta como terminado.

## F0 — Fundaciones ✅

Repositorio, compilación, decodificación de video (D3D11VA/CPU) y audio, salida de audio con reloj,
reproductor con sincronía A/V, visor en GPU, interfaz básica, i18n, pruebas, instalación.

## F1 — Editor mínimo funcional ✅

- [x] Modelo de proyecto, ediciones puras con invariantes, deshacer/rehacer por instantáneas
- [x] Archivo `.mxproj` versionado con rutas relativas, autoguardado y recuperación
- [x] Motor de línea de tiempo: lectores por clip, composición por fotograma, mezclador de audio
- [x] Compositor GPU único para visor y exportación (Qt RHI, también fuera de pantalla)
- [x] Codificador: H.264/HEVC/AV1/VP9/ProRes por CPU y NVENC/AMF/QSV, AAC/Opus/PCM, MP4/MOV/WebM/MKV
- [x] Reproductor de la línea de tiempo (sustituye al de F0) con ediciones en caliente
- [x] Interfaz de editor: biblioteca de medios, visor programa/medio, inspector, línea de tiempo
      multipista (mover, recortar, dividir, imán, zoom, pistas), exportación, ajustes del proyecto
- [x] 49 casos de prueba (Debug y Release) + verificación manual de la app con capturas

### Correcciones que salieron de las pruebas

- Pre-roll en la búsqueda de audio (sin transitorios al buscar) y reapertura cerca del inicio para
  no perder el primer bloque de un AAC (afectaba a la vista previa y a la exportación).
- Al ajustar el proyecto al primer clip, la posición de soltado se convierte de fps.

### Limitaciones conocidas (pasan a F2)

- La decodificación por GPU copia cada fotograma a memoria del sistema (sin ruta de copia cero).
- La exportación es secuencial (decodificar → componer → codificar): ~50 fps en 1080p60 en el
  equipo de desarrollo; paralelizar las etapas debería acercarse a ~120 fps.
- Las imágenes fijas no se pueden usar todavía en la línea de tiempo.
- Soltar o mover siempre sobrescribe (no hay modo de inserción con desplazamiento) y el audio de
  un clip de video no se puede separar a una pista de audio.
- Falta copiar/pegar, selección por recuadro y edición de varios clips a la vez en el inspector.
- El contenido de 10 bits se muestra a 8 bits; sin HDR.
- Los mensajes de error del motor de medios aún no son traducibles.
- La carpeta distribuible ocupa ~250 MB (sin depurar plugins de Qt ni reducir FFmpeg).

## F2 — Edición completa ✅

- [x] Valores animables con keyframes (lineal, mantener, suave) que se mueven con el clip
- [x] Transformación (posición, escala, rotación, opacidad) en el compositor y sobre el visor
- [x] Fundidos de video y audio; volumen animable por clip y volumen por pista
- [x] Velocidad constante por clip (0,25×–8×), audio con tono conservado (atempo)
- [x] Transiciones entre clips contiguos: disolver, fundido a negro, barridos, empujes, deslizar
- [x] Títulos (QPainter) e imágenes fijas con transparencia (capas RGBA)
- [x] Separar audio, modo inserción, copiar/cortar/pegar
- [x] Formato `.mxproj` v2 (abre los v1)
- [x] Exportación en cadena de tres hilos
- [x] 62 casos de prueba en Debug y Release, prueba aleatoria con 18 operaciones

### Correcciones que salieron de las pruebas

- `setTransition` con clips de un fotograma llamaba a `std::clamp` con límites invertidos.
- El reloj de audio se suaviza (sigue el tiempo real y se corrige hacia el audio): con dispositivos
  de periodo largo o irregular el video avanzaba a saltos. Tras una búsqueda no informa de un
  instante anterior al pedido.
- La prueba de cadencia usa el dispositivo de audio real y una espera precisa (el virtual y
  `sleep_until` dependen de la resolución del temporizador de Windows).

### Pendiente (pasa a F3 o posterior)

- *Speed ramping* (velocidad variable) y reproducción inversa.
- Elegir la interpolación de un keyframe desde la interfaz (el núcleo y el archivo ya la admiten).
- Recorte (crop) como propiedad del clip; animaciones de texto predefinidas.
- Atajos configurables y proxies automáticos.
- Decodificación de copia cero y conversión RGBA→YUV en la GPU para exportar (hoy la composición
  y esa conversión limitan a ~94 fps en 1080p60).
- Selección por recuadro y edición de varios clips a la vez en el inspector.

## F3 — Color y composición ✅

- [x] Compositor con lienzo propio en coma flotante (RGBA16F) y pasadas adicionales para los modos
      de fusión que leen el fondo; sin modos de fusión (ni scopes) dibuja directamente en el
      destino, en una sola pasada. Misma ruta en el visor y en la exportación
- [x] Corrección de color por clip aplicada en la GPU como LUT 3D (33³) generada en la CPU:
      exposición, contraste, saturación, intensidad, temperatura, matiz, altas luces, sombras,
      blancos, negros; ruedas lift/gamma/gain; curvas general y RGB (monótonas); HSL en 8 gamas;
      LUT `.cube` 1D/3D con intensidad; copiar/pegar la corrección
- [x] Corrección de color animable: keyframes con la corrección completa (lineal, mantener, suave);
      entre dos keyframes se mezclan sus LUT, así que se animan también curvas, HSL y LUT
- [x] OpenColorIO 2.6 con el config de estudio de ACES incluido: 28 espacios de cámara (S-Log3,
      V-Log, LogC, C-Log…) llevados a la señal del proyecto con la vista estándar de su pantalla,
      dentro de la misma LUT del clip
- [x] 10 bits y HDR: decodificación P016, señales PQ y HLG (Rec.2020) detectadas y convertidas a la
      de trabajo del proyecto (SDR Rec.709, HDR10 o HLG; SDR a 203 nits; mapeo de tonos a SDR);
      visor HDR mostrado en SDR; exportación de 10 bits con la señalización y los metadatos HDR10
- [x] Clave de croma (distancia en Cb/Cr sobre la señal de la fuente, borde suave, supresión del
      derrame) con cuentagotas
- [x] Hasta 8 máscaras por clip (rectángulo, elipse, lineal y forma libre de Bézier) que se suman,
      restan o intersecan, con difuminado, inversión y keyframes; edición de puntos sobre el visor
- [x] 14 modos de fusión (fórmulas de W3C) y recorte animable
- [x] Clips compuestos: secuencias anidadas que se crean desde la selección, se abren para
      editarlas (ruta de navegación), se recortan, cambian de velocidad, admiten efectos y se
      pueden deshacer; vídeo compuesto en una textura transparente y audio mezclado recursivamente
- [x] Scopes: forma de onda, desfile RGB, vectorscopio (con objetivos y línea de piel) e histograma
- [x] Formato `.mxproj` v4 (abre v1–v3)
- [x] 91 casos de prueba en Debug y Release; la GPU coincide con la referencia en la CPU
      (corrección ≤ 1 nivel, cada modo de fusión ≤ 2, PQ ≤ 0,03 %), exportación HDR10 verificada al
      decodificarla; prueba aleatoria de 3000 ediciones que incluye compuestos, máscaras y color

### Correcciones que salieron de las pruebas

- Con una capa normal y otra con fusión en la misma pasada, la segunda leía un fondo sin copiar.
- La lectura de la GPU para los scopes se completa en el fotograma siguiente: en pausa no llegaba
  nunca; ahora el visor pide otro refresco solo mientras hay una lectura o una imagen nueva.
- El disco de las ruedas de color se genera en C++ (el `Canvas` de QML no mostraba los píxeles
  escritos con `putImageData`).
- Al arrastrar un punto de una máscara de forma libre, la lista de tiradores se recreaba y se
  perdía el arrastre.
- En proyectos HDR la clave de croma se calculaba después de convertir la señal y no coincidía
  con el color clave (tomado de la fuente).

### Limitaciones conocidas

- El visor muestra los proyectos HDR convertidos a SDR (no usa la salida HDR de Windows).
- La corrección, los modos de fusión y la clave trabajan sobre la señal codificada (no en luz
  lineal); los modos de fusión dentro de un compuesto suponen un fondo opaco. *(Luz lineal y
  fusiones en compuestos: resuelto en F6.)*
- Los puntos de las máscaras de forma libre no se animan (sí su posición, tamaño, giro y borde).
- Deshacer un clip compuesto exige velocidad 1× y sobrescribe lo que haya en su sitio. *(Resuelto
  en F6.)*
- Pendientes de F2 que siguen abiertos: *speed ramping*, interpolación de keyframes en la interfaz,
  animaciones de texto, atajos configurables, proxies, copia cero, selección por recuadro.

## F4 — IA de audio y texto (local) ✅

- [x] Proceso `movix-ai-worker` aparte (un fallo o falta de memoria no cierra el editor): JSON por
      líneas en stdin/stdout, cola de trabajos, progreso, cancelación y detección de caídas
- [x] Gestor de modelos: catálogo con tamaño, licencia y SHA-256; descarga verificada sobre la
      marcha (`.part` → renombrado solo si coincide); carpeta en `%LOCALAPPDATA%\MovixStudio\models`
- [x] whisper.cpp 1.8 con el backend de CPU de ggml en variantes (SSE4.2…AVX-512) elegidas en tiempo
      de ejecución (*overlay port* de vcpkg): AVX2 en el equipo de desarrollo, ~6× más rápido que la
      compilación genérica
- [x] Transcripción con marcas por palabra (DTW sobre las cabezas de alineamiento del modelo) y
      bordes ajustados a los tramos de voz de Silero VAD; idioma automático o elegido; se guarda en
      el medio (`.mxproj` v5) y se reutiliza
- [x] Subtítulos automáticos: palabras llevadas a la línea de tiempo a través de los clips
      (recortes, velocidad, pistas silenciadas, audio separado, compuestos), agrupadas por pausas,
      frases, duración y longitud, en líneas equilibradas; pista de títulos editable; SRT
      importar/exportar
- [x] Edición por texto: pestaña Texto con las palabras de la línea de tiempo; borrar palabras corta
      ese tramo en todas las pistas desbloqueadas cerrando el hueco (sincronía intacta)
- [x] Eliminar silencios con Silero VAD: silencio mínimo, margen y umbral configurables
- [x] Reducción de ruido por clip con RNNoise (filtro `arnndn` de FFmpeg) con intensidad ajustable,
      en reproducción y exportación, sin desfase (el retardo de 10 ms se compensa y cada búsqueda
      precalienta la red 0,3 s)
- [x] Detección de ritmo (flujo espectral por bandas, tempo por autocorrelación y pulsos por
      programación dinámica): marca los pulsos de la música como marcadores
- [x] Marcadores en la línea de tiempo (por secuencia, en el `.mxproj`, con imán, Ctrl+M, Alt+←/→)
- [x] Detección de escenas (luz, color y composición con umbral adaptativo): divide el clip en sus
      planos
- [x] Texto a voz con Kokoro 82M (ONNX) y eSpeak NG (fonemas): 3 voces en español y 2 en inglés
- [x] Traducción de subtítulos español ↔ inglés con Opus-MT (Marian en ONNX + SentencePiece)
- [x] Separación de voz y música con HTDemucs v4 (ONNX): dos pistas nuevas alineadas con el clip
- [x] ONNX Runtime 1.31 (CPU, MIT) descargado y verificado por CMake; eSpeak NG compilado con un
      *overlay port* de vcpkg

### Correcciones que salieron de las pruebas

- El ggml de vcpkg se compila sin AVX (`GGML_NATIVE=OFF`, todo apagado): la transcripción tardaba
  34 s para 10 s de audio. El *overlay port* compila todas las variantes y carga la mejor.
- Las marcas de tiempo por token de Whisper se desviaban hasta 1 s (palabras dentro de silencios);
  DTW + el ajuste a la voz las dejan a menos de 0,15 s.
- Un subtítulo de 84 caracteres no siempre cabe en 2×42 cortando por palabras: el corte de
  subtítulos comprueba el reparto real en líneas.
- `TapHandler` no da los modificadores del clic (Mayús+clic en la transcripción): se usa `MouseArea`.
- RNNoise retrasa su salida 480 muestras: sin compensarlo, la voz filtrada iba 10 ms tarde.
- El flujo espectral por bins daba mucho más peso a la caja que al bombo y el tempo salía a la
  mitad (150 → 75 BPM); por bandas logarítmicas, y sumando los retardos vecinos, sale el correcto.
- `setFrameRate` solo convertía las pistas de la secuencia activa: los clips compuestos quedaban con
  los fotogramas de la velocidad anterior.

### Limitaciones conocidas

- La IA se ejecuta en la CPU. La GPU (DirectML o CUDA) queda pendiente de decidir: el paquete de
  DirectML incluye un redistribuible propietario de Microsoft. *(Resuelto en F5 sin componentes propietarios:
  Whisper con Vulkan y los modelos ONNX con WebGPU. Kokoro y Opus-MT siguen en la CPU porque en la
  GPU van más lentos; ver F6.)*
- El inglés de Kokoro se fonetiza con eSpeak (el modelo original usa un léxico propio): suena algo
  menos natural que el español. La traducción usa búsqueda voraz (sin *beam search*). *(Las dos
  cosas, resueltas en F6: léxico de Kokoro y búsqueda en haz.)*
- La detección de escenas no reconoce los fundidos lentos; la de ritmo supone un tempo constante.
  *(Fundidos y disolvencias, y tempo variable: resuelto en F6.)*

## F5 — IA visual (local) ✅

- [x] GPU 100 % libre: whisper.cpp con Vulkan (cargador de Khronos, sin Vulkan SDK) y ONNX Runtime
      con el proveedor WebGPU (plugin oficial MIT; Dawn sobre Vulkan, sin `dxil.dll` propietario).
      Si un modelo no cabe en la GPU, la sesión se recarga en la CPU y repite (nunca falla por la GPU)
- [x] Mates de IA por clip: video en escala de grises cuya luma es la opacidad, decodificado al
      instante de la fuente y combinado con las máscaras (`.mxproj` v6); invertir o quitar
- [x] Quitar el fondo: MODNet (personas, en GPU: ~7 fps en 1080p, 3,7× la CPU) y BiRefNet lite
      (cualquier sujeto; en CPU porque supera el límite de búferes del proveedor WebGPU; en GPU
      desde F6)
- [x] Seleccionar un objeto con un clic (SAM 2.1 tiny, en GPU) y seguirlo por el clip
- [x] Seguimiento de movimiento: correlación cruzada normalizada sobre luma y croma con plantilla
      gaussiana adaptable; anima la máscara y mueve con ella los clips adjuntos (títulos, imágenes)
- [x] Reencuadre automático a 9:16, 1:1 o 4:5: cambia el formato del proyecto, escala para cubrir
      y anima la posición siguiendo al sujeto (MODNet o, sin personas, lo que destaca del fondo)
- [x] Aumentar la resolución ×2/×4 (Real-ESRGAN general x4v3, por teselas, en GPU) y cámara lenta
      suave ×2/×4 (RIFE 4 con paso de tiempo, en GPU); el audio original se conserva separado

### Correcciones que salieron de las pruebas

- Dawn no encontraba `vulkan-1.dll` (lo busca junto a su DLL) y caía a Direct3D 12: se copia el
  cargador de Vulkan de vcpkg junto a los ejecutables.
- Cerrar un proceso con sesiones de ONNX Runtime vivas en el plugin WebGPU fallaba
  (`0xc0000409`): el entorno y las sesiones no se destruyen al salir.
- El rastreador solo con luma perdía objetos que se distinguen del fondo por el color.
- La prueba del escalado medía PSNR, que favorece el desenfoque; ahora mide la nitidez recuperada.
- `frameToRgba` no admite fotogramas RGBA de entrada (la referencia bilineal de una prueba era basura).

### Limitaciones conocidas

- BiRefNet en la CPU tarda ~10 s por fotograma (1024 × 1024): para video, mejor «Personas» o el
  clic con SAM 2. HTDemucs sigue en la CPU (crear su sesión en la GPU cuesta más de lo que ahorra).
  *(Resuelto en F6: los dos van en la GPU.)*
- La primera ejecución en la GPU tarda unos segundos más (el controlador compila los sombreadores).
- SAM 2 se propaga desde el cabezal hasta el final del clip (no hacia atrás) guiándose por la
  máscara anterior; con oclusiones largas puede perder el objeto. *(Hacia atrás: resuelto en F6.)*
- El seguimiento usa una región rectangular sin escala ni giro; el reencuadre solo desplaza en
  horizontal (pensado para pasar de un video horizontal a vertical, cuadrado o 4:5).
  *(Escala y giro, y reencuadre en los dos ejes: resuelto en F6.)*

## F6 — Pulido y ecosistema (en curso)

Orden acordado: instalador y actualizaciones → OpenTimelineIO → multicámara → el resto.

- [x] Instalador MSI (WiX 4+, con CPack) en español: menú Inicio y escritorio, asociación de los
      `.mxproj`, icono y datos de versión en el ejecutable, actualización mayor sobre la versión
      anterior; y ZIP portable. Las DLL se resuelven al instalar (OpenColorIO arrastraba siete que
      faltaban en la carpeta instalada) y la biblioteca de ejecución de MSVC va junto al programa
- [x] Sin componentes propietarios ni sobrantes: fuera `dxil.dll`/`dxcompiler.dll`, el compilador
      de sombreadores que ya trae Windows, OpenGL por software, `vc_redist.x64.exe` y los
      complementos de depuración de QML (407 → 349 MB instalados; MSI de 109 MB)
- [x] Avisos de terceros y texto de cada licencia en `licenses/`, con dónde obtener el código de
      los componentes copyleft
- [x] Actualizaciones: consulta la versión más reciente (API de versiones de GitHub) al iniciar,
      como mucho una vez al día y desactivable, o desde Ayuda; con el MSI instalado descarga el
      instalador, comprueba su SHA-256 (resumen que publica GitHub) y lo abre al cerrar la
      aplicación; si no, ofrece la página de la versión. Se puede omitir una versión
- [x] OpenTimelineIO: importar y exportar la línea de tiempo (`.otio`, Archivo o arrastrando el
      archivo) con lector y escritor propios en `core/Otio` (vcpkg no tiene OTIO y el formato es
      JSON). Viajan pistas (ocultas/silenciadas), clips, huecos, transiciones, velocidad
      (`LinearTimeWarp`), títulos (`GeneratorReference`), compuestos (pilas anidadas) y marcadores.
      El audio de los clips de video sale en pistas de audio aparte y al importar se vuelve a unir
      al clip de video que coincide. Admite `Clip.1`/`Clip.2`, medios con código de tiempo, rutas
      relativas, colecciones y medios que faltan (se conservan para reconectarlos). Verificado con
      la biblioteca oficial (OpenTimelineIO 0.18 lee lo que exportamos y un archivo suyo se importa
      en las pruebas). Los efectos de imagen no tienen equivalente en OTIO y no se exportan
- [x] Multicámara: se eligen varias grabaciones en la biblioteca (Ctrl+clic) y se crea un clip
      multicámara sincronizado por el audio (GCC-PHAT a 8 kHz, desfase con precisión de
      submuestra; las que no se pueden sincronizar se alinean al inicio y se avisa) o alineado al
      inicio. Es un compuesto cuya secuencia tiene un ángulo por pista de video (y los micrófonos
      aparte en pistas de audio); el clip guarda el ángulo que se ve y el audio que suena (el del
      ángulo o uno fijo). Vista «Multicámara» del visor: todos los ángulos en cuadrícula (la compone
      el propio reproductor), rotulados, con el activo resaltado; las teclas 1–9 o un clic cortan
      al ángulo en el cabezal, también reproduciendo. Se ajusta la sincronía abriendo el clip; al
      romperlo queda el ángulo y el audio elegidos; en OTIO se exporta lo que se ve y se oye.
      `.mxproj` v7 *(Desde la ampliación de más abajo: cualquier duración y deriva corregida; en
      OTIO, todos los ángulos.)*
- [x] Plantillas propias: de título (estilo, posición, duración y fundidos; se guardan desde las
      propiedades de un título y aparecen en la pestaña Títulos) y de proyecto (ajustes, pistas,
      títulos, marcadores y medios; Archivo → Nuevo desde plantilla). En la carpeta de datos
- [x] Scripts en JavaScript (QJSEngine) con una API `movix` para consultar y editar el proyecto
      ([docs/SCRIPTS.md](SCRIPTS.md)): menú Scripts con cinco incluidos y los de la carpeta del
      usuario. Un script es un paso de deshacer y, si falla, no cambia nada; sin acceso a archivos
      ni red y con un límite de 10 s
- [x] OpenFX: anfitrión propio (`src/ofx`, sobre las cabeceras oficiales 1.4, BSD-3) para plugins
      de efectos de terceros en los clips con imagen. Busca en `OFX_PLUGIN_PATH`,
      `%CommonProgramFiles%\OFX\Plugins` y la carpeta del usuario; describe cada plugin una vez y
      crea una instancia por aparición del clip. Suites de propiedades, efecto, parámetros, memoria,
      hilos y mensajes; imágenes RGBA de 8 bits o en coma flotante, fotograma completo, de abajo
      arriba como pide OFX; un fallo dentro del plugin no cierra el editor. Pestaña Efectos: añadir,
      activar, reordenar y quitar, con controles generados (números, casillas, listas, colores,
      vectores). `.mxproj` v8. Verificado con un plugin propio hecho con la biblioteca de apoyo
      oficial y con cuatro ejemplos del repositorio de OpenFX (API en C y biblioteca de apoyo)
- Linux y macOS: descartados el 30-11-2026 (la aplicación es de uso personal en Windows)

### Mejoras pendientes de fases anteriores (orden pedido)

- [x] Velocidad variable (keyframes de velocidad, integrada fotograma a fotograma) y clips al revés
      (también combinados). Video hacia atrás por bloques de 1 s guardados (sin buscar en cada
      fotograma); audio a velocidad variable o al revés leído por ventanas y remuestreado (cambia
      el tono, como una cinta). OTIO: al revés como velocidad negativa; la variable, como su media
- [x] Interpolación de los keyframes desde la interfaz: clic derecho en el rombo del keyframe
      (también en los de color): lineal, suave o mantener; la forma del icono la indica
- [x] Animaciones de texto: de entrada y de salida (fundido, deslizar desde cada lado, zoom y
      máquina de escribir, que dibuja los caracteres en su sitio) con su duración
- [x] Atajos configurables: Editar → Atajos de teclado (pulsar la combinación nueva; quita el
      atajo a la acción que lo usaba y avisa; restablecer uno o todos). Se guardan en la
      configuración y los menús muestran los actuales
- [x] Selección por recuadro (arrastrar en una zona vacía; Ctrl o Mayús añade) y edición de varios
      clips a la vez en el inspector: activos, opacidad, escala, volumen, velocidad, al revés,
      fundidos y pegar el color, cada cambio en un solo paso de deshacer
- [x] Proxies automáticos: los medios de más de 1080p se copian a 540p (H.264, una clave cada
      medio segundo) en segundo plano; la vista previa los usa y la exportación, el original.
      Se reconocen en otros proyectos, se crean o borran a mano desde el menú del medio y se
      desactivan en Ver → Usar proxies en la vista previa
- [x] Exportación más rápida: conversión a NV12 en la GPU (sin bajar RGBA) y decodificación de
      copia cero con D3D11VA en el mismo dispositivo que compone. 1080p60 con NVENC: de ~115 a
      ~190 fps (decodificar 1,1 · componer 3,1 · codificar 4,0 ms); el límite es el codificador.
      La vista previa todavía baja los fotogramas a memoria *(resuelto: copia cero en la vista
      previa, más abajo)*
- [x] Forma animada de las máscaras de forma libre: keyframes de todos los puntos a la vez
      (fila «Forma» del panel de efectos); mover los puntos en otro instante crea su keyframe y
      añadir o quitar un punto lo hace en todos los keyframes
- [x] Composición en luz lineal (ajuste del proyecto): fusión, opacidad y fundidos mezclan luz;
      el lienzo RGBA16F guarda luz y la copia final vuelve a la señal del proyecto. La corrección
      de color sigue trabajando sobre la señal
- [x] Monitor HDR (Ver → Monitor HDR): ventana aparte, o a pantalla completa en la pantalla
      elegida, con la misma imagen que el visor. Con el HDR de Windows activo usa una cadena de
      intercambio scRGB en coma flotante: nits absolutos, compresión por encima del pico de la
      pantalla y proyectos SDR con su blanco SDR. Sin HDR muestra la conversión a SDR. Dibuja en
      su propio hilo y dispositivo D3D11; solo en Windows
- [x] BiRefNet y HTDemucs en la GPU. Al cargar un modelo para la GPU se reescriben, leyendo el
      protobuf directamente, los nodos que el proveedor WebGPU no admite o ejecuta muy despacio:
      Split de más salidas que búferes por sombreador → Slice, Sum → Add y ConvTranspose 1D de
      núcleo grande (la STFT inversa de HTDemucs) → MatMul y suma con solapamiento. Mismo
      resultado que en la CPU. BiRefNet pasa a media precisión (115 MB en vez de 224 MB; mate
      igual a ≤ 0,03/255 de media en fotos reales) para caber en 8 GB: ~1,1 s por fotograma
      1024² (CPU ~9,5 s). HTDemucs: ~0,5 s por ventana de 7,8 s (CPU ~3 s). Si un nodo aún falla
      en la GPU, solo ese nodo pasa a la CPU (se recuerda en `<modelo>.cpu-nodes`)
- [x] Seguimiento con escala y giro (IA → «Seguir el movimiento con escala y giro»): la plantilla
      se muestrea con una transformación de semejanza y se ajusta por descenso de coordenadas,
      anclada a la del primer fotograma para que el error no se acumule. La máscara crece y gira
      con el objeto, y los clips adjuntos conservan su separación, escalada y girada con él. En una
      tarjeta que avanza, crece ×1,8 y gira 69°: error ≤ 1,2 px, 0,6 % y 0,3°
- [x] SAM 2 hacia atrás: el clic recorta el objeto en todo el clip. Desde el fotograma del clic se
      segmenta hacia el principio por tramos de 1 s decodificados y recorridos al revés (las
      máscaras se guardan comprimidas a la resolución de SAM) y luego hacia el final
- [x] Escenas con disolvencias y fundidos: además de los cortes, se buscan tramos de 1/3 a 2,7 s
      en los que la imagen reducida pasa en línea recta de un plano al otro (una mezcla lo hace;
      el movimiento de cámara no). La disolvencia corta a mitad de la mezcla; el fundido a negro y
      la aparición, en el fotograma más uniforme del negro. Los cortes que caen dentro de una
      transición se descartan, y un fundido al principio o al final no separa escenas
- [x] Multicámara larga: las grabaciones de más de 10 minutos (o con desfases mayores) se
      sincronizan en dos pasos. Primero, uno grueso con la envolvente de inicios de sonido (cuatro
      bandas, 100 valores por segundo, cualquier desfase); después, uno fino a 8 kHz en tres
      puntos del solape, que mide la deriva entre los relojes de las grabadoras y la corrige con la
      velocidad del clip de ese ángulo. Cada archivo se decodifica una sola vez. Error: desfase
      ≤ 2 ms y deriva de ±5 ppm (20 min sintéticos, 100 ppm); con archivos de 13 min, desfase de
      11 min a 0,8 ms
- [x] Multicámara en OTIO: cada tramo es una pila con todos los ángulos en la que solo están
      activos el que se ve y el audio que suena, así que otros editores lo reproducen igual. Los
      metadatos guardan el ángulo y el audio, y al importar vuelve a ser una multicámara cuyos
      tramos comparten la secuencia. Comprobado con la biblioteca oficial (0.18.1)
- [x] Keyframes en los parámetros OpenFX: cada parámetro animable tiene su keyframe en el cabezal
      (con anterior/siguiente e interpolación, como el resto); en los de varios componentes
      (colores, vectores) los keyframes van en los mismos fotogramas, y las casillas y listas
      saltan de un valor a otro. El plugin lee el valor en cualquier instante, también entre
      fotogramas, y la suite de keyframes (número, instantes, índice, derivada e integral) responde
      con los del proyecto. Recortar el clip los mantiene en su instante. `.mxproj` v9 (los
      parámetros fijos siguen siendo números)
- [x] OpenFX en 10 bits y HDR: el video de más de 8 bits o con señal HDR pasa al plugin en coma
      flotante, convertido con la misma matriz que usa la GPU, y vuelve como RGBA de 16 bits en coma
      flotante que conserva su señal (PQ/HLG, Rec.2020). Con un efecto neutro, un clip HDR10 se ve
      igual que sin él (diferencia ≤ 0,0005); en 10 bits, el 60 % de los valores no caen en la
      rejilla de 8 bits. Si el plugin solo admite 8 bits, la imagen pasa por 8 bits pero no pierde
      la señal
- [x] Copia cero en la vista previa: el reproductor decodifica en el dispositivo Direct3D 11 de
      la ventana y los fotogramas no bajan a memoria. Componer 1080p60 pasa de ~240 a ~580 fps;
      reproduciendo, la aplicación usa ~30 % menos CPU. Lo que necesita los píxeles en la CPU
      (el cuentagotas de la clave) baja solo ese fotograma; con el monitor HDR abierto (otro
      dispositivo) y en los clips con efectos OpenFX se sigue usando la memoria.
      `MOVIX_NO_ZERO_COPY` la desactiva
- [x] Deshacer un clip compuesto a cualquier velocidad: cada clip recibe la velocidad (también
      variable) y la dirección con que lo mostraba el compuesto, y sus keyframes, fundidos y
      transiciones se recolocan con él; fotograma a fotograma se ve lo mismo que antes. Nada se
      sobrescribe: las pistas de video del compuesto siguen juntas y en orden sobre la suya (se
      intercala una pista nueva donde la de encima tiene algo en ese tramo) y el audio va a la
      primera pista libre
- [x] Fusiones dentro de un compuesto con fondo transparente: como en el W3C, donde no hay nada
      debajo la capa se ve tal cual (antes se mezclaba con negro)
- [x] Reencuadre en los dos ejes: se localizan el centro y el tamaño del sujeto, y el encuadre lo
      sigue en horizontal y en vertical; nuevo formato horizontal 16:9 (para videos verticales) y,
      opcional, acercarse (hasta ×2, con cambios lentos) cuando el sujeto ocupa poco
- [x] Pulsos con tempo variable: el tempo se estima en ventanas de 8 s cada segundo y se elige el
      recorrido más probable entre ellas (Viterbi, que castiga los saltos de octava); la
      programación dinámica sigue el periodo de cada instante. Con tempo constante se usa el
      global, como antes. Percusión sintética: accelerando de 90 a 150 BPM (79 de 79 pulsos a
      menos de 50 ms), ritardando de 140 a 100 (60 de 60) y salto de 100 a 128 (57 de 58)
- [x] Traducción con búsqueda en haz (4 hipótesis, como la configuración de Opus-MT): el
      decodificador evalúa las hipótesis en un mismo lote y se elige la de mayor log-probabilidad
      media. En frases de prueba, 4 de 6 traducciones más probables que con la voraz y ninguna
      peor («Hace un frío que pela»: «It's cold and cold» → «It's freezing»), casi sin más tiempo
- [x] OpenFX en clips compuestos: la secuencia se compone en la GPU (fuera de pantalla, sobre fondo
      transparente) y el plugin la recibe como imagen con su transparencia, en coma flotante y en la
      señal del proyecto si es HDR. Con un efecto neutro se ve igual que sin él (≤ 1/255; HDR10,
      idéntico). Lo que no se ve dentro del compuesto sigue sin verse aunque el plugin cambie su
      color. Al deshacer el compuesto sus efectos se pierden, como su color y sus máscaras
- [x] Generadores OpenFX: un plugin con contexto de generador crea un clip propio, como un título
      (pestaña Títulos → Generadores OpenFX: se arrastra a la línea de tiempo o con doble clic en el
      cabezal). Sus parámetros, con keyframes, van en las propiedades del clip, y admite efectos,
      color, máscaras y transformación como cualquier clip. En SDR Rec.709, en coma flotante si el
      plugin la admite; en el archivo (`.mxproj` v10) y en OTIO (`GeneratorReference`)
- [x] Transiciones OpenFX: los plugins con contexto de transición aparecen junto a las propias
      (pestaña Transiciones y propiedades del clip, con sus parámetros fijos). Cada lado del corte
      se compone en memoria con todo lo suyo y el plugin recibe las dos imágenes y el progreso; si
      falta el plugin queda una disolvencia. En OTIO viaja el plugin con sus parámetros. Cada plugin
      se describe en cada papel que admite (filtro, generador o transición), con sus parámetros de
      ese contexto. Verificado con plugins propios y con los ejemplos oficiales Noise, Rectangle
      (generadores) y Cross Fade (transición)
- [x] Interfaz de los plugins OpenFX sobre el visor (overlays): el botón ◎ del efecto (o del
      generador) la muestra sobre su capa. El plugin dibuja con OpenGL en un contexto propio fuera de
      pantalla (WGL, sin depender del visor Direct3D) y recibe el ratón en las coordenadas de su
      imagen; los parámetros que cambia pasan al proyecto como una edición (un paso de deshacer por
      arrastre, con keyframe si el parámetro está animado), y lo que no usa pasa a mover el clip.
      Verificado con un plugin propio y con el ejemplo oficial Overlay
- [x] IA en la GPU para el resto de modelos: medido y descartado. Whisper ya usa Vulkan y los
      modelos de imagen y HTDemucs, WebGPU; Silero VAD es diminuto. Kokoro y Opus-MT son modelos
      pequeños en los que el coste de cada llamada a la GPU pesa más que el cálculo: sus versiones
      de 8 bits usan operadores enteros que WebGPU no tiene (576 y 476 nodos a la CPU) y van más
      lentas que en la CPU (traducir 6 frases: 3,4 s en la CPU, 5,6 s en la GPU; Kokoro: ~0,5 s por
      frase en la CPU, 0,6–1 s en la GPU). En fp32, Kokoro acierta en la GPU pero tarda el doble que
      en la CPU; en fp16 da NaN. Opus-MT en q4f16 (`MatMulNBits`) empata en la GPU con la CPU
      (en haz, 2,4 s; la voraz, 2,9 s en la GPU y 2,2 s en la CPU), y en la CPU es un 35 % más
      rápido que el de 8 bits: queda como posible mejora de la CPU, no de la GPU
- [x] Opus-MT en q4f16 (pesos de 4 bits, `MatMulNBits`) en lugar de la versión de 8 bits, en la
      CPU: traducir es un 35–45 % más rápido en los dos sentidos (6 frases de español a inglés: 3,9 s
      → 2,3 s en haz; 5 de inglés a español: 2,8 s → 1,5 s). Las traducciones son equivalentes,
      con diferencias de estilo en ambas direcciones («Hey, how you doing?» por «¿Cómo estás?»,
      «sin fallar» por «sin falta», pero «If I'd known you'd come» donde la de 8 bits decía «If I
      knew»). Los archivos pesan más (78 + 82 MB por sentido en vez de 53 + 60): quien tuviera la
      versión anterior la verá como no instalada y tendrá que descargarla de nuevo
- [x] Keyframes en los parámetros de las transiciones OpenFX: cuentan desde el primer fotograma de
      la transición (en el inspector, con el cabezal dentro de ella), se recorren con ‹ › y viajan
      en el proyecto y en OpenTimelineIO como los de los efectos
- [x] Teclado en la interfaz de los plugins sobre el visor: al hacer clic en ella toma el foco y las
      teclas van al plugin (con su símbolo de OFX y su texto) antes que a los atajos de la
      aplicación; las que no usa siguen siendo atajos. Cada pulsación es un paso de deshacer
- [x] Voz en inglés de Kokoro con su léxico: adaptación a C++ del de misaki, el fonetizador con el
      que se entrenó el modelo (90 000 palabras con sus fonemas, reglas de -s, -ed e -ing, siglas
      letra a letra, «the», «to», «a» o «I» según el contexto). eSpeak solo fonetiza lo que no está
      (números, nombres poco comunes), con las mismas equivalencias que misaki. Corrige lo que
      eSpeak hacía mal con el modelo: «I» sin acento (Whisper no lo oía), «the» ante vocal, ɹ
      dobles («editor», «victory»), palabras pegadas («in the»). Sin el etiquetador gramatical de
      misaki: «read», «live» o «record» usan siempre su pronunciación habitual. El léxico (6 MB) se
      descarga con el modelo; quien ya lo tenga solo baja esos dos archivos. En 8 frases leídas
      por cada voz inglesa, Whisper entiende las 79 palabras (con eSpeak, 78)
- [x] OpenTimelineIO con DaVinci Resolve 21.1 y Kdenlive 26.08 (30-10-2026), con medios reales:
      un montaje con corte, disolvencia, hueco, título, audio y marcador, abierto en los dos y vuelto
      a exportar por ellos. Resolve conserva todo menos el título (propio de Nova MovixStudio: queda como
      clip sin medio); Kdenlive pierde además la disolvencia (su OTIO no tiene transiciones). Lo
      que exportan se importa entero en Nova MovixStudio. Corregido en el camino: Kdenlive no encontraba
      los medios porque exportábamos URL `file:///` (ahora rutas absolutas, como escriben los dos) y
      mostraba los marcadores sin nombre (lee el comentario: ahora va en los dos campos); los
      efectos desactivados que Resolve pone en cada clip ya no dan aviso. Sus archivos quedan como
      pruebas (`tests/data/otio/resolve.otio` y `kdenlive.otio`)
- [x] Títulos en OTIO para otros editores: cada título distinto se exporta como un PNG con
      transparencia del tamaño del proyecto, en la carpeta `<nombre>_titulos` junto al `.otio`, y su
      clip lo referencia como a cualquier imagen (ruta absoluta). Los metadatos del clip conservan el
      título: al importar en Nova MovixStudio vuelve a ser editable, salvo que otro editor haya cambiado
      el archivo del clip. La imagen muestra el título quieto (sin sus animaciones). Pendiente de
      comprobar en Resolve y Kdenlive
- [x] OpenFX en la GPU: el anfitrión ofrece la *suite* de render por OpenGL de OFX 1.4. Los plugins
      que la admiten reciben sus imágenes como texturas en un contexto OpenGL propio de cada hilo y
      dibujan el resultado en la GPU (en 8 bits o en coma flotante, RGBA32F); si no hay OpenGL o el
      plugin falla con él, renderizan en la CPU. Verificado con un plugin propio escrito sobre la
      API en C: 1080p en 5,5 ms con OpenGL, contando subir la imagen y leer el resultado
- [x] Menos trabajo del anfitrión en cada efecto, para todos los plugins: el video de 8 bits pasa al
      plugin en 8 bits si lo admite (antes, en coma flotante siempre que pudiera, con dos
      conversiones por fotograma) y el plugin lee y escribe las imágenes del motor sin copias. Con
      un efecto en un clip 1080p, el anfitrión pasa de ~14 ms a ~4 ms por fotograma, más los ~4 ms
      de convertir NV12 a RGBA
- [x] Cambio de nombre a **Nova MovixStudio** (antes MovixStudio): interfaz, documentación,
      ejecutable (`NovaMovixStudio.exe`), instalador y repositorio. Para que actualizar no pierda
      nada se conservan los identificadores internos: las carpetas de ajustes y datos
      (`%APPDATA%\MovixStudio`, `%LOCALAPPDATA%\MovixStudio` con los modelos y los medios
      generados), el formato `.mxproj`, los metadatos de OTIO, el identificador del anfitrión OpenFX
      y el código de actualización del MSI (el instalador nuevo sustituye al anterior)

## F7 — Básicos de edición, audio y exportación ✅

Primera fase del plan para igualar a Filmora ([COMPARATIVA_FILMORA.md](COMPARATIVA_FILMORA.md)),
iniciada el 30-11-2026.

- [x] Interfaz solo en español de Perú: se retira la traducción al inglés, los números usan punto
      decimal y los botones propios de Qt (Aceptar, Cancelar, Cerrar) salen en español
- [x] Voltear (espejo horizontal y vertical) con su recorte y sus máscaras; punto de anclaje
      animable alrededor del cual se escala y se gira. El visor, el seguimiento y el reencuadre los
      tienen en cuenta
- [x] Congelar fotograma (`Mayús+F`): inserta en la pista una imagen quieta de 2 s, sin audio, que
      conserva transformación, color, máscaras y efectos de ese instante y se alarga sin límite. En
      OTIO viaja como `FreezeFrame`
- [x] Guardar el fotograma del cabezal como PNG o JPEG a la resolución del proyecto (`Ctrl+Mayús+E`)
- [x] `.mxproj` v11 (abre las versiones anteriores; una instalación antigua no abre los nuevos)
- [x] Exportar GIF animado (paleta de 256 colores por fotograma, repetición sin fin), secuencias
      PNG o JPEG (en una carpeta propia, sin pisar nada y sin restos si se cancela) y solo audio en
      MP3, AAC (M4A), WAV o FLAC. GIF e imágenes salen en SDR aunque el proyecto sea HDR
- [x] Preajustes (YouTube 1080p y 4K, vertical para TikTok, Reels y Shorts, Instagram 4:5 y
      cuadrado, WhatsApp) con aviso si la proporción deja franjas, y cola de exportación: cada
      trabajo guarda el proyecto tal como estaba al añadirlo; cancelar detiene la cola. La cola no
      se conserva al cerrar la aplicación
- [x] Mezclador (Ver → Mezclador de audio, `Ctrl+Mayús+M`): por pista, volumen en dB, balance y
      silencio; volumen general; medidores de pico con aviso de saturación de lo que se oye
- [x] Por clip de un medio: ecualizador de cinco bandas con preajustes y compresor, aplicados igual
      al reproducir y al exportar (al buscar arrancan 0,3 s antes)
- [x] Normalizar la sonoridad a −14, −16 o −23 LUFS (ITU-R BS.1770, medida del clip en segundo
      plano), limitada para que el pico no pase de −1 dBFS
- [x] Atenuar la música bajo la voz (IA → «Atenuar la música bajo la voz…»): detecta la voz en lo
      demás que suena y baja los clips elegidos con rampas, sin tocar su volumen; se puede quitar
- [x] `.mxproj` v12. El balance, los efectos y la atenuación no tienen equivalente en OTIO
- [x] Grabar voz en off (`Ctrl+Mayús+R`): micrófono elegible, cuenta regresiva y nivel; reproduce
      la línea de tiempo desde el cabezal (silenciada si se quiere) y coloca la grabación en una
      pista «Voz en off» sin pisar nada. El audio se escribe en disco mientras se graba (junto al
      proyecto o en Música/Nova MovixStudio)
- [x] Estabilización: analiza el movimiento de la cámara (desplazamiento y giro) y lo suaviza al
      componer, acercando lo justo para tapar los bordes (hasta un 35 %); no recodifica el video,
      se ajusta el suavizado al momento y se puede quitar
- [x] Reducir parpadeo (con el mismo análisis), reducir ruido (filtro espacial en la GPU, sin
      comparar fotogramas) y corregir la distorsión de la lente. `.mxproj` v13; nada de esto viaja
      en OTIO

Cambios respecto del plan: la estabilización, el ruido, el parpadeo y la lente se hacen en el
compositor en lugar de con filtros de FFmpeg, para no recodificar ni perder calidad.

Pendiente de comprobar en la aplicación real: el aspecto de los controles nuevos (se verificó que la
interfaz carga y responde, sin ventana), la voz en off con un micrófono de verdad (las pruebas usan
uno virtual) y la estabilización y el ruido con grabaciones propias (se midieron con material
sintético).

### Limitaciones de OpenFX

- Sin los contextos de retoque, cambio de velocidad, lectura o escritura. La interfaz sobre el
  visor solo funciona en Windows (OpenGL por WGL).
- Los clips con efectos no usan la copia cero: la imagen baja a la memoria para el plugin y vuelve a
  subir al visor (Direct3D), también con los que renderizan con OpenGL. Entre dos efectos con
  OpenGL seguidos la imagen también pasa por la memoria. Las *suites* de CUDA, OpenCL y Metal de
  OFX 1.5 (las de muchos plugins comerciales) no están.

### Pendiente de comprobar

- MSI: la instalación real (accesos directos, asociación de `.mxproj`, entrada en «Aplicaciones
  instaladas») y la reinstalación sobre la misma versión se comprobaron en un equipo el 22-10-2026,
  y la actualización de la 0.1.0 a la 0.2.0 desde la propia aplicación el 26-10-2026 (aviso al
  iniciar, descarga verificada, cierre, instalador; una sola entrada instalada y los mismos 541
  archivos que el MSI, sin restos), y la desinstalación y reinstalación ese mismo día (quita la
  entrada, la carpeta, los accesos directos y la asociación; conserva los ajustes y los datos del
  usuario).
- Actualizar FFmpeg cuando la rama 9.0 incorpore las correcciones de `arnndn` de la rama principal
  (5474b1e05a: lee entradas de las GRU sin inicializar; 279f225d98: modelos con capas que no
  encajan). Con el modelo que usamos no se observa efecto (salida idéntica en cientos de pasadas).
  Comprobado de nuevo el 30-10-2026: la rama 9.0 aún no las tiene.

### Corregido: cierres y salida errática de la reducción de ruido

`arnndn` (FFmpeg) consume bloques de 480 muestras, pero al recibir el fin de flujo se le entrega
el último bloque incompleto y lo lee entero: lee fuera del búfer de entrada. Eso daba NaN o salida
distinta en cada ejecución y, cuando el búfer acababa en el borde de una página, el cierre del
proceso (≈ 1 de cada 10 pruebas; también podía ocurrir al reproducir o exportar el final de un clip
con reducción de ruido). Se localizó con una traza de la pila en `tests/main.cpp` (instrucción del
filtro paso alto de `rnnoise_channel` sobre la entrada) y el código de FFmpeg. `Denoiser::flush`
ya no envía el fin de flujo: empuja silencio hasta recuperar toda la salida retenida. Prueba nueva
(12 pasadas idénticas al bit y sin NaN con una longitud que no es múltiplo de 480): fallaba 15 de
15 veces con el código anterior; las pruebas `[denoise]` pasan 40 de 40.

## F8 — Efectos, transiciones, títulos y biblioteca

- [x] Efectos propios en la GPU: pila por clip (hasta 16) en la pestaña «Efectos», con keyframes,
      activar, reordenar y restablecer. Se aplican después de la corrección de color y el croma, y
      antes de las máscaras, la transformación y la fusión; también en títulos y clips compuestos.
      Sus medidas son relativas al alto de la imagen (la vista previa y la exportación se ven igual)
      y los que se mueven dependen solo del tiempo del clip. `.mxproj` v14; no viajan en OTIO
- [x] 48 efectos: desenfoque y nitidez (6), color (12), luz (7), estilo (11), distorsión (6) y
      retro (6). A 1080p, cada uno cuesta menos de 3 ms por fotograma en una RTX 3050
- [x] 90 transiciones de [gl-transitions](https://github.com/gl-transitions/gl-transitions) en la
      GPU, además de las 7 propias y las OpenFX: disolvencias, barridos, formas, movimiento, 3D,
      distorsión, luz y digital, con búsqueda y categorías. Todas con licencia MIT o BSD (lista y
      textos en `packaging/licenses/gl-transitions`); se escogieron entre 446 y se revisó cada una a
      la vista. `scripts/importar-transiciones.ps1` incorpora más. Cuestan hasta unos 10 ms por
      fotograma a 1080p en una RTX 3050. `.mxproj` v15; en OTIO viajan solo entre copias de Nova
      MovixStudio (otros editores ven una transición genérica). Sus parámetros quedan en los valores
      por defecto
- [x] Biblioteca nueva: pestaña de efectos y miniaturas en efectos, transiciones y títulos,
      calculadas en la GPU al verlas (con el mismo compositor que el video) y animadas al pasar el
      ratón; favoritas y búsqueda por categoría; los efectos se arrastran a un clip o se añaden con
      doble clic a toda la selección. Las OpenFX no tienen miniatura
- [x] Capas de ajuste y mate de pista. La capa de ajuste (menú Editar o pestaña «Efectos» de la
      biblioteca) aplica su color, efectos propios, máscaras, opacidad, fundidos y modo de fusión a
      lo compuesto en las pistas de debajo; no admite transformación, recorte, croma, animaciones,
      transiciones ni efectos OpenFX. El mate de pista (pestaña «Clip») recorta un clip con la forma
      (alfa) o la luminancia de la pista de video de encima, tal cual o invertidas; esa pista no se
      dibuja mientras tanto y donde está vacía u oculta cuenta como transparente. `.mxproj` v17; en
      OTIO viajan solo entre copias de Nova MovixStudio, y de la capa de ajuste, sin su color ni
      efectos
- [x] Animaciones de entrada, salida y combinadas para cualquier clip (video, imagen, título y
      compuesto), en la pestaña «Animación»: 33 de entrada y salida (básicas, deslizar, zoom y giro,
      rebote, desenfoque, cortinas y estilo) y 18 combinadas (12 en bucle y 6 que recorren el clip),
      con miniaturas, favoritas y duración, también sobre varios clips seleccionados. Se suman a los
      keyframes y efectos del clip sin modificarlos. En un corte con transición manda la transición;
      al dividir un clip, cada parte conserva la animación de su borde. Las animaciones de texto de
      los títulos siguen aparte. `.mxproj` v16; en OTIO viajan solo entre copias de Nova MovixStudio
- [x] Editor de curvas Bézier: cuarto tipo de interpolación («Curva Bézier…» con clic derecho en un
      keyframe) en propiedades, color, formas de máscara, efectos y OpenFX, con dos tiradores, ocho
      curvas hechas y muestra del movimiento. La curva puede pasarse del valor final (rebote, tomar
      impulso); donde el valor tiene límites (opacidad, escala, volumen, velocidad, efectos) se
      queda en ellos, y el color solo mezcla entre sus dos keyframes. Un keyframe añadido dentro de
      una curva la parte sin deformarla
- [x] Desenfoque de movimiento por clip (pestaña «Clip», ángulo de obturador de 0 a 360°): el
      compositor promedia hasta 64 posiciones de la capa según lo que recorre en pantalla. Sigue el
      movimiento del clip (keyframes de posición, escala, giro y anclaje, animaciones y animaciones
      de texto), no el de dentro del video, ni el de las transiciones o la estabilización.
      `.mxproj` v18; en OTIO viaja solo entre copias de Nova MovixStudio
- [x] Títulos con degradado de dos colores (con su dirección), brillo (alcance y color), texto en
      curva (de −360° a 360°, hasta cerrar un círculo; las líneas quedan concéntricas) y separación
      de letras. 30 plantillas nuevas además de las 4 anteriores, en 8 categorías y con sus
      animaciones, con fuentes que trae Windows; en lienzos verticales o cuadrados se reducen y se
      acercan al centro. La biblioteca de títulos tiene búsqueda y favoritas, y las plantillas
      propias guardan también las animaciones del clip. En curva, cada letra se coloca por separado:
      las escrituras que unen letras (como la árabe) no se ven bien. `.mxproj` v19
- [x] Formas vectoriales (pestaña «Elementos»): 30 incluidas (básicas, flechas y líneas,
      bocadillos, resaltados y fondos) con relleno o degradado, contorno continuo o a guiones,
      redondeo, brillo, sombra y trazo que se dibuja al empezar. Dibujo sobre el visor con pluma y
      con lápiz, y edición de los puntos y tiradores de un trazado (los puntos no se animan; cualquier
      forma se puede convertir en trazado). `.mxproj` v20
- [x] Stickers animados en formato Lottie, dibujados con ThorVG (MIT): 20 propios (los genera
      `scripts/generar-stickers.py`) y los `.json` o `.lot` que se importen (no `.lottie`
      comprimido), con tamaño, velocidad y repetición. Los importados se referencian por su ruta: en
      otro equipo hay que tener el archivo en el mismo sitio. En OTIO, formas y stickers viajan solo
      entre copias de Nova MovixStudio
- [x] Pantalla dividida: 18 disposiciones (iguales, una principal e imagen sobre imagen) con cuatro
      separaciones. Escala y recorta los clips seleccionados para cubrir cada hueco; si no se ven a
      la vez, los apila en pistas desde el que empieza antes (un audio separado en otra pista no se
      mueve con su video). Sustituye la posición, escala, giro y recorte que tuvieran; el recorte va
      centrado y se ajusta después en las propiedades
- [x] Mover un clip o una máscara arrastrando en el visor se deshace de una vez (antes quedaba un
      paso por cada movimiento del ratón)
- [x] Probar efectos OpenFX libres:
      [openfx-misc](https://github.com/NatronGitHub/openfx-misc) (GPL-2.0 o posterior; CImg,
      CeCILL-C), compilación oficial de pruebas para Windows del commit `35c8791`. De 161 usos de
      plugins (148 como filtro, 12 como generador y 1 como transición) 159 dibujan y ninguno cerró
      el programa; fallan PIK (exige una segunda imagen) y la interfaz en el visor de NoOp. A 1080p
      en este equipo, 96 tardan 33 ms o menos por fotograma, 36 entre 33 y 100 ms y 27 más (algunos
      suavizados de CImg, varios segundos). Límites del anfitrión: solo conecta una imagen (los de
      mezcla no tienen con qué mezclar) y entrega siempre el fotograma actual (los que usan otros
      instantes, como desenfoque temporal, no hacen nada). No se incluyen en el instalador: se
      copian sus carpetas `.ofx.bundle` a la carpeta de plugins. Para repetir la prueba:
      `movix_tests [externos]` con `MOVIX_OFX_EXTERNAL` (ver `tests/test_ofx.cpp`)

Pendiente de comprobar en la aplicación real: los efectos, transiciones, animaciones, capas de
ajuste, mates, curvas, desenfoque de movimiento, títulos, formas, stickers y pantalla dividida en el
visor y al exportar con material propio, el dibujo y la edición de puntos con el ratón (probados con
clics simulados), el
arrastre de los tiradores de la curva, y en la biblioteca la animación al pasar el ratón y el
arrastre (las pruebas componen en la GPU sin ventana y la interfaz se revisó con capturas).

## F9 — Grabación (en curso)

- [x] Grabar a la vez la pantalla (entera, una región o una ventana), la cámara, el micrófono y el
      audio del sistema, desde «Archivo → Grabar pantalla o cámara…» (Ctrl+Mayús+P). Cada fuente va
      a su archivo (video `.mkv`, audio `.wav`) y al detener se colocan juntas al final de la línea
      de tiempo, con la cámara en un recuadro sobre la pantalla. La pantalla usa
      Windows.Graphics.Capture; la cámara, DirectShow; el audio del sistema, el bucle de WASAPI
- [x] Reloj común: todos los archivos empiezan y duran lo mismo; el audio se ajusta al reloj del
      equipo estirando como mucho un 0,3 % (los huecos del audio del sistema se rellenan con
      silencio). En una simulación de 30 minutos con un dispositivo un 0,05 % rápido o un 0,1 % lento
      la diferencia queda por debajo de 25 ms
- [x] Cuenta regresiva, minimizar la aplicación, controles flotantes que no salen en la captura,
      marcadores durante la grabación y atajos globales (Ctrl+Mayús+F9 detiene, Ctrl+Mayús+F10 marca)
- [x] Teleprompter (menú «Archivo» o la barra de grabación): el guion avanza solo, con velocidad en
      líneas por minuto, tamaño de letra, modo espejo, abrir un archivo de texto y seguir a la
      grabación; Ctrl+Mayús+F8 avanza o pausa. Siempre encima y fuera de las capturas
- [x] Anotaciones en vivo: lápiz, resaltador, flecha, rectángulo y elipse sobre la pantalla que se
      graba, con colores, grosor, deshacer, trazos que se desvanecen y modo «Usar el equipo», en el
      que los clics llegan a los programas (Ctrl+Mayús+F7; Ctrl+Mayús+F6 borra). Salen al grabar la
      pantalla o una región, no al grabar una sola ventana
- [x] Comprobado en el equipo real (`movix_tests "[.equipo]"`, prueba manual): pantalla 2560 × 1440
      a 30 fps (54 001 fotogramas en 30 minutos) y audio del sistema con señal; en 30 minutos la
      pantalla y el audio difieren 17 ms. Ese equipo no tiene micrófono ni cámara: el programa avisa
      («No se pudo abrir el micrófono») y no se pudieron probar
- [ ] Comprobar a mano: el micrófono y una cámara (hace falta un equipo que los tenga), los atajos
      globales y las anotaciones dentro de una grabación de pantalla

Límites conocidos: la conversión de color se hace en la CPU (con una imagen sintética, 1440p a 60 y
4K a 30 se graban sin atraso en este equipo; falta medirlo con la pantalla real); no se compensa la
diferencia de latencia entre dispositivos (unas centésimas de segundo); no hay pausa; la cámara se
pide a 1280 × 720 y, si no los ofrece, usa su tamaño; el borde amarillo de captura puede verse en
Windows 10.

## Correcciones

- [x] Orientación de los videos de móvil: se aplica el giro (90, 180 o 270 grados) o el reflejo
      anotado en el archivo, en la vista previa, la exportación, las miniaturas, los proxies y los
      análisis. `.mxproj` v23: al abrir un proyecto anterior se corrigen las medidas de esos videos
      y se avisa (quien los hubiera girado a mano debe quitar ese giro; máscaras, seguimientos y
      recortes hechos sobre ellos hay que revisarlos). Los proxies se vuelven a crear. Límites: esos
      videos se giran en memoria (sin copia cero; unos 2 ms por fotograma en 1080p y 7 ms en 4K);
      las fotos con orientación EXIF también se giran

## 0.9.1 — Confianza

Antes de la F11, una versión dedicada a no perder trabajo.

- [x] Atajos: «Grabar pantalla o cámara» compartía Ctrl+Mayús+G con «Romper clip compuesto»; ahora es
      Ctrl+Mayús+P. Una prueba comprueba que ningún atajo por defecto se repita
- [x] Autoguardado por ventana: cada una tiene su carpeta y un bloqueo mientras vive, así que dos
      ventanas abiertas ya no se ofrecen ni se borran las copias. Se guardan las 5 últimas copias (si la
      más nueva no se puede leer, se usa la anterior) y se reconoce la que dejó una versión anterior
- [x] Versiones anteriores («Archivo → Abrir una versión anterior»): al guardar se conserva lo que
      contenía el archivo; quedan las 10 últimas y la última de cada día, hasta 30
- [x] Archivos que faltan: al abrir un proyecto se listan los medios, LUT y videos de la IA que no están
      y se buscan en una carpeta (por nombre, y en los medios también por tamaño y duración) o uno a uno.
      Un paso de deshacer. Límites: los stickers importados no se comprueban
- [x] Proyectos recientes («Archivo → Abrir reciente», los 10 últimos)
- [x] Registro de errores: un archivo por ejecución (los 10 últimos) y, si el programa se cierra por un
      fallo, un volcado (los 5 últimos), en «Ayuda → Abrir la carpeta de registros». Se quedan en el
      equipo; contienen rutas de archivos. El proceso de IA no los tiene todavía

Para probar la aplicación sin tocar los ajustes ni las copias del usuario: `MOVIX_PERFIL=nombre`.

## 0.10 — Edición diaria

- [x] Corregido: los atajos de teclado configurables no respondían. A la interfaz le llegaba cada lista
      de teclas dentro de otra, así que los atajos existían sin tecla. El código venía de la 0.2.0. Una
      prueba comprueba ahora que la tecla llega. Además, el foco sale del cuadro de texto al terminar de
      renombrar una pista o al hacer clic en la línea de tiempo
- [x] Exportar un tramo: principio y final con `I` y `O`, visibles en la regla y guardados en el
      proyecto; en «Exportar» se elige todo, el tramo o la parte que ocupa la selección
- [x] Recortes avanzados: sin dejar hueco (`R`), mover el corte entre dos clips (`W`) y deslizar el
      contenido (`Y`), con el resultado a la vista mientras se arrastra
- [x] Video y audio vinculados: al separar el audio quedan unidos y se mueven, recortan, dividen, copian
      y eliminan juntos. `Alt` al arrastrar actúa solo sobre uno; `Ctrl+L` vincula o desvincula
- [x] Pistas: cambiar el nombre (doble clic) y el orden (menú de la pista)
- [x] `J` / `K` / `L`: atrás, pausa y adelante; repetir la tecla sube hasta 8×

`.mxproj` v26. Límites: a una velocidad distinta de 1× no hay sonido; al cerrar o abrir hueco, un clip
vinculado que no cabe se queda donde estaba; las pistas no se reordenan arrastrando; falta mover un clip
entre sus vecinos sin dejar hueco (slide).

## 0.11 — Interfaz

- [x] Menú IA en cinco grupos (texto y subtítulos, voz y sonido, montaje, imagen y movimiento). Lo que no
      se puede usar dice por qué: falta seleccionar un clip, la línea de tiempo está vacía o hay otra
      tarea en curso
- [x] Propiedades por secciones que se pliegan y se recuerdan, y pestaña «Audio» en los clips con imagen.
      «Reparar video», «Pegar a un plano» y «Reiluminar» empiezan plegadas, salvo si están en uso
- [x] Espacio de trabajo: se recuerdan la ventana, los paneles, la pestaña de la biblioteca, el mezclador,
      el imán y la altura de las pistas («Ver → Altura de las pistas»). «Ver → Restablecer los paneles»
      vuelve a lo inicial
- [x] Avisos: historial de la sesión (campana, o «Ver → Avisos de esta sesión»), un error ya no lo tapa el
      aviso siguiente, y la barra de tareas parpadea al terminar algo con la ventana detrás de otra
- [x] Pruebas con etiquetas: `ctest -L ai`, `ctest -LE "ai|perf"`

Límites: el historial no se guarda al cerrar; el espacio de trabajo se guarda al cerrar, así que un fallo
pierde los cambios de esa sesión; el tamaño de la letra no se puede cambiar.

## F11 — IA generativa (en curso)

Detalle y orden en la [propuesta](PROPUESTA_F11.md).

- [x] Turno de la GPU: antes de las tareas de IA pesadas se mira la memoria libre de la tarjeta, contando
      la de todos los programas, y se avisa si quedan menos de 1,5 GB. Solo avisa: no cierra ni descarga
      otros programas, y sigue habiendo una sola tarea de IA a la vez. Solo en Windows
- [x] Crear imágenes («IA → Imagen → Crear imágenes…») con el Stable Diffusion WebUI del usuario (API de
      AUTOMATIC1111, `http://127.0.0.1:7860` u otra dirección): descripción, qué evitar, modelo, tamaño con
      la proporción del proyecto, de 1 a 4 imágenes, pasos y semilla. Muestra el avance y el tiempo que
      queda, respeta la cola del servidor y al cancelar interrumpe solo el encargo propio. Las elegidas se
      copian junto al proyecto y pasan a la biblioteca; las demás se descartan. No cambia los ajustes del
      servidor ni guarda nada en él. Límites: hace falta tenerlo abierto con `--api`; medido en una RTX 3050
      de 8 GB, una imagen de 1024 × 576 con 12 pasos tardó 92 s (un modelo SDXL casi no cabe en su memoria)
- [x] Miniaturas de portada («Archivo → Crear miniatura de portada…»), sin IA: propone hasta seis fotogramas
      nítidos, con color y distintos entre sí, sin los títulos ni subtítulos del video; también sirve el del
      cabezal o una imagen de la biblioteca (por ejemplo, una creada con IA). El título se reparte en líneas y
      se ajusta solo, en cinco diseños con color a elegir. Medidas de YouTube, vertical, cuadrada o la del
      proyecto; en JPEG, por debajo de 2 MB. No cambia el proyecto. Límites: el título va donde dice el diseño,
      aunque tape una cara; los fotogramas se eligen por su aspecto, no por lo que muestran
- [x] Variar el fotograma actual («IA → Imagen → Variar el fotograma actual…»), con el mismo Stable Diffusion que
      «Crear imágenes» (`img2img`): parte de lo que se ve en el cabezal, con o sin los títulos de la línea de
      tiempo, y se elige cuánto cambia (del 20 al 90 %). La descripción es opcional. Las elegidas pasan a la
      biblioteca; el proyecto no cambia. Con Stable Diffusion recién abierto, muchos modelos SDXL fallan al leer
      la imagen de partida: se prepara solo, con una imagen rápida que se descarta, y se repite. Medido en una
      RTX 3050 de 8 GB, a 1024 × 576 y 25 pasos: de 47 a 56 s por imagen, y 142 s con la memoria de la tarjeta
      desbordada. Límites: a partir del 65 % hace falta la descripción o inventa otra cosa; no quita el texto que
      ya forme parte del video; las caras y el texto pueden salir deformados; son imágenes fijas, no un clip
- [x] Asistente («IA → Asistente…») con un modelo de Ollama de esta computadora: la orden escrita se
      convierte en un programa que usa funciones sencillas (`src/app/asistente`), se ejecuta sobre una
      copia, se enseña en palabras lo que hizo de verdad y solo se aplica al aceptarlo, en un paso de
      deshacer. Puede cortar, ordenar, cambiar velocidad, volumen, color, efectos, transiciones y
      títulos, añadir medios, y lanzar «Eliminar silencios» o los subtítulos. El programa no accede a
      archivos ni a la red, y los modelos en la nube de Ollama no se ofrecen. Si falla, se le devuelve el
      error hasta dos veces. Medido con `qwen3-vl:8b-instruct` (Apache 2.0): 29 de 30 órdenes de ajuste;
      en órdenes que no había visto, 12 de 15 y 7 de 10 a la primera; tras añadir lo que faltaba, 14 y
      10. Unos 2 s por orden con la tarjeta libre, 12 a 14 s la primera. La medida se repite con
      `movix_tests "[.asistente-real]"`. Límites: se equivoca a veces, no ve la imagen ni oye el sonido
- [x] Voces («IA → Texto a voz…»): voz propia a partir de una muestra de 10 a 15 s con Chatterbox
      Multilingual LatAm (MIT) sobre el mismo ggml que Whisper, y una voz mexicana de Piper. Elegidas a
      ciegas entre cuatro ([docs/ELECCION_VOCES.md](ELECCION_VOCES.md)). Se guarda un perfil de la voz
      (unos 160 KB), no la grabación, y hay que confirmar que se tiene permiso. El modelo a veces se
      salta o añade palabras: cada trozo se transcribe con Whisper y, si no se parece al texto, se
      repite con otra semilla (hasta 4 veces); lo que siga dudoso se avisa. Un guion de 45 s tardó 29 s y
      ocupó 5,4 GB de la RTX 3050. Límites: solo español; sin control de velocidad; Whisper Base no
      distingue una palabra corta cambiada; el modelo no se descarga desde el programa, se prepara con
      `scripts/preparar-voz-imitada.ps1` o se copia
- [x] Corrección: la transcripción podía cerrar el proceso de IA con música, ruido o audios muy cortos.
      whisper.cpp aborta si un segmento dura menos de 0,15 s; se corrige con un parche en
      `cmake/vcpkg-ports/whisper-cpp` y una prueba que lo reproduce
- [x] Música («IA → Voz y sonido → Crear música…»): instrumental, de 10 s a 5 min, con ACE Music v1 Flash,
      elegido a ciegas entre tres ([docs/ELECCION_MUSICA.md](ELECCION_MUSICA.md)). Doce estilos listos y
      detalles en español, que se traducen al inglés porque el modelo entiende mal otros idiomas; de 1 a 3
      propuestas para escuchar antes de añadirlas. Lo ejecuta un programa aparte (`movix-music`, de
      acemusic.cpp) con su propio ggml. En la RTX 3050: 60 s de música en unos 50 s y 4 min en 3,5 min, con
      hasta 3,8 GB. Límites: no respeta siempre los detalles; sin letra ni voz; el modelo son 6 GB y su
      licencia pide mostrar «ACE Music» con enlace
- [x] Efectos de sonido («IA → Voz y sonido → Crear efecto de sonido…»): de 1 a 30 s, con MOSS-SoundEffect v2
      (Apache 2.0), elegido a ciegas entre tres ([docs/ELECCION_EFECTOS_DE_SONIDO.md](ELECCION_EFECTOS_DE_SONIDO.md)).
      La descripción en español se traduce al inglés y la ventana enseña la traducción; de 1 a 3 propuestas para
      escuchar antes de añadirlas. Lo ejecuta `movix-sound` (de audio.cpp). En la RTX 3050: de 35 a 80 s por
      sonido, dure lo que dure, con 5,4 GB. Límites: mono; una traducción mala da otro sonido; el modelo son 4 GB
- [ ] Video (en estudio, ver la [propuesta](PROPUESTA_F11.md))
- [ ] Guion a video ([propuesta](PROPUESTA_GUION.md))
  - [x] Primera entrega («IA → Montaje → Guion a video…»): un tema, que escribe un modelo de Ollama, o un texto
        propio, que se reparte en escenas sin cambiar ni una palabra. Se revisa escena por escena (narración, medio
        de la biblioteca o texto en pantalla) y se crean la voz, los subtítulos y la música, cada cosa en su pista y
        en un paso de deshacer; si la línea de tiempo no está vacía, en un clip compuesto al final. Propone los
        medios por nombre y etiquetas, mueve despacio las fotos e iguala el volumen. El borrador se guarda junto al
        proyecto. Marca cifras y nombres para comprobarlos. En la RTX 3050, escribir un guion de 30 a 60 s tarda de
        30 a 100 s, porque el modelo se queda corto y hay que pedirle que lo amplíe. Crear el video tarda unos 10 s
        sin música y 50 s con ella; con la voz imitada y música, unos 40 s para 19 s de video. Los diez guiones de
        prueba llegaron a la línea de tiempo, con el cambio de escena a menos de 0,35 s de la primera palabra. Se
        repite con `movix_tests "[.guion-real]"`. Límites: el modelo afirma cosas falsas que no siempre se marcan;
        hasta 600 palabras; una foto muy vertical en un video horizontal deja franjas
  - [x] Imágenes creadas por escena, con el Stable Diffusion del usuario: una para cada escena que solo tiene
        texto, en uno de seis estilos comunes, y rehacer solo una. Ollama da por separado la época, el personaje, lo
        que se ve y el lugar, y el programa arma la descripción en inglés, para que el personaje y la época vayan
        con las mismas palabras en todas; sin Ollama se traduce el texto de la escena. Al cancelar se conservan las
        ya creadas, y entran en la biblioteca al crear el video, en el mismo paso de deshacer. Además: diez tipos de
        video, desde 15 s, con una escena cada 5 s en los cortos. En la RTX 3050 (SDXL, 1024 × 576), un video de
        15 s con tres imágenes tarda de 4 a 7 minutos, casi todo en describirlas y dibujarlas.
        Límites: el resultado depende del modelo cargado; la cara del personaje se parece, pero no es idéntica;
        no siempre sale cada detalle narrado (un reflejo, un tejado de lana) y a veces hay letreros inventados; el filtro
        de contenido no lo impide todo, así que hay que revisarlas; con Stable Diffusion abierto,
        Ollama va más lento porque comparten la tarjeta
  - [ ] Clips de video por escena

## F10 — IA de edición (en curso)

- [x] Subtítulos dinámicos: la palabra que se dice se resalta con color, recuadro, karaoke,
      apareciendo o agrandada, con los tiempos de la transcripción. Cinco estilos preparados además
      del clásico al generar los subtítulos, y en las propiedades de cualquier título («Resaltar
      palabras», con «Aplicar esta apariencia a toda la pista»). Los tiempos se conservan al dividir
      y recortar; si se cambia el número de palabras, se reparten según su longitud. `.mxproj` v21;
      en OTIO viajan solo entre copias de Nova MovixStudio (otros editores reciben una imagen fija)
- [x] Montaje automático al ritmo («IA → Montaje al ritmo…»): reparte los clips seleccionados
      entre los pulsos marcados, con un corte cada 1, 2, 4 u 8, repitiéndolos por turnos hasta el
      último pulso o usando cada uno una vez, sin su audio si se prefiere. Elige los tramos en
      orden, sin analizar qué se ve
- [x] Pixelar caras («IA → Pixelar caras», con un clip de video o imagen seleccionado): detector
      YuNet (MIT, 230 KB, en la CPU) en cada fotograma, caras seguidas en recorridos y tapadas con un
      mosaico ovalado antes de los efectos y la transformación, igual en la vista previa y al
      exportar. En las propiedades del clip: intensidad, margen, qué caras se tapan, «Ver» y volver a
      analizar. Avisa cuando un clip pasa a usar un tramo sin analizar (al alargarlo, añadir una
      transición o cambiar su medio). `.mxproj` v22; en OTIO viaja solo entre copias de Nova
      MovixStudio. Límites: la detección puede fallar (caras muy pequeñas, de perfil, tapadas o
      borrosas), así que hay que revisar el video antes de publicarlo; una cara perdida más de medio
      segundo se cuenta como otra; esos clips se decodifican en memoria (sin copia cero); las
      miniaturas y el visor del medio muestran el original; el archivo original no cambia
- [x] Corrección ortográfica de títulos y subtítulos («IA → Revisar la ortografía…»): Hunspell con los
      diccionarios de LibreOffice (español de Perú e inglés de EE. UU., unos 0,9 MB y 0,6 MB, se
      descargan al primer uso y no van en el instalador). Lista las palabras dudosas de todos los
      títulos con sus propuestas (sin espacios, para no romper el tiempo de las palabras), y permite
      cambiarlas (un paso de deshacer), ignorarlas en la sesión o añadirlas a un diccionario personal.
      Sin IA: no corrige gramática, ni nombres propios ni palabras de otro idioma; se salta siglas,
      letras sueltas y lo pegado a números
- [ ] Traducción a más idiomas (pendiente: el usuario prefirió no añadir pares por ahora)
- [x] Mejorar la voz (propiedades de un clip con audio → «Mejorar la voz»): con un solo botón sube la
      reducción de ruido al menos a la mitad, aplica un ecualizador para voz (menos graves, más
      dicción), un compresor 3:1 y lleva la sonoridad a −16 LUFS sin pasar de −1 dBFS de pico. Son
      dos pasos de deshacer (los ajustes y la sonoridad, que se mide aparte). Sustituye los ajustes
      de ecualizador, compresor y ganancia del clip. Límite: no separa la voz de la música ni quita
      ecos
- [x] Igualar color y corrección automática (panel Color: «Automático» e «Igualar»): sin modelo de IA,
      con tres fotogramas del clip y la misma matemática de color que usa la GPU. Automático: balance
      de blancos por «mundo gris» en los tonos medios (solo en parte), exposición hacia una luminancia
      media, negro y blanco estirados sin recortar canales, y algo de intensidad si la imagen es
      apagada. Igualar: con dos clips seleccionados, acerca el primero al aspecto del otro (luminancia,
      balance, contraste y saturación medios). Ambos sustituyen la sección «Básica» y conservan ruedas,
      curvas, HSL y LUT; un solo paso de deshacer. Límites: no actúan sobre clips con color animado ni
      tienen en cuenta el espacio de entrada de cámara; el «mundo gris» falla en escenas de un solo
      color dominante, así que conviene revisar el resultado
- [x] Color local por máscara de IA («IA → Color local», con un clip de video seleccionado): usa los
      mismos recortadores que «Quitar el fondo» (personas o cualquier sujeto) y, en lugar de recortar
      el clip, deja encima una copia recortada (sin audio, en una pista libre de encima o una nueva)
      ya seleccionada: el color y los efectos que se le den en el panel Color solo se ven en el
      sujeto, o en el fondo si se eligió «detrás de». El original no cambia; un solo paso de
      deshacer. Límites: el recorte es el de esos modelos (bordes aproximados, sujetos que se
      funden con el fondo) y se genera un video de recorte por cada uso
- [x] Buscar y etiquetar medios (biblioteca de medios): cuadro de búsqueda por nombre, etiquetas y
      lo que se dice en el audio (si está transcrito; el resultado muestra el trozo y su instante),
      sin distinguir mayúsculas ni acentos; varias palabras deben estar todas, «#etiqueta» mira solo
      las etiquetas y las comillas juntan palabras. Etiquetas puestas a mano (clic derecho →
      «Etiquetas…», varias a la vez con Ctrl+clic) y automáticas que salen de los datos del medio
      (video, audio, imagen, vertical, horizontal, 4K, Full HD, HD, corto, largo, con o sin audio,
      transcrito, en uso, sin usar); botones de filtro rápido con las etiquetas más usadas.
      `.mxproj` v24. (Lo que se ve en la imagen se etiqueta aparte, con IA: ver más abajo)
- [x] Etiquetas por el contenido de la imagen («IA → Etiquetar los medios por su contenido»): CLIP
      ViT-B/32 de OpenAI (MIT, ONNX cuantizado, 89 MB, se descarga al primer uso) compara hasta 6
      fotogramas repartidos por cada video (o la imagen) con 208 etiquetas en español (lugares,
      personas y actividades, animales, vehículos, objetos, comida, clima, estilos…); salen hasta 5,
      las que superan el 12 % de probabilidad entre todas, y se tratan como las etiquetas
      automáticas: se buscan, salen en los filtros rápidos y se guardan en el proyecto (`.mxproj`
      v25). Sin selección etiqueta los medios que aún no tienen; con clips seleccionados, vuelve a
      etiquetar los suyos. Los vectores de las etiquetas se calculan una sola vez con el codificador
      de texto (`tools/make_clip_labels.py`; no se distribuye ni se descarga). Límites: solo reconoce
      lo de su lista; si la imagen es ambigua no pone nada; confunde cosas parecidas; entiende mejor
      objetos y escenas grandes que detalles pequeños
- [x] Borrar objetos (propiedades de un clip de video → Efectos → «Borrar un objeto con un clic»; el
      cabezal sobre el clip y clic en el objeto): SAM 2.1 lo sigue en todo el clip y LaMa (Apache 2.0,
      208 MB, ONNX) rellena cada fotograma: solo una ventana alrededor del objeto, a la resolución del
      video, con la máscara ensanchada para cubrir bordes y sombras suaves y el borde del relleno
      difuminado; las ventanas de fotogramas vecinos se unen para que el relleno tiemble menos. El
      clip pasa a usar el video nuevo (sin audio: el original se separa antes a su pista), en un solo
      paso de deshacer. Límites: tarda (LaMa trabaja a 512 × 512 por fotograma, del orden de segundos
      en CPU); el relleno es una estimación y puede notarse o variar entre fotogramas, sobre todo con
      cámara en movimiento o fondos con detalle: conviene revisarlo; no admite clips al revés ni con
      rampa de velocidad; si el objeto sale del encuadre o cambia de aspecto, la máscara puede perderlo
- [x] Visión nocturna (botón «Noche» del panel Color): aclara una toma oscura levantando las sombras,
      conteniendo las luces y llevando la mediana a un valor visible, y activa la reducción de ruido de la
      imagen en proporción a lo que se aclara; todo en un solo paso de deshacer. Es una corrección de
      color y ruido, no una reconstrucción con IA: una toma casi negra seguirá con grano
- [x] Retoque de piel («IA → Retocar la piel de las caras»): usa el mismo análisis de caras que el
      pixelado (YuNet) y, dentro de cada cara, suaviza la piel conservando bordes (ojos, labios, pelo)
      y baja los brillos; solo toca los tonos de piel. Suavizado, brillos, margen y qué caras se retocan
      son ajustables. Sin modelo nuevo. Límites: es un filtro, no un retoque con IA (no cambia rasgos);
      la detección puede fallar en caras pequeñas, de perfil o tapadas, y el retoque se hace en la CPU
- [x] Reiluminación («IA → Reiluminar…», pestaña Clip): Depth Anything V2 Small (ONNX, Apache-2.0, 99 MB)
      estima la profundidad de cada fotograma (video en escala de grises junto a los demás medios
      generados) y de ella salen las normales sobre las que cae una luz virtual (dirección, altura,
      intensidad —negativa: luz inversa—, relieve y color). Lo plano y de frente no cambia. Límites: el
      relieve es una estimación (no ve sombras ni luces reales de la escena), la profundidad puede
      vibrar un poco entre fotogramas, se aplica en la CPU (la vista previa puede ir más lenta con
      fotogramas grandes) (las imágenes fijas se admiten desde después)
- [x] Reiluminación de imágenes fijas: la profundidad de una imagen es un video de un solo fotograma
- [x] Retoque de piel con IA («IA → Retocar caras»): BiSeNet ResNet18 de yakhyo/face-parsing (MIT, ONNX,
      53 MB, se descarga al primer uso) separa píxel a píxel la piel (con nariz y orejas) de ojos,
      cejas, labios, pelo y fondo en cada cara detectada, durante todo el clip. El mapa se guarda como
      un video en grises junto al proyecto (como la profundidad de la reiluminación) y el retoque
      (suavizado que conserva bordes y reducción de brillos) solo actúa donde el mapa marca piel y no
      mezcla pelo ni labios con ella. Sin el mapa (retoques anteriores o si se cambia de pixelar a
      retocar en el panel) sigue valiendo el filtro por color de piel. Sigue siendo un retoque con
      filtros guiado por IA: no rehace la cara. Límites: el modelo se entrenó con CelebAMask-HQ
      (investigación no comercial; ver AVISOS); caras muy pequeñas, de perfil o tapadas dan un mapa
      peor; entre fotogramas parecidos el mapa se mezcla con el anterior (45 %) para que los bordes no parpadeen, y se parte de cero si la cara se mueve mucho; tarda más
      que el filtro solo
- [x] Clips cortos automáticos («IA → Clips cortos automáticos…», con un clip largo con audio
      seleccionado): busca los mejores tramos de 15 a 90 s (hasta 10) según lo que suena (cuánto se
      habla, con qué fuerza y cuánto varía) y, si el medio está transcrito, cuántas palabras se dicen.
      Corta en pausas y finales de frase; donde no las hay (música, un discurso seguido), cada 2 s,
      con algo menos de puntuación. Lista con la frase inicial y botón «Ver»; los elegidos se sacan
      como copias recortadas (con su audio, si va en otra pista) después del final de la línea de
      tiempo, cada una con un marcador «Corto N», en un solo paso de deshacer. El original no cambia.
      Sin modelo de IA: no entiende el contenido, solo el audio, así que un tramo muy hablado pero
      aburrido puntúa alto. Límite: clips a velocidad normal
- [x] Seguimiento planar («IA → Pegar a un plano que se mueve», o el panel «Pegar a un plano» de la
      pestaña Clip): se coloca un clip de imagen o de video sobre una pantalla, un cartel o una pared de
      un video de debajo, se pone el cabezal ahí y el programa sigue ese plano hasta el final del clip
      (Lucas–Kanade con una homografía de ocho parámetros, de menor a mayor resolución, tolerante a
      cambios de brillo y con un a priori que evita estirar o inclinar el plano donde la textura no lo
      fija) y deforma el clip con perspectiva para que lo acompañe. Las esquinas se guardan por
      fotograma (se reparten bien al dividir el clip y con cambios de velocidad del fondo). Se puede
      desactivar, quitar y volver a seguir desde otro punto. Sin modelo de IA. Límites: el plano debe
      tener textura y no taparse ni girar mucho (la plantilla no se adapta: si se pierde, avisa y se
      divide el clip para seguir desde otra parte); el clip pegado no usa su posición, escala ni giro; el
      fondo debe ser un video (no una imagen) en una pista inferior; no hay tiradores de esquinas en el
      visor; no se admiten títulos ni formas
