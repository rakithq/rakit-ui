// The format of a link that keeps the text of the visitor.
import assert from "node:assert/strict";
import { test } from "node:test";
import { deflateSync } from "node:zlib";
import { TooLargeError, UnknownFormatError, makeHash, readHash } from "../src/link.js";

// A hash with any data, also data that the page does not make.
const pack = (data) => `#1.${deflateSync(data).toString("base64url")}`;
const small = { example: "menu", html: "<body></body>", css: "" };

test("a hash gives the same texts back", async () => {
    const texts = { example: "styles", html: '<p>\u00e9 \u{1f600} "</p>\r\n\0', css: "a > b {}" };
    const hash = await makeHash(texts);
    assert.match(hash, /^#1\.[\w-]+$/);
    assert.deepEqual(await readHash(hash), texts);
});

test("a damaged hash gives an error, and never a wrong text", async () => {
    const hash = await makeHash({ ...small, css: "a { color: red; } b { color: blue; }" });
    for (let end = 0; end < hash.length; ++end) {
        await assert.rejects(readHash(hash.slice(0, end)), `the first ${end} characters`);
    }
    // The first 3 characters are the format. The last one also has bits that
    // base64 does not use.
    for (let place = 3; place < hash.length - 1; ++place) {
        const other = hash[place] === "A" ? "B" : "A";
        const damaged = hash.slice(0, place) + other + hash.slice(place + 1);
        await assert.rejects(readHash(damaged), `another character at ${place}`);
    }
    for (const data of [
        "",
        "null",
        "[]",
        '{"example":"menu"}',
        '{"example":1,"html":"","css":""}',
    ]) {
        await assert.rejects(readHash(pack(data)), data);
    }
    await assert.rejects(readHash(pack(Buffer.from([0x22, 0xff, 0x22]))), "not UTF-8");
});

test("a hash with another format number has its own error", async () => {
    const hash = await makeHash(small);
    await assert.rejects(readHash(hash.replace("#1.", "#2.")), UnknownFormatError);
});

test("the largest text fits in a hash, and one byte more does not", async () => {
    const size = JSON.stringify(small).length;
    // A text with no order is the worst one to compress. JSON adds nothing to the
    // characters from "#" to "[".
    let state = 1;
    const css = Array.from({ length: 200_000 - size }, () => {
        state = (state * 48271) % 2147483647;
        return String.fromCharCode(0x23 + (state % 57));
    }).join("");
    const largest = { ...small, css };
    assert.deepEqual(await readHash(await makeHash(largest)), largest);
    const larger = { ...small, css: `${css}a` };
    await assert.rejects(makeHash(larger), TooLargeError);
    await assert.rejects(readHash(pack(JSON.stringify(larger))), TooLargeError);
});

test("a small hash with a very large text stops at the limit", async () => {
    // 200 MB, which are 194 KB in the link.
    const hash = pack(Buffer.alloc(200_000_000, "a"));
    assert.ok(hash.length < 265_000, `the hash has ${hash.length} characters`);
    const Original = globalThis.DecompressionStream;
    let unpacked = 0;
    globalThis.DecompressionStream = class {
        constructor(format) {
            const { writable, readable } = new Original(format);
            const count = new TransformStream({
                transform(chunk, controller) {
                    unpacked += chunk.length;
                    controller.enqueue(chunk);
                },
            });
            this.writable = writable;
            this.readable = readable.pipeThrough(count);
        }
    };
    try {
        await assert.rejects(readHash(hash), TooLargeError);
    } finally {
        globalThis.DecompressionStream = Original;
    }
    assert.ok(unpacked < 5_000_000, `it unpacked ${unpacked} bytes`);
});

test("a hash that is too long does not unpack", async () => {
    await assert.rejects(readHash(`#1.${"A".repeat(300_000)}`), TooLargeError);
});
