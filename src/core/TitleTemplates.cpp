#include "core/TitleTemplates.h"

namespace movix::core {

namespace {

constexpr std::uint32_t kWhite = 0xFFFFFFFF, kBlack = 0xFF000000, kInk = 0xFF101420;

// Estilo de partida de una plantilla nueva: sin sombra ni adornos.
TitleStyle text(const char* content, const char* font, double size, std::uint32_t color = kWhite, bool bold = true)
{
    TitleStyle s;
    s.text = content;
    s.font = font;
    s.size = size;
    s.color = color;
    s.bold = bold;
    s.shadow = false;
    return s;
}

std::vector<TitleTemplate> build()
{
    std::vector<TitleTemplate> list;
    auto add = [&](const char* id, const char* name, const char* category, TitleStyle style) -> TitleTemplate& {
        TitleTemplate t;
        t.id = id;
        t.name = name;
        t.category = category;
        t.style = std::move(style);
        list.push_back(std::move(t));
        return list.back();
    };
    // Entrada, salida y combinada.
    auto animate = [](TitleTemplate& t, const char* in, const char* out = "", const char* combo = "", double comboSeconds = 0.0) {
        t.animations = {TemplateAnimation{in, 0.0}, TemplateAnimation{out, 0.0}, TemplateAnimation{combo, comboSeconds}};
    };
    const char *basic = "Básicos", *lower = "Rótulos", *head = "Cabeceras", *gradient = "Degradados", *neon = "Neón y brillo",
               *curved = "Curvos", *cinema = "Cine", *social = "Redes";

    // ---- Las cuatro de siempre ----
    {
        TitleStyle s;
        s.text = "Título";
        add("titulo", "Título", basic, s);

        s.text = "Nombre Apellido";
        s.size = 0.06;
        s.align = 0;
        s.background = 0xB0101420;
        TitleTemplate& lowerThird = add("rotulo", "Rótulo inferior", lower, s);
        lowerThird.x = -0.22;
        lowerThird.y = 0.32;

        TitleStyle boxed;
        boxed.text = "Capítulo 1";
        boxed.size = 0.1;
        boxed.background = 0xC07C6CFF;
        add("fondo", "Título con fondo", basic, boxed);

        TitleStyle sub;
        sub.text = "Texto del subtítulo";
        sub.size = 0.055;
        sub.bold = false;
        sub.outline = 0.08;
        add("subtitulo", "Subtítulo", basic, sub).y = 0.38;
    }

    // ---- Básicos ----
    {
        TitleStyle s = text("Título limpio", "Segoe UI", 0.11, kWhite, false);
        s.shadow = true;
        s.spacing = 0.04;
        animate(add("limpio", "Título limpio", basic, s), "fade", "fade");

        s = text("NUEVO", "Segoe UI", 0.055);
        s.background = 0xFFFF3D57;
        s.spacing = 0.08;
        TitleTemplate& tag = add("etiqueta", "Etiqueta", basic, s);
        tag.x = -0.36;
        tag.y = -0.38;
        animate(tag, "pop", "fade");
    }

    // ---- Rótulos ----
    {
        auto place = [](TitleTemplate& t, double x, double y) { t.x = x, t.y = y; };

        TitleStyle s = text("Nombre Apellido\nCargo o profesión", "Segoe UI", 0.048, kInk);
        s.align = 0;
        s.background = 0xF0FFFFFF;
        TitleTemplate& light = add("rotuloClaro", "Rótulo claro", lower, s);
        place(light, -0.24, 0.30);
        animate(light, "wipeRight", "wipeLeft");

        s = text("NOMBRE APELLIDO", "Bahnschrift", 0.055);
        s.align = 0;
        s.background = 0xF0FF7A00;
        TitleTemplate& orange = add("rotuloColor", "Rótulo de color", lower, s);
        place(orange, -0.23, 0.33);
        animate(orange, "wipeRight", "wipeLeft");

        s = text("Nombre Apellido", "Segoe UI", 0.062, 0xFF4FE3FF);
        s.align = 0;
        s.color2 = 0xFFB98CFF;
        s.gradientAngle = 0.0;
        s.background = 0xD8101420;
        TitleTemplate& duo = add("rotuloDegradado", "Rótulo degradado", lower, s);
        place(duo, -0.23, 0.33);
        animate(duo, "fadeRight", "fade");

        s = text("Nombre Apellido", "Verdana", 0.06);
        s.align = 0;
        s.outline = 0.08;
        s.shadow = true;
        TitleTemplate& outlined = add("rotuloContorno", "Rótulo con contorno", lower, s);
        place(outlined, -0.21, 0.33);
        animate(outlined, "elastic", "fade");

        s = text("ÚLTIMA HORA\nEscribe aquí el titular", "Arial", 0.048);
        s.align = 0;
        s.background = 0xF0C8102E;
        TitleTemplate& news = add("noticia", "Noticia", lower, s);
        place(news, -0.22, 0.30);
        animate(news, "slideRight", "slideLeft");

        s = text("Lima, Perú", "Segoe UI", 0.048);
        s.background = 0xC0101420;
        TitleTemplate& where = add("lugar", "Lugar", lower, s);
        place(where, 0.32, -0.38);
        animate(where, "fadeLeft", "fade");
    }

    // ---- Cabeceras ----
    {
        TitleStyle s = text("GRAN ESTRENO", "Impact", 0.16, kWhite, false);
        s.outline = 0.04;
        s.shadow = true;
        animate(add("impacto", "Impacto", head, s), "zoomIn", "fade");

        s = text("Capítulo 1\nEl comienzo", "Georgia", 0.085, kWhite, false);
        s.spacing = 0.05;
        s.shadow = true;
        animate(add("capitulo", "Capítulo", head, s), "fadeUp", "fade");

        s = text("OFERTA", "Verdana", 0.14, kInk);
        s.background = 0xFFFFD23F;
        TitleTemplate& block = add("bloque", "Bloque de color", head, s);
        block.rotation = -4.0;
        animate(block, "pop", "zoomOut");

        s = text("¡INCREÍBLE!", "Trebuchet MS", 0.13, 0xFFFFD23F);
        s.outline = 0.12;
        s.outlineColor = 0xFF7A1FA2;
        s.shadow = true;
        animate(add("increible", "Contorno grueso", head, s), "bounce", "fade");
    }

    // ---- Degradados ----
    {
        auto fill = [](TitleStyle s, std::uint32_t second, double angle = 90.0) {
            s.color2 = second;
            s.gradientAngle = angle;
            s.shadow = true;
            return s;
        };
        animate(add("amanecer", "Amanecer", gradient,
                    fill(text("AMANECER", "Verdana", 0.14, 0xFFFFE259), 0xFFFF4F7B)),
                "fadeUp", "fade");
        animate(add("oceano", "Océano", gradient, fill(text("Océano", "Candara", 0.18, 0xFF6BF7FF), 0xFF2459E0)), "wipeRight",
                "fade");
        TitleStyle s = fill(text("AURORA", "Bahnschrift", 0.15, 0xFF7CFFB2), 0xFFB05CFF, 0.0);
        s.spacing = 0.1;
        animate(add("aurora", "Aurora", gradient, s), "fade", "fade", "float");

        s = fill(text("PREMIOS", "Cambria", 0.14, 0xFFFFF3B0), 0xFFC28A10);
        s.outline = 0.03;
        s.outlineColor = 0xFF4A2E00;
        s.glow = 0.3;
        s.glowColor = 0x90FFC84A;
        animate(add("oro", "Oro", gradient, s), "zoomOut", "fade");

        s = fill(text("FUEGO", "Impact", 0.17, 0xFFFFF176, false), 0xFFE53935);
        s.glow = 0.35;
        s.glowColor = 0xFFFF6A00;
        animate(add("fuego", "Fuego", gradient, s), "zoomBlur", "fade", "glowPulse");
    }

    // ---- Neón y brillo ----
    {
        auto light = [](TitleStyle s, std::uint32_t color, double reach) {
            s.glow = reach;
            s.glowColor = color;
            return s;
        };
        TitleStyle s = light(text("Abierto", "Segoe Script", 0.15, 0xFFFFE3F4), 0xFFFF2EA6, 0.45);
        s.outline = 0.025;
        s.outlineColor = 0xFFFF5CC0;
        animate(add("neonRosa", "Neón rosa", neon, s), "fade", "fade", "glowPulse");

        s = light(text("EN VIVO", "Bahnschrift", 0.13, 0xFFE6FBFF), 0xFF19C8FF, 0.5);
        s.spacing = 0.08;
        animate(add("neonAzul", "Neón azul", neon, s), "glitch", "fade");

        s = light(text("A JUGAR", "Consolas", 0.13, 0xFFEFFFF1), 0xFF2BFF88, 0.45);
        animate(add("neonVerde", "Neón verde", neon, s), "glitch", "glitch");

        s = light(text("Sueños", "Gabriola", 0.2, kWhite, false), 0xFFFFC978, 0.5);
        animate(add("resplandor", "Resplandor", neon, s), "blur", "blur");
    }

    // ---- Curvos ----
    {
        TitleStyle s = text("BIENVENIDOS", "Verdana", 0.095, 0xFFFFD23F);
        s.curve = 90.0;
        s.outline = 0.06;
        s.shadow = true;
        animate(add("arco", "Arco", curved, s), "pop", "fade");

        s = text("¡Gracias por ver!", "Segoe Print", 0.085);
        s.curve = -70.0;
        s.shadow = true;
        animate(add("sonrisa", "Sonrisa", curved, s), "fadeUp", "fade");

        s = text("★ CALIDAD GARANTIZADA ★ HECHO EN PERÚ ", "Bahnschrift", 0.055);
        s.curve = 360.0;
        s.spacing = 0.06;
        s.shadow = true;
        animate(add("sello", "Sello circular", curved, s), "zoomIn", "zoomOut", "spin", 12.0);
    }

    // ---- Cine ----
    {
        TitleStyle s = text("LA ÚLTIMA NOCHE", "Constantia", 0.08, 0xFFEDEDED, false);
        s.spacing = 0.2;
        TitleTemplate& film = add("pelicula", "Título de película", cinema, s);
        film.seconds = 6.0;
        animate(film, "blur", "fade", "slowZoomIn");

        s = text("Dirección\nNombre Apellido\n\nProducción\nNombre Apellido", "Georgia", 0.045, kWhite, false);
        s.shadow = true;
        TitleTemplate& credits = add("creditos", "Créditos", cinema, s);
        credits.seconds = 6.0;
        animate(credits, "fadeUp", "fadeUp");

        s = text("Lima, 1 de enero…", "Courier New", 0.07);
        s.shadow = true;
        s.animIn = TextAnimation::Typewriter;
        s.animSeconds = 2.0;
        animate(add("maquina", "Máquina de escribir", cinema, s), "", "fade");
    }

    // ---- Redes ----
    {
        TitleStyle s = text("SUSCRÍBETE", "Verdana", 0.065);
        s.background = 0xFFE62117;
        TitleTemplate& subscribe = add("suscribete", "Suscríbete", social, s);
        subscribe.y = 0.32;
        animate(subscribe, "pop", "fade", "heartbeat");

        s = text("@tu_usuario", "Segoe UI", 0.05, kInk);
        s.background = 0xF0FFFFFF;
        TitleTemplate& handle = add("usuario", "Usuario", social, s);
        handle.y = 0.38;
        animate(handle, "fadeUp", "fadeDown");

        s = text("NO TE LO\nPIERDAS", "Impact", 0.14, kWhite, false);
        s.outline = 0.1;
        s.outlineColor = kBlack;
        s.shadow = true;
        TitleTemplate& hook = add("gancho", "Gancho", social, s);
        hook.y = -0.2;
        animate(hook, "bounce", "zoomOut");
    }
    return list;
}

} // namespace

const std::vector<TitleTemplate>& titleTemplates()
{
    static const std::vector<TitleTemplate> list = build();
    return list;
}

} // namespace movix::core
