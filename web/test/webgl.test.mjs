// The page when the browser takes the WebGL context away, and in a browser with no
// WebGL 2.
import assert from "node:assert/strict";
import { test } from "node:test";
import {
    address,
    browser,
    color,
    edit,
    near,
    page,
    pageErrors,
    problems,
    sent,
    showExample,
    waitFor,
} from "./page.mjs";

const green = [0, 255, 0];
const message = () => page.locator("#message");
const picture = () => page.locator("#canvas").screenshot();

// Takes the context away, as a restart of the graphics driver does.
async function lose() {
    await page.evaluate(() => {
        const webgl = document.querySelector("#canvas").getContext("webgl2");
        window.extension ??= webgl.getExtension("WEBGL_lose_context");
        window.extension.loseContext();
    });
    await message().waitFor({ state: "visible" });
    assert.match(await message().innerText(), /stopped the graphics/);
}

async function restore() {
    const warnings = [];
    const listener = (entry) => warnings.push(entry.text());
    page.on("console", listener);
    await page.evaluate(() => window.extension.restoreContext());
    await message().waitFor({ state: "hidden" });
    page.off("console", listener);
    // The new renderer uses nothing of the old one.
    assert.deepEqual(
        warnings.filter((text) => text.includes("INVALID")),
        [],
    );
}

test("a lost context comes back with the same drawing", async () => {
    await edit("menu.css", "#f97316", "#00ff00");
    // The transition of the button is at its end.
    await page.waitForTimeout(400);
    const menu = await picture();
    // It can also go away more than one time.
    for (let count = 0; count < 2; ++count) {
        await lose();
        await restore();
        assert.deepEqual(await picture(), menu);
        assert.equal(await problems(), "No problems");
    }

    await showExample("HUD");
    await page.getByLabel("health").fill("50");
    await page.waitForTimeout(400);
    const hud = await picture();
    await lose();
    await restore();
    assert.deepEqual(await picture(), hud);
});

test("the game continues after a lost context", async () => {
    const hasBackButton = async () => near(await color(728, 30), [30, 41, 59]);
    await page.locator("#canvas").click({ position: { x: 100, y: 300 } });
    await waitFor(hasBackButton, "the settings show");
    await lose();
    await restore();
    assert.ok(await hasBackButton(), "the settings show again");
    await page.locator("#canvas").click({ position: { x: 728, y: 45 } });
    await waitFor(async () => !(await hasBackButton()), "the mouse works again");
});

test("a change without a context shows when the context is back", async () => {
    await lose();
    await edit("menu.css", "#f97316", "#00ff00");
    await page.getByRole("button", { name: "HUD", exact: true }).click();
    await page.getByRole("button", { name: "Game menu", exact: true }).click();
    await restore();
    assert.ok(near(await color(68, 226), green), `the Play button is ${await color(68, 226)}`);
});

test("a text with an error keeps the last good drawing after a lost context", async () => {
    await edit("menu.css", "#f97316", "#00ff00");
    await edit("menu.html", "</template>", "");
    await lose();
    await restore();
    assert.ok(near(await color(68, 226), green));
    assert.match(await problems(), /The page cannot load\. The drawing shows the last good one\./);
});

test("a renderer that cannot start again shows a message", async () => {
    await lose();
    await page.evaluate(() => {
        WebGL2RenderingContext.prototype.createProgram = () => {
            throw new Error("a test error");
        };
        window.extension.restoreContext();
    });
    await page.getByText("The demo stopped because of an error.").waitFor();
    assert.match(pageErrors.join(), /a test error/);
    pageErrors.length = 0;
    // The browser can take the graphics away again.
    await page.evaluate(() => window.extension.loseContext());
    await page.waitForTimeout(200);
    assert.match(await message().innerText(), /The demo stopped/);
});

test("the first visit does not load the video", async () => {
    await page.waitForLoadState("networkidle");
    assert.ok(!sent.some(({ path }) => path.endsWith(".mp4")));
    assert.ok(!(await page.locator("#no-webgl2").isVisible()));
});

for (const [name, remove] of [
    [
        "a browser that has turned WebGL 2 off",
        () => {
            const original = HTMLCanvasElement.prototype.getContext;
            HTMLCanvasElement.prototype.getContext = function (type, ...rest) {
                return type === "webgl2" ? null : original.call(this, type, ...rest);
            };
        },
    ],
    // The modules of the page do not run there, so the test stops them.
    ["an old browser", () => delete window.WebGL2RenderingContext],
]) {
    test(`${name} shows the reason, the video and the link`, async () => {
        const context = await browser.newContext({ viewport: { width: 390, height: 664 } });
        const plain = await context.newPage();
        const errors = [];
        plain.on("pageerror", (error) => errors.push(String(error)));
        await plain.addInitScript(remove);
        if (name === "an old browser") {
            await plain.route("**/main-*.js", (route) => route.abort());
        }
        const videoResponse = plain.waitForResponse(/\.mp4$/);
        await plain.goto(address);
        await plain.getByText("The demo needs WebGL 2").waitFor();
        assert.ok(await plain.locator("video").isVisible());
        // A browser does not play a compressed video. The Chromium of the tests plays no
        // MP4, so this looks at the response.
        const { "content-type": type, "content-encoding": encoding } = (
            await videoResponse
        ).headers();
        assert.deepEqual([type, encoding], ["video/mp4", undefined]);
        const link = plain.locator("#no-webgl2").getByRole("link", { name: "Getting started" });
        assert.match(await link.getAttribute("href"), /getting-started\.md$/);
        for (const part of ["main", "#examples", "#start-again", "#copy-link"]) {
            assert.ok(!(await plain.locator(part).isVisible()), `${part} does not show`);
        }
        assert.ok(await plain.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
        assert.deepEqual(errors, []);
        await context.close();
    });
}
