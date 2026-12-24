// The drawing of Rakit UI: the WebAssembly program (demo.c) on a canvas, with
// its files, its input and its frames.
import createProgram from "#program/rakit_ui_demo.mjs";
import programUrl from "#program/rakit_ui_demo.wasm";

const RKUI_OK = 0;
const RKUI_ERROR_VERSION_MISMATCH = 3;

// The keys that edit text, in the order of rkui_key_id.
const editKeys = ["Backspace", "Delete", "ArrowLeft", "ArrowRight", "Home", "End", "Enter"];
// The keys that move the focus, in the order of rkui_nav_direction.
const directions = ["ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight"];

// On a Mac, Option types characters. On other systems, Alt is for shortcuts.
const altTypes = navigator.platform.startsWith("Mac");

// The browser cannot give a WebGL 2 context.
export class NoWebGL2Error extends Error {}

export class Drawing {
    #program;
    #canvas;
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
    //   onStop     gets the error when the program cannot continue.
    static async create(canvas, { onProblem, onFrame, onQuit, onStop }) {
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
        drawing.#listen();
        drawing.#followSize();
        const step = (time) => {
            if (drawing.#isStopped) {
                return;
            }
            // After a pause, for example in a hidden tab, the time does not jump.
            const seconds = Math.min(Math.max(time - drawing.#lastTime, 0) / 1000, 0.1);
            drawing.#lastTime = time;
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

    // Starts a new game with the example of the HTML file `path`. Gives true when
    // it could load.
    start(path) {
        const start = () => this.#program.ccall("demo_start", "number", ["string"], [path]);
        return this.#run(() => start() === RKUI_OK) ?? false;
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
        if (this.#width === 0 || this.#height === 0) {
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
            if (result !== RKUI_OK) {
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
        listen("pointerdown", (event) => {
            // The canvas gets the release too when it is outside the canvas.
            canvas.setPointerCapture(event.pointerId);
            followPointer(event);
        });
        listen("pointermove", followPointer);
        listen("pointerup", followPointer);
        listen("pointerleave", () => program._demo_pointer_leave());
        listen("pointercancel", () => {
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
