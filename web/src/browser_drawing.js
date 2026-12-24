// The drawing of the visitor's own browser, to compare it with Rakit UI. It
// shows the same HTML and CSS, with the same fonts and images, in an iframe.
//
// The HTML can come from a link of a stranger. The iframe has an empty sandbox,
// so it runs no scripts and cannot reach this page, and a policy that permits
// no network. So all files are in its document, as data URLs.
//
// The policy stops each request, but not each connection: Chrome connects to the
// server of a link or of an inner frame before it asks the policy, and
// rel="preconnect" has no rule in it. So the server could see the address of the
// visitor. The parts that do this go out of the document. Rakit UI does not draw
// them.
import { toBase64 } from "./link.js";

const policy = "default-src 'none'; style-src 'unsafe-inline'; img-src data:; font-src data:";

// The first line can connect to a server. In the second line, the browser can
// read the text again in another way than before, and find a part of the first
// line in it.
const removed =
    "link, meta, iframe, frame, fencedframe, object, embed, " +
    "template, style, svg, math, noscript, noembed, noframes, xmp, plaintext";

export class BrowserDrawing {
    #parent;
    #urls = new Map();
    #text = "";

    // Shows its iframe in `parent`. `assets` has the bytes of each font and each
    // image by its path.
    constructor(parent, assets) {
        this.#parent = parent;
        for (const [path, bytes] of assets) {
            const type = path.endsWith(".png") ? "image/png" : "font/ttf";
            this.#urls.set(path, `data:${type};base64,${toBase64(bytes)}`);
        }
    }

    // Shows the text `html`. `cssPath` is the path of its style sheet.
    show(html, cssPath, css) {
        const text = this.#document(html, cssPath, css);
        if (text === this.#text) {
            return;
        }
        this.#text = text;
        // The old iframe stays on top until the new one is ready. So the picture
        // does not become white at each key press.
        const [shown, ...waiting] = this.#parent.children;
        for (const frame of waiting) {
            frame.remove();
        }
        const frame = document.createElement("iframe");
        frame.title = "The drawing of your browser";
        frame.setAttribute("sandbox", "");
        frame.srcdoc = text;
        frame.addEventListener("load", () => shown?.remove());
        this.#parent.append(frame);
    }

    clear() {
        this.#text = "";
        this.#parent.replaceChildren();
    }

    #document(html, cssPath, css) {
        // This parser loads nothing and runs nothing.
        const page = new DOMParser().parseFromString(html, "text/html");
        const links = [
            ...page.querySelectorAll("link[rel~=stylesheet]:not([rel~=alternate])"),
        ].filter((link) => normalize(link.getAttribute("href") ?? "") === cssPath);
        for (const element of page.querySelectorAll(removed)) {
            element.remove();
        }
        for (const element of page.querySelectorAll("[href]")) {
            element.removeAttribute("href");
        }
        for (const image of page.querySelectorAll("img[src]")) {
            const url = this.#urls.get(normalize(image.getAttribute("src")));
            if (url) {
                image.src = url;
            }
        }
        for (const element of page.querySelectorAll("[style]")) {
            element.setAttribute("style", this.#withDataUrls(element.getAttribute("style")));
        }
        for (const { media } of links) {
            const style = page.createElement("style");
            style.media = media;
            // The text must not end the element.
            style.textContent = this.#withDataUrls(css).replace(/<\/(?=style)/gi, "<\\/");
            page.head.append(style);
        }
        // The policy is first, so it is there for all of the text. Rakit UI draws no
        // scrollbar, and none takes space.
        return (
            `<!DOCTYPE html><meta http-equiv="Content-Security-Policy" content="${policy}">` +
            `<style>* { scrollbar-width: none; }</style>` +
            page.documentElement.outerHTML
        );
    }

    #withDataUrls(css) {
        // No part of this pattern can match the same text in two ways. Such a pattern
        // needs minutes for some texts, and a stranger can make one.
        const pattern = /url\(\s*(?:"([^"\n]*)"|'([^'\n]*)'|([^\s"'()]+))\s*\)/gi;
        return css.replace(pattern, (all, double, single, plain) => {
            const url = this.#urls.get(normalize(double ?? single ?? plain));
            return url ? `url(${url})` : all;
        });
    }
}

// Gives the path of a file as the library knows it: "./a/../b.png?1" is "b.png".
// The library reads only relative paths, so another path stays as it is.
function normalize(path) {
    const base = "file:///";
    if (/^\s*[/\\]|:/.test(path) || !URL.canParse(path, base)) {
        return path;
    }
    return new URL(path, base).pathname.slice(1);
}
