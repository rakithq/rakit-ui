// Makes src/demo.mp4, the video for a browser with no WebGL 2, from the built page.
// It needs ffmpeg and a Chromium, as the tests do:
//
//   npm run build && npm run film && npm run build
import { spawn } from "node:child_process";
import { once } from "node:events";
import { fileURLToPath } from "node:url";
import { chromium } from "playwright-core";
import { serve } from "./serve.mjs";

const framesPerSecond = 15;
const out = fileURLToPath(new URL("src/demo.mp4", import.meta.url));

const server = await serve(0);
const browser = await chromium.launch({
    executablePath: process.env.CHROMIUM || undefined,
    args: ["--use-angle=swiftshader", "--enable-unsafe-swiftshader"],
});
const page = await browser.newPage({ viewport: { width: 1200, height: 720 } });
// The film moves the clock of the page, so a slow computer makes the same film.
await page.clock.install();
await page.goto(`http://127.0.0.1:${server.address().port}`);
await page.clock.runFor(1000);
await page.locator("#message").waitFor({ state: "hidden" });

// A picture of the page has no mouse pointer.
await page.evaluate(() => {
    const pointer = document.createElement("div");
    pointer.style.cssText =
        "position: fixed; z-index: 9; width: 14px; height: 20px; background: white;" +
        "filter: drop-shadow(0 0 1px black); pointer-events: none;" +
        "clip-path: polygon(0 0, 100% 65%, 55% 68%, 30% 100%, 0 85%)";
    document.body.append(pointer);
    addEventListener(
        "pointermove",
        ({ clientX, clientY }) => (pointer.style.translate = `${clientX}px ${clientY}px`),
        true,
    );
});

const ffmpeg = spawn(
    "ffmpeg",
    `-v error -y -f image2pipe -c:v mjpeg -framerate ${framesPerSecond} -i - -c:v libx264
     -preset veryslow -crf 26 -pix_fmt yuv420p -movflags +faststart`
        .split(/\s+/)
        .concat(out),
    { stdio: ["pipe", "inherit", "inherit"] },
);

async function film(frames) {
    for (let frame = 0; frame < frames; ++frame) {
        await page.clock.runFor(1000 / framesPerSecond);
        const picture = await page.screenshot({ type: "jpeg", quality: 95 });
        if (!ffmpeg.stdin.write(picture)) {
            await once(ffmpeg.stdin, "drain");
        }
    }
}

let place = { x: 900, y: 600 };

async function movePointer(x, y) {
    const from = place;
    const steps = 8;
    for (let step = 1; step <= steps; ++step) {
        const part = step / steps;
        const eased = part * part * (3 - 2 * part);
        place = { x: from.x + (x - from.x) * eased, y: from.y + (y - from.y) * eased };
        await page.mouse.move(place.x, place.y);
        await film(1);
    }
}

async function click(x, y) {
    await movePointer(x, y);
    await page.mouse.down();
    await film(2);
    await page.mouse.up();
}

async function clickButton(name) {
    const { x, y, width, height } = await page
        .getByRole("button", { name, exact: true })
        .boundingBox();
    await click(x + width / 2, y + height / 2);
}

// Selects `from` in an editor and types `to`.
async function edit(file, from, to) {
    await page
        .getByLabel(file, { exact: true })
        .locator(".cm-line", { hasText: from })
        .first()
        .evaluate((line, text) => {
            const nodes = document.createTreeWalker(line, NodeFilter.SHOW_TEXT);
            while (nodes.nextNode()) {
                const start = nodes.currentNode.data.indexOf(text);
                if (start >= 0) {
                    line.closest(".cm-content").focus();
                    getSelection().setBaseAndExtent(
                        nodes.currentNode,
                        start,
                        nodes.currentNode,
                        start + text.length,
                    );
                    return;
                }
            }
        }, from);
    await film(6);
    for (const character of to) {
        await page.keyboard.insertText(character);
        await film(2);
    }
}

async function slide(name, values) {
    for (const value of values) {
        await page.locator(`[name=${name}]`).fill(String(value));
        await film(2);
    }
}

const { x: left, y: top } = await page.locator("#canvas").boundingBox();
await film(8);
await movePointer(left + 160, top + 226);
await movePointer(left + 160, top + 300);
await film(4);
await edit("menu.css", "#f97316", "#22c55e");
await film(10);
await click(left + 160, top + 300);
await film(16);
await clickButton("HUD");
await film(12);
await slide("health", [64, 56, 48, 40, 32, 24, 16, 10]);
await film(14);
await slide("ammo", [9, 6, 3, 0]);
await film(6);
await slide("score", [6000, 7500, 9000, 10500, 12000]);
await film(10);
await clickButton("Visual styles");
await film(45);

ffmpeg.stdin.end();
await once(ffmpeg, "close");
await browser.close();
server.close();
