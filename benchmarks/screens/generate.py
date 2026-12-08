#!/usr/bin/env python3
"""Writes the long benchmark screens in the forms of each library.

html/    Rakit UI: data-model bindings, data-for lists.
chrome/  Chrome: the same HTML and CSS, with the bound values written in and
         the lists made by a small script.
rmlui/   RmlUi: RML and RCSS, with RmlUi data bindings.

The menu screen is written by hand (html/menu.*, rmlui/menu.*). Run this
script again after a change to a screen, and commit its output.
"""

import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

SECTIONS = [
    ("Video", ["Fullscreen", "Vertical sync", "Brightness", "Field of view", "Frame limit",
               "Motion blur", "Shadows", "Texture detail", "Render scale", "Monitor name"]),
    ("Audio", ["Master volume", "Music volume", "Effects volume", "Voice volume", "Mute in background",
               "Subtitles", "Subtitle size", "Speaker setup", "Night mode", "Output device"]),
    ("Controls", ["Invert camera", "Camera speed", "Aim assist", "Vibration", "Dead zone",
                  "Toggle sprint", "Toggle crouch", "Mouse speed", "Raw mouse input", "Profile name"]),
    ("Gameplay", ["Difficulty hints", "Auto save", "Save interval", "Show tutorials", "Camera shake",
                  "Head bob", "Show damage numbers", "HUD scale", "Show compass", "Player name"]),
    ("Accessibility", ["High contrast", "Color filter", "Text size", "Reduce motion", "Hold to press",
                       "Menu narration", "Narration speed", "Captions background", "Large cursor",
                       "Narrator voice"]),
]

LIST_ROWS = 2000
NESTED_PANELS = 20
NESTED_ROWS = 30


def kind_of(row_index):
    """Each row of 10 has checkboxes, ranges and one text field at the end."""
    position = row_index % 10
    if position == 9:
        return "text"
    return "range" if position in (2, 3, 4, 7, 8) else "checkbox"


def setting_rows():
    rows = []
    for section, labels in SECTIONS:
        for label in labels:
            index = len(rows)
            kind = kind_of(index)
            if kind == "checkbox":
                value = index % 3 != 0
            elif kind == "range":
                value = (index * 7) % 101
            else:
                value = label.split(" ")[0] + " one"
            rows.append({"section": section, "label": label, "kind": kind, "name": "r%d" % index,
                         "value": value})
    return rows


def list_rows():
    names = ["Ada", "Bima", "Chen", "Dara", "Eko", "Fay", "Gita", "Hana", "Iris", "Joko"]
    return [{"name": "%s %d" % (names[i % 10], i), "score": (i * 7919) % 100000,
             "level": 1 + (i * 31) % 60} for i in range(LIST_ROWS)]


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(text)


SETTINGS_CSS = """\
.screen { display: flex; flex-direction: column; height: 720px; padding: 0 96px; }
.header { display: flex; align-items: center; height: 96px; gap: 24px; }
.header h1 { font-size: 36px; font-weight: bold; color: #f8fafc; }
.tab { font-size: 16px; padding: 8px 16px; border-radius: 6px; background-color: #1e293b; color: #cbd5e1; }
.tab.selected { background-color: #f97316; color: #111827; font-weight: bold; }
.panel { height: 560px; overflow-y: scroll; padding: 0 16px; border-radius: 12px; background-color: #111827; }
.section { font-size: 20px; font-weight: bold; color: #fdba74; padding: 20px 0 8px 0; }
.row { display: flex; align-items: center; height: 44px; padding: 0 12px; border-radius: 6px;
       transition: background-color 0.15s; }
.row:hover { background-color: #1e293b; }
.label { flex-grow: 1; font-size: 16px; }
.value { width: 48px; text-align: right; color: #94a3b8; }
.row input { font-family: inherit; }
.range { width: 240px; }
.text { width: 240px; padding: 4px 8px; font-size: 15px; color: #e5e7eb; background-color: #1e293b; border: 0; }
.footer { display: flex; align-items: center; height: 64px; gap: 32px; font-size: 15px; color: #94a3b8; }
"""

LIST_CSS = """\
.screen { display: flex; flex-direction: column; height: 720px; padding: 0 96px; }
.header { display: flex; align-items: center; height: 96px; gap: 24px; }
.header h1 { font-size: 36px; font-weight: bold; color: #f8fafc; }
.count { font-size: 16px; color: #94a3b8; }
.list { height: 592px; overflow-y: scroll; border-radius: 12px; background-color: #111827; }
.entry { display: flex; align-items: center; height: 32px; padding: 0 16px; gap: 16px;
         transition: background-color 0.15s; }
.entry:hover { background-color: #1e293b; }
.rank { width: 64px; color: #64748b; }
.name { flex-grow: 1; }
.level { width: 96px; color: #93c5fd; }
.score { width: 96px; text-align: right; color: #fdba74; font-weight: bold; }
"""

NESTED_CSS = """\
.screen { display: flex; flex-direction: column; height: 720px; padding: 0 96px; }
.header { display: flex; align-items: center; height: 96px; }
.header h1 { font-size: 36px; font-weight: bold; color: #f8fafc; }
.outer { height: 592px; overflow-y: scroll; padding: 0 16px; border-radius: 12px; background-color: #111827; }
.group { margin: 16px 0; }
.group-title { font-size: 18px; font-weight: bold; color: #fdba74; margin-bottom: 6px; }
.inner { height: 160px; overflow-y: scroll; border-radius: 8px; background-color: #1e293b; }
.line { height: 28px; padding: 0 12px; font-size: 15px; transition: background-color 0.15s; }
.line:hover { background-color: #334155; }
"""


def html_head(title, css, script=""):
    return ("<!DOCTYPE html>\n<html>\n<head>\n  <meta charset=\"utf-8\">\n  <title>%s</title>\n"
            "  <link rel=\"stylesheet\" href=\"common.css\">\n  <link rel=\"stylesheet\" href=\"%s\">\n%s"
            "</head>\n" % (title, css, script))


def html_settings(rows, bound):
    out = [html_head("Settings", "settings.css")]
    out.append("<body>\n  <div class=\"screen\"%s>\n" % (" data-model=\"settings\"" if bound else ""))
    out.append("    <div class=\"header\"><h1>Settings</h1>")
    for index, (section, _) in enumerate(SECTIONS):
        out.append("<span class=\"tab%s\">%s</span>" % (" selected" if index == 0 else "", section))
    out.append("</div>\n    <div class=\"panel\" id=\"panel\">\n")
    section = None
    for row in rows:
        if row["section"] != section:
            section = row["section"]
            out.append("      <p class=\"section\">%s</p>\n" % section)
        out.append("      <div class=\"row\"><span class=\"label\">%s</span>" % row["label"])
        name, value = row["name"], row["value"]
        if row["kind"] == "checkbox":
            if bound:
                out.append("<input type=\"checkbox\" data-value=\"%s\">" % name)
            else:
                out.append("<input type=\"checkbox\"%s>" % (" checked" if value else ""))
        elif row["kind"] == "range":
            if bound:
                out.append("<span class=\"value\">{{%s}}</span><input class=\"range\" type=\"range\" "
                           "min=\"0\" max=\"100\" data-value=\"%s\">" % (name, name))
            else:
                out.append("<span class=\"value\">%d</span><input class=\"range\" type=\"range\" "
                           "min=\"0\" max=\"100\" value=\"%d\">" % (value, value))
        else:
            if bound:
                out.append("<input class=\"text\" data-value=\"%s\">" % name)
            else:
                out.append("<input class=\"text\" value=\"%s\">" % value)
        out.append("</div>\n")
    out.append("    </div>\n    <div class=\"footer\"><span>Enter: change</span><span>Esc: back</span>"
               "</div>\n  </div>\n</body>\n</html>\n")
    return "".join(out)


def html_list(bound, rows):
    if bound:
        out = [html_head("List", "list.css")]
        out.append("<body>\n  <div class=\"screen\" data-model=\"scores\">\n")
        out.append("    <div class=\"header\"><h1>High scores</h1><span class=\"count\">{{count}} players</span>"
                   "</div>\n    <div class=\"list\" id=\"list\">\n")
        out.append("      <div class=\"entry\" data-for=\"row in rows\"><span class=\"rank\">{{row.rank}}</span>"
                   "<span class=\"name\">{{row.name}}</span><span class=\"level\">Level {{row.level}}</span>"
                   "<span class=\"score\">{{row.score}}</span></div>\n")
        out.append("    </div>\n  </div>\n</body>\n</html>\n")
        return "".join(out)
    # Chrome: the same rows from a script, as a page without a framework
    # makes them.
    data = json.dumps([[r["name"], r["level"], r["score"]] for r in rows], separators=(",", ":"))
    script = ("  <script>\n  const rows = %s;\n"
              "  addEventListener('DOMContentLoaded', () => {\n"
              "    const list = document.getElementById('list');\n"
              "    document.getElementById('count').textContent = rows.length + ' players';\n"
              "    rows.forEach((row, index) => {\n"
              "      const entry = document.createElement('div');\n"
              "      entry.className = 'entry';\n"
              "      for (const [name, text] of [['rank', index + 1], ['name', row[0]],\n"
              "                                  ['level', 'Level ' + row[1]], ['score', row[2]]]) {\n"
              "        const span = document.createElement('span');\n"
              "        span.className = name;\n"
              "        span.textContent = text;\n"
              "        entry.appendChild(span);\n"
              "      }\n"
              "      list.appendChild(entry);\n"
              "    });\n"
              "  });\n  </script>\n" % data)
    out = [html_head("List", "list.css", script)]
    out.append("<body>\n  <div class=\"screen\">\n")
    out.append("    <div class=\"header\"><h1>High scores</h1><span class=\"count\" id=\"count\"></span>"
               "</div>\n    <div class=\"list\" id=\"list\"></div>\n  </div>\n</body>\n</html>\n")
    return "".join(out)


def nested_lines(panel):
    return ["Entry %d.%d: harbor log line" % (panel + 1, line + 1) for line in range(NESTED_ROWS)]


def html_nested():
    out = [html_head("Nested scroll", "nested.css")]
    out.append("<body>\n  <div class=\"screen\">\n    <div class=\"header\"><h1>Logbook</h1></div>\n"
               "    <div class=\"outer\" id=\"outer\">\n")
    for panel in range(NESTED_PANELS):
        out.append("      <div class=\"group\"><p class=\"group-title\">Day %d</p>"
                   "<div class=\"inner\">\n" % (panel + 1))
        for line in nested_lines(panel):
            out.append("        <p class=\"line\">%s</p>\n" % line)
        out.append("      </div></div>\n")
    out.append("    </div>\n  </div>\n</body>\n</html>\n")
    return "".join(out)


# RmlUi: RCSS has the same properties for this page, with these differences:
# gradients are decorators, text-shadow is a font effect, transitions list
# the properties before the time, and the document root is <rml>. RCSS has
# no cubic-bezier: quadratic-out is its tween nearest to the CSS default
# (ease). An RmlUi text field shows no text with "font-family: inherit".
def rcss(css):
    replacements = [
        ("overflow-y: scroll", "overflow-y: auto"),
        (".row input { font-family: inherit; }", ".row input { font-family: Noto Sans; }"),
        ("transition: background-color 0.15s", "transition: background-color 0.15s quadratic-out"),
    ]
    for before, after in replacements:
        css = css.replace(before, after)
    return css


def rml_head(title, rcss_name):
    return ("<rml>\n<head>\n  <title>%s</title>\n  <link type=\"text/rcss\" href=\"common.rcss\"/>\n"
            "  <link type=\"text/rcss\" href=\"%s\"/>\n</head>\n" % (title, rcss_name))


def rml_settings(rows):
    out = [rml_head("Settings", "settings.rcss")]
    out.append("<body>\n  <div class=\"screen\" data-model=\"settings\">\n")
    out.append("    <div class=\"header\"><h1>Settings</h1>")
    for index, (section, _) in enumerate(SECTIONS):
        out.append("<span class=\"tab%s\">%s</span>" % (" selected" if index == 0 else "", section))
    out.append("</div>\n    <div class=\"panel\" id=\"panel\">\n")
    section = None
    for row in rows:
        if row["section"] != section:
            section = row["section"]
            out.append("      <p class=\"section\">%s</p>\n" % section)
        out.append("      <div class=\"row\"><span class=\"label\">%s</span>" % row["label"])
        name = row["name"]
        if row["kind"] == "checkbox":
            out.append("<input type=\"checkbox\" data-checked=\"%s\"/>" % name)
        elif row["kind"] == "range":
            out.append("<span class=\"value\">{{%s}}</span><input class=\"range\" type=\"range\" "
                       "min=\"0\" max=\"100\" data-value=\"%s\"/>" % (name, name))
        else:
            out.append("<input class=\"text\" type=\"text\" data-value=\"%s\"/>" % name)
        out.append("</div>\n")
    out.append("    </div>\n    <div class=\"footer\"><span>Enter: change</span><span>Esc: back</span>"
               "</div>\n  </div>\n</body>\n</rml>\n")
    return "".join(out)


def rml_list():
    out = [rml_head("List", "list.rcss")]
    out.append("<body>\n  <div class=\"screen\" data-model=\"scores\">\n")
    out.append("    <div class=\"header\"><h1>High scores</h1><span class=\"count\">{{count}} players</span>"
               "</div>\n    <div class=\"list\" id=\"list\">\n")
    out.append("      <div class=\"entry\" data-for=\"row : rows\"><span class=\"rank\">{{row.rank}}</span>"
               "<span class=\"name\">{{row.name}}</span><span class=\"level\">Level {{row.level}}</span>"
               "<span class=\"score\">{{row.score}}</span></div>\n")
    out.append("    </div>\n  </div>\n</body>\n</rml>\n")
    return "".join(out)


def rml_nested():
    out = [rml_head("Nested scroll", "nested.rcss")]
    out.append("<body>\n  <div class=\"screen\">\n    <div class=\"header\"><h1>Logbook</h1></div>\n"
               "    <div class=\"outer\" id=\"outer\">\n")
    for panel in range(NESTED_PANELS):
        out.append("      <div class=\"group\"><p class=\"group-title\">Day %d</p>"
                   "<div class=\"inner\">\n" % (panel + 1))
        for line in nested_lines(panel):
            out.append("        <p class=\"line\">%s</p>\n" % line)
        out.append("      </div></div>\n")
    out.append("    </div>\n  </div>\n</body>\n</rml>\n")
    return "".join(out)


def main():
    rows = setting_rows()
    scores = list_rows()
    html = os.path.join(HERE, "html")
    chrome = os.path.join(HERE, "chrome")
    rmlui = os.path.join(HERE, "rmlui")
    write(os.path.join(html, "settings.html"), html_settings(rows, True))
    write(os.path.join(html, "settings.css"), SETTINGS_CSS)
    write(os.path.join(html, "list.html"), html_list(True, scores))
    write(os.path.join(html, "list.css"), LIST_CSS)
    write(os.path.join(html, "nested.html"), html_nested())
    write(os.path.join(html, "nested.css"), NESTED_CSS)
    write(os.path.join(chrome, "settings.html"), html_settings(rows, False))
    write(os.path.join(chrome, "list.html"), html_list(False, scores))
    write(os.path.join(chrome, "nested.html"), html_nested())
    write(os.path.join(rmlui, "settings.rml"), rml_settings(rows))
    write(os.path.join(rmlui, "settings.rcss"), rcss(SETTINGS_CSS))
    write(os.path.join(rmlui, "list.rml"), rml_list())
    write(os.path.join(rmlui, "list.rcss"), rcss(LIST_CSS))
    write(os.path.join(rmlui, "nested.rml"), rml_nested())
    write(os.path.join(rmlui, "nested.rcss"), rcss(NESTED_CSS))
    write(os.path.join(HERE, "screen_data.h"), data_header(rows, scores))
    return 0


def c_string(text):
    return json.dumps(text)


def data_header(rows, scores):
    """The values that the native hosts bind: the same for all libraries."""
    kinds = {"checkbox": 0, "range": 1, "text": 2}
    out = ["/* Written by generate.py: do not change by hand. */\n/* clang-format off */\n",
           "#ifndef RAKIT_BENCH_SCREEN_DATA_H\n#define RAKIT_BENCH_SCREEN_DATA_H\n\n",
           "/* kind: 0 checkbox, 1 range, 2 text. */\n",
           "typedef struct bench_setting { const char* name; const char* label; int kind; float number; const char* text; } "
           "bench_setting;\n",
           "typedef struct bench_score { const char* name; int level; int score; } bench_score;\n\n",
           "enum { BENCH_SETTING_COUNT = %d, BENCH_SCORE_COUNT = %d };\n\n" % (len(rows), len(scores)),
           "static const bench_setting bench_settings[BENCH_SETTING_COUNT] = {\n"]
    for row in rows:
        value = row["value"]
        if row["kind"] == "text":
            out.append("    {%s, %s, 2, 0.0f, %s},\n" % (c_string(row["name"]), c_string(row["label"]),
                                                     c_string(value)))
        else:
            out.append("    {%s, %s, %d, %d.0f, \"\"},\n" % (c_string(row["name"]), c_string(row["label"]),
                                                           kinds[row["kind"]], int(value)))
    out.append("};\n\nstatic const bench_score bench_scores[BENCH_SCORE_COUNT] = {\n")
    for score in scores:
        out.append("    {%s, %d, %d},\n" % (c_string(score["name"]), score["level"], score["score"]))
    out.append("};\n\n#endif\n")
    return "".join(out)


if __name__ == "__main__":
    sys.exit(main())
