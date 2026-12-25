// The drawing of Rakit UI: the WebAssembly program (demo.c) on a canvas, with
// its files, its input and its frames.
import createProgram from "#program/rakit_ui_demo.mjs";
import programUrl from "#program/rakit_ui_demo.wasm";
import { GamepadInput } from "./gamepad.js";
import { ScreenKeyboard } from "./screen_keyboard.js";
import { TouchInput } from "./touch.js";

const RKUI_OK = 0;
const RKUI_ERROR_VERSION_MISMATCH = 3;

// The keys that edit text, in the order of rkui_key_id.
const editKeys = ["Backspace", "Delete", "ArrowLeft", "ArrowRight", "Home", "End", "Enter"];
// The keys that move the focus, in the order of rkui_nav_direction.
const directions = ["ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight"];
// The same directions of a gamepad.
const gamepadDirections = ["up", "down", "left", "right"];

// On a Mac, Option types characters. On other systems, Alt is for shortcuts.
const altTypes = navigator.platform.startsWith("Mac");

// The browser cannot give a WebGL 2 context.
export class NoWebGL2Error extends Error {}

export class Drawing {
    #program;
    #canvas;
    #webgl;
    #onStop;
    #files = new Map();
    #width = 0;
    #height = 0;
    #lastTime = 0;
    #isPressed = false;
    #isStopped = false;

    // Makes the program and its renderer on `canvas`.
    //   onProblem  gets each problem of a file (src/problems.js).
    //   onFrame    runs after each frame.
    //   onQuit     runs when the player chooses Quit in the menu.
    //   onLost     runs when the browser takes the WebGL context away.
    //   onRestored runs when the browser gave it back. The program then has no page:
    //              call open().
    //   onStop     gets the error when the program cannot continue.
    static async create(canvas, { onProblem, onFrame, onQuit, onLost, onRestored, onStop }) {
        const drawing = new Drawing();
        drawing.#canvas = canvas;
        drawing.#onStop = onStop;
        drawing.#program = await createProgram({
            canvas,
            locateFile: () => programUrl,
            demo: { files: drawing.#files, report: onProblem, quit: onQuit },
        });
        const result = drawing.#program._demo_create();
        if (result === RKUI_ERROR_VERSION_MISMATCH) {
            throw new NoWebGL2Error();
        }
        if (result !== RKUI_OK) {
            throw new Error(`Rakit UI cannot start (result ${result})`);
        }
        // This gives the context that the program made.
        drawing.#webgl = canvas.getContext("webgl2");
        drawing.#followContext(onLost, onRestored);
        drawing.#listen();
        drawing.#followSize();
        const gamepad = drawing.#gamepad();
        const step = (time) => {
            if (drawing.#isStopped) {
                return;
            }
            // After a pause, for example in a hidden tab, the time does not jump.
            const seconds = Math.min(Math.max(time - drawing.#lastTime, 0) / 1000, 0.1);
            drawing.#lastTime = time;
            drawing.#run(() => gamepad.update([...(navigator.getGamepads?.() ?? [])], seconds));
            drawing.#frame(seconds);
            onFrame();
            requestAnimationFrame(step);
        };
        requestAnimationFrame(step);
        return drawing;
    }

    // The name and the version of the library, as "Rakit UI 0.6.0".
    get version() {
        return this.#program.ccall("demo_version", "string");
    }

    // Gives a file to the program: a text or bytes. It does not load it.
    setFile(path, content) {
        this.#files.set(
            path,
            typeof content === "string" ? new TextEncoder().encode(content) : content,
        );
    }

    // The browser took the WebGL context away, for example after a restart of the
    // graphics driver. Until it comes back, the program cannot load or draw.
    get isLost() {
        return this.#webgl.isContextLost();
    }

    // Starts a new game with the example of the HTML file `path`. Gives true when
    // it could load.
    start(path) {
        return this.#load("demo_start", path);
    }

    // Loads the example, and the game continues. Gives true when it could load.
    open(path) {
        return this.#load("demo_open", path);
    }

    #load(name, path) {
        const load = () => this.#program.ccall(name, "number", ["string"], [path]);
        return this.#run(() => load() === RKUI_OK) ?? false;
    }

    // Sets the values of the HUD, as the code of a game does.
    setHud({ health, ammo, score }) {
        this.#run(() => this.#program._demo_set_hud(health, ammo, score));
    }

    // Loads the changed files again. Gives false when one has an error: then the
    // old page stays.
    reload() {
        return this.#run(() => this.#program._demo_reload() === RKUI_OK) ?? false;
    }

    // Draws now, and does not wait for the next frame of the browser.
    draw() {
        this.#frame(0);
    }

    #frame(seconds, mustDraw = false) {
        if (this.#width === 0 || this.#height === 0 || this.isLost) {
            return;
        }
        this.#run(() => {
            const result = this.#program._demo_frame(
                this.#width,
                this.#height,
                devicePixelRatio,
                seconds,
                mustDraw,
            );
            // The context can also go away during the call.
            if (result !== RKUI_OK && !this.isLost) {
                throw new Error(`Rakit UI cannot draw (result ${result})`);
            }
        });
    }

    // Runs a call of the program. After an error in WebAssembly, the memory of the
    // program is not reliable, so it gets no more calls.
    #run(call) {
        if (this.#isStopped) {
            return undefined;
        }
        try {
            return call();
        } catch (error) {
            this.#isStopped = true;
            this.#onStop(error);
            return undefined;
        }
    }

    #followContext(onLost, onRestored) {
        this.#canvas.addEventListener("webglcontextlost", (event) => {
            // Without this, the browser does not give the context back.
            event.preventDefault();
            this.#run(() => this.#program._demo_lose());
            if (!this.#isStopped) {
                onLost();
            }
        });
        this.#canvas.addEventListener("webglcontextrestored", () => {
            this.#run(() => {
                const result = this.#program._demo_restore();
                if (result !== RKUI_OK && !this.isLost) {
                    throw new Error(`Rakit UI cannot start again (result ${result})`);
                }
            });
            if (!this.#isStopped) {
                onRestored();
            }
        });
    }

    // Gives the canvas one pixel for each device pixel. So the picture is also
    // sharp when the browser has a zoom.
    #followSize() {
        const observer = new ResizeObserver(([entry]) => {
            const { width, height } = entry.contentRect;
            const exact = entry.devicePixelContentBoxSize?.[0];
            this.#width = devicePixels(width, exact?.inlineSize);
            this.#height = devicePixels(height, exact?.blockSize);
            // This clears the canvas, so it needs a new picture before the browser
            // shows it.
            this.#canvas.width = this.#width;
            this.#canvas.height = this.#height;
            this.#frame(0, true);
        });
        try {
            observer.observe(this.#canvas, { box: "device-pixel-content-box" });
        } catch {
            // Safari does not have this box.
            observer.observe(this.#canvas);
        }
    }

    #listen() {
        const canvas = this.#canvas;
        const program = this.#program;
        const listen = (type, listener, options) => {
            canvas.addEventListener(type, (event) => this.#run(() => listener(event)), options);
        };

        // The event of a second button is a move, so each event looks at the state
        // of the main button.
        const followPointer = (event) => {
            const box = canvas.getBoundingClientRect();
            program._demo_pointer_move(event.clientX - box.left, event.clientY - box.top);
            const isPressed = (event.buttons & 1) !== 0;
            if (isPressed !== this.#isPressed) {
                this.#isPressed = isPressed;
                program._demo_pointer_press(isPressed);
            }
        };
        // The input of a mouse. A finger has its own (#listenToTouch).
        const listenToMouse = (type, listener) => {
            listen(type, (event) => {
                if (event.pointerType === "mouse") {
                    listener(event);
                }
            });
        };
        listenToMouse("pointerdown", (event) => {
            // The canvas gets the release too when it is outside the canvas.
            canvas.setPointerCapture(event.pointerId);
            followPointer(event);
        });
        listenToMouse("pointermove", followPointer);
        listenToMouse("pointerup", followPointer);
        listenToMouse("pointerleave", () => program._demo_pointer_leave());
        listenToMouse("pointercancel", () => {
            // The pointer leaves first, so the release is not a click.
            program._demo_pointer_leave();
            this.#isPressed = false;
            program._demo_pointer_press(false);
        });
        listen(
            "wheel",
            (event) => {
                // With Control, the browser changes its zoom.
                if (event.ctrlKey) {
                    return;
                }
                const step = event.deltaMode === WheelEvent.DOM_DELTA_LINE ? 16 : 1;
                if (program._demo_wheel(event.deltaX * step, event.deltaY * step)) {
                    event.preventDefault();
                }
            },
            { passive: false },
        );

        listen("keydown", (event) => {
            if (this.#pressKey(event)) {
                event.preventDefault();
            }
        });
        listen("keyup", (event) => {
            if (event.key === "Enter" || event.key === " ") {
                program._demo_accept(false);
            }
        });
        listen("blur", () => program._demo_accept(false));
        this.#listenToTouch(listen);
    }

    // A finger or a pen on the screen.
    #listenToTouch(listen) {
        const canvas = this.#canvas;
        const program = this.#program;
        const box = () => canvas.getBoundingClientRect();
        const touch = new TouchInput({
            move: (x, y) => program._demo_pointer_move(x - box().left, y - box().top),
            press: (isPressed) => program._demo_pointer_press(isPressed),
            leave: () => program._demo_pointer_leave(),
            scroll: (x, y) => {
                if (program._demo_wheel(x, y)) {
                    return true;
                }
                // As in a browser, the page scrolls when the UI cannot.
                window.scrollBy(0, y);
                return false;
            },
        });
        const listenToFinger = (type, listener) => {
            listen(type, (event) => {
                // A second finger does nothing.
                if (event.pointerType !== "mouse" && event.isPrimary) {
                    listener(event);
                }
            });
        };
        let isTap = false;
        listenToFinger("pointerdown", (event) => touch.down(event.clientX, event.clientY));
        listenToFinger("pointermove", (event) => touch.move(event.clientX, event.clientY));
        listenToFinger("pointerup", () => (isTap = touch.up()));
        listenToFinger("pointercancel", () => touch.cancel());

        // A phone shows its keyboard only for an input of the page that gets the
        // focus in a click. So this hidden input takes the text for the UI.
        const keyboard = new ScreenKeyboard(canvas, {
            type: (text) => program.ccall("demo_type", "number", ["string"], [text]),
            erase: () => program._demo_edit_key(editKeys.indexOf("Backspace")),
        });
        listen("click", (event) => {
            if (isTap) {
                isTap = false;
                // The tap has its effect in the next update.
                this.draw();
                if (program._demo_takes_text()) {
                    keyboard.show(event.clientX - box().left, event.clientY - box().top);
                }
            }
        });
    }

    #gamepad() {
        const program = this.#program;
        return new GamepadInput({
            navigate: (direction) => program._demo_navigate(gamepadDirections.indexOf(direction)),
            accept: (isPressed) => program._demo_accept(isPressed),
            back: () => program._demo_back(),
        });
    }

    // Gives a key to the UI. Gives true when the browser must not use the key.
    #pressKey({ key, repeat, ctrlKey, altKey, metaKey }) {
        const program = this.#program;
        // Tab stays with the browser, so that a visitor can leave the canvas.
        // Control and Alt together are AltGr, which types text.
        const isShortcut = metaKey || (ctrlKey !== altKey && !(altKey && altTypes));
        if (key === "Tab" || isShortcut) {
            return false;
        }
        // A focused text input takes the keys first.
        if (editKeys.includes(key) && program._demo_edit_key(editKeys.indexOf(key))) {
            return true;
        }
        const isCharacter = Array.from(key).length === 1;
        if (isCharacter && program.ccall("demo_type", "number", ["string"], [key])) {
            return true;
        }
        if (key === "Enter" || key === " ") {
            if (!repeat) {
                program._demo_accept(true);
            }
            return true;
        }
        if (directions.includes(key)) {
            program._demo_navigate(directions.indexOf(key));
            return true;
        }
        if ((key === "Escape" || key === "Backspace") && !repeat) {
            return program._demo_back() !== 0;
        }
        return false;
    }
}

// The device pixels of a length in CSS px. `exact` is the number from the
// browser, which knows how it rounds the box. Safari does not give it, and the
// device mode of the developer tools of Chrome gives it for the real screen.
function devicePixels(length, exact) {
    const pixels = length * devicePixelRatio;
    return exact !== undefined && Math.abs(exact - pixels) <= 1 ? exact : Math.round(pixels);
}
