#include "ld69/link.h"

#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/strbuf.h"

/* Linker.objs[].import_sym for an import that nothing exports. */
#define LINK_UNRESOLVED ((size_t)-1)

/* How a name has been used so far (Linker.name_use). */
enum {
    LINK_IMPORTED = 1,
    LINK_EXPORTED = 2
};

static void note_name(Linker *l, const char *name, uint8_t use);

void link_init(Linker *l, Config *cfg)
{
    memset(l, 0, sizeof *l);
    l->cfg = cfg;
    l->segs = xcalloc(cfg->nsegs ? cfg->nsegs : 1, sizeof *l->segs);
    strpool_init(&l->names);
    /* As in ld65, which reads its configuration before the input files. */
    for (size_t i = 0; i < cfg->nsyms; i++) {
        const CfgSymbol *cs = &cfg->syms[i];
        if (cs->kind != CFG_SYM_WEAK)
            note_name(l, strpool_str(&cfg->pool, cs->name),
                      cs->kind == CFG_SYM_IMPORT ? LINK_IMPORTED : LINK_EXPORTED);
    }
}

void link_free(Linker *l)
{
    for (size_t i = 0; i < l->nobjs; i++) {
        free(l->objs[i].name);
        free(l->objs[i].module);
        obj_free(&l->objs[i].obj);
        free(l->objs[i].seg_addr);
        free(l->objs[i].seg_fill);
        free(l->objs[i].seg_area);
        free(l->objs[i].seg_load);
        free(l->objs[i].import_sym);
    }
    free(l->objs);
    for (size_t i = 0; i < l->cfg->nsegs; i++)
        free(l->segs[i].pieces);
    free(l->segs);
    if (l->areas) {
        for (size_t i = 0; i < l->cfg->nmems; i++) {
            free(l->areas[i].data);
            free(l->areas[i].init);
        }
        free(l->areas);
    }
    free(l->area_end);
    strpool_free(&l->names);
    free(l->syms);
    free(l->sym_of);
    free(l->name_use);
    free(l->forced);
    for (size_t i = 0; i < l->nlibs; i++)
        free(l->libs[i]);
    free(l->libs);
    memset(l, 0, sizeof *l);
}

/* Record that `name` is imported or exported (`use`). */
static void note_name(Linker *l, const char *name, uint8_t use)
{
    StrId id = strpool_intern(&l->names, name);
    if (id >= l->name_use_cap) {
        size_t old = l->name_use_cap;
        l->name_use = xgrow(l->name_use, &l->name_use_cap, (size_t)id + 1, 1);
        memset(l->name_use + old, 0, l->name_use_cap - old);
    }
    l->name_use[id] |= use;
}

/* Record an object's imports and exports, for library searches. */
static void note_names(Linker *l, const ObjFile *obj)
{
    for (size_t i = 0; i < obj->nimports; i++)
        note_name(l, strpool_str(&obj->pool, obj->imports[i].name), LINK_IMPORTED);
    for (size_t i = 0; i < obj->nexports; i++)
        note_name(l, strpool_str(&obj->pool, obj->exports[i].name), LINK_EXPORTED);
}

/* Whether `name` is imported, and not exported, by what is linked so far. */
static bool unresolved(Linker *l, const char *name)
{
    StrId id = strpool_intern(&l->names, name);
    return id < l->name_use_cap && l->name_use[id] == LINK_IMPORTED;
}

void link_force_import(Linker *l, const char *name, ObjAddrSize addrsize)
{
    l->forced = xgrow(l->forced, &l->forced_cap, l->nforced + 1, sizeof *l->forced);
    l->forced[l->nforced++] = (LinkForced){ strpool_intern(&l->names, name), addrsize };
    note_name(l, name, LINK_IMPORTED);
}

void link_set_entry_symbol(Linker *l, const char *name)
{
    l->has_entry = true;
    l->entry_named = true;
    l->entry_name = strpool_intern(&l->names, name);
    note_name(l, name, LINK_IMPORTED);
}

void link_set_entry_address(Linker *l, uint32_t addr)
{
    l->has_entry = true;
    l->entry_named = false;
    l->entry = addr;
}

/* The name of a file without its directories, as ld65 names a module. */
static const char *base_name(const char *path)
{
    const char *base = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\')
            base = p + 1;
    }
    return base;
}

/* Add an object named `name`, the module `module`, from library `lib` (1 + its index, or 0). */
static void add_object(Linker *l, ObjFile *obj, const char *name, const char *module, size_t lib)
{
    note_names(l, obj);
    l->objs = xgrow(l->objs, &l->objs_cap, l->nobjs + 1, sizeof *l->objs);
    LinkObject *o = &l->objs[l->nobjs++];
    memset(o, 0, sizeof *o);
    o->name = xstrdup(name);
    o->module = xstrdup(module);
    o->lib = lib;
    o->obj = *obj;
    obj_init(obj);
    size_t n = o->obj.nsegs ? o->obj.nsegs : 1;
    o->seg_addr = xcalloc(n, sizeof *o->seg_addr);
    o->seg_fill = xcalloc(n, sizeof *o->seg_fill);
    o->seg_area = xcalloc(n, sizeof *o->seg_area);
    o->seg_load = xcalloc(n, sizeof *o->seg_load);
    o->import_sym = xcalloc(o->obj.nimports ? o->obj.nimports : 1, sizeof *o->import_sym);
}

void link_add_object(Linker *l, ObjFile *obj, const char *name)
{
    add_object(l, obj, name, base_name(name), 0);
}

bool link_add_library(Linker *l, const LibFile *lib, const char *name)
{
    size_t n = lib->nmembers;
    ObjFile *objs = xmalloc((n ? n : 1) * sizeof *objs);
    char **names = xcalloc(n ? n : 1, sizeof *names);
    bool ok = true;
    for (bool added = true; added && ok;) {
        added = false;
        for (size_t i = 0; i < n && ok; i++) {
            const LibMember *m = &lib->members[i];
            if (names[i])
                continue;
            size_t e = 0;
            while (e < m->nexports && !unresolved(l, m->exports[e]))
                e++;
            if (e == m->nexports)
                continue;
            StrBuf member = STRBUF_INIT;
            sb_printf(&member, "%s(%s)", name, m->name);
            names[i] = sb_detach(&member);
            obj_init(&objs[i]);
            ok = obj_decode(&objs[i], names[i], m->data, m->size);
            if (ok)
                note_names(l, &objs[i]);
            added = true;
        }
    }
    size_t used = 0;
    for (size_t i = 0; i < n; i++)
        used += names[i] != NULL;
    if (ok && used) { /* the libraries listed are those members are linked from, as in ld65 */
        l->libs = xgrow(l->libs, &l->libs_cap, l->nlibs + 1, sizeof *l->libs);
        l->libs[l->nlibs++] = xstrdup(name);
    }
    for (size_t i = 0; i < n; i++) {
        if (!names[i])
            continue;
        if (ok)
            add_object(l, &objs[i], names[i], lib->members[i].name, l->nlibs);
        obj_free(&objs[i]);
        free(names[i]);
    }
    free(objs);
    free(names);
    return ok;
}

bool link_read_file(Linker *l, const char *path)
{
    StrBuf data = STRBUF_INIT;
    bool ok = read_file(path, &data);
    if (ok) {
        const uint8_t *bytes = (const uint8_t *)sb_cstr(&data);
        if (lib_is_library(bytes, data.len)) {
            LibFile lib;
            lib_init(&lib);
            ok = lib_decode(&lib, path, bytes, data.len) && link_add_library(l, &lib, path);
            lib_free(&lib);
        } else {
            ObjFile obj;
            obj_init(&obj);
            ok = obj_decode(&obj, path, bytes, data.len);
            if (ok)
                link_add_object(l, &obj, path);
            obj_free(&obj);
        }
    }
    sb_free(&data);
    return ok;
}

/* ------------------------------------------------------------------ */

static const char *cfg_seg_name(const Linker *l, size_t i)
{
    return strpool_str(&l->cfg->pool, l->cfg->segs[i].name);
}

static const char *cfg_mem_name(const Linker *l, size_t i)
{
    return strpool_str(&l->cfg->pool, l->cfg->mems[i].name);
}

static const char *addrsize_name(ObjAddrSize size)
{
    return size == OBJ_ADDR_DIRECT ? "direct" : "absolute";
}

/*
 * Give each object segment to its configured segment, as a piece. The
 * pieces of a segment must agree about its address size.
 */
static bool collect(Linker *l)
{
    bool ok = true;
    for (size_t i = 0; i < l->nobjs; i++) {
        const LinkObject *o = &l->objs[i];
        for (size_t j = 0; j < o->obj.nsegs; j++) {
            const char *name = strpool_str(&o->obj.pool, o->obj.segs[j].name);
            long s = config_find_segment(l->cfg, name);
            if (s < 0) {
                diag_error(NULL, "%s: segment '%s' isn't in the linker configuration", o->name,
                           name);
                ok = false;
                continue;
            }
            if (l->cfg->segs[s].bss && o->obj.segs[j].nruns > 0) {
                diag_error(NULL, "%s: segment '%s' has initialized bytes, but its type is bss",
                           o->name, name);
                ok = false;
            }
            LinkSegment *ls = &l->segs[s];
            ObjAddrSize size = o->obj.segs[j].addrsize;
            if (ls->npieces == 0) {
                ls->addrsize = size;
            } else if (size != ls->addrsize) {
                diag_error(NULL, "%s: segment '%s' is %s, but it's %s in %s", o->name, name,
                           addrsize_name(size), addrsize_name(ls->addrsize),
                           l->objs[ls->pieces[0].obj].name);
                ok = false;
            }
            ls->pieces = xgrow(ls->pieces, &ls->pieces_cap, ls->npieces + 1, sizeof *ls->pieces);
            ls->pieces[ls->npieces++] = (LinkPiece){ i, j };
        }
    }
    for (size_t s = 0; s < l->cfg->nsegs; s++) {
        if (l->segs[s].npieces == 0 && !l->cfg->segs[s].optional) {
            diag_error(&l->cfg->segs[s].pos, "segment '%s' isn't in any object file (add "
                       "'optional = yes' if it may be missing)", cfg_seg_name(l, s));
            ok = false;
        }
    }
    return ok;
}

static uint64_t align_up(uint64_t addr, uint32_t align)
{
    return (addr + align - 1) / align * align;
}

/* How far memory areas have been placed. */
typedef enum AreaState { AREA_TODO, AREA_BUSY, AREA_DONE } AreaState;

static bool place_area(Linker *l, size_t m, uint8_t *state);

/*
 * Place segment `s` at its run address in memory area `m` (its run
 * area), from *pc: at its `start` or `offset`, or aligned to its
 * `align`, then its pieces, each aligned to its own alignment. False
 * after reporting an error that stops the placement of `m`; *ok is set
 * false after reporting one that doesn't.
 */
static bool place_run(Linker *l, size_t m, size_t s, uint64_t *pc, bool *ok)
{
    const CfgMemory *mem = &l->cfg->mems[m];
    const CfgSegment *cs = &l->cfg->segs[s];
    LinkSegment *ls = &l->segs[s];
    uint64_t limit = (uint64_t)mem->start + mem->size;
    const char *name = cfg_seg_name(l, s);
    if (cs->has_start || cs->has_offset) {
        uint64_t at = cs->has_start ? cs->start : (uint64_t)mem->start + cs->offset;
        if (cs->has_offset && at > limit) {
            diag_error(&cs->pos, "segment '%s' is at offset $%X, past the end of memory area "
                       "'%s' (size $%X)", name, (unsigned)cs->offset, cfg_mem_name(l, m),
                       (unsigned)mem->size);
            return false;
        }
        if (cs->has_start && (at < mem->start || at >= limit)) {
            diag_error(&cs->pos, "segment '%s' starts at $%04X, outside memory area '%s' "
                       "($%04X-$%04X)", name, (unsigned)at, cfg_mem_name(l, m),
                       (unsigned)mem->start, (unsigned)(limit - 1));
            return false;
        }
        if (at < *pc) {
            if (cs->has_offset)
                diag_error(&cs->pos, "segment '%s' is at offset $%X, but the segments before "
                           "it in '%s' end at offset $%X", name, (unsigned)cs->offset,
                           cfg_mem_name(l, m), (unsigned)(*pc - mem->start));
            else
                diag_error(&cs->pos, "segment '%s' starts at $%04X, but the segments before "
                           "it in '%s' end at $%04X", name, (unsigned)at, cfg_mem_name(l, m),
                           (unsigned)*pc);
            return false;
        }
        if (at % cs->align != 0) {
            diag_error(&cs->pos, "segment '%s' starts at $%04X, which isn't a multiple of "
                       "its alignment ($%X)", name, (unsigned)at, (unsigned)cs->align);
            *ok = false;
        }
        *pc = at;
    } else {
        *pc = align_up(*pc, cs->align);
    }
    ls->start = (uint32_t)(*pc < limit ? *pc : limit);
    for (size_t i = 0; i < ls->npieces; i++) {
        LinkObject *o = &l->objs[ls->pieces[i].obj];
        size_t j = ls->pieces[i].seg;
        uint64_t before = *pc;
        *pc = align_up(*pc, o->obj.segs[j].align);
        o->seg_fill[j] = (uint32_t)(*pc - before);
        o->seg_addr[j] = (uint32_t)(*pc < limit ? *pc : limit);
        *pc += o->obj.segs[j].size;
    }
    ls->size = (uint32_t)(*pc - ls->start);
    ls->run_placed = true;
    if (ls->addrsize == OBJ_ADDR_DIRECT && ls->size > 0
        && ls->start >> 8 != (ls->start + ls->size - 1) >> 8) {
        diag_error(&cs->pos, "direct segment '%s' ($%04X-$%04X) crosses a page boundary",
                   name, (unsigned)ls->start, (unsigned)(ls->start + ls->size - 1));
        *ok = false;
    }
    return true;
}

/*
 * Place segment `s`, which runs in another area, at its load address in
 * memory area `m`, from *pc: aligned to its `align_load`. Its size is
 * known once its run area is placed, so that area is placed first. False
 * after reporting an error.
 */
static bool place_load(Linker *l, size_t m, size_t s, uint64_t *pc, uint8_t *state)
{
    const CfgSegment *cs = &l->cfg->segs[s];
    LinkSegment *ls = &l->segs[s];
    if (!ls->run_placed) {
        if (state[cs->run] == AREA_BUSY)
            diag_error(&cs->pos, "can't place segment '%s' in memory area '%s': it runs in "
                       "'%s', which can't be placed until '%s' is", cfg_seg_name(l, s),
                       cfg_mem_name(l, m), cfg_mem_name(l, cs->run), cfg_mem_name(l, m));
        /* (An area placed already has reported why the segment isn't in it.) */
        if (state[cs->run] != AREA_TODO || !place_area(l, cs->run, state) || !ls->run_placed)
            return false;
    }
    uint64_t limit = (uint64_t)l->cfg->mems[m].start + l->cfg->mems[m].size;
    *pc = align_up(*pc, cs->align_load);
    ls->load = (uint32_t)(*pc < limit ? *pc : limit);
    *pc += ls->size;
    return true;
}

/*
 * Place the segments that run or load in memory area `m`, in the order
 * SEGMENTS lists them, as ld65 does. A segment that runs in another area
 * takes up its size in both. False after reporting an error.
 */
static bool place_area(Linker *l, size_t m, uint8_t *state)
{
    const CfgMemory *mem = &l->cfg->mems[m];
    uint64_t limit = (uint64_t)mem->start + mem->size;
    uint64_t pc = mem->start;
    bool ok = true;
    state[m] = AREA_BUSY;
    for (size_t s = 0; s < l->cfg->nsegs; s++) {
        const CfgSegment *cs = &l->cfg->segs[s];
        bool placed;
        if (cs->run == m) {
            placed = place_run(l, m, s, &pc, &ok);
            if (cs->load == m)
                l->segs[s].load = l->segs[s].start;
        } else if (cs->load == m) {
            placed = place_load(l, m, s, &pc, state);
        } else {
            continue;
        }
        if (placed && pc > limit) {
            diag_error(&cs->pos, "segment '%s' overflows memory area '%s' by %llu byte%s",
                       cfg_seg_name(l, s), cfg_mem_name(l, m),
                       (unsigned long long)(pc - limit), pc - limit == 1 ? "" : "s");
            placed = false;
        }
        if (!placed) {
            ok = false;
            break;
        }
    }
    l->area_end[m] = (uint32_t)(pc < limit ? pc : limit);
    state[m] = AREA_DONE;
    return ok;
}

/* ------------------------------------------------------------------ */
/* Fixups                                                              */

/* Where an expression is evaluated: in an object, for its leaves. */
typedef struct EvalCtx {
    Linker *l;
    size_t obj;
} EvalCtx;

static EvalStatus eval_symbol(Linker *l, size_t s, int32_t *value);

static EvalStatus import_value(void *ctx, uint32_t sym, ExprValue *value)
{
    const EvalCtx *c = ctx;
    const LinkObject *o = &c->l->objs[c->obj];
    if (sym >= o->obj.nimports)
        return EVAL_UNKNOWN;
    if (o->import_sym[sym] == LINK_UNRESOLVED)
        return EVAL_ERROR; /* reported already */
    int32_t v;
    EvalStatus st = eval_symbol(c->l, o->import_sym[sym], &v);
    if (st == EVAL_OK)
        *value = expr_value_const(v);
    return st;
}

static EvalStatus segment_value(void *ctx, uint32_t seg, ExprValue *value)
{
    const EvalCtx *c = ctx;
    const LinkObject *o = &c->l->objs[c->obj];
    if (seg >= o->obj.nsegs || !c->l->placed)
        return EVAL_UNKNOWN;
    *value = expr_value_const((int32_t)o->seg_addr[seg]);
    return EVAL_OK;
}

EvalStatus link_eval(Linker *l, size_t obj, const Expr *e, int32_t *value)
{
    EvalCtx ctx = { l, obj };
    ExprEnv env = { import_value, NULL, segment_value, &ctx };
    return expr_eval(e, &env, true, value);
}

static size_t symbol_of(const Linker *l, StrId id);

/* Names in the configuration's expressions, for config_eval and config_resolve. */
static CfgLookup config_lookup(void *ctx, const char *name, int32_t *value)
{
    Linker *l = ctx;
    size_t s = symbol_of(l, strpool_intern(&l->names, name));
    if (s == 0)
        return CFG_LOOKUP_UNDEFINED;
    switch (eval_symbol(l, s - 1, value)) {
    case EVAL_OK:
        return CFG_LOOKUP_OK;
    case EVAL_ERROR:
        return CFG_LOOKUP_ERROR;
    default:
        return CFG_LOOKUP_NOT_CONSTANT;
    }
}

/* Whether memory areas `a` and `b` are written to the same file. */
static bool same_file(const Linker *l, size_t a, size_t b)
{
    const CfgMemory *x = &l->cfg->mems[a], *y = &l->cfg->mems[b];
    return x->file == y->file && (x->file != CFG_FILE_NAMED || x->file_name == y->file_name);
}

uint32_t link_area_offset(const Linker *l, size_t m)
{
    /* After the areas before it in the same file (none without a file). */
    uint32_t offset = 0;
    if (l->cfg->mems[m].file != CFG_FILE_NONE) {
        for (size_t k = 0; k < m; k++) {
            if (same_file(l, k, m))
                offset += l->areas[k].len;
        }
    }
    return offset;
}

/*
 * The value of a symbol the linker makes for a memory area or segment;
 * EVAL_UNKNOWN until the segments are placed.
 */
static EvalStatus placed_value(const Linker *l, const LinkSymbol *sym, int32_t *value)
{
    if (!l->placed)
        return EVAL_UNKNOWN;
    const CfgMemory *mem = sym->gen >= LGEN_MEM_START ? &l->cfg->mems[sym->exp] : NULL;
    uint32_t v = 0;
    switch (sym->gen) {
    case LGEN_SEG_LOAD: v = l->segs[sym->exp].load; break;
    case LGEN_SEG_RUN: v = l->segs[sym->exp].start; break;
    case LGEN_SEG_SIZE: v = l->segs[sym->exp].size; break;
    case LGEN_MEM_START: v = mem->start; break;
    case LGEN_MEM_SIZE: v = mem->size; break;
    case LGEN_MEM_LAST: v = l->area_end[sym->exp]; break;
    case LGEN_MEM_FILEOFFS: v = link_area_offset(l, sym->exp); break;
    case LGEN_SYMBOL: break;
    }
    *value = (int32_t)v;
    return EVAL_OK;
}

/*
 * The value of symbol `s`, computing it the first time. Before the
 * segments are placed, one that depends on placement is EVAL_UNKNOWN
 * (and is computed again later).
 */
static EvalStatus eval_symbol(Linker *l, size_t s, int32_t *value)
{
    LinkSymbol *sym = &l->syms[s];
    switch (sym->state) {
    case LSYM_DONE:
        *value = sym->value;
        return EVAL_OK;
    case LSYM_FAILED:
        return EVAL_ERROR;
    case LSYM_BUSY:
        diag_error(&sym->pos, "the value of '%s' depends on itself",
                   strpool_str(&l->names, sym->name));
        sym->state = LSYM_FAILED;
        return EVAL_ERROR;
    case LSYM_PENDING:
        break;
    }
    int32_t v;
    EvalStatus st;
    if (sym->obj == LINK_CONFIG && sym->gen != LGEN_SYMBOL) {
        st = placed_value(l, sym, &v);
        if (st == EVAL_OK) {
            sym->state = LSYM_DONE;
            sym->value = v;
            *value = v;
        }
        return st;
    }
    sym->state = LSYM_BUSY;
    if (sym->obj == LINK_CONFIG) {
        switch (config_eval(l->cfg, l->cfg->syms[sym->exp].value, config_lookup, l, NULL, &v)) {
        case CFG_LOOKUP_OK: st = EVAL_OK; break;
        case CFG_LOOKUP_NOT_CONSTANT: st = EVAL_UNKNOWN; break;
        default: st = EVAL_ERROR; break;
        }
    } else {
        EvalCtx ctx = { l, sym->obj };
        ExprEnv env = { import_value, NULL, segment_value, &ctx };
        st = expr_eval(l->objs[sym->obj].obj.exports[sym->exp].expr, &env, true, &v);
    }
    sym = &l->syms[s];
    if (st == EVAL_UNKNOWN && !l->placed && sym->state == LSYM_BUSY) {
        sym->state = LSYM_PENDING;
        return EVAL_UNKNOWN;
    }
    if (st == EVAL_OK && sym->state == LSYM_BUSY) {
        sym->state = LSYM_DONE;
        sym->value = v;
        *value = v;
        return EVAL_OK;
    }
    if (st != EVAL_ERROR && sym->state == LSYM_BUSY)
        diag_error(&sym->pos, "internal error: the value of '%s' can't be computed",
                   strpool_str(&l->names, sym->name));
    sym->state = LSYM_FAILED;
    return EVAL_ERROR;
}

/* Check a value against the range of its kind and store it at `p`. */
static bool store(uint8_t *p, ObjFixupKind kind, int32_t v, const SrcPos *pos)
{
    long lv = (long)v;
    switch (kind) {
    case OBJ_FIX_BYTE:
        if (v < -128 || v > 255) {
            diag_error(pos, "value %ld doesn't fit in 8 bits (-128 to 255)", lv);
            return false;
        }
        p[0] = (uint8_t)(v & 0xFF);
        return true;
    case OBJ_FIX_SBYTE:
        if (v < -128 || v > 127) {
            diag_error(pos, "offset %ld doesn't fit in 8 bits (-128 to 127)", lv);
            return false;
        }
        p[0] = (uint8_t)(v & 0xFF);
        return true;
    case OBJ_FIX_WORD:
        if (v < -32768 || v > 0xFFFF) {
            diag_error(pos, "value %ld doesn't fit in 16 bits (-32768 to 65535)", lv);
            return false;
        }
        p[0] = (uint8_t)(((uint32_t)v >> 8) & 0xFF);
        p[1] = (uint8_t)(v & 0xFF);
        return true;
    case OBJ_FIX_WRAP16:
        p[0] = (uint8_t)(((uint32_t)v >> 8) & 0xFF);
        p[1] = (uint8_t)(v & 0xFF);
        return true;
    case OBJ_FIX_LONG:
        for (int i = 0; i < 4; i++)
            p[i] = (uint8_t)(((uint32_t)v >> (24 - 8 * i)) & 0xFF);
        return true;
    case OBJ_FIX_OFFSET5:
        if (v < -16 || v > 15) {
            diag_error(pos, "offset %ld doesn't fit in 5 bits (-16 to 15)", lv);
            return false;
        }
        p[0] = (uint8_t)((p[0] & 0xE0) | (v & 0x1F));
        return true;
    case OBJ_FIX_DIRECT:
        if (v < 0 || v > 0xFFFF) {
            diag_error(pos, "address %ld doesn't fit in 16 bits (0 to 65535)", lv);
            return false;
        }
        p[0] = (uint8_t)(v & 0xFF);
        return true;
    }
    diag_error(pos, "internal error: unknown fixup kind %d", (int)kind);
    return false;
}

/* Evaluate and store the fixups of every object. */
static bool apply_fixups(Linker *l)
{
    bool ok = true;
    for (size_t i = 0; i < l->nobjs; i++) {
        LinkObject *o = &l->objs[i];
        EvalCtx ctx = { l, i };
        ExprEnv env = { import_value, NULL, segment_value, &ctx };
        for (size_t j = 0; j < o->obj.nsegs; j++) {
            const ObjSegment *sg = &o->obj.segs[j];
            const CfgMemory *mem = &l->cfg->mems[o->seg_area[j]];
            uint8_t *data = l->areas[o->seg_area[j]].data + (o->seg_load[j] - mem->start);
            for (size_t k = 0; k < sg->nfixups; k++) {
                const ObjFixup *f = &sg->fixups[k];
                int32_t v;
                EvalStatus st = expr_eval(f->expr, &env, true, &v);
                if (st == EVAL_OK) {
                    ok = store(data + f->offset, f->kind, v, &f->pos) && ok;
                } else {
                    if (st != EVAL_ERROR)
                        diag_error(&f->pos, "internal error: the value can't be computed");
                    ok = false;
                }
            }
        }
    }
    return ok;
}

/*
 * The page a page assertion names: its own, or the page segment
 * `as->segment` starts in, which must be direct. False after reporting a
 * problem with the segment (once for each object and segment).
 */
static bool assert_page(Linker *l, size_t obj, const ObjAssert *as, uint8_t *page)
{
    const ObjFile *o = &l->objs[obj].obj;
    if (strpool_len(&o->pool, as->segment) == 0) {
        *page = as->page;
        return true;
    }
    const char *name = strpool_str(&o->pool, as->segment);
    long s = config_find_segment(l->cfg, name);
    bool first = true;
    for (size_t j = 0; j < (size_t)(as - o->asserts); j++)
        first = first && !(o->asserts[j].kind == OBJ_ASSERT_PAGE &&
                           o->asserts[j].segment == as->segment);
    if (s < 0) {
        if (first)
            diag_error(&as->pos, "'.setdp' names segment '%s', which isn't in the linker "
                       "configuration", name);
        return false;
    }
    const LinkSegment *ls = &l->segs[s];
    if (ls->npieces == 0 || ls->addrsize != OBJ_ADDR_DIRECT) {
        if (first)
            diag_error(&as->pos, "'.setdp' names segment '%s', which isn't direct", name);
        return false;
    }
    *page = (uint8_t)(ls->start >> 8);
    return true;
}

/* Check a page assertion whose address is `v`; false after reporting. */
static bool check_page(Linker *l, size_t obj, const ObjAssert *as, int32_t v)
{
    uint8_t page;
    if (!assert_page(l, obj, as, &page))
        return false;
    if (v >= 0 && v <= 0xFFFF && (uint32_t)v >> 8 == page)
        return true;
    const ObjFile *o = &l->objs[obj].obj;
    StrBuf where = STRBUF_INIT;
    if (strpool_len(&o->pool, as->segment) > 0)
        sb_printf(&where, "of '%s' ", strpool_str(&o->pool, as->segment));
    diag_error(&as->pos, "address $%04lX is not in the direct page %s($%02X00-$%02XFF)",
               (unsigned long)((uint32_t)v & 0xFFFF), sb_cstr(&where), page, page);
    sb_free(&where);
    return false;
}

/*
 * Check every object's assertions, in order. A failed expression
 * assertion is an error or a warning, with its message or "assertion
 * failed"; a failed page assertion is an error.
 */
static bool check_asserts(Linker *l)
{
    bool ok = true;
    for (size_t i = 0; i < l->nobjs; i++) {
        const ObjFile *obj = &l->objs[i].obj;
        EvalCtx ctx = { l, i };
        ExprEnv env = { import_value, NULL, segment_value, &ctx };
        for (size_t j = 0; j < obj->nasserts; j++) {
            const ObjAssert *as = &obj->asserts[j];
            int32_t v;
            EvalStatus st = expr_eval(as->expr, &env, true, &v);
            if (st != EVAL_OK) {
                if (st != EVAL_ERROR)
                    diag_error(&as->pos, "internal error: the value can't be computed");
                ok = false;
                continue;
            }
            if (as->kind == OBJ_ASSERT_PAGE) {
                ok = check_page(l, i, as, v) && ok;
                continue;
            }
            if (v != 0)
                continue;
            const char *msg = strpool_len(&obj->pool, as->message) > 0
                                  ? strpool_str(&obj->pool, as->message)
                                  : "assertion failed";
            if (as->action == OBJ_ASSERT_WARNING) {
                diag_warning(&as->pos, "%s", msg);
            } else {
                diag_error(&as->pos, "%s", msg);
                ok = false;
            }
        }
    }
    return ok;
}

/* ------------------------------------------------------------------ */
/* Symbols                                                             */

/* The symbol named `id` in l->names: 1 + its index, or 0. */
static size_t symbol_of(const Linker *l, StrId id)
{
    return id < l->sym_of_cap ? l->sym_of[id] : 0;
}

static const char *definer(const Linker *l, const LinkSymbol *sym)
{
    if (sym->obj != LINK_CONFIG)
        return l->objs[sym->obj].name;
    if (sym->gen == LGEN_SYMBOL && l->cfg->syms[sym->exp].kind == CFG_SYM_DEFINE)
        return "the command line (-D)";
    return "the linker configuration";
}

/* Add a symbol; false after reporting if the name is already defined. */
static bool add_symbol(Linker *l, const char *name, size_t obj, size_t exp, LinkGen gen,
                       SrcPos pos, ObjAddrSize addrsize, bool label)
{
    StrId id = strpool_intern(&l->names, name);
    size_t first = symbol_of(l, id);
    if (first) {
        const LinkSymbol *other = &l->syms[first - 1];
        diag_error(pos.line ? &pos : NULL, "'%s' is already defined by %s", name,
                   definer(l, other));
        if (other->pos.line)
            diag_note(&other->pos, "the first definition is here");
        return false;
    }
    if (id >= l->sym_of_cap) {
        size_t old = l->sym_of_cap;
        l->sym_of = xgrow(l->sym_of, &l->sym_of_cap, (size_t)id + 1, sizeof *l->sym_of);
        memset(l->sym_of + old, 0, (l->sym_of_cap - old) * sizeof *l->sym_of);
    }
    l->syms = xgrow(l->syms, &l->syms_cap, l->nsyms + 1, sizeof *l->syms);
    l->syms[l->nsyms] = (LinkSymbol){ id, obj, exp, gen, pos, addrsize, label, false,
                                      LSYM_PENDING, 0 };
    l->sym_of[id] = ++l->nsyms;
    return true;
}

/* Add the symbols the linker makes for a memory area or segment: __NAME_X__. */
static bool add_generated(Linker *l, const char *area, size_t index, LinkGen gen,
                          const char *suffix, SrcPos pos, bool label)
{
    StrBuf name = STRBUF_INIT;
    sb_printf(&name, "__%s_%s__", area, suffix);
    bool ok = add_symbol(l, sb_cstr(&name), LINK_CONFIG, index, gen, pos, OBJ_ADDR_ABSOLUTE,
                         label);
    sb_free(&name);
    return ok;
}

/*
 * Define every symbol, in this order: -D's and SYMBOLS's exports, the
 * memory areas' and segments' (define = yes), the objects' exports, and
 * SYMBOLS's weak symbols that none of those defines. The configuration's
 * symbols are absolute, even for a direct segment, as in ld65: its
 * address can be in any page.
 */
static bool define_symbols(Linker *l)
{
    const Config *cfg = l->cfg;
    bool ok = true;
    for (size_t i = 0; i < cfg->nsyms; i++) {
        const CfgSymbol *cs = &cfg->syms[i];
        if (cs->kind == CFG_SYM_DEFINE || cs->kind == CFG_SYM_EXPORT)
            ok = add_symbol(l, strpool_str(&cfg->pool, cs->name), LINK_CONFIG, i, LGEN_SYMBOL,
                            cs->pos, cs->direct ? OBJ_ADDR_DIRECT : OBJ_ADDR_ABSOLUTE,
                            false) && ok;
    }
    for (size_t m = 0; m < cfg->nmems; m++) {
        const CfgMemory *mem = &cfg->mems[m];
        if (!mem->define)
            continue;
        const char *name = cfg_mem_name(l, m);
        ok = add_generated(l, name, m, LGEN_MEM_START, "START", mem->pos, true) && ok;
        ok = add_generated(l, name, m, LGEN_MEM_SIZE, "SIZE", mem->pos, false) && ok;
        ok = add_generated(l, name, m, LGEN_MEM_LAST, "LAST", mem->pos, true) && ok;
        ok = add_generated(l, name, m, LGEN_MEM_FILEOFFS, "FILEOFFS", mem->pos, false) && ok;
    }
    for (size_t s = 0; s < cfg->nsegs; s++) {
        const CfgSegment *cs = &cfg->segs[s];
        if (!cs->define)
            continue;
        const char *name = cfg_seg_name(l, s);
        ok = add_generated(l, name, s, LGEN_SEG_LOAD, "LOAD", cs->pos, true) && ok;
        ok = add_generated(l, name, s, LGEN_SEG_RUN, "RUN", cs->pos, true) && ok;
        ok = add_generated(l, name, s, LGEN_SEG_SIZE, "SIZE", cs->pos, false) && ok;
    }
    for (size_t i = 0; i < l->nobjs; i++) {
        const ObjFile *obj = &l->objs[i].obj;
        for (size_t j = 0; j < obj->nexports; j++) {
            const ObjExport *exp = &obj->exports[j];
            ok = add_symbol(l, strpool_str(&obj->pool, exp->name), i, j, LGEN_SYMBOL, exp->pos,
                            exp->addrsize, exp->kind == OBJ_EXPORT_LABEL) && ok;
        }
    }
    for (size_t i = 0; i < cfg->nsyms; i++) {
        const CfgSymbol *cs = &cfg->syms[i];
        const char *name = strpool_str(&cfg->pool, cs->name);
        if (cs->kind == CFG_SYM_WEAK && symbol_of(l, strpool_intern(&l->names, name)) == 0)
            add_symbol(l, name, LINK_CONFIG, i, LGEN_SYMBOL, cs->pos,
                       cs->direct ? OBJ_ADDR_DIRECT : OBJ_ADDR_ABSOLUTE, false);
    }
    return ok;
}

/*
 * Find the symbol an import names (`how` says how it is imported, for
 * messages: "", " with -u" or " by the linker configuration"); 1 + its
 * index, or 0 after reporting that nothing exports it. A direct import
 * of an absolute symbol is correct only if DP holds the symbol's page,
 * so it is a warning (assertions from .setdp check the page).
 */
static size_t find_import(Linker *l, const char *name, ObjAddrSize addrsize, const SrcPos *pos,
                          const char *how)
{
    size_t s = symbol_of(l, strpool_intern(&l->names, name));
    if (s == 0) {
        diag_error(pos, "'%s' is imported%s, but nothing exports it", name, how);
        return 0;
    }
    LinkSymbol *sym = &l->syms[s - 1];
    sym->referenced = true;
    if (addrsize == OBJ_ADDR_DIRECT && sym->addrsize != OBJ_ADDR_DIRECT) {
        diag_warning(pos, "'%s' is imported%s as direct, but %s defines it as %s", name, how,
                     definer(l, sym), addrsize_name(sym->addrsize));
        if (sym->pos.line)
            diag_note(&sym->pos, "it is defined here");
    }
    return s;
}

/* Find the symbol each import names: the objects', -u's and SYMBOLS's. */
static bool resolve_imports(Linker *l)
{
    bool ok = true;
    for (size_t i = 0; i < l->nobjs; i++) {
        LinkObject *o = &l->objs[i];
        for (size_t j = 0; j < o->obj.nimports; j++) {
            const ObjImport *imp = &o->obj.imports[j];
            size_t s = find_import(l, strpool_str(&o->obj.pool, imp->name), imp->addrsize,
                                   &imp->pos, "");
            o->import_sym[j] = s ? s - 1 : LINK_UNRESOLVED;
            ok = s != 0 && ok;
        }
    }
    for (size_t i = 0; i < l->nforced; i++) {
        const LinkForced *f = &l->forced[i];
        ok = find_import(l, strpool_str(&l->names, f->name), f->addrsize, NULL, " with -u") &&
             ok;
    }
    if (l->entry_named)
        ok = find_import(l, strpool_str(&l->names, l->entry_name), OBJ_ADDR_ABSOLUTE, NULL,
                         " by -e") &&
             ok;
    const Config *cfg = l->cfg;
    for (size_t i = 0; i < cfg->nsyms; i++) {
        const CfgSymbol *cs = &cfg->syms[i];
        if (cs->kind == CFG_SYM_IMPORT)
            ok = find_import(l, strpool_str(&cfg->pool, cs->name),
                             cs->direct ? OBJ_ADDR_DIRECT : OBJ_ADDR_ABSOLUTE, &cs->pos,
                             " by the linker configuration") && ok;
    }
    return ok;
}

bool link_symbol_value(Linker *l, const char *name, int32_t *value)
{
    size_t s = symbol_of(l, strpool_intern(&l->names, name));
    return s && eval_symbol(l, s - 1, value) == EVAL_OK;
}

bool link_run(Linker *l)
{
    if (!collect(l))
        return false;

    /*
     * The symbols first, since the configuration's values that name
     * symbols are computed before the segments are placed.
     */
    const Config *cfg = l->cfg;
    bool ok = define_symbols(l);
    ok = resolve_imports(l) && ok;
    if (!config_resolve(l->cfg, config_lookup, l) || !ok)
        return false;
    l->area_end = xcalloc(cfg->nmems ? cfg->nmems : 1, sizeof *l->area_end);
    uint8_t *state = xcalloc(cfg->nmems ? cfg->nmems : 1, sizeof *state);
    for (size_t m = 0; m < cfg->nmems; m++) {
        if (state[m] == AREA_TODO)
            ok = place_area(l, m, state) && ok;
    }
    free(state);
    if (!ok)
        return false;
    /* Each piece's bytes are at its load address, in its segment's load area. */
    for (size_t s = 0; s < cfg->nsegs; s++) {
        const LinkSegment *ls = &l->segs[s];
        for (size_t i = 0; i < ls->npieces; i++) {
            LinkObject *o = &l->objs[ls->pieces[i].obj];
            size_t j = ls->pieces[i].seg;
            o->seg_area[j] = cfg->segs[s].load;
            o->seg_load[j] = ls->load + (o->seg_addr[j] - ls->start);
        }
    }

    /*
     * Each area starts out as its fillval, and the space of each segment
     * in it (where it loads, and where it runs) as the segment's;
     * uninitialized bytes keep them. An area's image ends at its last
     * initialized byte unless `fill = yes`.
     */
    l->areas = xcalloc(cfg->nmems ? cfg->nmems : 1, sizeof *l->areas);
    for (size_t m = 0; m < cfg->nmems; m++) {
        const CfgMemory *mem = &cfg->mems[m];
        LinkArea *a = &l->areas[m];
        a->data = xmalloc(mem->size ? mem->size : 1);
        memset(a->data, mem->fillval, mem->size);
        a->init = xcalloc(mem->size ? mem->size : 1, sizeof *a->init);
        a->len = mem->fill ? mem->size : 0;
    }
    for (size_t s = 0; s < cfg->nsegs; s++) {
        const CfgSegment *cs = &cfg->segs[s];
        const LinkSegment *ls = &l->segs[s];
        uint8_t fillval = cs->has_fillval ? cs->fillval : cfg->mems[cs->load].fillval;
        memset(l->areas[cs->load].data + (ls->load - cfg->mems[cs->load].start), fillval,
               ls->size);
        if (cs->run != cs->load)
            memset(l->areas[cs->run].data + (ls->start - cfg->mems[cs->run].start), fillval,
                   ls->size);
    }
    for (size_t i = 0; i < l->nobjs; i++) {
        const LinkObject *o = &l->objs[i];
        for (size_t j = 0; j < o->obj.nsegs; j++) {
            const ObjSegment *sg = &o->obj.segs[j];
            LinkArea *a = &l->areas[o->seg_area[j]];
            uint32_t base = o->seg_load[j] - cfg->mems[o->seg_area[j]].start;
            for (size_t k = 0; k < sg->nruns; k++) {
                const ObjRun *r = &sg->runs[k];
                memcpy(a->data + base + r->offset, sg->data + r->offset, r->len);
                memset(a->init + base + r->offset, true, r->len);
                if (base + r->offset + r->len > a->len)
                    a->len = base + r->offset + r->len;
            }
        }
    }
    l->placed = true;
    ok = apply_fixups(l);
    ok = check_asserts(l) && ok;
    /* Every export, used or not (each error is reported once, by eval_symbol). */
    for (size_t s = 0; s < l->nsyms; s++) {
        int32_t v;
        if (eval_symbol(l, s, &v) != EVAL_OK)
            ok = false;
    }
    if (ok && l->entry_named) {
        const char *name = strpool_str(&l->names, l->entry_name);
        int32_t v;
        if (!link_symbol_value(l, name, &v)) {
            ok = false;
        } else if ((uint32_t)v > 0xFFFF) {
            diag_error(NULL, "the entry point '%s' is $%X, which is not an address", name,
                       (unsigned)(uint32_t)v);
            ok = false;
        } else {
            l->entry = (uint32_t)v;
        }
    }
    return ok;
}

/* ------------------------------------------------------------------ */
/* Output                                                              */

/* The file memory area `m` is written to, or NULL for none. */
const char *link_area_file(const Linker *l, size_t m, const char *output)
{
    const CfgMemory *mem = &l->cfg->mems[m];
    switch (mem->file) {
    case CFG_FILE_OUTPUT: return output;
    case CFG_FILE_NAMED: return strpool_str(&l->cfg->pool, mem->file_name);
    case CFG_FILE_NONE: break;
    }
    return NULL;
}

/* Append one record of a record format: `n` bytes of `data` at `addr`. */
static void put_record(StrBuf *out, CfgFormat format, uint32_t addr, const uint8_t *data, size_t n)
{
    if (format == CFG_FORMAT_FLEX) {
        /* $02, the address (high byte first), the count, the bytes. */
        char head[4] = { 0x02, (char)(addr >> 8), (char)(addr & 0xFF), (char)n };
        sb_appendn(out, head, sizeof head);
        sb_appendn(out, (const char *)data, n);
        return;
    }
    unsigned sum = (unsigned)n + (addr >> 8) + (addr & 0xFF);
    if (format == CFG_FORMAT_SREC) {
        sum += 3; /* the count includes the address and the checksum */
        sb_printf(out, "S1%02X%04X", (unsigned)n + 3, (unsigned)addr);
    } else {
        sb_printf(out, ":%02X%04X00", (unsigned)n, (unsigned)addr);
    }
    for (size_t i = 0; i < n; i++) {
        sb_printf(out, "%02X", (unsigned)data[i]);
        sum += data[i];
    }
    /* S-records: the ones' complement; Intel HEX: the two's complement. */
    unsigned check = format == CFG_FORMAT_SREC ? ~sum & 0xFF : (0x100 - (sum & 0xFF)) & 0xFF;
    sb_printf(out, "%02X\r\n", check);
}

/* Append memory area `m`'s initialized bytes as records. */
static void put_records(StrBuf *out, const Linker *l, size_t m, CfgFormat format)
{
    const LinkArea *a = &l->areas[m];
    uint32_t start = l->cfg->mems[m].start;
    uint32_t size = l->cfg->mems[m].size;
    uint32_t max = format == CFG_FORMAT_FLEX ? 255 : 16;
    uint32_t i = 0;
    while (i < size) {
        if (!a->init[i]) {
            i++;
            continue;
        }
        uint32_t n = 0;
        while (n < max && i + n < size && a->init[i + n])
            n++;
        put_record(out, format, start + i, a->data + i, n);
        i += n;
    }
}

/*
 * Append a record format's end: S-records' S9 record, with the entry
 * point's address (0 without one); Intel HEX's end record, after a type
 * 05 record with the entry point if there is one; a FLEX binary's
 * transfer address ($16 and the address), if there is an entry point.
 */
static void put_end(StrBuf *out, CfgFormat format, bool has_entry, uint32_t entry)
{
    unsigned sum = (entry >> 8) + (entry & 0xFF);
    if (format == CFG_FORMAT_SREC) {
        sb_printf(out, "S903%04X%02X\r\n", (unsigned)entry, ~(3 + sum) & 0xFF);
    } else if (format == CFG_FORMAT_IHEX) {
        if (has_entry)
            sb_printf(out, ":04000005%08X%02X\r\n", (unsigned)entry,
                      (0x100 - ((4 + 5 + sum) & 0xFF)) & 0xFF);
        sb_append(out, ":00000001FF\r\n");
    } else if (format == CFG_FORMAT_FLEX && has_entry) {
        char rec[3] = { 0x16, (char)(entry >> 8), (char)(entry & 0xFF) };
        sb_appendn(out, rec, sizeof rec);
    }
}

bool link_write(const Linker *l, const char *output)
{
    const Config *cfg = l->cfg;
    bool *written = xcalloc(cfg->nmems ? cfg->nmems : 1, sizeof *written);
    bool ok = true;
    for (size_t m = 0; m < cfg->nmems; m++) {
        const char *path = link_area_file(l, m, output);
        if (written[m] || !path)
            continue;
        CfgFormat format = config_format(cfg, m);
        StrBuf data = STRBUF_INIT;
        for (size_t k = m; k < cfg->nmems; k++) {
            const char *other = link_area_file(l, k, output);
            if (other && strcmp(other, path) == 0) {
                if (format == CFG_FORMAT_BIN)
                    sb_appendn(&data, (const char *)l->areas[k].data, l->areas[k].len);
                else
                    put_records(&data, l, k, format);
                written[k] = true;
            }
        }
        put_end(&data, format, l->has_entry, l->entry);
        ok = write_file(path, sb_cstr(&data), data.len) && ok;
        sb_free(&data);
    }
    free(written);
    return ok;
}
