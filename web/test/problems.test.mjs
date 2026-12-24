import assert from "node:assert/strict";
import { test } from "node:test";
import { ProblemList } from "../src/problems.js";

const html = { isError: false, file: "menu.html", line: 3, column: 1, text: "html" };
const css = { isError: false, file: "menu.css", line: 2, column: 5, text: "css" };
const brokenCss = { isError: true, file: "menu.css", line: 1, column: 1, text: "broken" };

test("a problem that comes again in a later update is not new", () => {
    const list = new ProblemList();
    assert.equal(list.add({ ...html }), true);
    assert.equal(list.add({ ...html }), false);
    assert.deepEqual(list.all, [html]);
});

test("errors come before warnings, then the HTML file, then the order of the lines", () => {
    const list = new ProblemList();
    const later = { ...html, line: 10 };
    [css, later, html, brokenCss].forEach((problem) => list.add(problem));
    assert.deepEqual(list.all, [brokenCss, html, later, css]);
});
