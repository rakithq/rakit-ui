// The warnings and the errors of the last load of the page, as the library
// reports them. Each problem is { isError, file, line, column, text }. The line
// and the column are 0 when the problem has no place in the file.
export class ProblemList {
    #problems = new Map();

    clear() {
        this.#problems.clear();
    }

    // Adds a problem. The library can report the same one in more than one
    // update, so a second one does nothing. Gives true for a new one.
    add(problem) {
        const key = JSON.stringify([problem.file, problem.line, problem.column, problem.text]);
        if (this.#problems.has(key)) {
            return false;
        }
        this.#problems.set(key, problem);
        return true;
    }

    // The problems, with the errors first, then by their place. The HTML file
    // comes before the CSS file.
    get all() {
        return [...this.#problems.values()].sort(
            (a, b) =>
                b.isError - a.isError ||
                b.file.endsWith(".html") - a.file.endsWith(".html") ||
                a.file.localeCompare(b.file) ||
                a.line - b.line ||
                a.column - b.column,
        );
    }
}
