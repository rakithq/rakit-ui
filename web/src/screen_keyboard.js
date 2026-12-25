// The keyboard of a phone for a text input that Rakit UI draws.

// The hidden input always has this text, because a phone does not tell about the
// key that erases in an empty input.
const filler = "x";

export class ScreenKeyboard {
    #input = document.createElement("input");

    // Puts the hidden input next to `canvas`. `type` gets the new text, and `erase`
    // runs for each erased character.
    constructor(canvas, { type, erase }) {
        const input = this.#input;
        input.className = "screen-keyboard";
        input.tabIndex = -1;
        input.setAttribute("aria-label", "Text for the drawing");
        for (const name of ["autocomplete", "autocorrect", "autocapitalize"]) {
            input.setAttribute(name, "off");
        }
        input.spellcheck = false;
        input.enterKeyHint = "done";
        input.addEventListener("input", (event) => {
            // For example Japanese: the text comes when it is complete.
            if (!event.isComposing) {
                this.#send(type, erase);
            }
        });
        input.addEventListener("compositionend", () => this.#send(type, erase));
        input.addEventListener("keydown", ({ key }) => {
            if (key === "Enter") {
                // This closes the keyboard.
                input.blur();
            }
        });
        canvas.after(input);
    }

    // Shows the keyboard for the text input at x, y of the canvas, in CSS px. Call
    // it in a click.
    show(x, y) {
        const input = this.#input;
        // The browser scrolls the page so that this place is above the keyboard.
        input.style.left = `${x}px`;
        input.style.top = `${y}px`;
        input.value = filler;
        input.focus();
    }

    #send(type, erase) {
        const input = this.#input;
        const text = input.value;
        if (text.startsWith(filler)) {
            if (text !== filler) {
                type(text.slice(filler.length));
            }
        } else {
            erase();
            // An automatic correction can put a text in the place of the filler.
            if (text !== "") {
                type(text);
            }
        }
        input.value = filler;
    }
}
