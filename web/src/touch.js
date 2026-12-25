// Changes a finger into the pointer and the wheel, because Rakit UI has no touch
// input. As in a browser, a tap is a click, and a drag scrolls. A drag to the side
// moves a slider, where nothing scrolls to the side.

// A finger always moves a little in a tap: this many CSS px.
const tapDistance = 10;

export class TouchInput {
    #ui;
    // What the finger does: "tap", "scroll" or "drag". Empty for no finger.
    #action = "";
    #x = 0;
    #y = 0;

    // `ui` has the input functions of the UI: move(x, y), press(isPressed),
    // leave() and scroll(x, y). All places are in CSS px of the window, not of the
    // canvas, because the canvas moves when the page scrolls.
    constructor(ui) {
        this.#ui = ui;
    }

    down(x, y) {
        this.#action = "tap";
        this.#x = x;
        this.#y = y;
        // This shows what is below the finger. The press waits, so that a scroll
        // that starts on a slider does not change it.
        this.#ui.move(x, y);
    }

    move(x, y) {
        if (this.#action === "") {
            return;
        }
        const right = x - this.#x;
        const down = y - this.#y;
        if (this.#action === "tap") {
            if (Math.hypot(right, down) < tapDistance) {
                return;
            }
            const isToTheSide = Math.abs(right) > Math.abs(down);
            if (isToTheSide && !this.#ui.scroll(-right, 0)) {
                this.#action = "drag";
                this.#ui.press(true);
            } else {
                this.#action = "scroll";
            }
        } else if (this.#action === "scroll") {
            this.#ui.scroll(-right, -down);
        }
        if (this.#action === "drag") {
            this.#ui.move(x, y);
        }
        this.#x = x;
        this.#y = y;
    }

    // Gives true for a tap.
    up() {
        const isTap = this.#action === "tap";
        if (isTap) {
            this.#ui.press(true);
        }
        if (isTap || this.#action === "drag") {
            this.#ui.press(false);
        }
        this.#action = "";
        this.#ui.leave();
        return isTap;
    }

    // The browser took the finger, for example for a zoom.
    cancel() {
        // The pointer leaves first, so the release is not a click.
        this.#ui.leave();
        if (this.#action === "drag") {
            this.#ui.press(false);
        }
        this.#action = "";
    }
}
