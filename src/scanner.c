#include "tree_sitter/array.h"
#include "tree_sitter/parser.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum TokenType {
    NEWLINE,
    INDENT,
    DEDENT,
    STRING_START,
    STRING_CONTENT,
    ESCAPE_INTERPOLATION,
    STRING_END,
    COMMENT,
    CLOSE_PAREN,
    CLOSE_BRACKET,
    CLOSE_BRACE,
    EXCEPT,
    LINE_CONTINUATION,
    FORMAT_COLON,
    ALLOW_WC_DEF,
    ALLOW_WC_INTERP,
    DISALLOW_WC,
    WILDCARD_DEF_OPEN,
    WILDCARD_INTERP_OPEN,
    IN_DIRECTIVE_PARAMETERS,
    PYTHON_BODY_START,
    PYTHON_ANNOTATION
};

typedef enum { NONE, DEFINITION, INTERPOLATION } AllowWildcard;

typedef enum {
    SingleQuote = 1 << 0,
    DoubleQuote = 1 << 1,
    BackQuote = 1 << 2,
    Raw = 1 << 3,
    Format = 1 << 4,
    Triple = 1 << 5,
    Bytes = 1 << 6,
    Template = 1 << 7,
} Flags;

#define MAX_SKIPPED_CONTINUATIONS 16

typedef struct {
    char flags;
} Delimiter;

static inline Delimiter new_delimiter() { return (Delimiter){0}; }

static inline bool is_format(Delimiter *delimiter) { return delimiter->flags & Format; }

static inline bool is_raw(Delimiter *delimiter) { return delimiter->flags & Raw; }

static inline bool is_triple(Delimiter *delimiter) { return delimiter->flags & Triple; }

static inline bool is_bytes(Delimiter *delimiter) { return delimiter->flags & Bytes; }

static inline bool is_template(Delimiter *delimiter) { return delimiter->flags & Template; }

static inline int32_t end_character(Delimiter *delimiter) {
    if (delimiter->flags & SingleQuote) {
        return '\'';
    }
    if (delimiter->flags & DoubleQuote) {
        return '"';
    }
    if (delimiter->flags & BackQuote) {
        return '`';
    }
    return 0;
}

static inline void set_format(Delimiter *delimiter) { delimiter->flags |= Format; }

static inline void set_raw(Delimiter *delimiter) { delimiter->flags |= Raw; }

static inline void set_triple(Delimiter *delimiter) { delimiter->flags |= Triple; }

static inline void set_bytes(Delimiter *delimiter) { delimiter->flags |= Bytes; }

static inline void set_template(Delimiter *delimiter) { delimiter->flags |= (Template | Format); }

static inline void set_end_character(Delimiter *delimiter, int32_t character) {
    switch (character) {
        case '\'':
            delimiter->flags |= SingleQuote;
            break;
        case '"':
            delimiter->flags |= DoubleQuote;
            break;
        case '`':
            delimiter->flags |= BackQuote;
            break;
        default:
            assert(false);
    }
}

typedef struct {
    Array(uint16_t) indents;
    Array(Delimiter) delimiters;
    AllowWildcard allow_wc;
    bool inside_interpolated_string;
    // Set from the colon of a `run:` or `on...:` body until it is indented or ends on its line.
    bool python_body_pending;
    // The number of indents inside that body, or 0 outside one.
    uint16_t python_body_depth;
} Scanner;


static inline bool is_name_start(int32_t c) {
    return c == '_' || c > 127 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static inline bool is_name_char(int32_t c) { return is_name_start(c) || (c >= '0' && c <= '9'); }

static void skip_blanks(TSLexer *lexer) {
    while (lexer->lookahead == ' ' || lexer->lookahead == '\t') {
        lexer->advance(lexer, false);
    }
}

static bool match_name(TSLexer *lexer) {
    if (!is_name_start(lexer->lookahead)) {
        return false;
    }
    while (is_name_char(lexer->lookahead)) {
        lexer->advance(lexer, false);
    }
    return true;
}

// The text up to where a match gives up is emitted as string content, so none
// of the matchers may step over a brace, a backslash, a line end or the quote
// that closes the string. ~keep
static bool match_subscript(TSLexer *lexer, Delimiter *delimiter) {
    uint32_t depth = 0;
    do {
        int32_t c = lexer->lookahead;
        if (c == '[') {
            depth++;
        } else if (c == ']') {
            depth--;
        } else if (c == 0 || c == '{' || c == '}' || c == '\\' || c == '\n' || c == '\r' ||
                   (c == end_character(delimiter) && !is_triple(delimiter))) {
            return false;
        } else if (c == end_character(delimiter)) {
            // Stop at a second quote: it may be the closing triple.
            lexer->advance(lexer, false);
            if (lexer->lookahead == end_character(delimiter)) {
                return false;
            }
            continue;
        }
        lexer->advance(lexer, false);
    } while (depth > 0);
    return true;
}

// `{name}` or `{name,constraint}`, as in Snakemake's wildcard regex.
static bool match_wc_definition(TSLexer *lexer) {
    skip_blanks(lexer);
    if (!match_name(lexer)) {
        return false;
    }
    skip_blanks(lexer);
    return lexer->lookahead == ',' || lexer->lookahead == '}';
}

// A name with attributes and subscripts and an optional format specification.
// Format fields keep their blanks, so `{ x }` is not a placeholder.
static bool match_wc_interpolation(TSLexer *lexer, Delimiter *delimiter) {
    if (!match_name(lexer)) {
        return false;
    }
    for (;;) {
        if (lexer->lookahead == '.') {
            lexer->advance(lexer, false);
            if (!match_name(lexer)) {
                return false;
            }
        } else if (lexer->lookahead == '[') {
            if (!match_subscript(lexer, delimiter)) {
                return false;
            }
        } else {
            break;
        }
    }
    return lexer->lookahead == ':' || lexer->lookahead == '}';
}

// Opening bracket for wildcard interpolation
static bool parse_wc_interp_open(TSLexer *lexer, Delimiter *delimiter, bool has_content) {
    // Encountered '{' as next symbol and a wildcard interpolation is allowed
    lexer->mark_end(lexer);
    if (has_content) {
        lexer->result_symbol = STRING_CONTENT;
        return true;
    }
    lexer->advance(lexer, false);
    if (lexer->lookahead == '{') {
        // Double {{ -> escaped.
        lexer->advance(lexer, false);
        lexer->mark_end(lexer);
        lexer->result_symbol = STRING_CONTENT;
        return true;
    }
    // The open token is zero-width: the end was marked before the brace.
    lexer->result_symbol = WILDCARD_INTERP_OPEN;
    if (!match_wc_interpolation(lexer, delimiter)) {
        lexer->mark_end(lexer);
        lexer->result_symbol = STRING_CONTENT;
    }
    return true;
}

// Opening bracket for wildcard definition
static bool parse_wc_def_open(TSLexer *lexer, bool has_content) {
    // Encountered '{' as next symbol and a wildcard definition is allowed
    // Consume additional { - only the last one opens a wildcard.
    lexer->mark_end(lexer);
    lexer->advance(lexer, false);
    while (lexer->lookahead == '{') {
        lexer->mark_end(lexer);
        lexer->advance(lexer, false);
        has_content = true;
    }
    if (has_content) {
        lexer->result_symbol = STRING_CONTENT;
    } else if (match_wc_definition(lexer)) {
        lexer->result_symbol = WILDCARD_DEF_OPEN;
    } else {
        // Not a wildcard, e.g. `{}`, `{0}` or `{sample.id}`: plain text.
        lexer->mark_end(lexer);
        lexer->result_symbol = STRING_CONTENT;
    }
    return true;
}

static inline void advance(TSLexer *lexer) { lexer->advance(lexer, false); }

static inline void skip(TSLexer *lexer) { lexer->advance(lexer, true); }

// The words that otherwise start a Snakemake construct.
static const char *const CONSTRUCT_WORDS[] = {
    "checkpoint",   "conda",     "configfile", "container",       "containerized", "envvars",   "include",
    "inputflags",   "localrules", "module",    "onerror",         "onstart",       "onsuccess", "outputflags",
    "pathvars",     "pepfile",   "pepschema",  "report",          "resource_scopes", "rule",    "ruleorder",
    "scattergather", "singularity", "storage", "subworkflow",     "use",           "wildcard_constraints",
    "workdir",
};

#define MAX_WORD 24

static void skip_string(TSLexer *lexer) {
    int32_t quote = lexer->lookahead;
    uint32_t opening = 0;
    while (lexer->lookahead == quote && opening < 3) {
        advance(lexer);
        opening++;
    }
    if (opening == 2) {
        return;
    }
    uint32_t closing = 0;
    while (!lexer->eof(lexer) && closing < opening && (opening == 3 || lexer->lookahead != '\n')) {
        if (lexer->lookahead == quote) {
            closing++;
        } else {
            closing = 0;
            if (lexer->lookahead == '\\') {
                advance(lexer);
            }
        }
        advance(lexer);
    }
}

// Whether the line reads as `word: type` or `word: type = value`, `consumed` being the start of the word that has
// been read already. A list of values, as in `include: "a", "b"`, is not an annotation.
static bool match_annotation(TSLexer *lexer, const char *consumed, size_t length) {
    char word[MAX_WORD];
    memcpy(word, consumed, length);
    while (is_name_char(lexer->lookahead)) {
        if (length + 1 >= MAX_WORD || lexer->lookahead > 127) {
            return false;
        }
        word[length++] = (char)lexer->lookahead;
        advance(lexer);
    }
    word[length] = '\0';

    bool found = false;
    for (size_t i = 0; i < sizeof(CONSTRUCT_WORDS) / sizeof(CONSTRUCT_WORDS[0]); i++) {
        found = found || strcmp(word, CONSTRUCT_WORDS[i]) == 0;
    }
    if (!found) {
        return false;
    }
    skip_blanks(lexer);
    if (lexer->lookahead != ':') {
        return false;
    }
    advance(lexer);
    if (lexer->lookahead == '=') {
        return false;
    }
    skip_blanks(lexer);
    // The type may start on a continued line.
    while (lexer->lookahead == '\\') {
        advance(lexer);
        if (lexer->lookahead == '\r') {
            advance(lexer);
        }
        if (lexer->lookahead != '\n') {
            return false;
        }
        advance(lexer);
        skip_blanks(lexer);
    }
    if (lexer->lookahead == '#' || lexer->lookahead == '\n' || lexer->lookahead == '\r' || lexer->eof(lexer)) {
        return false;
    }

    uint32_t depth = 0;
    while (!lexer->eof(lexer)) {
        int32_t c = lexer->lookahead;
        if (c == '\'' || c == '"') {
            skip_string(lexer);
            continue;
        }
        if (depth == 0) {
            if (c == ',') {
                return false;
            }
            if (c == '=' || c == ';' || c == '#' || c == '\n') {
                break;
            }
        }
        if (c == '(' || c == '[' || c == '{') {
            depth++;
        } else if ((c == ')' || c == ']' || c == '}') && depth > 0) {
            depth--;
        } else if (c == '\\') {
            advance(lexer);
            if (lexer->lookahead == '\r') {
                advance(lexer);
            }
        }
        advance(lexer);
    }
    return true;
}

bool tree_sitter_snakemake_external_scanner_scan(void *payload, TSLexer *lexer, const bool *valid_symbols) {
    Scanner *scanner = (Scanner *)payload;

    bool error_recovery_mode = valid_symbols[STRING_CONTENT] && valid_symbols[INDENT];
    bool within_brackets = valid_symbols[CLOSE_BRACE] || valid_symbols[CLOSE_PAREN] || valid_symbols[CLOSE_BRACKET];
    // directive parameters behave as if they were bracketed.
    // IN_DIRECTIVE_PARAMETERS is a sentinel token that is valid only within
    // directive_parameters 
    within_brackets = within_brackets || valid_symbols[IN_DIRECTIVE_PARAMETERS];

    // Set flag if and which wildcards are allowed. Affects string parsing.
    if (valid_symbols[ALLOW_WC_DEF]) {
        scanner->allow_wc = DEFINITION;
        lexer->result_symbol = ALLOW_WC_DEF;
        if (!error_recovery_mode) {
            return true;
        }
    }
    if (valid_symbols[ALLOW_WC_INTERP]) {
        scanner->allow_wc = INTERPOLATION;
        lexer->result_symbol = ALLOW_WC_INTERP;
        if (!error_recovery_mode) {
            return true;
        }
    }
    if (valid_symbols[DISALLOW_WC]) {
        scanner->allow_wc = NONE;
        lexer->result_symbol = DISALLOW_WC;
        if (!error_recovery_mode) {
            return true;
        }
    }

    if (valid_symbols[PYTHON_BODY_START] && !error_recovery_mode) {
        scanner->python_body_pending = true;
        lexer->result_symbol = PYTHON_BODY_START;
        return true;
    }

    bool advanced_once = false;
    // Only inside a string: the parse states that accept this token are shared with set literals and
    // other brackets, where `:=` is the walrus operator.
    if (valid_symbols[FORMAT_COLON] && scanner->delimiters.size > 0 && !error_recovery_mode) {
        while (lexer->lookahead == ' ' || lexer->lookahead == '\t') {
            skip(lexer);
        }
        if (lexer->lookahead == ':') {
            advance(lexer);
            lexer->mark_end(lexer);
            lexer->result_symbol = FORMAT_COLON;
            return lexer->lookahead == '=';
        }
    }

    if (valid_symbols[ESCAPE_INTERPOLATION] && scanner->allow_wc == NONE && scanner->delimiters.size > 0 &&
        (lexer->lookahead == '{' || lexer->lookahead == '}') && !error_recovery_mode) {
        Delimiter *delimiter = array_back(&scanner->delimiters);
        if (is_format(delimiter) || is_template(delimiter)) {
            lexer->mark_end(lexer);
            bool is_left_brace = lexer->lookahead == '{';
            advance(lexer);
            advanced_once = true;
            if ((lexer->lookahead == '{' && is_left_brace) || (lexer->lookahead == '}' && !is_left_brace)) {
                advance(lexer);
                lexer->mark_end(lexer);
                lexer->result_symbol = ESCAPE_INTERPOLATION;
                return true;
            }
            return false;
        }
    }

    if (valid_symbols[STRING_CONTENT] && scanner->delimiters.size > 0 && !error_recovery_mode) {
        Delimiter *delimiter = array_back(&scanner->delimiters);
        int32_t end_char = end_character(delimiter);
        bool has_content = advanced_once;
        while (lexer->lookahead) {
            if (advanced_once || lexer->lookahead == '{' || lexer->lookahead == '}') {
                // How brackets are handled depends on two factors:
                // 1. Are we in a format string?
                // 2. Are wildcards allowed?
                if (is_format(delimiter) || is_template(delimiter)) {
                    // Format string: no wildcards allowed
                    lexer->mark_end(lexer);
                    lexer->result_symbol = STRING_CONTENT;
                    return has_content;
                } else if (scanner->allow_wc == INTERPOLATION && lexer->lookahead == '{') {
                    return parse_wc_interp_open(lexer, delimiter, has_content);
                } else if (scanner->allow_wc == DEFINITION && lexer->lookahead == '{') {
                    return parse_wc_def_open(lexer, has_content);
                }
            }
            if (lexer->lookahead == '\\') {
                if (is_raw(delimiter)) {
                    // Step over the backslash.
                    advance(lexer);
                    // Step over any escaped quotes.
                    if (lexer->lookahead == end_character(delimiter) || lexer->lookahead == '\\') {
                        advance(lexer);
                    }
                    // Step over newlines
                    if (lexer->lookahead == '\r') {
                        advance(lexer);
                        if (lexer->lookahead == '\n') {
                            advance(lexer);
                        }
                    } else if (lexer->lookahead == '\n') {
                        advance(lexer);
                    }
                    continue;
                }
                if (is_bytes(delimiter)) {
                    lexer->mark_end(lexer);
                    advance(lexer);
                    if (lexer->lookahead == 'N' || lexer->lookahead == 'u' || lexer->lookahead == 'U') {
                        // In bytes string, \N{...}, \uXXXX and \UXXXXXXXX are
                        // not escape sequences
                        // https://docs.python.org/3/reference/lexical_analysis.html#string-and-bytes-literals
                        advance(lexer);
                    } else {
                        lexer->result_symbol = STRING_CONTENT;
                        return has_content;
                    }
                } else {
                    lexer->mark_end(lexer);
                    lexer->result_symbol = STRING_CONTENT;
                    return has_content;
                }
            } else if (lexer->lookahead == end_char) {
                if (is_triple(delimiter)) {
                    lexer->mark_end(lexer);
                    advance(lexer);
                    if (lexer->lookahead == end_char) {
                        advance(lexer);
                        if (lexer->lookahead == end_char) {
                            if (has_content) {
                                lexer->result_symbol = STRING_CONTENT;
                            } else {
                                advance(lexer);
                                lexer->mark_end(lexer);
                                array_pop(&scanner->delimiters);
                                lexer->result_symbol = STRING_END;
                                scanner->inside_interpolated_string = false;
                            }
                            return true;
                        }
                        lexer->mark_end(lexer);
                        lexer->result_symbol = STRING_CONTENT;
                        return true;
                    }
                    lexer->mark_end(lexer);
                    lexer->result_symbol = STRING_CONTENT;
                    return true;
                }
                if (has_content) {
                    lexer->result_symbol = STRING_CONTENT;
                } else {
                    advance(lexer);
                    array_pop(&scanner->delimiters);
                    lexer->result_symbol = STRING_END;
                    scanner->inside_interpolated_string = false;
                }
                lexer->mark_end(lexer);
                return true;

            } else if (lexer->lookahead == '\n' && has_content && !is_triple(delimiter)) {
                return false;
            }
            advance(lexer);
            has_content = true;
        }
    }

    lexer->mark_end(lexer);

    bool found_end_of_line = false;
    bool line_continuation_at_eof = false;
    bool skipped_extra = false;
    uint32_t skipped_continuations = 0;
    uint16_t indent_length = 0;
    // The indentation of a joined line is the one before its first backslash, unless that is zero.
    uint16_t continued_indent_length = 0;
    int32_t first_comment_indent_length = -1;
    // An indent stands before the first comment of its block, or else at the first code, so that the block holds the
    // comments that open it and no space before them.
    bool indent_marked = false;
    for (;;) {
        if (lexer->lookahead == '\n') {
            found_end_of_line = true;
            indent_length = 0;
            continued_indent_length = 0;
            skip(lexer);
        } else if (lexer->lookahead == ' ') {
            indent_length++;
            skip(lexer);
        } else if (lexer->lookahead == '\r') {
            indent_length = 0;
            skip(lexer);
            // A carriage return with no line feed after it ends the line by itself.
            if (lexer->lookahead != '\n') {
                found_end_of_line = true;
                continued_indent_length = 0;
            }
        } else if (lexer->lookahead == '\f') {
            indent_length = 0;
            skip(lexer);
        } else if (lexer->lookahead == '\t') {
            indent_length += 8;
            skip(lexer);
        } else if (lexer->lookahead == '#' && (valid_symbols[INDENT] || valid_symbols[DEDENT] ||
                                               valid_symbols[NEWLINE] || valid_symbols[EXCEPT])) {
            // If we haven't found an EOL yet,
            // then this is a comment after an expression:
            //   foo = bar # comment
            // Just return, since we don't want to generate an indent/dedent
            // token.
            if (!found_end_of_line) {
                return false;
            }
            if (first_comment_indent_length == -1) {
                first_comment_indent_length = (int32_t)indent_length;
                // A comment indented at least as far as the block blocks a dedent, so when no
                // indent or new line is accepted either, there is no token to find. Reading on
                // would make a long comment block quadratic.
                if (!valid_symbols[INDENT] && !valid_symbols[NEWLINE] && scanner->indents.size > 0 &&
                    indent_length >= *array_back(&scanner->indents)) {
                    return false;
                }
            }
            skipped_extra = true;
            if (!indent_marked && valid_symbols[INDENT] && !error_recovery_mode) {
                lexer->mark_end(lexer);
                indent_marked = true;
            }
            while (lexer->lookahead && lexer->lookahead != '\n' && lexer->lookahead != '\r') {
                skip(lexer);
            }
            skip(lexer);
            indent_length = 0;
        } else if (lexer->lookahead == '\\') {
            // An indent stands before a continuation too, which it would otherwise swallow.
            if (!indent_marked && found_end_of_line && valid_symbols[INDENT] && !error_recovery_mode) {
                lexer->mark_end(lexer);
                indent_marked = true;
            }
            advance(lexer);
            bool carriage_return = lexer->lookahead == '\r';
            if (carriage_return) {
                advance(lexer);
            }
            if (lexer->eof(lexer)) {
                // A line continuation at the end of input has no new line for the
                // `line_continuation` token to match, so return it from here, after any
                // indent, dedent or new line. A comment or line continuation skipped before it
                // would end up inside the token, so leave those to the lexer first.
                line_continuation_at_eof = valid_symbols[LINE_CONTINUATION] && !skipped_extra;
                indent_length = 0;
                found_end_of_line = true;
                break;
            }
            if (lexer->lookahead == '\n' || carriage_return) {
                if (found_end_of_line && continued_indent_length == 0) {
                    continued_indent_length = indent_length;
                }
                // With no layout token to find from here, give up after a few continuations and leave
                // them to the lexer: reading the whole run every time would be quadratic. A short run
                // is still read, so that it doesn't end up inside a block or show up before a string.
                if (++skipped_continuations > MAX_SKIPPED_CONTINUATIONS &&
                    (!found_end_of_line ||
                     (!valid_symbols[NEWLINE] && !valid_symbols[INDENT] && !valid_symbols[DEDENT]))) {
                    return false;
                }
                skipped_extra = true;
                if (lexer->lookahead == '\n') {
                    skip(lexer);
                }
            } else {
                return false;
            }
        } else if (lexer->eof(lexer)) {
            indent_length = 0;
            found_end_of_line = true;
            break;
        } else {
            break;
        }
    }

    if (continued_indent_length > 0) {
        indent_length = continued_indent_length;
    }

    if (found_end_of_line) {
        if (scanner->indents.size > 0) {
            uint16_t current_indent_length = *array_back(&scanner->indents);

            if (valid_symbols[INDENT] && indent_length > current_indent_length) {
                array_push(&scanner->indents, indent_length);
                if (scanner->python_body_pending) {
                    scanner->python_body_pending = false;
                    scanner->python_body_depth = (uint16_t)(scanner->indents.size - 1);
                }
                if (!indent_marked && !error_recovery_mode) {
                    lexer->mark_end(lexer);
                }
                lexer->result_symbol = INDENT;
                return true;
            }

            if (valid_symbols[DEDENT] &&
                indent_length < current_indent_length && !scanner->inside_interpolated_string &&

                // Wait to create a dedent token until we've consumed any
                // comments
                // whose indentation matches the current block.
                first_comment_indent_length < (int32_t)current_indent_length) {
                array_pop(&scanner->indents);
                if (scanner->indents.size <= scanner->python_body_depth) {
                    scanner->python_body_depth = 0;
                }
                lexer->result_symbol = DEDENT;
                return true;
            }
        }

        if (valid_symbols[NEWLINE] && !error_recovery_mode) {
            scanner->python_body_pending = false;
            lexer->result_symbol = NEWLINE;
            return true;
        }
    }

    if (line_continuation_at_eof) {
        lexer->mark_end(lexer);
        lexer->result_symbol = LINE_CONTINUATION;
        return true;
    }

    bool may_be_annotation = valid_symbols[PYTHON_ANNOTATION] && !error_recovery_mode &&
                             (scanner->python_body_pending || scanner->python_body_depth > 0);

    if (first_comment_indent_length == -1 && valid_symbols[STRING_START]) {
        Delimiter delimiter = new_delimiter();
        // The letters read as a string prefix, which may instead start a directive name.
        char prefix[4];
        size_t prefix_length = 0;

        bool has_flags = false;
        while (lexer->lookahead) {
            if (lexer->lookahead == 'f' || lexer->lookahead == 'F') {
                set_format(&delimiter);
            } else if (lexer->lookahead == 'r' || lexer->lookahead == 'R') {
                set_raw(&delimiter);
            } else if (lexer->lookahead == 'b' || lexer->lookahead == 'B') {
                set_bytes(&delimiter);
            } else if (lexer->lookahead == 't' || lexer->lookahead == 'T') {
                set_template(&delimiter);
            } else if (lexer->lookahead != 'u' && lexer->lookahead != 'U') {
                break;
            }
            has_flags = true;
            if (prefix_length < sizeof(prefix)) {
                prefix[prefix_length++] = (char)lexer->lookahead;
            }
            advance(lexer);
        }

        if (lexer->lookahead == '`') {
            set_end_character(&delimiter, '`');
            advance(lexer);
            lexer->mark_end(lexer);
        } else if (lexer->lookahead == '\'') {
            set_end_character(&delimiter, '\'');
            advance(lexer);
            lexer->mark_end(lexer);
            if (lexer->lookahead == '\'') {
                advance(lexer);
                if (lexer->lookahead == '\'') {
                    advance(lexer);
                    lexer->mark_end(lexer);
                    set_triple(&delimiter);
                }
            }
        } else if (lexer->lookahead == '"') {
            set_end_character(&delimiter, '"');
            advance(lexer);
            lexer->mark_end(lexer);
            if (lexer->lookahead == '"') {
                advance(lexer);
                if (lexer->lookahead == '"') {
                    advance(lexer);
                    lexer->mark_end(lexer);
                    set_triple(&delimiter);
                }
            }
        }

        if (end_character(&delimiter)) {
            array_push(&scanner->delimiters, delimiter);
            lexer->result_symbol = STRING_START;
            scanner->inside_interpolated_string = is_format(&delimiter) || is_template(&delimiter);
            return true;
        }
        if (may_be_annotation && prefix_length < sizeof(prefix) && match_annotation(lexer, prefix, prefix_length)) {
            lexer->result_symbol = PYTHON_ANNOTATION;
            return true;
        }
        if (has_flags) {
            return false;
        }
    }

    return false;
}

unsigned tree_sitter_snakemake_external_scanner_serialize(void *payload, char *buffer) {
    Scanner *scanner = (Scanner *)payload;

    size_t size = 0;

    buffer[size++] = (char)scanner->allow_wc;
    buffer[size++] = (char)scanner->inside_interpolated_string;
    buffer[size++] = (char)scanner->python_body_pending;
    buffer[size++] = (char)(scanner->python_body_depth & 0xFF);
    buffer[size++] = (char)(scanner->python_body_depth >> 8);

    size_t delimiter_count = scanner->delimiters.size;
    if (delimiter_count > UINT8_MAX) {
        delimiter_count = UINT8_MAX;
    }
    buffer[size++] = (char)delimiter_count;

    if (delimiter_count > 0) {
        memcpy(&buffer[size], scanner->delimiters.contents, delimiter_count);
    }
    size += delimiter_count;

    uint32_t iter = 1;
    // Two bytes are written per iteration, so the guard must reserve two.
    // `size < BUFFER_SIZE` lets the second byte land one past the end. ~keep
    for (; iter < scanner->indents.size && size + 2 <= TREE_SITTER_SERIALIZATION_BUFFER_SIZE; ++iter) {
        uint16_t indent_value = *array_get(&scanner->indents, iter);
        buffer[size++] = (char)(indent_value & 0xFF);
        buffer[size++] = (char)((indent_value >> 8) & 0xFF);
    }

    return size;
}

void tree_sitter_snakemake_external_scanner_deserialize(void *payload, const char *buffer, unsigned length) {
    Scanner *scanner = (Scanner *)payload;

    array_delete(&scanner->delimiters);
    array_delete(&scanner->indents);
    array_push(&scanner->indents, 0);
    scanner->inside_interpolated_string = false;
    scanner->python_body_pending = false;
    scanner->python_body_depth = 0;

    if (length > 0) {
        size_t size = 0;

        scanner->allow_wc = (AllowWildcard)buffer[size++];
        scanner->inside_interpolated_string = (bool)buffer[size++];
        scanner->python_body_pending = (bool)buffer[size++];
        scanner->python_body_depth = (uint16_t)((unsigned char)buffer[size] | ((unsigned char)buffer[size + 1] << 8));
        size += 2;

        size_t delimiter_count = (uint8_t)buffer[size++];
        if (delimiter_count > 0) {
            array_reserve(&scanner->delimiters, delimiter_count);
            scanner->delimiters.size = delimiter_count;
            memcpy(scanner->delimiters.contents, &buffer[size], delimiter_count);
            size += delimiter_count;
        }

        for (; size + 1 < length; size += 2) {
            uint16_t indent_value = (unsigned char)buffer[size] | ((unsigned char)buffer[size + 1] << 8);
            array_push(&scanner->indents, indent_value);
        }
    }
}

void *tree_sitter_snakemake_external_scanner_create() {
#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
    _Static_assert(sizeof(Delimiter) == sizeof(char), "");
#else
    assert(sizeof(Delimiter) == sizeof(char));
#endif
    Scanner *scanner = calloc(1, sizeof(Scanner));
    array_init(&scanner->indents);
    array_init(&scanner->delimiters);
    tree_sitter_snakemake_external_scanner_deserialize(scanner, NULL, 0);
    return scanner;
}

void tree_sitter_snakemake_external_scanner_destroy(void *payload) {
    Scanner *scanner = (Scanner *)payload;
    array_delete(&scanner->indents);
    array_delete(&scanner->delimiters);
    free(scanner);
}
