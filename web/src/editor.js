// The editor of one file: CodeMirror with the colors of the page.
import { defaultKeymap, history, historyKeymap, indentWithTab } from "@codemirror/commands";
import { css } from "@codemirror/lang-css";
import {
    HighlightStyle,
    LRLanguage,
    indentNodeProp,
    syntaxHighlighting,
} from "@codemirror/language";
import { lintGutter, setDiagnostics } from "@codemirror/lint";
import { EditorState } from "@codemirror/state";
import {
    EditorView,
    drawSelection,
    highlightActiveLine,
    keymap,
    lineNumbers,
} from "@codemirror/view";
import { tags } from "@lezer/highlight";
import { parser as htmlParser } from "@lezer/html";

// @codemirror/lang-html also has a parser for JavaScript, which is 40 KB of the
// download. Rakit UI has no JavaScript, so this is only the HTML parser of it.
const html = LRLanguage.define({
    name: "html",
    parser: htmlParser.configure({
        props: [
            // A new line in an element starts one step more to the right.
            indentNodeProp.add({
                Element(context) {
                    const [before, close] = /^\s*(<\/)?/.exec(context.textAfter);
                    if (context.node.to <= context.pos + before.length) {
                        return context.continue();
                    }
                    return context.lineIndent(context.node.from) + (close ? 0 : context.unit);
                },
            }),
        ],
    }),
    languageData: { commentTokens: { block: { open: "<!--", close: "-->" } } },
});

const languages = { html, css: css() };

const theme = EditorView.theme(
    {
        "&": {
            height: "100%",
            fontSize: "var(--code-size)",
            color: "#d6dbe4",
            backgroundColor: "transparent",
        },
        "&.cm-focused": { outline: "none" },
        ".cm-scroller": { fontFamily: "var(--mono)", lineHeight: "1.6" },
        ".cm-gutters": { background: "var(--panel)", color: "#7d8796", border: "none" },
        ".cm-lineNumbers .cm-gutterElement": { padding: "0 6px 0 10px" },
        ".cm-activeLine": { background: "none" },
        "&.cm-focused .cm-activeLine": { background: "#ffffff0a" },
        ".cm-cursor": { borderLeftColor: "#ffffff" },
        "&.cm-focused .cm-selectionBackground, .cm-selectionBackground": {
            background: "#3b82f655 !important",
        },
        ".cm-tooltip": { background: "#1f2733", border: "1px solid var(--line)" },
    },
    { dark: true },
);

// The cursor at the end of a long line scrolls the editor to the side. A phone shows
// only some 30 characters of a line, so without the keyboard it shows the starts.
const showLineStarts = EditorView.domEventHandlers({
    blur(event, view) {
        if (matchMedia("(pointer: coarse)").matches) {
            view.scrollDOM.scrollLeft = 0;
        }
    },
});

const colors = HighlightStyle.define([
    { tag: [tags.tagName, tags.keyword], color: "#7cb7ff" },
    { tag: [tags.attributeName, tags.propertyName], color: "#a5d6c2" },
    {
        tag: [tags.attributeValue, tags.string, tags.number, tags.color, tags.unit, tags.atom],
        color: "#f0b98a",
    },
    { tag: [tags.className, tags.labelName], color: "#d9c2ff" },
    { tag: tags.variableName, color: "#d6dbe4" },
    { tag: [tags.angleBracket, tags.punctuation, tags.documentMeta], color: "#8b95a5" },
    { tag: tags.comment, color: "#8b95a5" },
]);

// It shows one of its files at a time. Each file keeps its text, its undo
// history and its cursor while another one shows.
export class Editor {
    #view;
    #path;
    #files = new Map();
    #isLoading = false;

    // `files` is a list of [path, text]. The undo history of each file starts at its
    // text. The first file shows. `language` is "html" or "css". `onChange` runs
    // after each change of the visitor.
    constructor(parent, { files, language, onChange }) {
        const extensions = [
            lineNumbers(),
            lintGutter(),
            history(),
            drawSelection(),
            highlightActiveLine(),
            languages[language],
            syntaxHighlighting(colors),
            theme,
            showLineStarts,
            // Escape, then Tab, leaves the editor.
            keymap.of([...defaultKeymap, ...historyKeymap, indentWithTab]),
            EditorView.updateListener.of((update) => {
                if (update.docChanged && !this.#isLoading) {
                    onChange();
                }
            }),
        ];
        for (const [path, text] of files) {
            const label = EditorView.contentAttributes.of({ "aria-label": path });
            const state = EditorState.create({ doc: text, extensions: [...extensions, label] });
            this.#files.set(path, { state });
        }
        [this.#path] = this.#files.keys();
        this.#view = new EditorView({ parent, state: this.#files.get(this.#path).state });
    }

    get text() {
        return this.#view.state.doc.toString();
    }

    // Shows another file, with no call of onChange.
    show(path) {
        this.#files.set(this.#path, {
            state: this.#view.state,
            scroll: this.#view.scrollSnapshot(),
        });
        const { state, scroll } = this.#files.get(path);
        this.#path = path;
        this.#view.setState(state);
        if (scroll) {
            this.#view.dispatch({ effects: scroll });
        } else {
            this.#view.scrollDOM.scrollTo(0, 0);
        }
    }

    // Replaces the text with no call of onChange.
    load(text) {
        this.#isLoading = true;
        this.#view.dispatch({
            changes: { from: 0, to: this.#view.state.doc.length, insert: text },
            selection: { anchor: 0 },
            scrollIntoView: true,
        });
        this.#isLoading = false;
    }

    // Marks the problems of this file in the text and at the line numbers. A
    // problem with no line gets no mark.
    mark(problems) {
        const { state } = this.#view;
        const places = problems.filter(({ line }) => line > 0);
        this.#view.dispatch(
            setDiagnostics(
                state,
                places.map((problem) => ({
                    ...range(state.doc, problem),
                    severity: problem.isError ? "error" : "warning",
                    message: problem.text,
                })),
            ),
        );
    }
}

// The word at the line and the column of a problem.
function range(doc, { line: number, column }) {
    const line = doc.line(Math.min(number, doc.lines));
    // The library counts code points, and CodeMirror counts UTF-16 units.
    const before = Array.from(line.text)
        .slice(0, Math.max(column - 1, 0))
        .join("");
    const word = /^[\w#.@-]+|^./u.exec(line.text.slice(before.length))?.[0] ?? "";
    const from = line.from + before.length;
    return { from, to: from + word.length };
}
