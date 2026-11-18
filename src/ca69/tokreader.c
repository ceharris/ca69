#include "ca69/tokreader.h"

void tokreader_init(TokenReader *r, TokenSourceFn next, void *source)
{
    r->next = next;
    r->source = source;
    r->filter = NULL;
    r->filter_ctx = NULL;
    r->has_ahead = false;
    r->next(r->source, &r->cur);
}

void tokreader_set_filter(TokenReader *r, TokenFilterFn filter, void *ctx)
{
    r->filter = filter;
    r->filter_ctx = ctx;
    if (filter)
        filter(ctx, r);
}

void tokreader_advance(TokenReader *r)
{
    if (r->has_ahead) {
        r->cur = r->ahead;
        r->has_ahead = false;
    } else {
        r->next(r->source, &r->cur);
    }
    if (r->filter)
        r->filter(r->filter_ctx, r);
}

const Token *tokreader_peek(TokenReader *r)
{
    if (!r->has_ahead) {
        r->next(r->source, &r->ahead);
        r->has_ahead = true;
    }
    return &r->ahead;
}
