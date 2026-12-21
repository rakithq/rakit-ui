#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/error.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {

// The token types of CSS Syntax Module Level 3, section 4. Comments make no
// token.
enum class TokenType : std::uint8_t {
    ident,
    function,
    at_keyword,
    hash,
    string,
    bad_string,
    url,
    bad_url,
    delim,
    number,
    percentage,
    dimension,
    whitespace,
    cdo,
    cdc,
    colon,
    semicolon,
    comma,
    open_square,
    close_square,
    open_paren,
    close_paren,
    open_curly,
    close_curly,
    // Not a token of CSS Syntax: the result of a math function that is a
    // length with a percentage. resolve_math() makes it.
    math_length,
};

struct Token {
    TokenType type;
    // For a hash: true when its name is a valid identifier, so that it can be
    // an id selector.
    bool hash_is_id;
    // True for the result of a math function, which has other rules than a
    // number of the author: it goes into the range of the property, and 0 is
    // not a length.
    bool computed = false;
    // All characters of the token in the source.
    std::string_view text;
    // The name of an ident, a function (with no '('), an at-keyword (with no
    // '@') or a hash (with no '#'); the content of a string or url; the unit
    // of a dimension; the character of a delim.
    std::string_view value;
    // The value of a number, percentage or dimension. For a math_length, the
    // index of its length in ValueContext::math_lengths.
    double number;
    // The place of the first character in the source file.
    SourcePosition position;
};

// Breaks CSS text into tokens. Each token refers to `source` or to
// `decoded`, so both must live as long as the tokens. `start` is the place of
// the first character in the file. When `exact_positions` is false, the text
// is not the same as the source, and each token gets `start`. A name or
// string with an escape gets its decoded value in `decoded`: the caller
// reserves room for twice the size of `source` there, so that the buffer
// never moves. A string keeps its escapes: no property reads strings yet.
// Gives Error::out_of_memory when the host has no memory.
std::expected<void, Error> tokenize_css(std::string_view source, SourcePosition start,
                                        bool exact_positions, Array<char>& decoded,
                                        Array<Token>& out) noexcept;

// The index after the token that closes the block or function at `open`:
// tokens[open] is a function, '(', '[' or '{'. A block that the text does not
// close ends at the end of `tokens`.
std::size_t block_end(std::span<const Token> tokens, std::size_t open) noexcept;

// True for a function, '(', '[' or '{': a token that starts a block.
bool opens_block(TokenType type) noexcept;

// True when `token` is an ident equal to `lower` in any ASCII case.
bool is_ident(const Token& token, std::string_view lower) noexcept;

// `tokens` with no white space at the start and the end.
std::span<const Token> trim_white_space(std::span<const Token> tokens) noexcept;

// Writes the text of tokens for a message or for a computed value: each
// token as in the source, white space as one space, with no white space at
// the start and the end.
template <class Writer> void write_tokens(std::span<const Token> tokens, Writer& writer) noexcept {
    for (const Token& token : trim_white_space(tokens)) {
        writer.append(token.type == TokenType::whitespace ? std::string_view(" ") : token.text);
    }
}

} // namespace rakit::ui
