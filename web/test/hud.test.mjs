// The HUD example, its sliders, and the change between the examples.
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { beforeEach, test } from "node:test";
import {
    color,
    colors,
    edit,
    near,
    open,
    page,
    problems,
    showExample,
    time,
    waitFor,
    write,
} from "./page.mjs";

const green = [0, 255, 0];
const emptyBar = [30, 41, 59];
const isRed = ([red, greenPart, blue]) => red > 1.5 * greenPart && red > 1.5 * blue;

const moveSlider = (name, value) => page.getByLabel(name).fill(String(value));

// The left end of the health bar, a point near its right end, and the left part
// of the warning.
const barStart = () => color(62, 592);
const barEnd = () => color(306, 592);
const warning = () => color(330, 52);

beforeEach(() => showExample("HUD"));

test("the HUD shows the values of the sliders", async () => {
    assert.equal(await problems(), "No problems");
    const [red, greenPart] = await barStart();
    assert.ok(greenPart > 2 * red, "72 health is a green bar");
    assert.ok(near(await barEnd(), emptyBar), "72 health is not a full bar");
    assert.ok(!isRed(await warning()), "72 health has no warning");

    await moveSlider("health", 100);
    assert.match(await time(), /^\d+\.\d ms$/);
    await waitFor(async () => !near(await barEnd(), emptyBar), "100 health is a full bar");
    assert.equal(await page.locator("#health-value").innerText(), "100");
});

test("below 25 health, the bar becomes red and the warning shows", async () => {
    await moveSlider("health", 25);
    assert.ok(!isRed(await barStart()), "25 health is not a red bar");
    assert.ok(!isRed(await warning()), "25 health has no warning");
    await moveSlider("health", 24);
    assert.ok(isRed(await barStart()), "24 health is a red bar");
    assert.ok(isRed(await warning()), "24 health has a warning");
});

test("with 0 ammunition, the number becomes red", async () => {
    // The number is in this part of the box in the right corner.
    const hasRedNumber = async () => (await colors(670, 550, 60, 50)).some(isRed);
    await moveSlider("ammo", 1);
    assert.ok(!(await hasRedNumber()));
    await moveSlider("ammo", 0);
    assert.ok(await hasRedNumber());
});

test("the bar moves smoothly to a new value", async () => {
    await moveSlider("health", 100);
    await waitFor(async () => !near(await barEnd(), emptyBar), "the bar is full");
    // The end of the green part of the bar in each frame, until it stops.
    const ends = await page.evaluate(async () => {
        const canvas = document.querySelector("#canvas");
        const slider = document.querySelector("[name=health]");
        const context = new OffscreenCanvas(canvas.width, 1).getContext("2d", {
            willReadFrequently: true,
        });
        const found = [];
        slider.value = 40;
        slider.dispatchEvent(new Event("input"));
        for (let frame = 0; frame < 60; ++frame) {
            // This runs after the frame of the page, so the canvas still has its
            // drawing. A frame with no change draws nothing, and gives no color.
            await new Promise(requestAnimationFrame);
            context.drawImage(canvas, 0, 592, canvas.width, 1, 0, 0, canvas.width, 1);
            const { data } = context.getImageData(0, 0, canvas.width, 1);
            let end = 0;
            for (let x = 54; x < 318; ++x) {
                end = data[4 * x + 1] > 150 ? x : end;
            }
            if (end > 0) {
                found.push(end);
            }
        }
        return found;
    });
    const last = 54 + 0.4 * 264;
    assert.ok(Math.abs(ends.at(-1) - last) <= 2, `the bar ends at ${last}: ${ends}`);
    assert.ok(
        ends.some((end) => end > last + 5 && end < 310),
        `the bar has positions between the two values: ${ends}`,
    );
    assert.deepEqual(
        ends,
        [...ends].sort((a, b) => b - a),
        "the bar moves in one direction",
    );
});

test("own HTML can use the values and percent()", async () => {
    await write(
        "hud.html",
        '<body data-model="hud" style="margin: 0">' +
            '<div style="width: {{percent(ammo, 30)}}; height: 100px; background: #00ff00"></div>' +
            '<div data-if="score == 20000 && health > 50" ' +
            'style="height: 100px; background: #00ff00"></div></body>',
    );
    assert.equal(await problems(), "No problems");
    await moveSlider("ammo", 15);
    assert.ok(near(await color(422, 50), green), "half of the ammunition is half of the width");
    assert.ok(!near(await color(442, 50), green), "half of the ammunition is half of the width");
    assert.ok(!near(await color(50, 150), green), "the condition is false");
    await moveSlider("score", 20000);
    assert.ok(near(await color(50, 150), green), "the condition is true");
});

test("the parts of the HUD do not overlap in a drawing that is 390 px wide", async () => {
    await open({ viewport: { width: 390, height: 844 } });
    await showExample("HUD");
    // The widest texts.
    await moveSlider("ammo", 30);
    await moveSlider("score", 20000);
    await moveSlider("health", 20);
    // A plain scene, so that each other color is a part of the HUD.
    const css = await readFile(new URL("../examples/hud/hud.css", import.meta.url), "utf8");
    await page.locator("#tabs").getByRole("button", { name: "CSS" }).click();
    await write("hud.css", `${css}body { background: #00ff00; } .sun, .sea { display: none; }`);
    assert.equal(await problems(), "No problems");

    // The second one is a phone with the bars of its browser.
    for (const windowHeight of [844, 664]) {
        await page.setViewportSize({ width: 390, height: windowHeight });
        const box = await page.locator("#canvas").boundingBox();
        const height = Math.floor(box.height);
        assert.equal(box.width, 390);
        // Lines of pixels with only the scene are between the parts.
        const countParts = (area, count, lineOf) => {
            const isPart = Array(count).fill(false);
            area.forEach((pixel, index) => (isPart[lineOf(index)] ||= !near(pixel, green)));
            assert.ok(!isPart[0] && !isPart[count - 1], "each part is in the drawing");
            return isPart.filter((part, line) => part && !isPart[line - 1]).length;
        };
        const countAcross = async (top, rows) =>
            countParts(await colors(0, top, 390, rows), 390, (index) => index % 390);
        // The small letters of SCORE have green between them, so these rows are below.
        assert.equal(await countAcross(32, 18), 2, "the warning and the score");
        assert.equal(await countAcross(height - 50, 20), 2, "the health and the ammunition");
        const all = await colors(0, 0, 390, height);
        const rows = countParts(all, height, (index) => Math.floor(index / 390));
        assert.equal(rows, 2, "the parts at the top and the parts at the bottom");
    }
});

test("percent() gives a part from 0% to 100%", async () => {
    const bar = (width) =>
        `<div style="width: {{${width}}}; height: 100px; background: #00ff00"></div>`;
    await write(
        "hud.html",
        `<body data-model="hud" style="margin: 0">${bar("percent(score, 100)")}` +
            `${bar("percent(ammo, 0)")}</body>`,
    );
    assert.equal(await problems(), "No problems");
    assert.ok(near(await color(860, 50), green), "a value above the maximum is a full bar");
    assert.ok(!near(await color(1, 150), green), "a maximum of 0 is an empty bar");
});

test("an example that shows before the program is there also draws", async () => {
    let release;
    const held = new Promise((resolve) => (release = resolve));
    await page.route("**/*.wasm", async (route) => {
        await held;
        await route.continue();
    });
    await page.reload();
    await showExample("HUD");
    release();
    await page.locator("#message").waitFor({ state: "hidden" });
    assert.ok(near(await barEnd(), emptyBar), "the bar shows");
});

test("each file keeps its place in the editor", async () => {
    const editor = page.locator("#css-editor .cm-scroller");
    const place = () => editor.evaluate((element) => element.scrollTop);
    await showExample("Game menu");
    await editor.evaluate((element) => element.scrollTo(0, 600));
    await showExample("HUD");
    assert.equal(await place(), 0);
    await showExample("Game menu");
    await waitFor(async () => Math.abs((await place()) - 600) <= 30, "the menu has its place");
});

test("each example keeps its text and its undo history", async () => {
    await edit("hud.css", "#1b2a4a", "#00ff00");
    assert.ok(near(await color(5, 1), green), "the sky has the new color");
    await showExample("Game menu");
    assert.equal(await page.getByLabel("hud.css", { exact: true }).count(), 0);
    assert.ok(await page.locator("#game-data").isHidden());
    await page.getByLabel("menu.css", { exact: true }).focus();
    await page.keyboard.press("ControlOrMeta+z");
    assert.match(await page.locator("#css-editor").innerText(), /--orange: #f97316;/);
    assert.equal(await problems(), "No problems");

    await showExample("HUD");
    assert.ok(near(await color(5, 1), green), "the sky still has the new color");
    await page.getByLabel("hud.css", { exact: true }).focus();
    await page.keyboard.press("ControlOrMeta+z");
    assert.ok(near(await color(5, 1), [27, 42, 74]), "undo gives the first color");
});

test("a change of example keeps the last good drawing of a file with an error", async () => {
    await edit("hud.css", "#1b2a4a", "#00ff00");
    await edit("hud.html", "</title>", "");
    assert.match(await problems(), /The page cannot load/);
    await showExample("Game menu");
    assert.equal(await problems(), "No problems");
    await showExample("HUD");
    assert.match(await problems(), /The page cannot load/);
    assert.ok(near(await color(5, 1), green), "the last good drawing shows");
});

test("Start again puts the values of the sliders back", async () => {
    await moveSlider("health", 10);
    await edit("hud.css", "#1b2a4a", "#00ff00");
    await page.getByRole("button", { name: "Start again" }).click();
    assert.equal(await page.getByLabel("health").inputValue(), "72");
    assert.equal(await page.locator("#health-value").innerText(), "72");
    assert.ok(!isRed(await barStart()), "the bar is green");
    assert.ok(near(await color(5, 1), [27, 42, 74]), "the sky has its first color");
});
