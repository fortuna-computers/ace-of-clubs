// The parser: a tokenizer, then a loop that builds the list of pipelines.
#include <string.h>

#include "sh.h"

typedef enum { TOK_WORD, TOK_PIPE, TOK_IN, TOK_OUT, TOK_APPEND, TOK_AMP, TOK_SEMI, TOK_END } tok_t;

typedef struct {
    const char *p;   // next input character
    char *out;       // where the next raw word goes (in sh_line_t.text)
} lexer_t;

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool is_operator(char c)
{
    return c != '\0' && strchr("|&;<>", c) != NULL;
}

// Copy a quoted part, opening quote at lx->p, up to its closing quote.
// Returns false when it is not closed.
static bool copy_quoted(lexer_t *lx)
{
    char quote = *lx->p;
    *lx->out++ = *lx->p++;
    while (*lx->p != quote) {
        if (*lx->p == '\0')
            return false;
        if (quote == '"' && *lx->p == '\\' && lx->p[1] != '\0')
            *lx->out++ = *lx->p++;   // \" does not close
        *lx->out++ = *lx->p++;
    }
    *lx->out++ = *lx->p++;
    return true;
}

// The next token; a word is copied raw to lx->out and *word points at it.
// Returns NULL, or an error message.
static const char *next_token(lexer_t *lx, tok_t *tok, char **word)
{
    while (is_space(*lx->p))
        lx->p++;
    char c = *lx->p;
    if (c == '\0' || c == '#') {
        *tok = TOK_END;
        return NULL;
    }
    if (is_operator(c)) {
        char c2 = lx->p[1];
        lx->p++;
        if ((c == '|' || c == '&') && c2 == c)
            return c == '|' ? "|| is not supported yet" : "&& is not supported yet";
        if (c == '>' && c2 == '>') {
            lx->p++;
            *tok = TOK_APPEND;
            return NULL;
        }
        *tok = c == '|' ? TOK_PIPE : c == '&' ? TOK_AMP : c == ';' ? TOK_SEMI
             : c == '<' ? TOK_IN : TOK_OUT;
        return NULL;
    }
    *tok = TOK_WORD;
    *word = lx->out;
    while (*lx->p != '\0' && !is_space(*lx->p) && !is_operator(*lx->p)) {
        if (*lx->p == '\'' || *lx->p == '"') {
            char quote = *lx->p;
            if (!copy_quoted(lx))
                return quote == '"' ? "unterminated \"" : "unterminated '";
            continue;
        }
        if (*lx->p == '\\' && lx->p[1] != '\0')
            *lx->out++ = *lx->p++;   // the escaped character is copied below
        *lx->out++ = *lx->p++;
    }
    *lx->out++ = '\0';
    return NULL;
}

static const char *token_text(tok_t tok)
{
    switch (tok) {
    case TOK_PIPE:   return "syntax error near |";
    case TOK_AMP:    return "syntax error near &";
    case TOK_SEMI:   return "syntax error near ;";
    default:         return "syntax error";
    }
}

const char *sh_parse(const char *line, sh_line_t *out)
{
    out->count = 0;
    if (strlen(line) >= SH_LINE_MAX)
        return "line too long";
    lexer_t lx = { line, out->text };
    sh_pipeline_t *pl = NULL;   // the pipeline being built
    sh_cmd_t *cmd = NULL;       // its command being built
    for (;;) {
        tok_t tok;
        char *word = NULL;
        const char *err = next_token(&lx, &tok, &word);
        if (err != NULL)
            return err;

        if (tok == TOK_PIPE || tok == TOK_AMP || tok == TOK_SEMI || tok == TOK_END) {
            if (tok == TOK_END && pl == NULL)
                return NULL;
            if (cmd != NULL && cmd->count == 0)
                return "missing command before a redirection";
            if (cmd == NULL)
                return tok == TOK_END ? "syntax error: | at the end" : token_text(tok);
            if (tok == TOK_END)
                return NULL;
            if (tok == TOK_PIPE) {
                cmd = NULL;
                continue;
            }
            pl->background = tok == TOK_AMP;
            pl = NULL;
            cmd = NULL;
            continue;
        }

        if (pl == NULL) {
            if (out->count == SH_PIPELINES_MAX)
                return "too many commands on one line";
            pl = &out->pipelines[out->count++];
            memset(pl, 0, sizeof *pl);
        }
        if (cmd == NULL) {
            if (pl->count == SH_CMDS_MAX)
                return "too many commands in one pipeline";
            cmd = &pl->cmds[pl->count++];
            memset(cmd, 0, sizeof *cmd);
        }
        if (tok == TOK_WORD) {
            if (cmd->count == SH_WORDS_MAX)
                return "too many words in one command";
            cmd->words[cmd->count++] = word;
            continue;
        }
        // A redirection: the next token is its file name.
        tok_t redirect = tok;
        err = next_token(&lx, &tok, &word);
        if (err != NULL)
            return err;
        if (tok != TOK_WORD)
            return redirect == TOK_IN ? "syntax error: < needs a file name"
                                      : "syntax error: > needs a file name";
        if (redirect == TOK_IN) {
            cmd->in = word;
        } else {
            cmd->out = word;
            cmd->append = redirect == TOK_APPEND;
        }
    }
}
