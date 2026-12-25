// Makes the page of the web demo in web/dist.
//
//   node build.mjs [PROGRAM_DIR]
//
// PROGRAM_DIR has the output of the CMake target rakit_ui_web_demo. The
// default is build/web-demo/web, the folder of the preset "web-demo".
import * as esbuild from "esbuild";
import { cp, mkdir, readdir, readFile, rm, writeFile } from "node:fs/promises";
import { basename, dirname, join, relative, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const web = dirname(fileURLToPath(import.meta.url));
const root = dirname(web);
const program = resolve(process.argv[2] ?? join(root, "build/web-demo/web"));
const out = join(web, "dist");

await rm(out, { recursive: true, force: true });
await mkdir(out);

// The hash in each file name changes with the content. So a browser never uses
// an old file from its cache together with a new one.
const { metafile } = await esbuild.build({
    absWorkingDir: web,
    entryPoints: ["src/main.js", "src/style.css", "src/demo.mp4"],
    outdir: out,
    entryNames: "[name]-[hash]",
    assetNames: "[name]-[hash]",
    bundle: true,
    minify: true,
    format: "esm",
    target: ["es2022"],
    legalComments: "none",
    metafile: true,
    loader: { ".mp4": "copy", ".html": "text", ".png": "file", ".ttf": "file", ".wasm": "file" },
    alias: {
        "#program": program,
        "#examples": join(web, "examples"),
        "#samples": join(root, "samples"),
        "#fonts": join(root, "tests/browser/fonts"),
    },
    // An editor shows the files of an example, so also a style sheet is a text
    // there.
    plugins: [
        {
            name: "example-files-as-text",
            setup(build) {
                // esbuild uses the first filter that fits.
                build.onLoad(
                    { filter: /[\\/]samples[\\/]styles[\\/]styles\.(html|css)$/ },
                    async ({ path }) => ({
                        contents: withoutGameOnlyTile(await readFile(path, "utf8")),
                        loader: "text",
                    }),
                );
                const filter = /[\\/](samples|examples)[\\/][^\\/]+[\\/][^\\/]+\.css$/;
                build.onLoad({ filter }, async ({ path }) => ({
                    contents: await readFile(path, "utf8"),
                    loader: "text",
                }));
            },
        },
    ],
    logLevel: "warning",
});

// This file is for old browsers, so the build must not write it in new JavaScript.
const { metafile: scriptMetafile } = await esbuild.build({
    absWorkingDir: web,
    entryPoints: ["src/no_webgl2.js"],
    outdir: out,
    entryNames: "[name]-[hash]",
    minify: true,
    target: ["es5"],
    metafile: true,
    logLevel: "warning",
});

const outputs = [metafile, scriptMetafile].flatMap((each) =>
    Object.keys(each.outputs).map((path) => basename(path)),
);
const output = (pattern) => {
    const found = outputs.filter((name) => pattern.test(name));
    if (found.length === 0) {
        throw new Error(`the build made no file like ${pattern}`);
    }
    return found;
};

// The browser gets the large files at once, not only after it ran the script.
const preloads = output(/\.(wasm|ttf)$/)
    .map((name) => `<link rel="preload" href="${name}" as="fetch" crossorigin>`)
    .join("\n");
const page = (await readFile(join(web, "src/index.html"), "utf8"))
    .replace("<!-- preloads -->", preloads)
    .replace("main.js", output(/^main-.*\.js$/)[0])
    .replace("style.css", output(/^style-.*\.css$/)[0])
    .replace('no_webgl2.js"', `${output(/^no_webgl2-.*\.js$/)[0]}"`)
    .replace("demo.mp4", output(/^demo-.*\.mp4$/)[0]);
await writeFile(join(out, "index.html"), page);

// The page compares the styles sample with a browser. So it does not have the one
// tile (class "frame") with a property that only Rakit UI has.
function withoutGameOnlyTile(text) {
    const lines = text.split("\n").filter((line) => !/\bframe\b/.test(line));
    const rest = lines.join("\n");
    if (rest.includes("-rk-")) {
        throw new Error("the styles sample has a new game-only part (see web/build.mjs)");
    }
    return rest;
}

const logo = join(root, "docs/images/logo");
await cp(join(logo, "rakit-ui-wordmark-dark.svg"), join(out, "logo.svg"));
await cp(join(logo, "rakit-ui-mark-dark.svg"), join(out, "icon.svg"));

await writeFile(join(out, "licenses.txt"), await licenses());

// The licenses of all parts of the page. The packages come from the files that
// are in the bundle, so the list has each new package.
async function licenses() {
    const read = (...path) => readFile(join(...path), "utf8");
    const folders = new Set(
        Object.keys(metafile.inputs)
            .map((path) => /^(.*node_modules[\\/](?:@[^\\/]+[\\/])?[^\\/]+)[\\/]/.exec(path)?.[1])
            .filter(Boolean),
    );
    const packages = await Promise.all(
        [...folders].sort().map(async (folder) => {
            const { name, version } = JSON.parse(await read(web, folder, "package.json"));
            const file = (await readdir(join(web, folder))).find((entry) =>
                /^licen[cs]e/i.test(entry),
            );
            if (!file) {
                throw new Error(`${relative(web, folder)} has no license file`);
            }
            return [`${name} ${version} (the editor)`, await read(web, folder, file)];
        }),
    );
    const parts = [
        ["Rakit UI", await read(root, "LICENSE")],
        ["Third-party code in Rakit UI", await read(root, "THIRD_PARTY_NOTICES.md")],
        ["Noto Sans (the fonts of the examples)", await read(root, "tests/browser/fonts/OFL.txt")],
        ...packages,
        ["Emscripten (the WebAssembly program)", await read(program, "licenses/emscripten.txt")],
        ["musl, the C library of Emscripten", await read(program, "licenses/musl.txt")],
        ["libc++ and compiler-rt of LLVM", await read(program, "licenses/llvm.txt")],
    ];
    const line = "=".repeat(78);
    return (
        "The licenses of the parts of the Rakit UI web demo.\n\n" +
        parts.map(([title, text]) => `${line}\n${title}\n${line}\n\n${text.trim()}\n`).join("\n")
    );
}
