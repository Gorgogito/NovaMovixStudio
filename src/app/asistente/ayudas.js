// Funciones que usa el asistente (ver guia.md): en segundos y en porcentajes, sobre `movix`. Cada una
// comprueba que el cambio se hizo y lo anota en palabras en `out.steps`, que es lo que se enseña antes
// de aplicarlo: la descripción sale de lo hecho, no de lo que el modelo diga que hizo.
(function (movix, out, global) {
    "use strict"
    const fps = movix.info().fps
    const F = s => Math.round(num(s) * fps)
    const S = f => Math.round(f / fps * 1000) / 1000

    function info() {
        const i = movix.info()
        return { duration: S(i.duration), playhead: S(i.playhead), width: i.width, height: i.height }
    }
    function num(v) {
        const n = typeof v === "string" ? parseFloat(v) : v
        if (typeof n !== "number" || !isFinite(n))
            throw new Error("Expected a number, got: " + v)
        return n
    }
    function clock(s) {
        const t = Math.round(s * 10) / 10, m = Math.floor(t / 60), r = Math.round((t - m * 60) * 10) / 10
        return m + ":" + (r < 10 ? "0" : "") + r
    }
    const n1 = v => String(Math.round(v * 100) / 100)
    function step(text) { out.steps.push(text) }
    function short(text) { const t = String(text).replace(/\s+/g, " "); return t.length > 40 ? t.slice(0, 39) + "…" : t }
    function title(c) { return "«" + short(c.name) + "» (" + clock(c.start) + ")" }

    // El motor de Qt no trae estos, y los modelos los usan.
    function polyfill(proto, name, f) { if (!proto[name]) Object.defineProperty(proto, name, { value: f }) }
    polyfill(Array.prototype, "at", function (i) { return this[i < 0 ? this.length + i : i] })
    polyfill(Array.prototype, "flat", function () { return [].concat.apply([], this) })
    polyfill(Array.prototype, "flatMap", function (f) { return [].concat.apply([], this.map(f)) })

    // --- Clips: objetos con los datos siempre al día ---

    function kindOf(raw, track) {
        if (track.kind === "audio") return "audio"
        if (raw.isTitle) return "title"
        return raw.mediaId > 0 || raw.isCompound ? "video" : "graphic"
    }
    function wrap(id, kind, trackName) {
        const raw = () => {
            const r = movix.clip(id)
            if (!r) throw new Error("That clip no longer exists")
            return r
        }
        const o = { id: id, kind: kind, track: trackName }
        const get = (name, f) => Object.defineProperty(o, name, { get: f, enumerable: true })
        get("name", () => raw().name)
        get("text", () => raw().name)
        get("start", () => S(raw().start))
        get("end", () => S(raw().end))
        get("duration", () => S(raw().duration))
        get("speed", () => raw().speed)
        get("volume", () => Math.round(raw().volume * 100))
        get("still", () => raw().isStill)
        get("selected", () => movix.info().selection.indexOf(id) >= 0)
        return o
    }
    function allClips() {
        const list = []
        let v = 0, a = 0
        for (const t of movix.tracks()) {
            const label = t.kind === "video" ? "V" + (++v) : "A" + (++a)
            for (const c of t.clips)
                list.push({ start: c.start, clip: wrap(c.id, kindOf(c, t), label) })
        }
        return list.sort((x, y) => x.start - y.start).map(x => x.clip)
    }
    function clips(kind) {
        const list = allClips()
        if (kind === undefined || kind === "all") return list
        if (["video", "audio", "title", "graphic"].indexOf(kind) < 0)
            throw new Error('clips() takes "video", "audio", "title" or "all"')
        return list.filter(c => c.kind === kind)
    }
    // Lo que el usuario señala: lo seleccionado o, si no hay nada, el video bajo el cabezal.
    function selected() {
        const sel = allClips().filter(c => c.selected)
        if (sel.length) return sel
        const at = S(movix.info().playhead)
        const under = allClips().filter(c => c.start <= at && at < c.end)
        return under.filter(c => c.kind === "video").slice(0, 1).concat(under.filter(c => c.kind !== "video")).slice(0, 1)
    }

    function each(target, f) {
        const list = Array.isArray(target) ? target : [target]
        if (list.length === 0) throw new Error("There are no clips to change")
        for (const c of list) {
            if (!c || c.id === undefined) throw new Error("Expected a clip from clips() or selected(), got: " + c)
            f(c)
        }
    }
    function need(ok, c, what) {
        if (ok === false || ok === -1 || ok === undefined) {
            const t = movix.tracks().find(t => t.clips.some(x => x.id === c.id))
            throw new Error(what + " failed on " + title(c) + (t && t.locked ? ": its track is locked" : ". Maybe it is already like that or this kind of clip does not allow it"))
        }
    }

    // --- Tiempo ---

    const linked = c => movix.linked([c.id])
    // Deja sitio detrás del clip mientras `f` cambia su duración y vuelve a acercar lo que le sigue.
    function withRoom(c, f) {
        const track = movix.tracks().find(t => t.clips.some(x => x.id === c.id))
        const oldEnd = movix.clip(c.id).end
        const later = movix.linked(track.clips.filter(x => x.start >= oldEnd).map(x => x.id))
        const far = movix.info().duration * 40 + 100000
        if (later.length) need(movix.move(later, far), c, "Making room")
        f()
        if (later.length) movix.move(later, movix.clip(c.id).end - oldEnd - far)
    }
    function remove(target, closeGap) {
        const ids = []
        each(target, c => { ids.push(c); step("Eliminar " + title(c)) })
        if (!movix.remove(movix.linked(ids.map(c => c.id)), closeGap !== false)) need(false, ids[0], "remove")
    }
    function removeTime(from, to) {
        if (num(to) <= num(from)) throw new Error("removeTime(from, to) needs to > from")
        if (movix.removeRanges([[F(from), F(to)]]) <= 0) throw new Error("There is nothing between " + from + " and " + to)
        step("Quitar de " + clock(from) + " a " + clock(to) + " en todas las pistas")
    }
    function split(c, time) {
        if (Array.isArray(c)) c = c[0]
        const label = title(c)
        const right = movix.split(c.id, F(time))
        if (right < 0) throw new Error("Cannot split " + label + " at " + time + ": the time must be inside " + c.start + ".." + c.end)
        for (const id of linked(c)) if (id !== c.id) movix.split(id, F(time))
        step("Dividir " + label + " en " + clock(time))
        return wrap(right, c.kind, c.track)
    }
    function splitAll(time) {
        if (movix.splitAll(F(time)).length === 0) throw new Error("There is nothing to split at " + time)
        step("Dividir todas las pistas en " + clock(time))
    }
    function trimStart(target, seconds) {
        each(target, c => {
            const label = title(c)
            if (num(seconds) <= 0 || seconds >= c.duration) throw new Error("trimStart: seconds must be between 0 and " + c.duration)
            need(movix.trimRipple(c.id, "start", movix.clip(c.id).start + F(seconds)), c, "trimStart")
            step("Quitar los primeros " + n1(seconds) + " s de " + label)
        })
    }
    function trimEnd(target, seconds) {
        each(target, c => {
            if (num(seconds) <= 0 || seconds >= c.duration) throw new Error("trimEnd: seconds must be between 0 and " + c.duration)
            need(movix.trimRipple(c.id, "end", movix.clip(c.id).end - F(seconds)), c, "trimEnd")
            step("Quitar los últimos " + n1(seconds) + " s de " + title(c))
        })
    }
    function setDuration(target, seconds) {
        if (num(seconds) <= 0) throw new Error("setDuration needs seconds > 0")
        each(target, c => {
            if (movix.clip(c.id).duration === F(seconds)) return
            const reached = movix.trimRipple(c.id, "end", movix.clip(c.id).start + F(seconds))
            need(reached, c, "setDuration")
            step("Dejar " + title(c) + " en " + n1(c.duration) + " s" + (Math.abs(c.duration - seconds) > 0.05 ? " (no tiene más material)" : ""))
        })
    }
    function moveTo(target, time) {
        const list = Array.isArray(target) ? target : [target]
        each(list, () => {})
        const first = Math.min.apply(null, list.map(c => movix.clip(c.id).start))
        for (const c of list) step("Mover " + title(c) + " a " + clock(num(time) + c.start - S(first)))
        const delta = F(time) - first
        if (delta !== 0) need(movix.move(movix.linked(list.map(c => c.id)), delta), list[0], "moveTo")
    }
    // Cambia el orden dentro de su pista y deja los clips seguidos.
    function reorder(c, index) {
        if (Array.isArray(c)) c = c[0]
        const track = movix.tracks().find(t => t.clips.some(x => x.id === c.id))
        const order = track.clips.filter(x => x.id !== c.id)
        index = Math.max(0, Math.min(order.length, Math.round(num(index))))
        step("Pasar " + title(c) + (index === 0 ? " al principio" : index === order.length ? " al final" : " a la posición " + (index + 1)))
        const begin = track.clips[0].start
        order.splice(index, 0, movix.clip(c.id))
        const far = movix.info().duration * 4 + 100000
        need(movix.move(movix.linked(order.map(x => x.id)), far), c, "reorder")
        let at = begin
        for (const x of order) {
            const now = movix.clip(x.id)
            movix.move(movix.linked([x.id]), at - now.start)
            at += now.duration
        }
    }
    function setOrder(list) {
        each(list, () => {})
        const track = movix.tracks().find(t => t.clips.some(x => x.id === list[0].id))
        const names = list.map(c => "«" + short(c.name) + "»").join(", ")
        const before = out.steps.length
        list.forEach((c, i) => {
            if (!track.clips.some(x => x.id === c.id)) throw new Error("setOrder needs clips of the same track")
            reorder(c, i)
        })
        out.steps.splice(before, out.steps.length - before, "Ordenar: " + names)
    }
    function keepOnly(from, to) {
        const end = info().duration
        if (num(to) <= num(from) || from >= end) throw new Error("keepOnly(from, to): the times must be inside 0.." + end)
        const ranges = []
        if (to < end) ranges.push([F(to), movix.info().duration])
        if (from > 0) ranges.push([0, F(from)])
        if (ranges.length && movix.removeRanges(ranges) <= 0) throw new Error("keepOnly failed")
        if (ranges.length) step("Dejar solo de " + clock(from) + " a " + clock(Math.min(to, end)) + " en todas las pistas")
    }
    function swap(a, b) {
        const track = movix.tracks().find(t => t.clips.some(x => x.id === a.id))
        const i = track.clips.findIndex(x => x.id === a.id), j = track.clips.findIndex(x => x.id === b.id)
        if (j < 0 || i === j) throw new Error("swap needs two different clips of the same track")
        const before = out.steps.length
        const text = "Intercambiar " + title(a) + " y " + title(b)
        reorder(i < j ? a : b, Math.max(i, j))
        reorder(i < j ? b : a, Math.min(i, j))
        out.steps.splice(before, out.steps.length - before, text)
    }
    function duplicate(c) {
        if (Array.isArray(c)) c = c[0]
        let copy = []
        const end = movix.clip(c.id).end, length = movix.clip(c.id).duration
        const track = movix.tracks().find(t => t.clips.some(x => x.id === c.id))
        const later = movix.linked(track.clips.filter(x => x.start >= end).map(x => x.id))
        if (later.length) need(movix.move(later, length), c, "duplicate")
        copy = movix.copy(linked(c), end)
        need(copy.length > 0, c, "duplicate")
        step("Duplicar " + title(c))
        return clips().find(x => copy.indexOf(x.id) >= 0 && x.kind === c.kind)
    }
    function setSpeed(target, factor) {
        if (num(factor) < 0.1 || factor > 16) throw new Error("setSpeed: factor must be between 0.1 and 16")
        each(target, c => {
            if (Math.abs(c.speed - factor) < 0.001) return
            withRoom(c, () => {
                for (const id of linked(c)) if (id !== c.id) movix.set(id, "speed", factor)
                need(movix.set(c.id, "speed", factor), c, "setSpeed (only for video and audio)")
            })
            step("Poner " + title(c) + " a velocidad ×" + n1(factor))
        })
    }
    function reverse(target) { each(target, c => { need(movix.reverse(c.id, true), c, "reverse"); step("Invertir " + title(c)) }) }
    function freeze(time, seconds) {
        const f = F(time)
        const c = clips("video").find(x => movix.clip(x.id).start <= f && f < movix.clip(x.id).end && !x.still)
        if (!c) throw new Error("There is no video at " + time)
        const label = title(c)
        need(movix.freeze(c.id, f, F(seconds)), c, "freeze")
        step("Congelar la imagen de " + label + " en " + clock(time) + " durante " + n1(seconds) + " s")
    }

    // --- Sonido ---

    function setVolume(target, percent) {
        if (num(percent) < 0 || percent > 400) throw new Error("setVolume: percent must be between 0 and 400")
        each(target, c => {
            if (c.volume === Math.round(percent)) return
            need(movix.set(c.id, "volume", percent / 100), c, "setVolume")
            for (const id of linked(c)) if (id !== c.id) movix.set(id, "volume", percent / 100)
            step(percent === 0 ? "Silenciar " + title(c) : "Volumen de " + title(c) + " al " + n1(percent) + " %")
        })
    }
    function audioFade(target, inSeconds, outSeconds) {
        if (!inSeconds && !outSeconds) throw new Error("audioFade(target, inSeconds, outSeconds): give the seconds, for example 2")
        each(target, c => {
            need(movix.audioFade(c.id, F(inSeconds || 0), F(outSeconds || 0)), c, "audioFade")
            step("Fundido de sonido en " + title(c) + ": " + n1(inSeconds || 0) + " s al entrar y " + n1(outSeconds || 0) + " s al salir")
        })
    }

    // --- Imagen ---

    function fade(target, inSeconds, outSeconds) {
        if (!inSeconds && !outSeconds) throw new Error("fade(target, inSeconds, outSeconds): give the seconds, for example 1")
        each(target, c => {
            need(movix.fade(c.id, F(inSeconds || 0), F(outSeconds || 0)), c, "fade")
            step("Fundido de imagen en " + title(c) + ": " + n1(inSeconds || 0) + " s al entrar y " + n1(outSeconds || 0) + " s al salir")
        })
    }
    const transitionNames = { dissolve: "disolución", black: "fundido a negro", wipeLeft: "barrido a la izquierda", wipeRight: "barrido a la derecha",
                              pushLeft: "empuje a la izquierda", pushRight: "empuje a la derecha", slideLeft: "deslizamiento", none: "ninguna" }
    function transition(target, type, seconds) {
        type = type || "dissolve"
        if (!transitionNames[type]) throw new Error("Unknown transition " + type + ". Use: " + Object.keys(transitionNames).join(", "))
        each(target, c => {
            if (!movix.transition(c.id, type, F(seconds || 1)))
                throw new Error("No transition possible on " + title(c) + ": it needs another clip right before it on the same track")
            step(type === "none" ? "Quitar la transición de " + title(c)
                                 : "Transición antes de " + title(c) + ": " + transitionNames[type] + ", " + n1(seconds || 1) + " s")
        })
    }
    function transitionBetween(a, b, type, seconds) {
        each([a, b], () => {})
        transition(a.start < b.start ? b : a, type, seconds)
    }
    function allTransitions(type, seconds) {
        let any = false
        for (const t of movix.tracks()) {
            if (t.kind !== "video" || t.locked) continue
            for (let i = 1; i < t.clips.length; ++i)
                if (t.clips[i].start === t.clips[i - 1].end && !t.clips[i].isTitle) {
                    transition(wrap(t.clips[i].id, "video", ""), type, seconds)
                    any = true
                }
        }
        if (!any) throw new Error("There are no cuts between contiguous clips")
    }
    const colorNames = { brightness: "brillo", contrast: "contraste", saturation: "saturación", temperature: "temperatura", tint: "matiz",
                         highlights: "luces", shadows: "sombras" }
    function color(target, values) {
        const native = {}, words = []
        for (const key of Object.keys(values)) {
            if (!colorNames[key]) throw new Error("Unknown color setting " + key + ". Use: " + Object.keys(colorNames).join(", "))
            const v = Math.max(-100, Math.min(100, num(values[key])))
            if (key === "brightness") native.exposure = v / 50
            else native[key] = v / 100
            words.push(colorNames[key] + " " + (v > 0 ? "+" : "") + n1(v))
        }
        if (Object.keys(native).every(k => native[k] === 0) && [].concat(target).every(c => c && !movix.clip(c.id).graded))
            throw new Error('color: with everything at 0 nothing changes. Give the values that must change; for black and white use effect(clip, "blackWhite")')
        each(target, c => { need(movix.color(c.id, native), c, "color"); step("Color de " + title(c) + ": " + words.join(", ")) })
    }
    const strength = { gaussianBlur: "radius", pixelate: "size" }
    function effect(target, name, amount) {
        const def = movix.effects().find(e => e.id === name)
        if (!def) throw new Error("Unknown effect " + name + ". Use: " + movix.effects().map(e => e.id).join(", "))
        const key = def.params.indexOf("amount") >= 0 ? "amount" : strength[name]
        each(target, c => {
            need(movix.effect(c.id, name, amount !== undefined && key ? { [key]: num(amount) } : {}), c, "effect")
            step("Efecto «" + def.name + "» en " + title(c) + (amount !== undefined && key ? " al " + n1(amount) + " %" : ""))
        })
    }
    function clearEffects(target) { each(target, c => { if (movix.removeEffects(c.id)) step("Quitar los efectos de " + title(c)) }) }
    function property(name, label, scale, unit) {
        return (target, value) => each(target, c => {
            movix.set(c.id, name, num(value) * scale)
            step(label + " de " + title(c) + ": " + n1(value) + unit)
        })
    }
    const setScale = property("scale", "Tamaño", 0.01, " %")
    const setOpacity = property("opacity", "Opacidad", 0.01, " %")
    const rotate = property("rotation", "Giro", 1, "°")
    const places = { left: [-0.3, 0], right: [0.3, 0], top: [0, -0.35], bottom: [0, 0.35], center: [0, 0],
                     "top-left": [-0.35, -0.35], "top-right": [0.35, -0.35], "bottom-left": [-0.35, 0.35], "bottom-right": [0.35, 0.35] }
    const placeNames = { left: "a la izquierda", right: "a la derecha", top: "arriba", bottom: "abajo", center: "en el centro",
                         "top-left": "arriba a la izquierda", "top-right": "arriba a la derecha",
                         "bottom-left": "abajo a la izquierda", "bottom-right": "abajo a la derecha" }
    function put(c, where) {
        if (!places[where]) throw new Error("Unknown position " + where + ". Use: " + Object.keys(places).join(", "))
        movix.set(c.id, "x", places[where][0])
        movix.set(c.id, "y", places[where][1])
    }
    function setPosition(target, where) { each(target, c => { put(c, where); step("Poner " + title(c) + " " + placeNames[where]) }) }
    function flip(target, direction) {
        const vertical = direction === "vertical"
        each(target, c => { need(movix.flip(c.id, !vertical, vertical), c, "flip"); step("Voltear " + title(c) + (vertical ? " en vertical" : " en horizontal")) })
    }

    // --- Títulos ---

    const sizes = { small: 0.05, normal: 0.09, big: 0.14 }
    function style(o) {
        const s = {}
        for (const key of Object.keys(o)) {
            const v = o[key]
            if (key === "size") {
                if (!sizes[v]) throw new Error("Unknown size " + v + ". Use: small, normal, big")
                s.size = sizes[v]
            } else if (key === "color" || key === "background" || key === "bold" || key === "italic") s[key] = v
            else if (key === "animation") s.animIn = v
            else if (["position", "start", "duration", "text", "opacity"].indexOf(key) < 0)
                throw new Error("Unknown title option " + key + ". Use: text, start, duration, position, size, color, background, bold, italic, animation, opacity")
        }
        return s
    }
    const sizeNames = { small: "pequeño", normal: "tamaño normal", big: "grande" }
    function look(o) { // el aspecto, en palabras
        const words = []
        if (o.position) words.push(placeNames[o.position])
        if (o.size) words.push(sizeNames[o.size])
        if (o.color) words.push("color " + o.color)
        if (o.background) words.push("fondo " + o.background)
        if (o.bold !== undefined) words.push(o.bold ? "negrita" : "sin negrita")
        if (o.italic !== undefined) words.push(o.italic ? "cursiva" : "sin cursiva")
        if (o.animation) words.push("animación " + o.animation)
        if (o.opacity !== undefined) words.push("opacidad " + n1(o.opacity) + " %")
        return words.length ? ", " + words.join(", ") : ""
    }
    function addTitle(text, o) {
        o = o || {}
        const start = o.start === undefined ? 0 : num(o.start), length = o.duration === undefined ? 4 : num(o.duration)
        const id = movix.addTitle(String(text), F(start), F(length))
        if (id < 0) throw new Error("addTitle failed")
        const c = wrap(id, "title", "")
        const s = style(o)
        if (Object.keys(s).length && !movix.titleStyle(id, s)) throw new Error("Invalid title style: " + JSON.stringify(s))
        if (o.position) put(c, o.position)
        if (o.opacity !== undefined) movix.set(id, "opacity", num(o.opacity) / 100)
        step("Añadir el título «" + short(text) + "» de " + clock(start) + " a " + clock(start + length) + look(o))
        return c
    }
    function editTitle(target, o) {
        each(target, c => {
            const before = title(c)
            if (o.text !== undefined) need(movix.set(c.id, "text", String(o.text)), c, "editTitle (is it a title?)")
            const s = style(o)
            if (Object.keys(s).length) need(movix.titleStyle(c.id, s), c, "editTitle (is it a title?)")
            if (o.position) put(c, o.position)
            if (o.opacity !== undefined) movix.set(c.id, "opacity", num(o.opacity) / 100)
            if (o.start !== undefined && F(o.start) !== movix.clip(c.id).start)
                need(movix.move([c.id], F(o.start) - movix.clip(c.id).start), c, "editTitle")
            if (o.duration !== undefined) movix.trim(c.id, "end", movix.clip(c.id).start + F(o.duration))
            step("Cambiar el título " + before + (o.text !== undefined ? " por «" + short(o.text) + "»" : "")
                + (o.start !== undefined || o.duration !== undefined ? ": de " + clock(c.start) + " a " + clock(c.end) : "") + look(o))
        })
    }

    // --- Biblioteca, marcadores y lo demás ---

    const plain = s => String(s).toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "")
    function addMedia(name, o) {
        o = o || {}
        for (const key of Object.keys(o))
            if (["at", "duration", "overlay", "position", "scale"].indexOf(key) < 0)
                throw new Error("Unknown addMedia option " + key + ". Use: at, duration, overlay, position, scale")
        const all = movix.media(), wanted = plain(name)
        const m = all.find(x => plain(x.name) === wanted) || all.find(x => plain(x.name).indexOf(wanted) >= 0)
        if (!m) throw new Error("No media called " + name + " in the library. There are: " + all.map(x => x.name).join(", "))
        const kind = m.hasVideo ? "video" : "audio"
        const length = o.duration !== undefined ? F(o.duration) : m.isStill ? F(5) : Math.floor(m.duration * fps)
        const tracks = movix.tracks().filter(t => t.kind === kind && !t.locked)
        const free = (t, at) => !t.clips.some(c => c.start < at + length && c.end > at)
        let at = o.at === undefined ? undefined : F(o.at), track
        if (kind === "audio") {
            if (at === undefined) at = 0
            track = tracks.find(t => free(t, at))
        } else if (o.overlay) {
            if (at === undefined) at = movix.info().playhead
            // Encima de todo lo que haya en ese momento.
            const top = tracks.reduce((n, t, i) => free(t, at) ? n : i, 0)
            track = tracks.slice(top + 1).find(t => free(t, at))
        } else {
            track = tracks[0]
            const last = track.clips.length ? track.clips[track.clips.length - 1].end : 0
            if (at === undefined) at = last
            if (!free(track, at)) { // en medio: se abre sitio
                const inside = track.clips.find(c => c.start < at && c.end > at)
                if (inside) split(wrap(inside.id, "video", ""), S(at))
                const later = movix.tracks().find(t => t.id === track.id).clips.filter(c => c.start >= at).map(c => c.id)
                movix.move(movix.linked(later), length)
            }
        }
        const id = movix.place(m.id, track ? track.id : movix.addTrack(kind), at, length)
        if (id < 0) throw new Error("addMedia failed for " + m.name)
        const c = wrap(id, kind, "")
        step("Añadir " + title(c) + (o.overlay ? " encima" : "") + ", " + n1(c.duration) + " s")
        if (o.scale !== undefined) setScale(c, o.scale)
        if (o.position) setPosition(c, o.position)
        return c
    }
    function addMarker(time, label) {
        if (!movix.addMarker(F(time), String(label || ""))) throw new Error("There is already a marker at " + time)
        step("Marcador en " + clock(time) + (label ? " «" + short(label) + "»" : ""))
    }
    function markers() { return movix.markers().map(m => ({ time: S(m.frame), label: m.label })) }
    function clearMarkers() {
        const list = movix.markers()
        for (const m of list) movix.removeMarker(m.frame)
        if (list.length) step("Quitar los marcadores (" + list.length + ")")
    }
    function removeSilences() { if (out.after.indexOf("silences") < 0) out.after.push("silences") }
    function createSubtitles() { if (out.after.indexOf("subtitles") < 0) out.after.push("subtitles") }
    function say(text) { out.say.push(String(text)) }

    // El estado que lee el modelo.
    function describe() {
        const i = info(), lines = []
        lines.push("Canvas " + i.width + "x" + i.height + ". Timeline duration " + i.duration + " s. Playhead at " + i.playhead + " s.")
        const limit = 40
        for (const kind of ["video", "title", "audio", "graphic"]) {
            const list = clips(kind)
            if (kind === "graphic" && !list.length) continue
            lines.push('clips("' + kind + '"):' + (list.length ? "" : " none"))
            list.slice(0, limit).forEach((c, n) => lines.push("  [" + n + "] " + JSON.stringify(short(c.name)) + " " + c.start + "-" + c.end + " s, track " + c.track
                + (c.still ? ", image" : "") + (c.speed !== 1 ? ", speed " + n1(c.speed) : "") + (c.volume !== 100 ? ", volume " + c.volume : "")
                + (c.selected ? ", SELECTED" : "")))
            if (list.length > limit) lines.push("  ... and " + (list.length - limit) + " more")
        }
        const m = movix.media()
        lines.push("Library: " + (m.length ? m.slice(0, limit).map(x => JSON.stringify(x.name) + " (" + (x.isStill ? "image" : (x.hasVideo ? "video " : "audio ") + Math.round(x.duration) + " s") + ")").join(", ") : "empty"))
        const k = markers()
        if (k.length) lines.push("Markers: " + k.slice(0, limit).map(x => x.time + " s" + (x.label ? " " + JSON.stringify(x.label) : "")).join(", "))
        return lines.join("\n")
    }

    const api = { clips, selected, info, remove, removeTime, keepOnly, setOrder, split, splitAll, trimStart, trimEnd, setDuration, moveTo, reorder, swap, duplicate, setSpeed,
                  reverse, freeze, setVolume, audioFade, fade, transition: transitionBetween, allTransitions, color, effect, clearEffects, setScale, setOpacity,
                  rotate, setPosition, flip, addTitle, editTitle, addMedia, addMarker, markers, clearMarkers, removeSilences, createSubtitles, say, describe }
    for (const key of Object.keys(api))
        Object.defineProperty(global, key, { value: api[key], writable: false, configurable: false })
})
