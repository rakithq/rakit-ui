// The visual styles, and the drawing of the visitor's browser next to them.
import assert from "node:assert/strict";
import { beforeEach, test } from "node:test";
import { serve } from "../serve.mjs";
import {
    color,
    colors,
    edit,
    near,
    open,
    page,
    pageErrors,
    problems,
    showExample,
    waitFor,
    write,
} from "./page.mjs";

const green = [0, 255, 0];
const browser = "#browser-stage";

const compare = () => page.getByLabel("Compare with my browser");
const browserColor = async (x, y) => (await colors(x, y, 1, 1, browser))[0];
// The document in the iframe of the newest drawing.
const drawing = () => page.frameLocator(`${browser} iframe:last-child`);
// Waits until only the newest drawing is there.
const settle = () =>
    waitFor(async () => (await page.locator(`${browser} iframe`).count()) === 1, "it is ready");

beforeEach(async () => {
    await showExample("Visual styles");
    await compare().check();
    await settle();
});

// The limit for difference(). On Linux, the drawings have 0.1%. On Windows, the
// browser draws bolder letters with colored edges, which gives 0.8%. A drawing that
// starts between two pixels has 2.7%.
const mostDifferent = 0.015;

// The part of the pixels that are clearly different in the two drawings.
async function difference(width, height) {
    const rakit = await colors(0, 0, width, height);
    const other = await colors(0, 0, width, height, browser);
    const isDifferent = (pixel, index) =>
        pixel.some((value, part) => Math.abs(value - other[index][part]) > 40);
    return rakit.filter(isDifferent).length / rakit.length;
}

test("both drawings show the same, also after a change", async () => {
    assert.equal(await problems(), "No problems");
    // The five rows of tiles with no animation, in two columns.
    const before = await difference(400, 640);
    assert.ok(before < mostDifferent, `${100 * before}% of the pixels are different`);

    await edit("styles.css", "#1e293b; border: 4px", "#00ff00; border: 4px");
    await edit("styles.html", "border, radius", "My own box");
    await waitFor(
        async () => near(await browserColor(100, 80), green),
        "the browser draws the new color",
    );
    await settle();
    assert.ok(near(await color(100, 80), green), "Rakit UI draws the new color");
    assert.equal(await drawing().locator(".border").innerText(), "My own box");
    const after = await difference(400, 640);
    assert.ok(after < mostDifferent, `${100 * after}% of the pixels are different`);
});

test("both drawings scroll", async () => {
    for (const element of ["#canvas", browser]) {
        const first = await colors(0, 0, 400, 100, element);
        await page.locator(element).hover({ position: { x: 5, y: 300 } });
        await page.mouse.wheel(0, 100);
        await waitFor(
            async () => (await colors(0, 0, 400, 100, element)).some((c, i) => !near(c, first[i])),
            `${element} scrolls`,
        );
    }
});

test("only the visual styles have the switch, and it stays on", async () => {
    await showExample("Game menu");
    assert.ok(await compare().isHidden());
    assert.ok(await page.locator("#browser").isHidden());
    assert.equal(await page.locator(`${browser} iframe`).count(), 0);
    await showExample("Visual styles");
    assert.ok(await compare().isChecked());
    await settle();
    await compare().uncheck();
    assert.ok(await page.locator("#browser").isHidden());
    assert.equal(await page.locator(`${browser} iframe`).count(), 0);
});

test("a phone has no switch and only one drawing", async () => {
    for (const viewport of [
        { width: 390, height: 844 },
        { width: 932, height: 430 },
    ]) {
        await open({ viewport, hasTouch: true, isMobile: true });
        await showExample("Visual styles");
        await compare().evaluate((input) => input.click());
        assert.ok(await compare().isHidden());
        assert.ok(await page.locator("#browser").isHidden());
    }
});

test("with an error, both drawings show the last good text", async () => {
    await edit("styles.html", "border, radius", "My own box");
    await edit("styles.html", "</head>", "");
    assert.match(await problems(), /The page cannot load/);
    await settle();
    assert.equal(await drawing().locator(".border").innerText(), "My own box");
});

test("the browser gets the images of the HTML and of a style attribute", async () => {
    await write(
        "styles.html",
        '<html><head><link rel="stylesheet" href="styles.css"></head><body><img src="images/picture.png">' +
            '<p style="background: url(images/picture.png)">Text</p></body></html>',
    );
    await settle();
    const size = (image) => image.naturalWidth;
    assert.ok((await drawing().locator("img").evaluate(size)) > 0, "the image is there");
    assert.match(await drawing().locator("p").getAttribute("style"), /url\(data:image\/png/);
});

test("the browser gets a file with each path that the library knows", async () => {
    await write(
        "styles.html",
        '<html><head><link rel="stylesheet" href="styles.css?v=2"></head>' +
            "<body style=\"background-image: url( 'images/../images/picture.png' )\">" +
            '<img src="./images/picture.png"></body></html>',
    );
    assert.equal(await problems(), "No problems");
    await settle();
    const size = (image) => image.naturalWidth;
    assert.ok((await drawing().locator("img").evaluate(size)) > 0, "the image is there");
    const style = (element) => {
        const { margin, backgroundImage } = getComputedStyle(element);
        return [margin, backgroundImage.slice(0, 15)];
    };
    assert.deepEqual(await drawing().locator("body").evaluate(style), ["0px", 'url("data:image']);
});

test("a text cannot make the page hang", async () => {
    await write("styles.css", `/* url(${" ".repeat(50_000)} */ body { background: #00ff00; }`);
    await waitFor(async () => near(await browserColor(5, 5), green), "the browser draws it");
});

test("a link to a style sheet keeps its media query", async () => {
    await write(
        "styles.html",
        '<html><head><link rel="stylesheet" href="styles.css" media="(min-width: 3000px)"></head>' +
            '<body style="background: #00ff00"><p class="border">Text</p></body></html>',
    );
    await settle();
    const width = (element) => getComputedStyle(element).borderTopWidth;
    assert.equal(await drawing().locator("p").evaluate(width), "0px");
    assert.ok(near(await browserColor(200, 200), green) && near(await color(200, 200), green));
});

test("a hostile page runs nothing and sends nothing", async () => {
    const requests = [];
    const stranger = await serve(0, () => {});
    stranger.on("connection", () => requests.push("a connection"));
    const url = `http://127.0.0.1:${stranger.address().port}`;
    const run = "document.body.textContent = 'it ran'";
    try {
        // The library loads these texts. It warns about some of them.
        await write(
            "styles.css",
            `</style><link rel="preconnect" href="${url}"><iframe src="${url}"></iframe><img src="${url}/a.png">
             body { background: #00ff00 url(${url}/b.png); }`,
        );
        await write(
            "styles.html",
            `<html><head><link rel="stylesheet" href="styles.css"><link rel="stylesheet" href="${url}/a.css">
             <link rel="preconnect" href="${url}"><link rel="prefetch" href="${url}/c.png">
             <meta http-equiv="refresh" content="0;url=${url}">
             <template><link rel="preconnect" href="${url}"></template>
             <noscript><link rel="preconnect" href="${url}"></noscript></head>
             <body onload="${run}"><img src="${url}/d.png" onerror="${run}">
             <img src="x" onerror="${run}"><iframe src="${url}"></iframe>
             <p title="&lt;/p&gt;&lt;link rel=preconnect href=${url}&gt;">The text</p>
             <a href="${url}">A link</a>
             <form action="${url}"><button>A form</button></form></body></html>`,
        );
        assert.doesNotMatch(await problems(), /cannot load/);
        await settle();
        const shown = drawing().locator("body");
        assert.match(await shown.innerText(), /The text/);
        await drawing().getByText("A link").click();
        await drawing().getByText("A form").click();
        // Chromium does not always open the connection of a preconnect. So this also
        // looks at the elements that the browser has.
        const rest = await drawing()
            .locator("html")
            .evaluate((html) =>
                [...html.querySelectorAll("link, meta, iframe, template, noscript, [href]")].map(
                    (element) => element.outerHTML,
                ),
            );
        assert.equal(rest.length, 1, `only the policy stays: ${rest}`);
        assert.match(rest[0], /^<meta http-equiv="Content-Security-Policy"/);
        await page.waitForTimeout(500);

        // The library does not load a page with a script, or with a font from a
        // server. The iframe is safe without these rules too.
        await page.locator(`${browser} iframe`).evaluate((frame, more) => {
            frame.srcdoc = frame.srcdoc.replace("</body>", `${more}</body>`);
        }, `<script>${run}</script><style>@font-face { font-family: a; src: url(${url}/a.ttf); } p { font-family: a; }</style>`);
        await page.waitForTimeout(500);
        assert.match(await shown.innerText(), /The text/);
        assert.deepEqual(requests, [], "no request goes to the other server");
        assert.equal(await page.locator(`${browser} iframe`).getAttribute("sandbox"), "");
    } finally {
        stranger.close();
    }
    // The browser tells about each thing that it stopped.
    assert.ok(pageErrors.length > 0);
    pageErrors.length = 0;
});

test("a link with the visual styles draws them in the browser too", async () => {
    await edit("styles.html", "border, radius", "My own box");
    const { makeHash } = await import("../src/link.js");
    const html =
        '<html><head><link rel="stylesheet" href="styles.css"></head><body><p>Own</p></body></html>';
    await open({}, await makeHash({ example: "styles", html, css: "p { color: red; }" }));
    await compare().check();
    await settle();
    assert.equal(await drawing().locator("p").innerText(), "Own");
});
