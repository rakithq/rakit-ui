// The page with the game menu, the editors and the problems.
import assert from "node:assert/strict";
import { test } from "node:test";
import {
    address,
    browser,
    color,
    edit,
    near,
    open,
    page,
    pageErrors,
    problems,
    sent,
    time,
    waitFor,
    write,
} from "./page.mjs";

const mostKilobytes = 1000;
const orange = [249, 115, 22];
const green = [0, 255, 0];

// The left end of the Play button, where its gradient starts.
const playButton = () => color(68, 226);

test("the first visit draws the menu, and is below the size limit", async () => {
    assert.ok(near(await playButton(), orange), `the Play button is ${await playButton()}`);
    assert.equal(await problems(), "No problems");
    assert.match(await page.locator("#version").innerText(), /^Rakit UI \d+\.\d+\.\d+$/);

    await page.waitForLoadState("networkidle");
    const paths = sent.map(({ path }) => path);
    assert.deepEqual(paths, [...new Set(paths)], "each file comes one time");
    const kilobytes = sent.reduce((sum, { size }) => sum + size, 0) / 1000;
    console.log(
        `The full download is ${kilobytes.toFixed(1)} KB compressed (limit: ${mostKilobytes} KB)`,
    );
    for (const { path, size } of [...sent].sort((a, b) => b.size - a.size)) {
        console.log(`  ${(size / 1000).toFixed(1).padStart(6)} KB  ${path}`);
    }
    assert.ok(kilobytes <= mostKilobytes, `${kilobytes} KB is above ${mostKilobytes} KB`);
});

test("a change of the CSS shows at once, with its time", async () => {
    assert.equal(await time(), "none");
    await edit("menu.css", "#f97316", "#00ff00");
    assert.match(await time(), /^\d+\.\d ms$/);
    assert.ok(near(await playButton(), green), `the Play button is ${await playButton()}`);
    assert.equal(await problems(), "No problems");
});

test("a change of the HTML shows at once", async () => {
    await edit("menu.html", 'class="item primary"', 'class="item"');
    assert.ok(near(await playButton(), [30, 41, 59]), `the Play button is ${await playButton()}`);
});

test("a problem shows its text with line and column, and a mark on its line", async () => {
    await edit("menu.css", "--ink: #e5e7eb;", "--ink: #e5e7eb; colour: red;");
    assert.match(await problems(), /^menu\.css:5:19 the property 'colour' is not supported$/);
    const editor = page.locator("#css-editor");
    assert.equal(await editor.locator(".cm-lintRange-warning").innerText(), "colour");
    const marker = await editor.locator(".cm-lint-marker-warning").boundingBox();
    const line = await editor.locator(".cm-line", { hasText: "colour" }).boundingBox();
    assert.ok(
        marker.y >= line.y && marker.y < line.y + line.height,
        "the mark is next to the line",
    );

    await edit("menu.css", "colour", "color");
    assert.equal(await problems(), "No problems");
    assert.equal(await editor.locator(".cm-lint-marker").count(), 0);
});

test("a change of the CSS corrects a problem of the HTML file", async () => {
    const box = '<p style="color: var(--new)">Text</p>';
    await edit("menu.html", '"game">', `"game">${box}`);
    const found = await problems();
    assert.match(found, /^menu\.html:\d+:\d+ .*--new/);
    await edit("menu.css", "--ink: #e5e7eb;", "--ink: #e5e7eb; --new: red;");
    assert.equal(await problems(), "No problems");
    await edit("menu.css", " --new: red;", "");
    assert.equal(await problems(), found);
});

test("a problem that the library finds later also shows", async () => {
    const late = '<p data-if="started" data-l10n="no.such.key"></p>';
    await edit("menu.html", '"game">', `"game">${late}`);
    assert.equal(await problems(), "No problems");
    await page.locator("#canvas").click({ position: { x: 100, y: 226 } });
    await waitFor(async () => /no\.such\.key/.test(await problems()), "the problem shows");
});

test("undo goes back to the example, and not to an empty file", async () => {
    await edit("menu.css", "#f97316", "#00ff00");
    for (let count = 0; count < 3; ++count) {
        await page.keyboard.press("ControlOrMeta+z");
    }
    assert.ok(near(await playButton(), orange), `the Play button is ${await playButton()}`);
});

test("a change before the program is there also draws", async () => {
    let release;
    const held = new Promise((resolve) => (release = resolve));
    await page.route("**/*.wasm", async (route) => {
        await held;
        await route.continue();
    });
    await page.reload();
    await edit("menu.html", "</template>", "");
    release();
    await page.locator("#message").waitFor({ state: "hidden" });
    assert.match(await problems(), /The page cannot load/);
    assert.ok(near(await playButton(), orange), `the Play button is ${await playButton()}`);
});

test("typed text goes to a text input of the page", async () => {
    await write(
        "menu.html",
        '<body data-model="game"><input data-value="player" style="width: 300px; height: 60px">' +
            '<div data-if="player == \'Zed\'" style="height: 200px; background: #00ff00"></div></body>',
    );
    await page.locator("#canvas").click({ position: { x: 280, y: 30 } });
    for (let count = 0; count < "Player One".length; ++count) {
        await page.keyboard.press("Backspace");
    }
    await page.keyboard.type("Zed");
    await waitFor(async () => near(await color(50, 150), green), "the player has the new name");
});

test("a screen with 2 device pixels in one CSS px gets all of them", async () => {
    await open({ deviceScaleFactor: 2 });
    const [pixels, width] = await page
        .locator("#canvas")
        .evaluate((canvas) => [canvas.width, canvas.clientWidth]);
    assert.equal(pixels, 2 * width);
    assert.ok(near(await playButton(), orange), `the Play button is ${await playButton()}`);
});

test("an error in the program shows a message", async () => {
    await page.evaluate(() => {
        WebGL2RenderingContext.prototype.drawElements = () => {
            throw new Error("a test error");
        };
    });
    await edit("menu.css", "#f97316", "#00ff00");
    await page.getByText("The demo stopped because of an error.").waitFor();
    assert.match(pageErrors.join(), /a test error/);
    pageErrors.length = 0;
});

test("a page at the largest depth of the library fits in the stack of the program", async () => {
    const box = '<div style="display: flex; opacity: 0.9; overflow: hidden; border-radius: 4px">';
    await write("menu.html", `${box.repeat(300)}${"</div>".repeat(300)}`);
    assert.match(await problems(), /nested more than 256 levels deep/);
    await page.getByRole("button", { name: "Start again" }).click();
    assert.ok(near(await playButton(), orange), `the Play button is ${await playButton()}`);
});

test("a page that cannot load keeps the last good drawing", async () => {
    await edit("menu.css", "#f97316", "#00ff00");
    const good = await page.locator("#canvas").screenshot();
    await edit("menu.html", "</template>", "");
    assert.match(await problems(), /The page cannot load\. The drawing shows the last good one\./);
    assert.match(await problems(), /menu\.html:\d+:\d+ /);
    assert.ok((await page.locator("#html-editor .cm-lint-marker-error").count()) > 0);
    assert.deepEqual(await page.locator("#canvas").screenshot(), good);

    await page.keyboard.insertText("</template>");
    assert.equal(await problems(), "No problems");
});

test("Start again puts the example and a new game back", async () => {
    await edit("menu.css", "#f97316", "#00ff00");
    await page.locator("#canvas").click({ position: { x: 100, y: 300 } });
    await waitFor(async () => !near(await playButton(), green), "the settings screen shows");
    await page.getByRole("button", { name: "Start again" }).click();
    assert.ok(near(await playButton(), orange), `the Play button is ${await playButton()}`);
    assert.match(await page.locator("#css-editor").innerText(), /--orange: #f97316;/);
    assert.equal(await time(), "none");
});

test("the mouse and the keyboard use the menu, and Tab leaves it", async () => {
    // The Back button, which only the settings screen has.
    const backButton = async () => near(await color(728, 30), [30, 41, 59]);
    const canvas = page.locator("#canvas");
    await canvas.focus();
    await page.keyboard.press("ArrowDown");
    await page.keyboard.press("ArrowDown");
    await page.keyboard.press("Enter");
    await waitFor(backButton, "Enter on Settings opens the settings screen");

    const top = await canvas.screenshot();
    await canvas.hover({ position: { x: 300, y: 400 } });
    await page.mouse.wheel(0, 200);
    await waitFor(async () => !top.equals(await canvas.screenshot()), "the wheel scrolls");

    await page.keyboard.press("Escape");
    // The Settings button has the focus. Its color has a transition.
    await waitFor(async () => near(await color(90, 300), [229, 231, 235]), "it has the focus");
    assert.ok(!(await backButton()), "Escape closes the settings screen");
    await page.keyboard.press("Tab");
    assert.equal(await page.evaluate(() => document.activeElement.textContent), "Licenses");

    await canvas.hover({ position: { x: 100, y: 370 } });
    await page.mouse.down();
    await page.mouse.up();
    // The message tells what a game does.
    await page.locator("#quit").waitFor();
});

test("the links go to GitHub, Getting started and the licenses of all parts", async () => {
    const link = (name) => page.getByRole("link", { name, exact: true }).getAttribute("href");
    assert.equal(await link("GitHub"), "https://github.com/rakithq/rakit-ui");
    assert.equal(
        await link("Getting started"),
        "https://github.com/rakithq/rakit-ui/blob/main/docs/getting-started.md",
    );
    const text = await (await fetch(`${address}/${await link("Licenses")}`)).text();
    for (const part of [
        "Rakit UI",
        "HarfBuzz",
        "FreeType",
        "Wuffs",
        "SIL OPEN FONT LICENSE",
        "@codemirror/view",
        "@lezer/html",
        "Emscripten",
        "musl",
        "LLVM",
    ]) {
        assert.ok(text.includes(part), `the licenses do not have ${part}`);
    }
});

test("a browser with no WebGL 2 shows the reason", async () => {
    const context = await browser.newContext();
    const plain = await context.newPage();
    await plain.addInitScript(() => {
        const original = HTMLCanvasElement.prototype.getContext;
        HTMLCanvasElement.prototype.getContext = function (type, ...rest) {
            return type === "webgl2" ? null : original.call(this, type, ...rest);
        };
    });
    await plain.goto(address);
    await plain.getByText("This browser has no WebGL 2").waitFor();
    await context.close();
});
