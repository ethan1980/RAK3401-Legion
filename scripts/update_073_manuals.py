#!/usr/bin/env python3
"""Build edition 1.8 from the corrected, illustrated 0.7.2 manuals.

Requires PyMuPDF. Existing illustrations and unaffected chapters are retained.
RF/WATCH pages stay beside zero-hop; SYS joins boot; maintenance and cheat
sheets describe the same syntax and limits as COMMANDS.md.
"""

from pathlib import Path
import re
import subprocess

import fitz
import update_072_manuals as layout

ROOT = Path(__file__).resolve().parents[1]
SOURCE = "55020fbdcbe9493dfebfa570f55194f41ba50b97"
BASE = "65961e2cd524f1746e855357c1991a9d3f639892"


# Copied pages contain subset fonts under the old resource names. Register new
# resources so replacement text gets a complete character map (including dates).
def edition_fonts(page):
    for name, font in layout.FONTS.items():
        page.insert_font(fontname="L073" + name, fontbuffer=font.buffer)


def edition_text(
    page,
    x,
    y,
    content,
    size=9.5,
    font="Sans",
    width=511,
    color=layout.BLACK,
    leading=None,
):
    # Wrapping uses the full metrics; only the PDF resource name changes.
    leading = leading or size * 1.35
    for line in layout.lines(content, font, size, width):
        page.insert_text(
            (x, y + size), line, fontsize=size, fontname="L073" + font, color=color
        )
        y += leading
    return y


layout.font_setup = edition_fonts
layout.text = edition_text


def footer(page, number, lang):
    page.draw_line((42, 785), (553, 785), color=(0.86, 0.85, 0.86), width=0.5)
    label = (
        "Legion · manual amigable · edición 1.8 · ID o nombre corto"
        if lang == "es"
        else "Legion · friendly user manual · edition 1.8 · ID or short name"
    )
    layout.text(page, 42, 801, label, 7, color=layout.GREY)
    layout.text(page, 534, 801, f"{number:02d}", 8, "Bold", width=22, color=layout.RED)


class Chapter(layout.Chapter):
    def __init__(self, out, source, old, lang, tag, title, intro, art=True):
        self.lang = lang
        self.page = out.new_page(width=595.276, height=841.89)
        page = self.page
        layout.font_setup(page)
        page.draw_rect(
            fitz.Rect(0, 0, page.rect.width, 9), color=layout.RED, fill=layout.RED
        )
        layout.text(
            page, 42, 28, f"{len(out):02d} / {tag}", 8, "Bold", color=layout.RED
        )
        layout.text(page, 466, 28, "LEGIONFW · 0.7.3", 7.2, width=90, color=layout.GREY)
        if art:
            image = source[old - 1].get_images()[0]
            pix = fitz.Pixmap(source, image[0])
            if image[1]:
                pix = fitz.Pixmap(pix, fitz.Pixmap(source, image[1]))
            page.insert_image(fitz.Rect(439, 71, 554, 181), pixmap=pix)
        layout.text(
            page, 42, 74, title, 26.5, "Bold", width=389 if art else 511, leading=31
        )
        end = layout.text(page, 42, 169, intro, 10.1, color=layout.GREY)
        self.y = max(210, end + 12)
        footer(page, len(out), lang)


def copy_page(out, source, old, lang):
    out.insert_pdf(source, from_page=old - 1, to_page=old - 1)
    page = out[-1]
    if old == 1:
        page.add_redact_annot(fitz.Rect(40, 787, 557, 810), fill=(0.035, 0.035, 0.04))
        page.apply_redactions(images=0, graphics=0)
        layout.font_setup(page)
        layout.text(
            page, 42, 790, "Legion 0.7.3  /  Manual 1.8", 9, color=(0.78, 0.78, 0.8)
        )
        layout.text(
            page,
            498,
            790,
            "04 DIC 2026" if lang == "es" else "04 DEC 2026",
            8,
            width=60,
            color=(0.78, 0.78, 0.8),
        )
        return
    tag = next(
        (line for line in page.get_text().splitlines() if re.match(r"^\d{2} / ", line)),
        "",
    )
    replacements = []
    if old == 5:
        replacements.append(("2.8.3.Legion0.7.2", "2.8.3.Legion0.7.3"))
    if old == 14:
        replacements.append(
            (
                "página 15" if lang == "es" else "page 15",
                "página 18" if lang == "es" else "page 18",
            )
        )
    for before, after in replacements:
        for rect in page.search_for(before):
            # Keep the original baseline and nearby text; replacements have equal width.
            span = next(
                span
                for block in page.get_text("dict")["blocks"]
                if "lines" in block
                for line in block["lines"]
                for span in line["spans"]
                if fitz.Rect(span["bbox"]).intersects(rect)
            )
            font = "Mono" if "Mono" in span["font"] else "Sans"
            origin = (rect.x0, span["origin"][1])
            page.add_redact_annot(rect, fill=layout.PALE if old == 5 else layout.WHITE)
            page.apply_redactions(images=0, graphics=0)
            layout.font_setup(page)
            page.insert_text(
                origin,
                after,
                fontname="L073" + font,
                fontsize=span["size"],
                color=layout.BLACK,
            )
    for rect in (fitz.Rect(41, 25, 556, 44), fitz.Rect(40, 787, 557, 820)):
        page.add_redact_annot(rect, fill=layout.WHITE)
    page.apply_redactions(images=0, graphics=0)
    layout.font_setup(page)
    if tag:
        layout.text(
            page,
            42,
            28,
            re.sub(r"^\d{2}", f"{len(out):02d}", tag),
            8,
            "Bold",
            color=layout.RED,
        )
    layout.text(page, 466, 28, "LEGIONFW · 0.7.3", 7.2, width=90, color=layout.GREY)
    footer(page, len(out), lang)


def build(lang):
    name = "Spanish" if lang == "es" else "English"
    relative = f"docs/Legion-{name}-friendly-user-manual.pdf"
    data = subprocess.check_output(["git", "show", f"{SOURCE}:{relative}"], cwd=ROOT)
    source = fitz.open(stream=data, filetype="pdf")
    assert len(source) == 29
    out = fitz.open()
    choose = lambda es, en: es if lang == "es" else en

    def chapter(old, tag_es, tag_en, title_es, title_en, intro_es, intro_en, art=True):
        return Chapter(
            out,
            source,
            old,
            lang,
            choose(tag_es, tag_en),
            choose(title_es, title_en),
            choose(intro_es, intro_en),
            art,
        )

    for old in range(1, 30):
        if old == 2:
            c = chapter(
                old,
                "EMPIEZA AQUÍ",
                "START HERE",
                "Tus demonios,\nbien explicados.",
                "Your demons,\nclearly explained.",
                "Legion 0.7.3 · RAK3401 1W + RAK13302 · manual 1.8.",
                "Legion 0.7.3 · RAK3401 1W + RAK13302 · manual 1.8.",
            )
            c.para(
                "Puedes enviar órdenes desde Meshtastic estándar; las ejecuta el nodo con Legion. Todas las órdenes dirigidas admiten el ID completo o el nombre corto real.",
                "You can send commands from standard Meshtastic; the executor runs Legion. Every targeted command accepts the full ID or the actual short name.",
            )
            c.code("/telemetry !nodeid | nombrecorto", "/telemetry !nodeid | shortname")
            c.para(
                "La barra | significa «o» y no se escribe. Tampoco se escriben los paréntesis o corchetes de la sintaxis. PSVR y AZTH son ejemplos, no palabras del comando.",
                "The | bar means “or” and is not typed. Do not type syntax parentheses or brackets either. PSVR and AZTH are examples, not command words.",
            )
            c.example("/telemetry PSVR\n/telemetry AZTH", size=9)
            c.table(
                [
                    ("Quiero…", "Página"),
                    ("Preparar LegionRF y elegir nodo", "3–4"),
                    ("Consultar telemetría, posición, boot/sys y componentes", "5–7"),
                    ("Mensajes, Dracarys, canales y reinicio", "8–11"),
                    ("Vecinos, saltos, relays, WATCH, rutas e ignorados", "12–18"),
                    ("Rescate y APC, incluido armado permanente", "19–23"),
                    ("Energía, mantenimiento y DAILY", "24–27"),
                    ("Recetas, dudas, chuletas y créditos", "28–33"),
                ],
                [
                    ("I want to…", "Page"),
                    ("Set up LegionRF and select a node", "3–4"),
                    ("Query telemetry, position, boot/sys and components", "5–7"),
                    ("Messages, Dracarys, channels and restart", "8–11"),
                    ("Peers, hops, relays, WATCH, routes and ignores", "12–18"),
                    ("Rescue and APC, including permanent arming", "19–23"),
                    ("Energy, maintenance and DAILY", "24–27"),
                    ("Recipes, questions, cheat sheets and credits", "28–33"),
                ],
                widths=[432, 79],
                size=9,
            )
            c.callout(
                "ESTADO DE ESTA VERSIÓN",
                "THIS VERSION'S STATUS",
                "Las funciones observadas en versiones anteriores conservan su historial. Base, informes y optimizaciones de la 0.7.3: pendientes de HW. Consulta la ficha final.",
                "Observations from earlier versions retain their history. The 0.7.3 base, reports and optimizations are pending HW. See the final edition page.",
            )
        elif old == 6:
            c = chapter(
                old,
                "CONSULTAR · /boot Y /sys",
                "QUERY · /boot AND /sys",
                "Del arranque\nal estado actual.",
                "From boot evidence\nto current status.",
                "Dos consultas de solo lectura, con alcances distintos.",
                "Two read-only queries with different scopes.",
            )
            c.code("/boot !nodeid | nombrecorto", "/boot !nodeid | shortname")
            c.table(
                [
                    ("Campo boot", "Qué te dice"),
                    (
                        "reset / prev",
                        "Motivo y máscara de reset capturados; parada protectora anterior, si consta. Sin evidencia queda desconocido.",
                    ),
                    (
                        "VBAT / VDD / USB",
                        "Primeras muestras del arranque, en mV, y detección USB de entonces. NA: no disponible.",
                    ),
                ],
                [
                    ("Boot field", "Meaning"),
                    (
                        "reset / prev",
                        "Captured reset reason/mask; previous protective stop if recorded. Missing evidence stays unknown.",
                    ),
                    (
                        "VBAT / VDD / USB",
                        "First boot samples in mV and USB detection at that time. NA means unavailable.",
                    ),
                ],
                widths=[140, 371],
                size=9.2,
            )
            c.heading("Diagnóstico del sistema", "System diagnostics")
            c.code("/sys !nodeid | nombrecorto", "/sys !nodeid | shortname")
            c.table(
                [
                    ("Campo sys", "Qué mide"),
                    (
                        "up / reset",
                        "Tiempo activo monótono, en segundos; la misma evidencia de reset guardada para boot.",
                    ),
                    (
                        "heap / min",
                        "Memoria heap libre/total y mínimo registrado, en bytes. NA si no hay medida.",
                    ),
                    (
                        "stack min / task",
                        "Mínimo margen de pila libre de la tarea consultada, en bytes. Se identifica la tarea; no representa todas las tareas.",
                    ),
                ],
                [
                    ("SYS field", "Measurement"),
                    (
                        "up / reset",
                        "Monotonic uptime in seconds; the same captured reset evidence used by boot.",
                    ),
                    (
                        "heap / min",
                        "Free/total heap and recorded minimum, in bytes. NA where unavailable.",
                    ),
                    (
                        "stack min / task",
                        "Minimum unused stack margin of the sampled task, in bytes. The task is named; this does not represent every task.",
                    ),
                ],
                widths=[140, 371],
                size=9.2,
            )
            c.para(
                "No guardan ajustes, no reinician componentes y no cambian el rescate. Los voltajes de boot no son lecturas en directo; para eso está telemetry. CC310, SPI, REG1 y SAVE: página siguiente.",
                "They do not save settings, restart components or change rescue state. Boot voltages are not live readings; use telemetry for those. CC310, SPI, REG1 and SAVE: next page.",
                size=9.2,
            )
        elif old == 12:
            c = chapter(
                old,
                "EXPLORAR · /zerohop",
                "EXPLORE · /zerohop",
                "¿A quién oye\ndirectamente?",
                "Who can it hear\ndirectly?",
                "La última muestra directa, con edad y orden a tu elección.",
                "The last direct sample, with age and your choice of order.",
            )
            c.code(
                "/zerohop (!nodeid | nombrecorto) [página] [snr | recent]",
                "/zerohop (!nodeid | shortname) [page] [snr | recent]",
                size=9,
            )
            c.para(
                "Lista hasta 128 vecinos cualificados en este arranque y perfil de radio permanente. Por defecto ordena por SNR descendente. recent muestra primero las observaciones directas más recientes. Se muestra el nombre corto actual; SNR y age pertenecen a la última muestra directa acreditada.",
                "Lists up to 128 qualified peers in this boot and permanent radio profile. Default order is descending SNR. recent puts the latest direct observations first. The current short name is shown; SNR and age refer to the last witnessed direct sample.",
            )
            c.example(
                "/zerohop PSVR\n/zerohop PSVR recent\n/zerohop !2fcd88d4 2 recent",
                size=9,
            )
            c.table(
                [
                    ("Campo", "Cómo leerlo"),
                    (
                        "age:Ns",
                        "Segundos desde la muestra directa, medidos al capturar la lista.",
                    ),
                    ("SNR", "Valor de esa muestra; cero o negativo es válido."),
                    (
                        "partial",
                        "Se superó la capacidad de observaciones; no es una lista exhaustiva.",
                    ),
                ],
                [
                    ("Field", "How to read it"),
                    (
                        "age:Ns",
                        "Seconds since the direct sample, measured when the list is captured.",
                    ),
                    ("SNR", "That sample's value; zero or negative is valid."),
                    (
                        "partial",
                        "Observation capacity was exceeded; this is not an exhaustive directory.",
                    ),
                ],
                widths=[115, 396],
                size=9.2,
            )
            c.para(
                "Las páginas comparten una captura fija de 15 minutos, ligada al solicitante, canal y radio. Repetir página 1 la reutiliza; al caducar se crea otra. Cambiar snr/recent exige página 1. Sigue Next: y deja al menos 6 s tras la respuesta.",
                "Pages share a frozen 15-minute capture bound to requester, channel and radio. Repeating page 1 reuses it; expiry permits a fresh capture. Changing snr/recent requires page 1. Follow Next: and allow at least six seconds after a reply.",
            )
            c.callout(
                "SOLO EVIDENCIA DIRECTA",
                "DIRECT EVIDENCE ONLY",
                "Saltos desconocidos, entrada API/MQTT y perfiles temporales no crean vecinos directos. La lista es pasiva: no demuestra comunicación en ambos sentidos. Para una ruta, usa trace.",
                "Unknown hops, API/MQTT ingress and temporary profiles cannot create direct peers. This passive list does not prove two-way communication. Use trace to request a route.",
            )
            c = chapter(
                old,
                "RF · SALTOS Y RELAYS",
                "RF · HOPS AND RELAYS",
                "Cuenta tramas.\nInterpreta los relays.",
                "Count frames.\nInterpret the relays.",
                "Recepciones físicas antes del filtrado de duplicados y del descifrado.",
                "Physical receptions before duplicate filtering and decryption.",
                art=False,
            )
            c.code(
                "/hopstats !nodeid | nombrecorto\n/relays (!nodeid | nombrecorto) [página]",
                "/hopstats !nodeid | shortname\n/relays (!nodeid | shortname) [page]",
                size=9,
            )
            c.para(
                "Cuentan tramas LoRa del perfil permanente: también duplicados, copias RF de origen propio y tramas via_mqtt recibidas por radio. No cuentan inyecciones API/MQTT ni perfiles temporales. No son los orígenes únicos de DAILY. Reinician al arrancar o cambiar el perfil permanente.",
                "Counts LoRa frames on the permanent profile: duplicates, own-origin RF copies and via_mqtt frames received over radio also count. API/MQTT injections and temporary profiles do not. These are not DAILY unique origins. Counts reset at boot or a permanent profile change.",
            )
            c.table(
                [
                    ("Informe", "Campos"),
                    (
                        "hopstats",
                        "Duración en segundos, RX total y grupos 0–7. ?: saltos desconocidos; nunca se convierten en directos.",
                    ),
                    (
                        "relays",
                        "Hasta 16 bytes de último relay, dos por página. Solo tramas con saltos conocidos mayores que cero.",
                    ),
                    (
                        "D / H? / R? / O",
                        "Directas / saltos desconocidos / reenviadas sin byte de relay conocido / fuera del top 16.",
                    ),
                    (
                        "0x55 AZTH 12",
                        "Doce tramas con byte 55; el nombre es una orientación de la NodeDB local, no una identidad completa.",
                    ),
                    (
                        "ambiguous / cap",
                        "Varios nodos coinciden en el byte / contador saturado, sin desbordamiento.",
                    ),
                ],
                [
                    ("Report", "Fields"),
                    (
                        "hopstats",
                        "Span in seconds, total RX and buckets 0–7. ?: unknown hops, never inferred as direct.",
                    ),
                    (
                        "relays",
                        "Up to 16 last-relay bytes, two per page. Only frames with known hops greater than zero.",
                    ),
                    (
                        "D / H? / R? / O",
                        "Direct / unknown hops / forwarded without a known relay byte / outside the top 16.",
                    ),
                    (
                        "0x55 AZTH 12",
                        "Twelve frames with relay byte 55; the name is local NodeDB orientation, not a full identity.",
                    ),
                    (
                        "ambiguous / cap",
                        "Several nodes match the byte / a counter saturated instead of wrapping.",
                    ),
                ],
                widths=[133, 378],
                size=9.1,
            )
            c.para(
                "El byte 00 indica relay desconocido. Los IDs acabados en 00 usan ff en radio y pueden coincidir con los acabados en ff. Se conserva siempre el byte; no se atribuye un ID completo.",
                "Byte 00 means unknown relay. IDs ending in 00 use ff on air and can collide with IDs ending in ff. The byte is always retained; no full ID is inferred.",
                size=9.1,
            )
            c.para(
                "Página 1 captura el ranking actual. Las siguientes permanecen fijas hasta 15 min, por solicitante, canal y radio. El mismo solicitante puede refrescar con página 1; otro recibe Report busy. Respeta las pausas y sigue Next:.",
                "Page 1 captures the current ranking. Later pages stay frozen for up to 15 minutes, per requester, channel and radio. The same requester can refresh with page 1; another receives Report busy. Respect cooldowns and follow Next:.",
                size=9.1,
            )
            c = chapter(
                old,
                "WATCH · OBJETIVOS",
                "WATCH · TARGETS",
                "Observa cuatro nodos.\nSin interrogarlos.",
                "Watch four nodes.\nWithout probing them.",
                "La primera selección elige al observador; la segunda, al origen observado.",
                "The first selector chooses the observer; the second chooses the observed origin.",
                art=False,
            )
            c.code(
                "/watch add (!nodeid | nombrecorto) (!peerid | nombrecorto)\n/watch del (!nodeid | nombrecorto) (!peerid | nombrecorto)\n/watch list !nodeid | nombrecorto\n/watch stats (!nodeid | nombrecorto) (!peerid | nombrecorto) [página]\n/watch reset (!nodeid | nombrecorto) (!peerid | nombrecorto)",
                "/watch add (!nodeid | shortname) (!peerid | shortname)\n/watch del (!nodeid | shortname) (!peerid | shortname)\n/watch list !nodeid | shortname\n/watch stats (!nodeid | shortname) (!peerid | shortname) [page]\n/watch reset (!nodeid | shortname) (!peerid | shortname)",
                size=8.5,
            )
            c.example(
                "/watch add PSVR AZTH\n/watch stats PSVR AZTH\n/watch list !2fcd88d4",
                size=9,
            )
            c.para(
                "En el ejemplo PSVR observa a AZTH. Ambos admiten su nombre corto real o ID. Un nombre de objetivo debe ser único en la NodeDB del observador y se comprueba de nuevo antes de actuar. Con ID completo puedes dar de alta un origen aún desconocido. No se permite observarse a sí mismo.",
                "In the example PSVR observes AZTH. Both accept their actual short name or ID. A target name must be unique in the observer's NodeDB and is checked again before acting. A full ID can add an origin not yet known locally. A node cannot watch itself.",
            )
            c.table(
                [
                    ("Acción", "Resultado"),
                    (
                        "add",
                        "Añade el ID completo a una de cuatro plazas. Si ya existe, conserva sus datos. Lista llena: WATCH full (4 slots).",
                    ),
                    (
                        "del / reset",
                        "Elimina un objetivo / borra solo sus estadísticas.",
                    ),
                    (
                        "list / stats",
                        "Lista IDs y nombres actuales / devuelve cuatro páginas de una captura de medidas.",
                    ),
                ],
                [
                    ("Action", "Result"),
                    (
                        "add",
                        "Adds the full ID to one of four slots. Existing targets keep their measurements. Full list: WATCH full (4 slots).",
                    ),
                    (
                        "del / reset",
                        "Removes one target / clears only its measurements.",
                    ),
                    (
                        "list / stats",
                        "Lists IDs and current names / returns four pages of a measurement capture.",
                    ),
                ],
                widths=[105, 406],
                size=9.1,
            )
            c.callout(
                "TODO EN RAM",
                "RAM ONLY",
                "Reiniciar borra lista y datos. Un cambio permanente de radio conserva los objetivos y reinicia sus medidas. WATCH escucha tráfico ya recibido: no envía sondeos ni fuerza descifrados adicionales.",
                "Reboot clears targets and data. A permanent radio change keeps targets and resets measurements. WATCH observes traffic already arriving: no probes or additional decryption.",
            )
            c = chapter(
                old,
                "WATCH · LEER LAS MEDIDAS",
                "WATCH · READ THE MEASUREMENTS",
                "Mismas páginas.\nMuestras distintas.",
                "Related pages.\nDifferent sample sets.",
                "RF, señal directa y mensajes decodificados no tienen el mismo denominador.",
                "RF frames, direct signal and decoded messages have different denominators.",
                art=False,
            )
            c.table(
                [
                    ("Página", "Qué devuelve"),
                    (
                        "1 · Tráfico",
                        "span: segundos observados. RF: tramas físicas. bytes: carga de radio, sin cabecera LoRa. sigN: muestras directas. dec: observaciones decodificadas. age: edad de última trama. I: intervalos mínimo/máximo en segundos.",
                    ),
                    (
                        "2 · Señal directa",
                        "R: RSSI en dBm; S: SNR en dB. Media, mínimo, máximo y desviación típica muestral (sd). Solo evidencia directa confirmada; si falta, lo dice.",
                    ),
                    ("3 · Saltos", "Tramas físicas por grupos 0–7 y ? desconocido."),
                    (
                        "4 · Puertos",
                        "Solo observaciones decodificadas: NI NodeInfo, PO posición, TE telemetría, TX texto, AD admin, RT routing, TR traceroute, OT otros. Last H: último salto (-1 desconocido); R: byte de último relay.",
                    ),
                ],
                [
                    ("Page", "Contents"),
                    (
                        "1 · Traffic",
                        "span: observed seconds. RF: physical frames. bytes: radio payload without LoRa header. sigN: direct samples. dec: decoded observations. age: last-frame age. I: minimum/maximum inter-frame intervals in seconds.",
                    ),
                    (
                        "2 · Direct signal",
                        "R: RSSI in dBm; S: SNR in dB. Mean, minimum, maximum and sample standard deviation (sd). Confirmed direct evidence only; missing samples are stated.",
                    ),
                    ("3 · Hops", "Physical frames in buckets 0–7 and ? unknown."),
                    (
                        "4 · Ports",
                        "Decoded observations only: NI NodeInfo, PO position, TE telemetry, TX text, AD admin, RT routing, TR traceroute, OT other. Last H: last hop value (-1 unknown); R: last-relay byte.",
                    ),
                ],
                widths=[115, 396],
                size=9.2,
            )
            c.para(
                "Un duplicado o una trama filtrada/no descifrable puede aumentar RF sin aumentar dec o sigN. Los puertos no clasifican todo lo recibido. Cero segundos entre tramas es posible por la resolución del reloj. NA significa sin evidencia; cap marca saturación.",
                "A duplicate, filtered or undecryptable frame can raise RF without raising dec or sigN. Port counts do not classify every received frame. Zero-second intervals can occur due to clock resolution. NA means missing evidence; cap marks saturation.",
            )
            c.heading("Continuar y refrescar", "Continue and refresh")
            c.para(
                "stats página 1 captura cuatro páginas; edades y valores se fijan en ese instante. Sigue Next: en 15 min. El solicitante puede refrescar con página 1. Otro recibe Report busy. Cambiar lista, reset, canal o radio invalida la captura; pide de nuevo página 1.",
                "stats page 1 captures four pages; ages and values freeze at that instant. Follow Next: within 15 minutes. The requester can refresh with page 1. Another receives Report busy. A list edit, reset, channel or radio change invalidates the capture; request page 1 again.",
            )
            c.callout(
                "OBSERVAR NO RECONFIGURA",
                "OBSERVATION DOES NOT RECONFIGURE",
                "Las consultas y la lista WATCH no escriben flash ni cambian APC, antispam, backup o potencia. Son observaciones locales; no miden cobertura garantizada ni la identidad completa de un relay.",
                "Queries and the WATCH list do not write flash or change APC, antispam, backup or power. These are local observations; they do not prove coverage or a relay's full identity.",
            )
        elif old == 23:
            c = chapter(
                old,
                "MANTENIMIENTO",
                "MAINTENANCE",
                "Lo que hace solo.\nY cómo actualizar.",
                "What it does itself.\nAnd how to update.",
                "Base aprobada: Meshtastic v2.8.3.65961e2 Alpha. Compilación C++20.",
                "Approved base: Meshtastic v2.8.3.65961e2 Alpha. C++20 build.",
            )
            c.table(
                [
                    ("Mejora", "Comportamiento"),
                    (
                        "CC310",
                        "Conserva SHA/HMAC y firmas aceleradas, bloqueo y fallback. Reutiliza sesiones en ráfagas con ventana inactiva de 100 ms; cierra al caducar sin interrumpir una operación.",
                    ),
                    (
                        "Lectura serie API",
                        "Cede tras una trama completa, 1024 bytes o 5 ms comprobados entre lecturas. Conserva tramas parciales; no descarta bytes para aplicar el límite.",
                    ),
                    (
                        "Producción",
                        "DEBUG fuera de la compilación; conserva INFO, avisos y errores. Perfilado de desarrollo desactivado; la reserva de rescate mantiene su límite.",
                    ),
                    (
                        "Funciones anteriores",
                        "SPI por bloques a 8 MHz, guardados verificados y sin duplicados, REG1 DC/DC, recuperación de energía y aviso de posición fija.",
                    ),
                ],
                [
                    ("Improvement", "Behavior"),
                    (
                        "CC310",
                        "Keeps accelerated SHA/HMAC and signing, locking and fallback. Reuses burst sessions with a 100 ms idle window; closes on expiry without interrupting an active operation.",
                    ),
                    (
                        "Serial API reader",
                        "Yields after one complete frame, 1024 bytes or 5 ms checked between reads. Preserves partial frames; no bytes are discarded to enforce the budget.",
                    ),
                    (
                        "Production",
                        "DEBUG compiled out; INFO, warnings and errors remain. Developer profiling is off; the rescue reserve retains its boundary.",
                    ),
                    (
                        "Earlier functions",
                        "8 MHz bulk SPI, verified/deduplicated saves, REG1 DC/DC, energy recovery and fixed-position warning.",
                    ),
                ],
                widths=[127, 384],
                size=9.2,
            )
            c.heading("Actualizar sin borrar", "Update without erasing")
            c.para(
                "Usa el UF2 por USB o el OTA ZIP con nRF Connect de la misma release. Son paquetes de aplicación: conservan preferencias y reserva de rescate; no actualizan bootloader ni SoftDevice. Un cambio normal no exige factory reset. El backup se guarda solo por orden expresa.",
                "Use the UF2 over USB or OTA ZIP with nRF Connect from the same release. These application packages preserve preferences and rescue reserve; no bootloader/SoftDevice update. A normal update needs no factory reset. Backups are saved only on explicit request.",
            )
            c.para(
                "Tras arrancar consulta telemetry, sys, components y backup status, con sus pausas. El armado permanente previo conserva sus comprobaciones, sesión nueva y calentamiento. Las estadísticas WATCH/RF se reinician según su alcance.",
                "After boot query telemetry, sys, components and backup status with their cooldowns. Saved permanent arming retains its checks, fresh session and warmup. WATCH/RF statistics restart according to their scope.",
                size=9.2,
            )
            c.callout(
                "PENDIENTE DE HW EN 0.7.3",
                "PENDING HW IN 0.7.3",
                "Adaptación Alpha, informes nuevos, SYS, reutilización CC310 y límites API. Las pruebas automáticas no miden potencia RF, OTA completa, consumo ni autonomía de esta imagen.",
                "Alpha adaptation, new reports, SYS, CC310 reuse and API bounds. Automated tests do not measure RF output, full OTA completion, current or battery life for this image.",
            )
        elif old == 27:
            c = chapter(
                old,
                "CHULETA · CONSULTAR Y ACTUAR",
                "CHEAT SHEET · QUERY AND ACT",
                "Lo que más vas\na escribir.",
                "What you will\ntype most often.",
                "Sustituye los marcadores por el ID o nombre corto real; no escribas |.",
                "Replace placeholders with the actual ID or short name; do not type |.",
            )
            c.heading("Estado, posición y DAILY", "Status, position and DAILY")
            c.code(
                "/telemetry PSVR\n/boot PSVR\n/sys PSVR\n/components PSVR\n/position PSVR\n/daily PSVR",
                size=8.7,
            )
            c.heading("Mensajes, canales y reinicio", "Messages, channels and restart")
            c.code(
                "/msg PSVR <canal> <mensaje>\n/dracarys PSVR <canal> <mensaje>\n/listchannels PSVR\n/createch PSVR <canal> <psk_base64>\n/deletech PSVR <canal>\n/reboot PSVR",
                "/msg PSVR <channel> <message>\n/dracarys PSVR <channel> <message>\n/listchannels PSVR\n/createch PSVR <channel> <psk_base64>\n/deletech PSVR <channel>\n/reboot PSVR",
                size=8.4,
            )
            c.para(
                "Dracarys envía a la máxima potencia disponible y 7 saltos. El usuario debe evaluar si la potencia disponible es legal en su región y si puede usar la orden; uso bajo su responsabilidad. Detalles: página 9.",
                "Dracarys sends at maximum available power and 7 hops. The user must assess whether that power is legal in their region and whether they may use the command; use is under their responsibility. Details: page 9.",
                size=8.8,
            )
            c.heading("Rutas e ignorados", "Routes and ignores")
            c.code(
                "/trace PSVR RLY1\n/ignore PSVR RLY1\n/unignore PSVR RLY1\n/ignorelist PSVR [página]",
                "/trace PSVR RLY1\n/ignore PSVR RLY1\n/unignore PSVR RLY1\n/ignorelist PSVR [page]",
                size=8.5,
            )
            c.para(
                "Los peers por nombre deben ser únicos en la NodeDB. APC, rescate y antispam: página siguiente. RF y WATCH: después de esa chuleta.",
                "Peer names must be unique in NodeDB. APC, rescue and antispam: next page. RF and WATCH follow that cheat sheet.",
                size=8.9,
            )
        elif old == 29:
            c = chapter(
                12,
                "CHULETA · RF Y WATCH",
                "CHEAT SHEET · RF AND WATCH",
                "Ver lo que llega.\nElegir qué observar.",
                "See what arrives.\nChoose what to watch.",
                "Consultas pasivas sobre el perfil de radio permanente.",
                "Passive queries on the permanent radio profile.",
                art=False,
            )
            c.code(
                "/zerohop (!nodeid | nombrecorto) [página] [snr | recent]\n/hopstats !nodeid | nombrecorto\n/relays (!nodeid | nombrecorto) [página]",
                "/zerohop (!nodeid | shortname) [page] [snr | recent]\n/hopstats !nodeid | shortname\n/relays (!nodeid | shortname) [page]",
                size=8.6,
            )
            c.code(
                "/watch add (!nodeid | nombrecorto) (!peerid | nombrecorto)\n/watch del (!nodeid | nombrecorto) (!peerid | nombrecorto)\n/watch list !nodeid | nombrecorto\n/watch stats (!nodeid | nombrecorto) (!peerid | nombrecorto) [página]\n/watch reset (!nodeid | nombrecorto) (!peerid | nombrecorto)",
                "/watch add (!nodeid | shortname) (!peerid | shortname)\n/watch del (!nodeid | shortname) (!peerid | shortname)\n/watch list !nodeid | shortname\n/watch stats (!nodeid | shortname) (!peerid | shortname) [page]\n/watch reset (!nodeid | shortname) (!peerid | shortname)",
                size=8.5,
            )
            c.example(
                "/zerohop PSVR recent\n/watch add PSVR AZTH\n/watch stats PSVR AZTH 2",
                size=9,
            )
            c.table(
                [
                    ("Recuerda", "Límite"),
                    (
                        "Selectores",
                        "Primer nodo: ejecutor. Segundo: origen observado. Usa ID cuando el nombre no sea único.",
                    ),
                    (
                        "RAM / radio",
                        "Cuatro WATCH; reiniciar borra lista y datos. Cambiar perfil permanente conserva lista y reinicia medidas.",
                    ),
                    (
                        "Capturas",
                        "15 min, solicitante/canal/radio. Sigue Next:. Espera al menos 6 s tras la respuesta.",
                    ),
                    (
                        "Muestras",
                        "Saltos ? son desconocidos. Un byte de relay no es un ID. RF, sigN y dec cuentan conjuntos distintos.",
                    ),
                ],
                [
                    ("Remember", "Limit"),
                    (
                        "Selectors",
                        "First node: executor. Second: observed origin. Use IDs when names are not unique.",
                    ),
                    (
                        "RAM / radio",
                        "Four WATCH targets; reboot clears targets/data. Permanent profile changes keep targets and reset measurements.",
                    ),
                    (
                        "Captures",
                        "15 min, requester/channel/radio. Follow Next:. Allow six seconds after a reply.",
                    ),
                    (
                        "Samples",
                        "? hops are unknown. A relay byte is not an ID. RF, sigN and dec count different sample sets.",
                    ),
                ],
                widths=[123, 388],
                size=9,
            )
            c = chapter(
                old,
                "SOBRE ESTA EDICIÓN",
                "ABOUT THIS EDITION",
                "Muchos demonios.\nUn mismo manual.",
                "Many demons.\nOne shared manual.",
                "Ediciones española e inglesa con la misma organización.",
                "Spanish and English editions share the same organization.",
            )
            c.table(
                [
                    ("Dato", "Referencia"),
                    ("Manual", "Edición 1.8 · 4 de diciembre de 2026."),
                    ("Firmware", "Legion 0.7.3 · 2.8.3.Legion0.7.3."),
                    ("Base Meshtastic", "v2.8.3.65961e2 Alpha · commit " + BASE),
                    ("Hardware", "RAK3401 1W + RAK13302; batería y RAK19007."),
                ],
                [
                    ("Item", "Reference"),
                    ("Manual", "Edition 1.8 · 4 December 2026."),
                    ("Firmware", "Legion 0.7.3 · 2.8.3.Legion0.7.3."),
                    ("Meshtastic base", "v2.8.3.65961e2 Alpha · commit " + BASE),
                    ("Hardware", "RAK3401 1W + RAK13302; battery and RAK19007."),
                ],
                widths=[125, 386],
                size=9,
            )
            c.heading(
                "Probado antes / pendiente en esta imagen",
                "Previously tested / pending in this image",
            )
            c.para(
                "Javier confirmó las funciones de 0.7.1 y los comandos añadidos en 0.7.2 probados en HW: nombres cortos, SAVE y armado permanente. Esas observaciones pertenecen a versiones anteriores.",
                "Javier confirmed 0.7.1 functions and commands added in 0.7.2 tested on HW, including short names, SAVE and permanent arming. Those observations belong to earlier versions.",
                size=9.2,
            )
            c.para(
                "0.7.3: base Alpha, edad/saltos/relays, WATCH, SYS y optimizaciones pendientes de HW. Las pruebas automáticas no certifican OTA física, potencia, alcance, consumo ni ahorro. Se conservan las releases anteriores para volver atrás.",
                "0.7.3: Alpha base, age/hop/relay tools, WATCH, SYS and optimizations pending HW. Automated tests do not certify physical OTA, RF output, range, current or savings. Earlier releases remain available for rollback.",
                size=9.2,
            )
            c.heading("Proyecto y fuentes", "Project and sources")
            c.para(
                "Legion es el proyecto de Ethan (Javier), sobre Meshtastic y su comunidad, con GPL-3.0. Reconoce inspiración de NavaTastic, Nexus/Jentastic y ZephtaCore. Las nuevas políticas de observación y sesión son implementaciones propias. Se conservan el logo y los demonios, incluido Dracarys.",
                "Legion is Ethan (Javier)'s project on Meshtastic and its community, under GPL-3.0. It acknowledges inspiration from NavaTastic, Nexus/Jentastic and ZephtaCore. New observation and session policies are original implementations. The logo and demons, including Dracarys, are retained.",
                size=9.2,
            )
            c.code(
                "github.com/ethan1980/RAK3401-Legion\nCOMMANDS.md · AUTOMATIC-FEATURES.md\nRECOVERY.md · APC.md · ANTISPAM.md\nRELEASE_NOTES.md · CHANGELOG.md",
                size=8.4,
            )
            c.para("Unleash your demons.", "Unleash your demons.")
        else:
            copy_page(out, source, old, lang)
    assert len(out) == 33
    out.set_metadata(
        {
            "title": f"Legion 0.7.3 · {name} friendly user manual · 1.8",
            "author": "Ethan / Javier · RAK3401 Legion",
            "subject": "Commands, RF observation, WATCH, diagnostics and recovery",
        }
    )
    out.subset_fonts()
    out.save(ROOT / relative, garbage=4, deflate=True)
    out.close()
    source.close()
    print(f"Updated {relative}: 33 pages")


if __name__ == "__main__":
    build("es")
    build("en")
