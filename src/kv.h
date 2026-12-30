/* Helpers de texto puros (sem Windows): leitura de pares "chave" "valor" em VDF/ACF e JSON simples. */
#ifndef SP_KV_H
#define SP_KV_H
#include <stdio.h>
#include <string.h>

/* Procura a próxima ocorrência de "key" a partir de *pp cujo valor seja uma string entre aspas.
   Aceita espaço, tab, quebra de linha e ':' entre chave e valor. Desfaz \\ \" \/ .
   Avança *pp para depois do valor. Retorna 1 se achou. */
static int kv_next(const char **pp, const char *key, char *out, size_t n)
{
    const char *s = *pp;
    char pat[160];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    for (;;) {
        const char *f = strstr(s, pat);
        if (!f) return 0;
        const char *q = f + strlen(pat);
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n' || *q == ':') q++;
        if (*q != '"') { s = f + 1; continue; }
        q++;
        size_t i = 0;
        while (*q && *q != '"') {
            if (*q == '\\' && q[1]) {
                q++;
                if (*q == 'u') {                       /* \uXXXX: não decodifica */
                    int k = 0;
                    while (k < 4 && q[1]) { q++; k++; }
                    if (i + 1 < n) out[i++] = '?';
                    q++;
                    continue;
                }
            }
            if (i + 1 < n) out[i++] = *q;
            q++;
        }
        out[i] = 0;
        *pp = *q ? q + 1 : q;
        return 1;
    }
}

static int kv_first(const char *text, const char *key, char *out, size_t n)
{
    const char *p = text;
    out[0] = 0;
    return kv_next(&p, key, out, n);
}

#endif
