// The page on a phone: the layout, the touch input and the keyboard of the screen.
import assert from "node:assert/strict";
import { beforeEach, test } from "node:test";
import { color, colors, edit, near, open, page, showExample, waitFor, write } from "./page.mjs";

const phone = { viewport: { width: 390, height: 664 }, hasTouch: true, isMobile: true };
const orange = [249, 115, 22];
const green = [0, 255, 0];

const canvas = () => page.locator("#canvas");
const tab = (name) => page.locator("#tabs").getByRole("button", { name, exact: true });
const tap = (x, y) => canvas().tap({ position: { x, y } });

// Moves a finger over the drawing, through all points [x, y] in CSS px of the
// canvas.
async function drag(...points) {
    const session = await page.context().newCDPSession(page);
    const box = await canvas().boundingBox();
    const send = (type, touchPoints) =>
        session.send("Input.dispatchTouchEvent", { type, touchPoints });
    for (const [index, [x, y]] of points.entries()) {
        const point = { x: box.x + x, y: box.y + y };
        await send(index === 0 ? "touchStart" : "touchMove", [point]);
    }
    await send("touchEnd", []);
}

beforeEach(() => open(phone));

test("the drawing is above the tabs, and all fits in the window", async () => {
    for (const [width, height] of [
        [390, 664],
        [390, 844],
        [360, 640],
    ]) {
        await page.setViewportSize({ width, height });
        for (const name of ["Game menu", "HUD", "Visual styles"]) {
            await showExample(name);
            const size = await page.evaluate(() => {
                const { scrollWidth, scrollHeight } = document.documentElement;
                return [scrollWidth, scrollHeight];
            });
            assert.deepEqual(size, [width, height], name);
            const drawing = await canvas().boundingBox();
            const tabs = await page.locator("#tabs").boundingBox();
            assert.equal(drawing.width, width);
            assert.ok(drawing.height >= 200, `the drawing has ${drawing.height} px`);
            assert.ok(tabs.y >= drawing.y + drawing.height);
        }
    }
});

test("one part of the example shows at a time", async () => {
    const parts = async () =>
        Promise.all(
            ["#html-editor", "#css-editor", "#game-data"].map((id) => page.locator(id).isVisible()),
        );
    assert.deepEqual(await parts(), [true, false, false]);
    assert.ok(!(await tab("Game data").isVisible()), "the menu has no game data");
    await tab("CSS").tap();
    assert.deepEqual(await parts(), [false, true, false]);
    assert.equal(await tab("CSS").getAttribute("aria-pressed"), "true");

    await showExample("HUD");
    assert.deepEqual(await parts(), [false, false, true]);
    await page.getByLabel("health").fill("10");
    assert.equal(await page.locator("#health-value").innerText(), "10");
    await showExample("Game menu");
    assert.deepEqual(await parts(), [true, false, false]);
});

test("a change in a tab shows in the drawing", async () => {
    await tab("CSS").tap();
    await edit("menu.css", "#f97316", "#00ff00");
    await waitFor(async () => near(await color(26, 118), green), "the Play button is green");
});

test("the text of the page and of the examples is not too small", async () => {
    for (const name of ["Game menu", "HUD", "Visual styles"]) {
        await showExample(name);
        const sizes = await page.evaluate(() =>
            [...document.querySelectorAll("body *")]
                .filter((element) => element.checkVisibility() && element.innerText)
                .map((element) => parseFloat(getComputedStyle(element).fontSize)),
        );
        assert.ok(Math.min(...sizes) >= 12, `${Math.min(...sizes)} px in ${name}`);
    }
    // Safari zooms the page for an editor below 16 px.
    const editor = page.locator("#html-editor .cm-content");
    assert.equal(await editor.evaluate((element) => getComputedStyle(element).fontSize), "16px");
});

test("a tap is a click", async () => {
    // The orange end of the Play button.
    const hasPlay = async () => near(await color(26, 118), orange);
    assert.ok(await hasPlay());
    await tap(100, 172);
    await waitFor(async () => !(await hasPlay()), "a tap on Settings opens the settings");
    // The Back button.
    await tap(340, 28);
    await waitFor(hasPlay, "a tap on Back closes the settings");
});

// A box that scrolls, with a slider at its top that gives a color, and no text.
const sliderPage =
    '<body data-model="game" style="margin: 0; height: 100vh; overflow-y: auto; background: #000000">' +
    '<input type="range" data-value="volume" style="display: block; width: 300px; height: 60px; margin: 0">' +
    '<div data-if="volume == 0" style="height: 100px; background: #00ff00"></div>' +
    '<div style="height: 1000px; background: #0000ff"></div></body>';
const isGreen = async (x, y) => near(await color(x, y), green);

test("a drag down or up scrolls, and does not change the slider below the finger", async () => {
    await write("menu.html", sliderPage);
    assert.ok(near(await color(200, 100), [0, 0, 255]), "the blue box is below the slider");
    await drag([5, 30], [5, 25], [6, 10], [6, -10], [6, -30]);
    await waitFor(async () => near(await color(200, 30), [0, 0, 255]), "the drawing scrolls");
    await drag([200, 30], [200, 60], [200, 100], [200, 140], [200, 200]);
    await waitFor(async () => !near(await color(200, 30), [0, 0, 255]), "it scrolls back");
    assert.ok(!(await isGreen(200, 100)), "the slider has its value");
});

test("a drag to the side moves a slider", async () => {
    await write("menu.html", sliderPage);
    await drag([200, 30], [185, 31], [100, 33], [-20, 35]);
    await waitFor(() => isGreen(200, 100), "the slider is at 0");
});

test("after a touch, nothing has the hover style", async () => {
    await write("menu.html", '<link rel="stylesheet" href="menu.css"><div></div>');
    await tab("CSS").tap();
    await write(
        "menu.css",
        "div { height: 100px; background: #0000ff } div:hover { background: #00ff00 }",
    );
    await tap(100, 50);
    await page.waitForTimeout(300);
    assert.ok(near(await color(100, 50), [0, 0, 255]));
});

test("the page scrolls when the drawing cannot", async () => {
    await page.setViewportSize({ width: 844, height: 390 });
    await showExample("HUD");
    const scroll = () => page.evaluate(() => scrollY);
    await drag([400, 150], [400, 130], [400, 90], [400, 50]);
    await waitFor(async () => (await scroll()) > 40, "the page scrolls");
});

test("the keyboard of the phone types into a text input of the drawing", async () => {
    await tab("HTML").tap();
    await write(
        "menu.html",
        '<body data-model="game" style="margin: 0"><input data-value="player" style="display: block; width: 300px; height: 60px">' +
            '<div data-if="player == \'Player Zed\'" style="height: 100px; background: #00ff00"></div>' +
            '<button style="width: 100px; height: 40px"></button></body>',
    );
    const hasKeyboard = () =>
        page.evaluate(() => document.activeElement.className === "screen-keyboard");
    await tap(280, 30);
    assert.ok(await hasKeyboard(), "a tap on a text input shows the keyboard");
    // Playwright gives the text and the keys to the hidden input.
    for (let count = 0; count < "One".length; ++count) {
        await page.keyboard.press("Backspace");
    }
    await page.keyboard.insertText("Zed");
    await waitFor(() => isGreen(200, 100), "the player has the new name");
    await page.keyboard.press("Enter");
    assert.ok(!(await hasKeyboard()), "Enter closes the keyboard");

    await tap(50, 180);
    assert.ok(!(await hasKeyboard()), "a tap on a button does not show it");
});

test("the settings of the menu fit in the width of a phone", async () => {
    await tap(100, 172);
    await page.waitForTimeout(500);
    // The panel has a margin of 8 px, and its rows do not go over it.
    const edge = await colors(384, 60, 4, 150);
    assert.ok(
        edge.every((pixel) => pixel[0] < 40 && pixel[2] < 80),
        "nothing is at the edge",
    );
});

test("after an edit, the editor shows the start of the lines again", async () => {
    await tab("CSS").tap();
    const editor = page.locator("#css-editor .cm-content");
    const left = () => page.locator("#css-editor .cm-scroller").evaluate((e) => e.scrollLeft);
    await editor.focus();
    await page.keyboard.press("End");
    await waitFor(async () => (await left()) > 0);
    await editor.evaluate((e) => e.blur());
    await waitFor(async () => (await left()) === 0);
});
