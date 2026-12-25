// The gamepad (src/gamepad.js), and its way into the menu.
import assert from "node:assert/strict";
import { test } from "node:test";
import { GamepadInput } from "../src/gamepad.js";
import { color, near, page, waitFor } from "./page.mjs";

const frame = 1 / 60;

function pad({ pressed = [], axes = [0, 0], ...rest } = {}) {
    const buttons = Array.from({ length: 17 }, (_, index) => ({
        pressed: pressed.includes(index),
    }));
    return { connected: true, mapping: "standard", buttons, axes, ...rest };
}

// Gives the input and the list of its calls.
function start() {
    const calls = [];
    const input = new GamepadInput({
        navigate: (direction) => calls.push(direction),
        accept: (isPressed) => calls.push(isPressed ? "press" : "release"),
        back: () => calls.push("back"),
    });
    return { calls, input };
}

test("each button does its action one time", () => {
    const { calls, input } = start();
    for (const pressed of [[], [13], [13], [], [0], [0], [], [1], [1], []]) {
        input.update([null, pad({ pressed })], frame);
    }
    assert.deepEqual(calls, ["down", "press", "release", "back"]);
});

test("a direction that is held repeats after a delay", () => {
    const { calls, input } = start();
    const hold = (seconds) => {
        for (let time = 0; time < seconds; time += frame) {
            input.update([pad({ axes: [0, 1] })], frame);
        }
    };
    hold(0.35);
    assert.deepEqual(calls, ["down"]);
    hold(0.1);
    assert.deepEqual(calls, ["down", "down"]);
    hold(0.24);
    assert.equal(calls.length, 4);
});

test("a stick that shakes gives one direction", () => {
    const { calls, input } = start();
    for (const axes of [
        [0.3, 0.2],
        [0.45, 0.1],
        [0.55, 0.1],
        [0.45, 0.1],
        [0.55, 0.6],
        [0.5, 0.52],
        [0.3, 0.1],
        [0.45, 0.1],
        [-0.8, 0.1],
    ]) {
        input.update([pad({ axes })], frame);
    }
    assert.deepEqual(calls, ["right", "left"]);
});

test("a gamepad that goes away releases its button, and other layouts do nothing", () => {
    const { calls, input } = start();
    input.update([pad({ pressed: [0] })], frame);
    input.update([], frame);
    input.update([pad({ pressed: [0, 1, 12], mapping: "" })], frame);
    assert.deepEqual(calls, ["press", "release"]);
});

test("a gamepad uses the menu", async () => {
    // Playwright has no gamepad, so the page gets one from the test.
    await page.evaluate(() => {
        window.held = [];
        navigator.getGamepads = () => [
            {
                connected: true,
                mapping: "standard",
                axes: [0, 0],
                buttons: Array.from({ length: 17 }, (_, index) => ({
                    pressed: window.held.includes(index),
                })),
            },
        ];
    });
    const press = async (button) => {
        await page.evaluate((index) => (window.held = [index]), button);
        await page.waitForTimeout(100);
        await page.evaluate(() => (window.held = []));
        await page.waitForTimeout(100);
    };
    const hasBackButton = async () => near(await color(728, 30), [30, 41, 59]);
    await press(13);
    await press(13);
    await press(0);
    await waitFor(hasBackButton, "the button on Settings opens the settings");
    await press(1);
    await waitFor(async () => !(await hasBackButton()), "the right button closes them");
});
