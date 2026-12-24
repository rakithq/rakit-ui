// The page: two editors, the drawing of their files, and the list of problems.
import menuCss from "#samples/menu/menu.css";
import menuHtml from "#samples/menu/menu.html";
import boldUrl from "#fonts/NotoSans-Bold.ttf";
import regularUrl from "#fonts/NotoSans-Regular.ttf";
import { Drawing, NoWebGL2Error } from "./drawing.js";
import { Editor } from "./editor.js";
import { ProblemList } from "./problems.js";

const example = { "menu.html": menuHtml, "menu.css": menuCss };
// The paths in the @font-face rules of menu.css.
const fonts = { "fonts/NotoSans-Regular.ttf": regularUrl, "fonts/NotoSans-Bold.ttf": boldUrl };

// A broken style sheet can have hundreds of problems. The list shows the first
// ones, and all of them have a mark in the editor.
const mostProblems = 50;

const find = (id) => document.getElementById(id);
const problems = new ProblemList();
let problemsChanged = false;
// The last load failed, so the drawing is older than the files.
let isOldPicture = false;
let drawing;

const editors = {};
for (const [path, language] of [
    ["menu.html", "html"],
    ["menu.css", "css"],
]) {
    editors[path] = new Editor(find(`${language}-editor`), {
        text: example[path],
        language,
        label: path,
        onChange: (text) => change(path, text),
    });
}

// Draws the changed file, and shows the time from the change to the end of the
// drawing calls.
function change(path, text) {
    if (!drawing) {
        return;
    }
    const start = performance.now();
    drawing.setFile(path, text);
    load(() => drawing.reload());
    find("time").textContent = `${(performance.now() - start).toFixed(1)} ms`;
}

function startAgain() {
    for (const [path, text] of Object.entries(example)) {
        editors[path].load(text);
        drawing.setFile(path, text);
    }
    load(() => drawing.start());
    find("time").textContent = "none";
}

// Runs a load of the page, which reports all problems again, and draws it.
function load(action) {
    problems.clear();
    const worked = action();
    drawing.draw();
    showProblems(worked);
}

function showProblems(worked) {
    isOldPicture = !worked;
    problemsChanged = false;
    const list = problems.all;
    for (const [path, editor] of Object.entries(editors)) {
        editor.mark(list.filter(({ file }) => file === path));
    }
    const lines = list.slice(0, mostProblems).map(({ isError, file, line, column, text }) => {
        const place = line > 0 ? `${file}:${line}:${column}` : file;
        return paragraph(isError ? "error" : "warning", `${place} ${text}`);
    });
    if (isOldPicture) {
        lines.unshift(
            paragraph("error", "The page cannot load. The drawing shows the last good one."),
        );
    }
    if (list.length > mostProblems) {
        lines.push(paragraph("warning", `and ${list.length - mostProblems} more`));
    }
    find("problems").replaceChildren(
        ...(lines.length > 0 ? lines : [paragraph("good", "No problems")]),
    );
}

function paragraph(className, text) {
    const element = document.createElement("p");
    element.className = className;
    element.textContent = text;
    return element;
}

// Shows a text in place of the drawing.
function showMessage(text) {
    find("message").textContent = text;
    find("message").hidden = false;
}

let quitTimer = 0;

function showQuit() {
    find("quit").hidden = false;
    clearTimeout(quitTimer);
    quitTimer = setTimeout(() => (find("quit").hidden = true), 5000);
}

async function start() {
    const files = Object.entries(fonts).map(async ([path, url]) => {
        const response = await fetch(url);
        if (!response.ok) {
            throw new Error(`cannot get ${path}`);
        }
        return [path, new Uint8Array(await response.arrayBuffer())];
    });
    const program = Drawing.create(find("canvas"), {
        onProblem: (problem) => {
            problemsChanged = problems.add(problem) || problemsChanged;
        },
        // The library finds some problems only when it updates the page, for example
        // in a screen that did not show before.
        onFrame: () => {
            if (problemsChanged) {
                showProblems(!isOldPicture);
            }
        },
        onQuit: showQuit,
        onStop: (error) => {
            console.error(error);
            showMessage(
                "The demo stopped because of an error. Your text is still in the editors. " +
                    "Copy it, then load this page again.",
            );
        },
    });
    const [created, ...loaded] = await Promise.all([program, ...files]);
    for (const [path, bytes] of loaded) {
        created.setFile(path, bytes);
    }
    for (const [path, text] of Object.entries(example)) {
        created.setFile(path, text);
    }
    drawing = created;
    find("version").textContent = drawing.version;
    // The example loads first, so there is always a good drawing.
    load(() => drawing.start());
    for (const [path, editor] of Object.entries(editors)) {
        if (editor.text !== example[path]) {
            change(path, editor.text);
        }
    }
    find("start-again").disabled = false;
    find("start-again").addEventListener("click", startAgain);
    find("message").hidden = true;
}

start().catch((error) => {
    console.error(error);
    showMessage(
        error instanceof NoWebGL2Error
            ? "This browser has no WebGL 2, so the demo cannot draw here."
            : "The demo could not load. Load this page again.",
    );
});
