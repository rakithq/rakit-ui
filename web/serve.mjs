// Serves web/dist at http://localhost:8000 (or at the port in PORT), with gzip
// as a web host does. The tests use the same server and count the bytes.
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import { extname, join, normalize } from "node:path";
import { fileURLToPath } from "node:url";
import { gzipSync } from "node:zlib";

const dist = fileURLToPath(new URL("dist/", import.meta.url));
const types = {
    ".html": "text/html; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".txt": "text/plain; charset=utf-8",
    ".svg": "image/svg+xml",
    ".png": "image/png",
    ".mp4": "video/mp4",
    ".ttf": "font/ttf",
    ".wasm": "application/wasm",
};

// Starts the server. `onSend` gets the path and the size of each file that it
// sends, compressed when the browser permits it.
export async function serve(port, onSend = () => {}) {
    const server = createServer(async (request, response) => {
        try {
            const { pathname } = new URL(request.url, "http://localhost");
            const path = normalize(pathname === "/" ? "/index.html" : pathname);
            const file = await readFile(join(dist, path));
            // A browser asks for a video with no compression.
            const isCompressed = /\bgzip\b/.test(request.headers["accept-encoding"]);
            const body = isCompressed ? gzipSync(file) : file;
            response.writeHead(200, {
                "Content-Type": types[extname(path)] ?? "application/octet-stream",
                "Content-Length": body.length,
                ...(isCompressed && { "Content-Encoding": "gzip" }),
            });
            response.end(body);
            onSend(path, body.length);
        } catch {
            response.writeHead(404).end();
        }
    });
    await new Promise((resolve, reject) => {
        server.on("error", reject);
        server.listen(port, "127.0.0.1", resolve);
    });
    return server;
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
    const server = await serve(Number(process.env.PORT ?? 8000));
    console.log(`http://localhost:${server.address().port}`);
}
