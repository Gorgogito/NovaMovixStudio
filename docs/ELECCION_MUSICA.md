# Elección del modelo de música (F11)

Revisado el 30-12-2026 con las fichas y licencias oficiales.

**Resultado:** en la escucha a ciegas se eligió **ACE Music v1 Flash** en los cuatro estilos.

## Medido en la RTX 3050 (8 GB), con Vulkan
Cuatro pistas instrumentales de 60 s por modelo, un intento cada una. El tiempo incluye cargar los modelos.

| | ACE-Step 1.5 turbo (Q8) | ACE-Step 1.5 XL turbo (Q4) | ACE Music v1 Flash (Q8, `--low-vram`) |
|---|---|---|---|
| Tiempo por pista | 17 a 18 s (la primera, 47 s) | 18 a 20 s (la primera, 34 s) | 48 a 54 s (la primera, 93 s) |
| Memoria de la tarjeta | hasta 4,4 GB | hasta 4,3 GB | hasta 3,2 GB |
| Duración obtenida | 59,2 a 60,0 s | 59,6 a 60,0 s | 59,2 a 60,0 s |

La XL comprimida cabe, aunque sus autores pidan 12 GB. Al separar las voces casi no queda señal en
ninguna pista, salvo algo débil en la electrónica de XL turbo (unos 20 dB por debajo de la música).
Varias pistas de ACE-Step pasan del tope de volumen; las de Flash se quedan justo en él.

Con Flash, además: 4 minutos de una vez tardan 208 s y usan 3,8 GB; 10 s, 9 s; tres propuestas de 30 s, 84 s.
Entiende mal las descripciones en español («piano tranquilo para hablar encima» acabó en un piano virtuoso
y fuerte); en inglés respeta mucho más los instrumentos y el género, aunque no siempre la intensidad.

## Comparación previa

Uso previsto: música de fondo **instrumental**, con la duración del proyecto, a partir de una descripción.

| Modelo | Condiciones | Descarga (Q8) | Memoria publicada | Motor |
|---|---|---|---|---|
| **ACE-Step 1.5 turbo** (feb. 2026) | MIT; sus autores permiten el uso comercial de la música | 5,7 GB | 2 a 3 GB, un modelo cada vez | `acestep.cpp` (MIT, Vulkan) |
| **ACE-Step 1.5 XL turbo** (abr. 2026) | MIT | 3 GB más (Q4), comparte el resto | Los autores piden 12 GB; comprimido podría caber, por comprobar | El mismo |
| **ACE Music v1 Flash** (dic. 2026) | Licencia propia, ver abajo | 6 GB | 3,9 GB con `--low-vram` | `acemusic.cpp` (MIT, Vulkan), muy reciente |
| MiniMax Music 3 (ago. 2026) | Licencia propia: mostrar su nombre si el uso es comercial | 12,7 GB | El modelo de lenguaje ya ocupa 9,1 GB en Q8; cabría muy comprimido | `llama.cpp` y otros |
| Stable Audio 3 Small Music | Comunidad de Stability: registro para uso comercial, hasta 1 millón de dólares al año | menos de 2 GB | Sin confirmar | Versiones de terceros |
| MusicGen | **Solo uso no comercial** | — | — | — |

## Condiciones de ACE Music v1 Flash
- Gratis, también para uso comercial, hasta 500 000 dólares de ingresos al año.
- No reclaman derechos sobre la música creada, y no hay que citarlos en los videos.
- Un editor de video queda fuera de la licencia especial para servicios de generación de música.
- Si el programa se pone a disposición de otros (el instalador publicado cuenta), debe mostrar
  «ACE Music» con enlace a acemusic.ai en la ventana de música, en «Acerca de» y en el README.
- No se puede imitar a un artista real sin permiso, ni entrenar otros modelos con el resultado.
- Hacer versiones de una canción usa además dos modelos con licencia no comercial (MERT y SheetSage2).
  No hacen falta para crear música nueva y no se descargarían.

## Lo que no se sabe
- **Calidad instrumental:** Flash publica las mejores notas entre los modelos abiertos que compara, pero
  las pruebas son sobre todo de canciones con voz. Hay que escuchar.
- **YouTube:** no hay datos de cómo trata Content ID esta música. Ninguna licencia garantiza que no haya
  reclamaciones.
- **Datos de entrenamiento:** ACE-Step declara música con licencia, libre y sintética, sin detallarla.
  En lo revisado de Flash no se ha encontrado esa información.

## Prueba propuesta
1. Descargar ACE-Step 1.5 turbo, XL turbo (Q4) y Flash: unos 14,7 GB, con SHA-256, fuera del proyecto.
2. Compilar los dos motores con Vulkan, también fuera del proyecto.
3. Crear con cada modelo las mismas cuatro pistas instrumentales de 60 s: viaje alegre con guitarra,
   fondo tranquilo para hablar encima, electrónica con ritmo y cinematográfica.
4. Medir tiempo, memoria, duración real y si aparecen voces que no se pidieron.
5. Escucha a ciegas. Se integra solo el elegido y se borra el resto.

## Cómo quedaría en el programa
«IA → Crear música…»: descripción o estilos listos, duración (por defecto, la del proyecto), varias
propuestas para escuchar, y «Añadir a la línea de tiempo» en una pista de audio, con la atenuación
automática bajo la voz que ya existe.

## Fuentes
- <https://huggingface.co/ACE-Step/Ace-Step1.5> · <https://github.com/ServeurpersoCom/acestep.cpp>
- <https://huggingface.co/ACE-Music/ACE-Music-V1-Flash> (con su `LICENSE`) ·
  <https://github.com/ServeurpersoCom/acemusic.cpp>
- <https://huggingface.co/ggml-org/MiniMax-Music3-GGUF>
- <https://huggingface.co/stabilityai/stable-audio-3-small-music>
