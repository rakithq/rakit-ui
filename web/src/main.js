// The page: the examples, two editors for the files of one example, the drawing
// of these files, and the list of problems.
import hudCss from "#examples/hud/hud.css";
import hudHtml from "#examples/hud/hud.html";
import menuCss from "#samples/menu/menu.css";
import menuHtml from "#samples/menu/menu.html";
import boldUrl from "#fonts/NotoSans-Bold.ttf";
import regularUrl from "#fonts/NotoSans-Regular.ttf";
import { Drawing, NoWebGL2Error } from "./drawing.js";
import { Editor } from "./editor.js";
import { ProblemList } from "./problems.js";

// The files of each example, and the description of its drawing.
const examples = {
    menu: {
        html: { path: "menu.html", text: menuHtml },
        css: { path: "menu.css", text: menuCss },
        label: "A game menu, drawn by Rakit UI. Use the arrow keys and Enter.",
    },
    hud: {
        html: { path: "hud.html", text: hudHtml },
        css: { path: "hud.css", text: hudCss },
        label: "A game HUD, drawn by Rakit UI. The sliders of the game data change it.",
    },
};
const languages = ["html", "css"];
// The last text of each file with which the example could load.
for (const each of Object.values(examples)) {
    each.good = firstTexts(each);
}
// The paths in the @font-face rules of the examples.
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

let example = examples.menu;

const editors = {};
for (const language of languages) {
    editors[language] = new Editor(find(`${language}-editor`), {
        files: Object.values(examples).map((each) => [each[language].path, each[language].text]),
        language,
        onChange: change,
    });
}

function firstTexts({ html, css }) {
    return { html: html.text, css: css.text };
}

function setFiles(texts) {
    for (const language of languages) {
        drawing.setFile(example[language].path, texts[language]);
    }
}

// Draws the text of the visitor.
function change() {
    if (!drawing) {
        return;
    }
    measure(() => {
        const texts = { html: editors.html.text, css: editors.css.text };
        setFiles(texts);
        if (load(() => drawing.reload())) {
            example.good = texts;
        }
    });
}

// Shows the time from a change to the end of the drawing calls.
function measure(action) {
    const start = performance.now();
    action();
    find("time").textContent = `${(performance.now() - start).toFixed(1)} ms`;
}

// Shows another example. The visitor's text of each example stays.
function showExample(name) {
    example = examples[name];
    for (const button of find("examples").children) {
        button.setAttribute("aria-pressed", button.dataset.example === name);
    }
    for (const language of languages) {
        const { path } = example[language];
        editors[language].show(path);
        find(`${language}-name`).textContent = path;
    }
    find("canvas").setAttribute("aria-label", example.label);
    find("game-data").hidden = example !== examples.hud;
    find("quit").hidden = true;
    if (drawing) {
        loadExample();
    }
}

// Loads the last good texts of the example, so there is always a good drawing.
// Then it loads the text of the visitor, which can have an error.
function loadExample() {
    setFiles(example.good);
    load(() => drawing.start(example.html.path));
    find("time").textContent = "none";
    if (languages.some((language) => editors[language].text !== example.good[language])) {
        change();
    }
}

function startAgain() {
    for (const language of languages) {
        editors[language].load(example[language].text);
    }
    example.good = firstTexts(example);
    if (example === examples.hud) {
        for (const slider of sliders) {
            slider.value = slider.defaultValue;
        }
        setGameData();
    }
    loadExample();
}

// The sliders take the place of the game. The name of each one is the name of
// its value in the data model.
const sliders = [...find("game-data").querySelectorAll("input")];

function setGameData() {
    for (const slider of sliders) {
        find(`${slider.name}-value`).textContent = slider.value;
    }
    drawing.setHud(Object.fromEntries(sliders.map(({ name, value }) => [name, Number(value)])));
}

// Runs a load of the page, which reports all problems again, and draws it. Gives
// true when the page could load.
function load(action) {
    problems.clear();
    const worked = action();
    drawing.draw();
    showProblems(worked);
    return worked;
}

function showProblems(worked) {
    isOldPicture = !worked;
    problemsChanged = false;
    const list = problems.all;
    for (const language of languages) {
        const { path } = example[language];
        editors[language].mark(list.filter(({ file }) => file === path));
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

for (const button of find("examples").children) {
    button.addEventListener("click", () => {
        if (example !== examples[button.dataset.example]) {
            showExample(button.dataset.example);
        }
    });
}

showExample("menu");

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
    drawing = created;
    find("version").textContent = drawing.version;
    setGameData();
    loadExample();
    for (const slider of sliders) {
        slider.addEventListener("input", () =>
            measure(() => {
                setGameData();
                drawing.draw();
            }),
        );
        slider.disabled = false;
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
