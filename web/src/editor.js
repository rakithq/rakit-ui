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
        "&": { height: "100%", fontSize: "13px", color: "#d6dbe4", backgroundColor: "transparent" },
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

export class Editor {
    #view;
    #isLoading = false;

    // `text` is the start of the undo history. `language` is "html" or "css". `onChange` gets the text after each change
    // of the visitor.
    constructor(parent, { text, language, label, onChange }) {
        this.#view = new EditorView({
            parent,
            state: EditorState.create({
                doc: text,
                extensions: [
                    lineNumbers(),
                    lintGutter(),
                    history(),
                    drawSelection(),
                    highlightActiveLine(),
                    languages[language],
                    syntaxHighlighting(colors),
                    theme,
                    // Escape, then Tab, leaves the editor.
                    keymap.of([...defaultKeymap, ...historyKeymap, indentWithTab]),
                    EditorView.contentAttributes.of({ "aria-label": label }),
                    EditorView.updateListener.of((update) => {
                        if (update.docChanged && !this.#isLoading) {
                            onChange(this.text);
                        }
                    }),
                ],
            }),
        });
    }

    get text() {
        return this.#view.state.doc.toString();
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
