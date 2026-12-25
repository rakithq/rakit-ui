// The page: the examples, two editors for the files of one example, the drawing
// of these files, and the list of problems.
import hudCss from "#examples/hud/hud.css";
import hudHtml from "#examples/hud/hud.html";
import menuCss from "#samples/menu/menu.css";
import menuHtml from "#samples/menu/menu.html";
import pictureUrl from "#samples/styles/images/picture.png";
import stylesCss from "#samples/styles/styles.css";
import stylesHtml from "#samples/styles/styles.html";
import boldUrl from "#fonts/NotoSans-Bold.ttf";
import regularUrl from "#fonts/NotoSans-Regular.ttf";
import { BrowserDrawing } from "./browser_drawing.js";
import { Drawing, NoWebGL2Error } from "./drawing.js";
import { Editor } from "./editor.js";
import { TooLargeError, UnknownFormatError, makeHash, readHash } from "./link.js";
import { ProblemList } from "./problems.js";

// The files of each example, and the description of its drawing.
const examples = {
    menu: {
        html: { path: "menu.html", text: menuHtml },
        css: { path: "menu.css", text: menuCss },
        label: "A game menu, drawn by Rakit UI. Use the arrow keys and Enter, or a gamepad.",
    },
    hud: {
        html: { path: "hud.html", text: hudHtml },
        css: { path: "hud.css", text: hudCss },
        label: "A game HUD, drawn by Rakit UI. The sliders of the game data change it.",
    },
    styles: {
        html: { path: "styles.html", text: stylesHtml },
        css: { path: "styles.css", text: stylesCss },
        label: "Boxes with borders, shadows, gradients and animations, drawn by Rakit UI.",
    },
};
const languages = ["html", "css"];
// The last text of each file with which the example could load.
for (const each of Object.values(examples)) {
    each.good = firstTexts(each);
}
// The fonts and the images, by their paths in the files of the examples.
const assets = {
    "fonts/NotoSans-Regular.ttf": regularUrl,
    "fonts/NotoSans-Bold.ttf": boldUrl,
    "images/picture.png": pictureUrl,
};

// A broken style sheet can have hundreds of problems. The list shows the first
// ones, and all of them have a mark in the editor.
const mostProblems = 50;

const find = (id) => document.getElementById(id);
const problems = new ProblemList();
let problemsChanged = false;
// The last load failed, so the drawing is older than the files.
let isOldPicture = false;
let drawing;
let browserDrawing;

let example = examples.menu;
const tabs = [...find("tabs").children];

const editors = {};
for (const language of languages) {
    editors[language] = new Editor(find(`${language}-editor`), {
        files: Object.values(examples).map((each) => [each[language].path, each[language].text]),
        language,
        onChange: change,
    });
}

// When the browser took the graphics away, the editors keep the text until the
// drawing is back.
function canDraw() {
    return drawing !== undefined && !drawing.isLost;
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
    if (!canDraw()) {
        return;
    }
    measure(() => {
        const texts = { html: editors.html.text, css: editors.css.text };
        setFiles(texts);
        if (load(() => drawing.reload())) {
            example.good = texts;
        }
    });
    compare();
}

// Shows the drawing of the visitor's browser next to the one of Rakit UI, or
// removes it. A browser does not know templates and data models, so only the
// visual styles have it. Both drawings have the same text: the last good one.
function compare() {
    const canCompare = example === examples.styles;
    const isOn = canCompare && find("compare").checked;
    find("compare-switch").hidden = !canCompare;
    find("views").classList.toggle("compare", isOn);
    if (isOn) {
        browserDrawing?.show(example.good.html, example.css.path, example.good.css);
    } else {
        browserDrawing?.clear();
    }
}

// Shows the time from a change to the end of the drawing calls.
function measure(action) {
    const start = performance.now();
    action();
    find("time").textContent = `${(performance.now() - start).toFixed(1)} ms`;
}

// Shows another example. The visitor's text of each example stays, unless
// `texts` has new ones.
function showExample(name, texts) {
    example = examples[name];
    if (texts) {
        example.good = firstTexts(example);
    }
    for (const button of find("examples").children) {
        button.setAttribute("aria-pressed", button.dataset.example === name);
    }
    for (const language of languages) {
        const { path } = example[language];
        editors[language].show(path);
        if (texts) {
            editors[language].load(texts[language]);
        }
        find(`${language}-name`).textContent = path;
    }
    find("canvas").setAttribute("aria-label", example.label);
    const hasData = example === examples.hud;
    find("game-data").hidden = !hasData;
    tabs.find(({ dataset }) => dataset.tab === "data").hidden = !hasData;
    // The sliders are the first thing to try in the HUD.
    showTab(hasData ? "data" : "html");
    find("quit").hidden = true;
    find("notice").textContent = "";
    loadExample();
}

// In a narrow window, only the part of this tab shows.
function showTab(name) {
    document.querySelector("main").dataset.tab = name;
    for (const button of tabs) {
        button.setAttribute("aria-pressed", button.dataset.tab === name);
    }
}

// Loads the last good texts of the example, so there is always a good drawing.
// Then it loads the text of the visitor, which can have an error. `open` loads
// the HTML file: it starts a new game, or the game continues.
function loadExample(open = (path) => drawing.start(path)) {
    if (!canDraw()) {
        return;
    }
    setFiles(example.good);
    load(() => open(example.html.path));
    find("time").textContent = "none";
    if (languages.some((language) => editors[language].text !== example.good[language])) {
        change();
    } else {
        compare();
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
    find("notice").textContent = "";
    loadExample();
}

// Opens the example and the texts that the address of the page has.
async function openLink() {
    const { hash } = location;
    if (hash === "" || hash === "#") {
        return;
    }
    let saved;
    let problem = "";
    try {
        saved = await readHash(hash);
        if (!Object.hasOwn(examples, saved.example)) {
            throw new Error(`there is no example ${saved.example}`);
        }
    } catch (error) {
        saved = undefined;
        problem = linkProblem(error);
    }
    // The visitor can open the next link while this one unpacks.
    if (hash !== location.hash) {
        return;
    }
    showExample(saved?.example ?? "menu", saved);
    find("notice").textContent = problem;
}

function linkProblem(error) {
    if (error instanceof TooLargeError) {
        return "The text in this link is too large, so the link did not open.";
    }
    if (error instanceof UnknownFormatError) {
        return "This page does not know the format of this link, so the link did not open.";
    }
    return "This link is damaged or not complete, so it did not open.";
}

// Gives false when the browser does not permit it.
async function writeToClipboard(text) {
    try {
        const blob = text.then((content) => new Blob([content], { type: "text/plain" }));
        // The caller tells about an error of the text.
        blob.catch(() => {});
        await navigator.clipboard.write([new ClipboardItem({ "text/plain": blob })]);
        return true;
    } catch {
        return false;
    }
}

let copiedTimer = 0;

async function copyLink() {
    const name = Object.keys(examples).find((key) => examples[key] === example);
    const texts = { html: editors.html.text, css: editors.css.text };
    const link = makeHash({ example: name, ...texts }).then(
        (hash) => new URL(hash, location.href).href,
    );
    // Safari only permits a copy that starts in the click, so it gets a promise
    // of the link.
    const copied = writeToClipboard(link);
    try {
        await link;
    } catch (error) {
        if (!(error instanceof TooLargeError)) {
            throw error;
        }
        find("notice").textContent = "The HTML and the CSS are too large for a link.";
        return;
    }
    if (!(await copied)) {
        history.replaceState(null, "", await link);
        find("notice").textContent =
            "The browser does not let this page copy the link. Copy it from the address bar.";
        return;
    }
    find("notice").textContent = "";
    const button = find("copy-link");
    button.textContent = "Link copied";
    clearTimeout(copiedTimer);
    copiedTimer = setTimeout(() => (button.textContent = "Copy link"), 2000);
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

// The browser takes the graphics away, for example after a restart of the graphics
// driver, or on a phone when the page was in the background.
function showLost() {
    showMessage(
        "The browser stopped the graphics of this page. The drawing comes back " +
            "when the browser permits it. Your text stays in the editors.",
    );
}

function showRestored() {
    // Before the end of start(), there is no example to load.
    if (canDraw()) {
        loadExample((path) => drawing.open(path));
        find("message").hidden = true;
    }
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

for (const button of tabs) {
    button.addEventListener("click", () => showTab(button.dataset.tab));
}

showExample("menu");
const linkOpened = openLink();
window.addEventListener("hashchange", openLink);
find("copy-link").addEventListener("click", copyLink);
find("compare").addEventListener("change", compare);

async function start() {
    const files = Object.entries(assets).map(async ([path, url]) => {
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
        onLost: showLost,
        onRestored: showRestored,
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
    // So the first drawing is the one of the link.
    await linkOpened;
    drawing = created;
    browserDrawing = new BrowserDrawing(find("browser-stage"), loaded);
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
    find("message").hidden = !drawing.isLost;
}

start().catch((error) => {
    if (error instanceof NoWebGL2Error) {
        window.showNoWebGL2();
        return;
    }
    console.error(error);
    showMessage("The demo could not load. Load this page again.");
});
