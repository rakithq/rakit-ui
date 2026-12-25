// The gamepads: the d-pad and the left stick move the focus, the lower button
// accepts, and the right button goes back, as in the menu sample.

// The numbers of the buttons in the "standard" layout of a browser.
const acceptButton = 0;
const backButton = 1;
const directionButtons = { up: 12, down: 13, left: 14, right: 15 };

// The stick has a direction from the first distance, until it is below the
// second one. It changes to the other axis only when that one is larger by the
// margin. So a stick that shakes does not move the focus.
const stickDistance = 0.5;
const stickRelease = 0.37;
const stickMargin = 0.12;
// A direction that the player holds moves the focus again after a delay, then at
// an interval, in seconds.
const repeatDelay = 0.4;
const repeatInterval = 0.12;

export class GamepadInput {
    #ui;
    #direction = "";
    #wait = 0;
    #isAccepting = false;
    #isGoingBack = false;

    // `ui` has the input functions of the UI: navigate(direction),
    // accept(isPressed) and back().
    constructor(ui) {
        this.#ui = ui;
    }

    // Call it in each frame with navigator.getGamepads() and the seconds from the
    // last frame.
    update(gamepads, seconds) {
        // In another layout, nobody knows where the buttons are.
        const pads = gamepads.filter((pad) => pad?.connected && pad.mapping === "standard");
        const isPressed = (button) => pads.some((pad) => pad.buttons[button]?.pressed);

        const direction =
            Object.keys(directionButtons).find((name) => isPressed(directionButtons[name])) ??
            this.#stickDirection(pads);
        this.#wait -= seconds;
        if (direction !== this.#direction) {
            this.#direction = direction;
            this.#wait = repeatDelay;
            if (direction !== "") {
                this.#ui.navigate(direction);
            }
        } else if (direction !== "" && this.#wait <= 0) {
            this.#wait = repeatInterval;
            this.#ui.navigate(direction);
        }

        const isAccepting = isPressed(acceptButton);
        if (isAccepting !== this.#isAccepting) {
            this.#isAccepting = isAccepting;
            this.#ui.accept(isAccepting);
        }
        const isGoingBack = isPressed(backButton);
        if (isGoingBack && !this.#isGoingBack) {
            this.#ui.back();
        }
        this.#isGoingBack = isGoingBack;
    }

    #stickDirection(pads) {
        const held = this.#direction;
        for (const { axes } of pads) {
            const [x = 0, y = 0] = axes;
            const distances = { up: -y, down: y, left: -x, right: x };
            const [name, distance] = Object.entries(distances).reduce((most, each) =>
                each[1] > most[1] ? each : most,
            );
            const heldDistance = held === "" ? 0 : distances[held];
            if (heldDistance >= stickRelease && distance < heldDistance + stickMargin) {
                return held;
            }
            if (distance >= stickDistance) {
                return name;
            }
        }
        return "";
    }
}
