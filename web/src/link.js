// A link that keeps the text of the visitor in the part after "#". A browser
// does not send this part to a server.
//
// The format is "#1." and base64url data. The data is zlib of the UTF-8 JSON
// { example, html, css }. zlib has a checksum, so a damaged link does not open
// with a wrong text. The number is the format: a page that changes the format
// takes the next number, and also reads the old one.
const format = "1";

// A link can come from a stranger, and a small one can unpack to a very large
// text. This is the limit of the unpacked data.
const mostBytes = 200_000;
// Data that zlib cannot make smaller grows by a few bytes for each 16 KB, and
// base64 makes 4 characters from 3 bytes.
const mostCharacters = Math.ceil((mostBytes * 1.001 + 100) / 3) * 4;

// The text of the visitor, or of a link, is above the limit.
export class TooLargeError extends Error {}
// The link has a format number that this page does not know.
export class UnknownFormatError extends Error {}

// Gives the part of the link after the address, with its "#".
export async function makeHash({ example, html, css }) {
    const bytes = new TextEncoder().encode(JSON.stringify({ example, html, css }));
    if (bytes.length > mostBytes) {
        throw new TooLargeError(`${bytes.length} bytes`);
    }
    const packed = new Blob([bytes]).stream().pipeThrough(new CompressionStream("deflate"));
    const base64 = toBase64(new Uint8Array(await new Response(packed).arrayBuffer()));
    return `#${format}.${base64.replaceAll("+", "-").replaceAll("/", "_").replaceAll("=", "")}`;
}

// Gives the { example, html, css } of a hash. Throws an error when it is not
// complete, has another format or is too large.
export async function readHash(hash) {
    const [, number, data] = /^#(\d+)\.(.*)$/s.exec(hash) ?? [];
    if (number === undefined) {
        throw new Error("the link has no format number");
    }
    if (number !== format) {
        throw new UnknownFormatError(number);
    }
    if (data.length > mostCharacters) {
        throw new TooLargeError(`${data.length} characters`);
    }
    const base64 = data.replaceAll("-", "+").replaceAll("_", "/");
    const packed = Uint8Array.from(atob(base64), (character) => character.charCodeAt(0));
    const text = new TextDecoder("utf-8", { fatal: true }).decode(await unpack(packed));
    const { example, html, css } = JSON.parse(text);
    if ([example, html, css].some((value) => typeof value !== "string")) {
        throw new Error("a text is missing in the link");
    }
    return { example, html, css };
}

// Unpacks zlib data, and stops at the limit.
async function unpack(packed) {
    // The stream unpacks each piece in one step, up to 1,000 times its size. So
    // the pieces are small, and the next one waits until this function reads.
    const pieceSize = 1024;
    let offset = 0;
    const pieces = new ReadableStream({
        pull(controller) {
            if (offset >= packed.length) {
                controller.close();
                return;
            }
            controller.enqueue(packed.subarray(offset, offset + pieceSize));
            offset += pieceSize;
        },
    });
    const reader = pieces.pipeThrough(new DecompressionStream("deflate")).getReader();
    const bytes = new Uint8Array(mostBytes);
    let size = 0;
    for (;;) {
        const { done, value } = await reader.read();
        if (done) {
            return bytes.subarray(0, size);
        }
        if (size + value.length > mostBytes) {
            // The error is the answer, also when the stream cannot stop well.
            reader.cancel().catch(() => {});
            throw new TooLargeError(`more than ${mostBytes} bytes`);
        }
        bytes.set(value, size);
        size += value.length;
    }
}

export function toBase64(bytes) {
    // A call can have only a limited number of arguments.
    const pieceSize = 8192;
    let characters = "";
    for (let offset = 0; offset < bytes.length; offset += pieceSize) {
        characters += String.fromCharCode(...bytes.subarray(offset, offset + pieceSize));
    }
    return btoa(characters);
}
