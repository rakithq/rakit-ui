// The page makes and opens links that keep the text of the visitor.
import assert from "node:assert/strict";
import { test } from "node:test";
import { makeHash, readHash } from "../src/link.js";
import { color, edit, near, open, page, problems, showExample, waitFor, write } from "./page.mjs";

const orange = [249, 115, 22];
const green = [0, 255, 0];
const small = { example: "menu", html: "<body></body>", css: "" };

const notice = () => page.locator("#notice").innerText();
const playButton = () => color(68, 226);
const cssText = () => page.locator("#css-editor").innerText();

// Clicks "Copy link" and gives the link from the clipboard.
async function copyLink() {
    await page.context().grantPermissions(["clipboard-read", "clipboard-write"]);
    await page.getByRole("button", { name: "Copy link" }).click();
    await page.getByRole("button", { name: "Link copied" }).waitFor();
    return page.evaluate(() => navigator.clipboard.readText());
}
const hashOf = (link) => link.slice(link.indexOf("#"));

test("a copied link opens the same example with the same changes", async () => {
    await edit("menu.css", "#f97316", "#00ff00");
    await edit("menu.html", 'class="item primary"', 'class="item primary mine"');
    const link = await copyLink();
    assert.equal(await notice(), "");
    await page.getByRole("button", { name: "Copy link" }).waitFor();

    await open({}, hashOf(link));
    assert.ok(near(await playButton(), green), `the Play button is ${await playButton()}`);
    assert.match(await cssText(), /--orange: #00ff00;/);
    assert.match(await page.locator("#html-editor").innerText(), /class="item primary mine"/);
    assert.equal(await problems(), "No problems");
    assert.equal(await notice(), "");

    await page.getByRole("button", { name: "Start again" }).click();
    assert.ok(near(await playButton(), orange), "Start again gives the text of the example");
});

test("a link opens each example", async () => {
    await showExample("HUD");
    await edit("hud.css", "#1b2a4a", "#00ff00");
    const link = await copyLink();
    await open({}, hashOf(link));
    assert.equal(
        await page.getByRole("button", { name: "HUD" }).getAttribute("aria-pressed"),
        "true",
    );
    assert.ok(near(await color(5, 1), green), "the sky has the new color");
});

test("a link to a text with an error shows the example and the error", async () => {
    await open({}, await makeHash({ ...small, html: "<body><p></body>" }));
    assert.match(await problems(), /The page cannot load/);
    assert.ok(near(await playButton(), orange), "the drawing is the one of the example");
});

test("a link that opens in the same tab also works", async () => {
    const css = "body { background: #00ff00; }";
    const html = '<html><head><link rel="stylesheet" href="menu.css"></head><body></body></html>';
    const hash = await makeHash({ example: "menu", html, css });
    await page.evaluate((next) => (location.hash = next), hash);
    await waitFor(async () => near(await color(400, 300), green), "the text of the link draws");
    await page.evaluate(() => (location.hash = "#1.damaged"));
    await page.getByText("This link is damaged").waitFor();
});

test("a slow link does not replace a newer one", async () => {
    const make = (color) =>
        makeHash({
            ...small,
            html: `<html><body style="background: ${color}"></body></html>`,
        });
    // Chromium unpacks a link in one step, so the test makes the first one slow.
    await page.evaluate(() => {
        const Original = DecompressionStream;
        window.DecompressionStream = class {
            constructor(format) {
                window.DecompressionStream = Original;
                const { writable, readable } = new Original(format);
                this.writable = writable;
                this.readable = readable.pipeThrough(
                    new TransformStream({
                        async transform(chunk, controller) {
                            await new Promise((resolve) => setTimeout(resolve, 500));
                            controller.enqueue(chunk);
                        },
                    }),
                );
            }
        };
    });
    await page.evaluate((hash) => (location.hash = hash), await make("#ff0000"));
    await page.evaluate((hash) => (location.hash = hash), await make("#00ff00"));
    await waitFor(async () => near(await color(400, 300), green), "the newer link draws");
    await page.waitForTimeout(700);
    assert.ok(near(await color(400, 300), green), "the newer link still draws");
});

test("a link that cannot open shows a message and the first example", async () => {
    const good = await makeHash({ ...small, example: "hud" });
    const links = [
        [good.slice(0, -5), /damaged or not complete/],
        ["#other", /damaged or not complete/],
        [await makeHash({ ...small, example: "constructor" }), /damaged or not complete/],
        [good.replace("#1.", "#2."), /does not know the format/],
        [`#1.${"A".repeat(300_000)}`, /too large/],
    ];
    for (const [hash, message] of links) {
        await open({}, hash);
        assert.match(await notice(), message);
        assert.ok(near(await playButton(), orange), `the menu shows for ${hash.slice(0, 20)}`);
        assert.equal(await problems(), "No problems");
    }
    await showExample("HUD");
    assert.equal(await notice(), "", "the message goes away");
});

test("a text that is too large gives no link", async () => {
    await write("menu.css", `/* ${"a".repeat(200_000)} */`);
    await page.getByRole("button", { name: "Copy link" }).click();
    await page.getByText("The HTML and the CSS are too large for a link.").waitFor();
    assert.equal(new URL(page.url()).hash, "");
});

test("when the browser does not permit a copy, the link is in the address bar", async () => {
    await page.evaluate(() => {
        navigator.clipboard.write = () => Promise.reject(new Error("a test error"));
    });
    await edit("menu.css", "#f97316", "#00ff00");
    await page.getByRole("button", { name: "Copy link" }).click();
    await page.getByText("Copy it from the address bar.").waitFor();
    const { css } = await readHash(new URL(page.url()).hash);
    assert.match(css, /--orange: #00ff00;/);
});
