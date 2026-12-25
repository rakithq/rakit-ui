// Opens the built page (npm run build) in Chromium before each test of the file
// that imports this module, as a visitor does. The other functions use the page.
//
// CHROMIUM is the path of the browser. Without it, Playwright uses its own
// browser: npx playwright-core install chromium-headless-shell
import assert from "node:assert/strict";
import { after, afterEach, before, beforeEach } from "node:test";
import { chromium } from "playwright-core";
import { serve } from "../serve.mjs";

export let browser;
export let page;
export let address;
// The path and the compressed size of each file that the page got.
export let sent;
// The errors of the page. A test that makes one must remove it.
export let pageErrors;
let server;

before(async () => {
    server = await serve(0, (path, size) => sent.push({ path, size }));
    address = `http://127.0.0.1:${server.address().port}`;
    browser = await chromium.launch({
        executablePath: process.env.CHROMIUM || undefined,
        // WebGL 2 in software: a CI runner has no GPU.
        args: ["--use-angle=swiftshader", "--enable-unsafe-swiftshader"],
    });
});

after(async () => {
    await browser?.close();
    server?.close();
});

beforeEach(async () => {
    sent = [];
    pageErrors = [];
    await open();
});

// `hash` is the part of a link that keeps a text.
export async function open(options = {}, hash = "") {
    await page?.context().close();
    const context = await browser.newContext({
        viewport: { width: 1440, height: 860 },
        ...options,
    });
    page = await context.newPage();
    page.on("pageerror", (error) => pageErrors.push(String(error)));
    page.on("console", (message) => {
        if (message.type() === "error") {
            pageErrors.push(message.text());
        }
    });
    await page.goto(address + hash);
    await page.locator("#message").waitFor({ state: "hidden" });
}

// Also a file that the Content-Security-Policy of the page stops is an error.
afterEach(() => assert.deepEqual(pageErrors, []));

export const problems = () => page.locator("#problems").innerText();
export const time = () => page.locator("#time").innerText();

// Changes the text of an editor, as a visitor who selects `from` and types `to`.
export async function edit(file, from, to) {
    const editor = page.getByLabel(file, { exact: true });
    const line = editor.locator(".cm-line", { hasText: from }).first();
    await line.evaluate((element, text) => {
        const nodes = document.createTreeWalker(element, NodeFilter.SHOW_TEXT);
        const range = document.createRange();
        const start = element.textContent.indexOf(text);
        let offset = 0;
        while (nodes.nextNode()) {
            const { length } = nodes.currentNode;
            if (start >= offset && start < offset + length) {
                range.setStart(nodes.currentNode, start - offset);
            }
            const end = start + text.length;
            if (end > offset && end <= offset + length) {
                range.setEnd(nodes.currentNode, end - offset);
            }
            offset += length;
        }
        element.closest(".cm-content").focus();
        getSelection().removeAllRanges();
        getSelection().addRange(range);
        // The browser tells the editor about the selection later, on a busy computer
        // much later. A text that comes before that goes to the old place of the
        // cursor, so tell the editor now.
        document.dispatchEvent(new Event("selectionchange"));
    }, from);
    if (to === "") {
        await page.keyboard.press("Delete");
    } else {
        await page.keyboard.insertText(to);
    }
}

// Shows the example with this name.
export const showExample = (name) => page.getByRole("button", { name, exact: true }).click();

// The colors of the picture in a rectangle (CSS px of the canvas), row by row.
// `element` can be another one than the canvas.
export async function colors(x, y, width, height, element = "#canvas") {
    const picture = await page.locator(element).screenshot({ scale: "css" });
    const bytes = await page.evaluate(
        async ([base64, ...area]) => {
            const file = Uint8Array.from(atob(base64), (character) => character.charCodeAt(0));
            const image = await createImageBitmap(new Blob([file]));
            const context = new OffscreenCanvas(image.width, image.height).getContext("2d");
            context.drawImage(image, 0, 0);
            return [...context.getImageData(...area).data];
        },
        [picture.toString("base64"), x, y, width, height],
    );
    return Array.from({ length: width * height }, (_, index) =>
        bytes.slice(4 * index, 4 * index + 3),
    );
}

// The color of the picture at x, y.
export async function color(x, y) {
    return (await colors(x, y, 1, 1))[0];
}

export function near(actual, expected) {
    return actual.every((value, index) => Math.abs(value - expected[index]) <= 6);
}

// The input of the drawing has its effect in the next frame, so a check after it
// must wait.
export async function waitFor(check, text) {
    for (let tries = 0; tries < 50; ++tries) {
        if (await check()) {
            return;
        }
        await page.waitForTimeout(100);
    }
    assert.fail(text);
}

// Replaces the text of a file.
export async function write(file, text) {
    await page.getByLabel(file, { exact: true }).click();
    await page.keyboard.press("ControlOrMeta+a");
    await page.keyboard.insertText(text);
}
