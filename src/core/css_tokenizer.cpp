#include "core/css_tokenizer.hpp"

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/error.hpp"
#include "core/source_cursor.hpp"
#include "core/utf8.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {
namespace {

// A name code point (CSS Syntax 3, section 4.2): a letter, a digit, '-',
// '_', or a code point that is not ASCII. Each byte of a UTF-8 form that is
// not ASCII is 0x80 or more, so one byte test is enough.
bool is_name_start(char character) noexcept {
    constexpr unsigned char first_non_ascii = 0x80;
    return is_ascii_alpha(character) || character == '_' ||
           static_cast<unsigned char>(character) >= first_non_ascii;
}

bool is_name_char(char character) noexcept {
    return is_name_start(character) || is_ascii_digit(character) || character == '-';
}

class Tokenizer {
  public:
    Tokenizer(std::string_view source, SourcePosition start, bool exact_positions,
              Array<char>& decoded, Array<Token>& out) noexcept
        : source_(source), cursor_(source, start), start_(start), exact_positions_(exact_positions),
          decoded_(&decoded), out_(&out) {}

    std::expected<void, Error> run() noexcept {
        while (true) {
            skip_comments();
            if (cursor_.at_end()) {
                return {};
            }
            const std::size_t first = offset();
            const SourcePosition position = this->position();
            Token token = next();
            token.text = source_.substr(first, offset() - first);
            token.position = position;
            if (const std::expected<void, Error> added = out_->push_back(token); !added) {
                return added;
            }
        }
    }

  private:
    [[nodiscard]] std::size_t offset() const noexcept {
        return source_.size() - cursor_.rest().size();
    }

    [[nodiscard]] SourcePosition position() const noexcept {
        return exact_positions_ ? cursor_.position() : start_;
    }

    // The character `ahead` places after the next one, or '\0'.
    [[nodiscard]] char peek(std::size_t ahead = 0) const noexcept {
        const std::string_view rest = cursor_.rest();
        return ahead < rest.size() ? rest[ahead] : '\0';
    }

    void skip_comments() noexcept {
        while (cursor_.consume("/*")) {
            while (!cursor_.at_end() && !cursor_.consume("*/")) {
                cursor_.advance();
            }
        }
    }

    // A backslash that starts an escape: a newline after it does not.
    [[nodiscard]] bool starts_escape(std::size_t ahead = 0) const noexcept {
        return peek(ahead) == '\\' && peek(ahead + 1) != '\n';
    }

    [[nodiscard]] bool starts_ident(std::size_t ahead = 0) const noexcept {
        const char first = peek(ahead);
        if (first == '-') {
            return is_name_start(peek(ahead + 1)) || peek(ahead + 1) == '-' ||
                   starts_escape(ahead + 1);
        }
        return is_name_start(first) || starts_escape(ahead);
    }

    [[nodiscard]] bool starts_number() const noexcept {
        std::size_t ahead = 0;
        if (peek() == '+' || peek() == '-') {
            ahead = 1;
        }
        if (is_ascii_digit(peek(ahead))) {
            return true;
        }
        return peek(ahead) == '.' && is_ascii_digit(peek(ahead + 1));
    }

    // Moves past an escape. decode() reads it again for the value.
    void consume_escape() noexcept {
        escaped_ = true;
        cursor_.advance();
        if (cursor_.at_end()) {
            return;
        }
        if (is_hex_digit(peek())) {
            constexpr int max_hex_digits = 6;
            for (int digits = 0; digits < max_hex_digits && is_hex_digit(peek()); ++digits) {
                cursor_.advance();
            }
            if (is_white_space(peek())) {
                cursor_.advance();
            }
            return;
        }
        cursor_.advance(cursor_.code_point().size());
    }

    std::string_view consume_name() noexcept {
        const std::size_t first = offset();
        escaped_ = false;
        while (!cursor_.at_end()) {
            if (is_name_char(peek())) {
                cursor_.advance();
            } else if (starts_escape()) {
                consume_escape();
            } else {
                break;
            }
        }
        return value_of(source_.substr(first, offset() - first));
    }

    // The value of the text of a name: the text itself, or its decoded copy
    // when it has an escape.
    std::string_view value_of(std::string_view text) noexcept {
        return escaped_ ? decode(text) : text;
    }

    void put(char byte) noexcept { decoded_->push_back_within_capacity(byte); }

    // Writes `text` with each escape changed to its code point (CSS Syntax 3,
    // section 4.3.7) into the decoded buffer, and gives the copy. The caller
    // reserved room for twice the source, which is more than any decoded
    // text needs.
    std::string_view decode(std::string_view text) noexcept {
        constexpr char32_t replacement_character = 0xFFFD;
        constexpr std::uint32_t hex_base = 16;
        constexpr int max_hex_digits = 6;
        const std::size_t first = decoded_->size();
        std::size_t index = 0;
        while (index < text.size()) {
            if (text[index] != '\\') {
                put(text[index++]);
                continue;
            }
            ++index;
            if (index == text.size()) {
                // A backslash at the end of the file stands for nothing.
                break;
            }
            if (!is_hex_digit(text[index])) {
                const std::size_t length = utf8_form_length(text, index);
                for (std::size_t byte = 0; byte < length; ++byte) {
                    put(text[index + byte]);
                }
                index += length;
                continue;
            }
            char32_t code_point = 0;
            for (int digits = 0;
                 digits < max_hex_digits && index < text.size() && is_hex_digit(text[index]);
                 ++digits) {
                code_point = (code_point * hex_base) + hex_digit_value(text[index++]);
            }
            // One white space after the digits ends the escape; CR LF counts
            // as one.
            if (index < text.size() && is_white_space(text[index])) {
                index += text.substr(index).starts_with("\r\n") ? std::size_t{2} : std::size_t{1};
            }
            if (code_point == 0 || code_point > max_code_point ||
                (code_point >= first_surrogate && code_point <= last_surrogate)) {
                code_point = replacement_character;
            }
            encode_utf8(code_point, [this](char byte) noexcept { put(byte); });
        }
        return {decoded_->data() + first, decoded_->size() - first};
    }

    double consume_digits(double value, double& scale) noexcept {
        constexpr double base = 10.0;
        while (is_ascii_digit(peek())) {
            const auto digit = static_cast<double>(peek() - '0');
            if (scale == 0.0) {
                value = (value * base) + digit;
            } else {
                scale /= base;
                value += digit * scale;
            }
            cursor_.advance();
        }
        return value;
    }

    // Reads a number (section 4.3.12). A value too large for a double is
    // infinite, which each property rejects.
    double consume_number() noexcept {
        double sign = 1.0;
        if (peek() == '+' || peek() == '-') {
            sign = peek() == '-' ? -1.0 : 1.0;
            cursor_.advance();
        }
        double scale = 0.0;
        double value = consume_digits(0.0, scale);
        if (peek() == '.' && is_ascii_digit(peek(1))) {
            cursor_.advance();
            scale = 1.0;
            value = consume_digits(value, scale);
        }
        const bool exponent_sign = peek(1) == '+' || peek(1) == '-';
        if ((peek() == 'e' || peek() == 'E') && is_ascii_digit(peek(exponent_sign ? 2 : 1))) {
            cursor_.advance();
            double exponent_sign_value = 1.0;
            if (exponent_sign) {
                exponent_sign_value = peek() == '-' ? -1.0 : 1.0;
                cursor_.advance();
            }
            double no_scale = 0.0;
            // A larger exponent changes nothing more: the value is already 0
            // or infinite.
            constexpr double max_exponent = 400.0;
            double exponent = consume_digits(0.0, no_scale);
            exponent = exponent > max_exponent ? max_exponent : exponent;
            constexpr double base = 10.0;
            for (int step = 0; step < static_cast<int>(exponent); ++step) {
                value = exponent_sign_value > 0.0 ? value * base : value / base;
            }
        }
        return sign * value;
    }

    Token consume_numeric() noexcept {
        Token token{};
        token.number = consume_number();
        if (starts_ident()) {
            token.type = TokenType::dimension;
            token.value = consume_name();
        } else if (cursor_.consume("%")) {
            token.type = TokenType::percentage;
        } else {
            token.type = TokenType::number;
        }
        return token;
    }

    Token consume_string(char quote) noexcept {
        cursor_.advance();
        const std::size_t first = offset();
        Token token{};
        token.type = TokenType::string;
        while (!cursor_.at_end() && peek() != quote) {
            if (peek() == '\n') {
                // A newline in a string is a parse error; it ends the string
                // and stays for the next token.
                token.type = TokenType::bad_string;
                token.value = source_.substr(first, offset() - first);
                return token;
            }
            if (peek() == '\\') {
                // An escape, a backslash before a newline or a backslash at
                // the end of the file. No property reads a string yet, so
                // its value keeps the escapes as they are.
                consume_escape();
                continue;
            }
            cursor_.advance(cursor_.code_point().size());
        }
        token.value = source_.substr(first, offset() - first);
        cursor_.consume(std::string_view(&quote, 1));
        return token;
    }

    // Reads a url( token with no quotes (section 4.3.6). The cursor is after
    // the '('.
    Token consume_url() noexcept {
        Token token{};
        token.type = TokenType::url;
        while (is_white_space(peek())) {
            cursor_.advance();
        }
        const std::size_t first = offset();
        std::size_t last = first;
        while (!cursor_.at_end() && peek() != ')') {
            const char character = peek();
            if (is_white_space(character)) {
                cursor_.advance();
                continue;
            }
            if (last != offset() || character == '"' || character == '\'' || character == '(' ||
                (character == '\\' && !starts_escape())) {
                token.type = TokenType::bad_url;
            }
            if (starts_escape()) {
                consume_escape();
            } else {
                cursor_.advance(cursor_.code_point().size());
            }
            last = offset();
        }
        if (token.type == TokenType::bad_url) {
            // Skip to the end of the bad url, so that the rest of the text
            // reads as before.
            while (!cursor_.at_end() && !cursor_.consume(")")) {
                cursor_.advance(cursor_.code_point().size());
            }
            return token;
        }
        token.value = source_.substr(first, last - first);
        cursor_.consume(")");
        return token;
    }

    Token consume_ident_like() noexcept {
        Token token{};
        token.value = consume_name();
        if (!cursor_.consume("(")) {
            token.type = TokenType::ident;
            return token;
        }
        std::size_t ahead = 0;
        while (is_white_space(peek(ahead))) {
            ++ahead;
        }
        if (equals_ignoring_ascii_case(token.value, "url") && peek(ahead) != '"' &&
            peek(ahead) != '\'') {
            return consume_url();
        }
        token.type = TokenType::function;
        return token;
    }

    Token single(TokenType type) noexcept {
        cursor_.advance();
        Token token{};
        token.type = type;
        return token;
    }

    Token delim() noexcept {
        Token token{};
        token.type = TokenType::delim;
        token.value = cursor_.code_point();
        cursor_.advance(token.value.size());
        return token;
    }

    Token next() noexcept {
        const char character = peek();
        if (is_white_space(character)) {
            while (is_white_space(peek())) {
                cursor_.advance();
            }
            Token token{};
            token.type = TokenType::whitespace;
            return token;
        }
        switch (character) {
        case '"':
        case '\'':
            return consume_string(character);
        case '#':
            if (is_name_char(peek(1)) || starts_escape(1)) {
                cursor_.advance();
                Token token{};
                token.type = TokenType::hash;
                token.hash_is_id = starts_ident();
                token.value = consume_name();
                return token;
            }
            return delim();
        case '(':
            return single(TokenType::open_paren);
        case ')':
            return single(TokenType::close_paren);
        case '[':
            return single(TokenType::open_square);
        case ']':
            return single(TokenType::close_square);
        case '{':
            return single(TokenType::open_curly);
        case '}':
            return single(TokenType::close_curly);
        case ',':
            return single(TokenType::comma);
        case ':':
            return single(TokenType::colon);
        case ';':
            return single(TokenType::semicolon);
        case '+':
        case '.':
            return starts_number() ? consume_numeric() : delim();
        case '-':
            if (starts_number()) {
                return consume_numeric();
            }
            if (cursor_.rest().starts_with("-->")) {
                cursor_.advance(3);
                Token token{};
                token.type = TokenType::cdc;
                return token;
            }
            return starts_ident() ? consume_ident_like() : delim();
        case '<':
            if (cursor_.rest().starts_with("<!--")) {
                cursor_.advance(4);
                Token token{};
                token.type = TokenType::cdo;
                return token;
            }
            return delim();
        case '@':
            if (starts_ident(1)) {
                cursor_.advance();
                Token token{};
                token.type = TokenType::at_keyword;
                token.value = consume_name();
                return token;
            }
            return delim();
        case '\\':
            return starts_escape() ? consume_ident_like() : delim();
        default:
            break;
        }
        if (is_ascii_digit(character)) {
            return consume_numeric();
        }
        if (is_name_start(character)) {
            return consume_ident_like();
        }
        return delim();
    }

    std::string_view source_;
    SourceCursor cursor_;
    SourcePosition start_;
    bool exact_positions_;
    Array<char>* decoded_;
    Array<Token>* out_;
    // True when the text of the current token has an escape.
    bool escaped_ = false;
};

TokenType closing_type(TokenType open) noexcept {
    switch (open) {
    case TokenType::open_square:
        return TokenType::close_square;
    case TokenType::open_curly:
        return TokenType::close_curly;
    default:
        return TokenType::close_paren;
    }
}

} // namespace

std::expected<void, Error> tokenize_css(std::string_view source, SourcePosition start,
                                        bool exact_positions, Array<char>& decoded,
                                        Array<Token>& out) noexcept {
    return Tokenizer(source, start, exact_positions, decoded, out).run();
}

bool opens_block(TokenType type) noexcept {
    return type == TokenType::function || type == TokenType::open_paren ||
           type == TokenType::open_square || type == TokenType::open_curly;
}

bool is_ident(const Token& token, std::string_view lower) noexcept {
    return token.type == TokenType::ident && equals_ignoring_ascii_case(token.value, lower);
}

std::span<const Token> trim_white_space(std::span<const Token> tokens) noexcept {
    while (!tokens.empty() && tokens.front().type == TokenType::whitespace) {
        tokens = tokens.subspan(1);
    }
    while (!tokens.empty() && tokens.back().type == TokenType::whitespace) {
        tokens = tokens.first(tokens.size() - 1);
    }
    return tokens;
}

std::size_t block_end(std::span<const Token> tokens, std::size_t open) noexcept {
    // The closing types of the blocks that are open, innermost last. Blocks
    // deeper than the stack still end at the right token, because each
    // close of the wrong type is skipped.
    constexpr std::size_t max_depth = 64;
    std::array<TokenType, max_depth> stack_storage{};
    const std::span<TokenType> stack(stack_storage);
    std::size_t depth = 0;
    std::size_t overflow = 0;
    stack[depth++] = closing_type(tokens[open].type);
    for (std::size_t index = open + 1; index < tokens.size(); ++index) {
        const TokenType type = tokens[index].type;
        if (opens_block(type)) {
            if (depth < max_depth) {
                stack[depth++] = closing_type(type);
            } else {
                ++overflow;
            }
        } else if (overflow == 0 && type == stack[depth - 1]) {
            if (--depth == 0) {
                return index + 1;
            }
        } else if (overflow != 0 &&
                   (type == TokenType::close_paren || type == TokenType::close_square ||
                    type == TokenType::close_curly)) {
            --overflow;
        }
    }
    return tokens.size();
}

} // namespace rakit::ui
