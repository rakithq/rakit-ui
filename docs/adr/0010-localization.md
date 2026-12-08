# 10. Localization with a host lookup function

Status: accepted (2026-12-08).

## Context

A game has its own translation tools, and the UI must show their texts
(spec stories 41 and 74). A UI author writes `data-l10n="key"` on an
element; the engine gives the text of the key in the current language, and
changes the language at run time. The library has no global state, makes no
allocation in a frame with no changes, and calls host functions only during
a call from the host (c-api-rules.md, rules 6 and 7). Milestone 1 shows
Latin text only.

## Decision

1. The host gives a lookup function in the context description: the last
   field, `localization`, of `rkui_context_desc`, a frozen struct with
   `user_data` and `lookup`. The function gets the key and the language and
   writes a pointer to the text and its length. `RKUI_OK` means that it has
   a text; any other result means that the key is missing. The text must stay
   valid until the next call, the same rule as a text result of a host
   function in a binding. The library copies it at once.
2. `rkui_set_language` sets the language: 1 to 64 bytes in a fixed buffer
   of the context, so a change does not allocate. The library does not read
   or check the bytes; the docs and the sample use BCP 47 tags. There is no
   language in the context description: before the first call, the lookup
   gets an empty language, which tells the host to use its default. The
   change shows at the next `rkui_update`. The same language again also gets
   all texts again, so a host can reload its translations.
3. data-l10n is a part of the bind step. The text replaces all children of
   the element, as textContent does, in the same way as the text of
   `rkui_element_set_text`. So a language change binds each document again,
   the text nodes change, and the layout of the text changes in the same
   update. Child elements of an element with data-l10n give a warning at the
   load.
4. The library reads the key from the attribute after the bindings and the
   changes from code. So a key can have `{{ }}` parts (`level.{{level}}`),
   and `rkui_element_set_attribute` can change the key. A text from
   `rkui_element_set_text` wins over data-l10n, because a change from code
   wins over the bindings. data-l10n works in data-for copies and in
   templates. It has no effect on an input element.
5. Without a lookup function, an element shows its key. A key that the
   lookup function does not find also shows the key, with one warning at the
   data-l10n attribute, until the key has a text again. The data-for copies
   of one attribute share that warning, as for other bindings, so it names
   only the first missing key of them. A key from code gets
   no warning, because a diagnostic is for the author of the file. A text
   that is not valid UTF-8 shows U+FFFD for each bad byte, with a warning.
6. The library has no cache. It calls the lookup once for each element with
   data-l10n at each bind of its document: the load, a change of the models
   or of the element, a language change and a hot reload. A frame with no
   changes never calls it, except in a document whose expressions call a
   host function, which binds at each update. A fallback language is a
   choice of the host, in its lookup function.
7. Not in milestone 1: arguments in a text (`"Volume: {0}"`; an author puts
   a `{{ }}` binding next to the text), translated attributes (a host
   function in `{{ }}` can do it), and `lang`, `dir` or `:lang()`.

## Consequences

- A host can use any translation tool: the library needs only one function.
- The bind step and its tests cover data-l10n, so a language change uses
  the same code as a change of a model value.
- A document whose expressions call host functions binds at each update, so
  it calls the lookup at each update too.
- A text with a value inside it, in another word order for each language,
  needs arguments. A later milestone can add them.
