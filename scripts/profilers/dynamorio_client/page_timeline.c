/**
 * @file page_timeline.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Claude-Haiku-5.5 opencode-go
 * @brief DynamoRIO client: per-page access heatmap over time chunks and reuse intervals
 * @version 0.1
 * @date Created: 2026-11-29
 * @modified Last Modified: 2026-11-29
 *
 * @copyright Copyright (c) 2026
 */

/*
 * Options (passed after "-c <lib>" and before "--"):
 *   -outdir <dir>      directory for the output CSVs (must exist)
 *   -chunk_refs <n>    memory references per time chunk (default 1000000)
 *   -page_shift <n>    log2 of the page size (default 12, 4 KiB pages)
 *
 * Time is measured in memory references per thread, so chunks are the same
 * across runs. Each thread writes pages_t<tid>.csv (chunk, page, accesses) and
 * reuse_t<tid>.csv (log2 bucket of references since the previous access to the
 * same page, count), plus a summary line with the total reference count.
 */

#include <stdlib.h>
#include <string.h>
#include "dr_api.h"
#include "drmgr.h"
#include "drreg.h"
#include "drutil.h"
#include "drx.h"

#define DEFAULT_CHUNK_REFS 1000000ULL
#define DEFAULT_PAGE_SHIFT 12
#define REUSE_BUCKETS 64

typedef struct _entry_t {
    uint64 chunk;
    uint64 page;
    uint64 count;
    bool used;
} entry_t;

typedef struct _htab_t {
    entry_t *slots;
    size_t cap;
    size_t used;
} htab_t;

typedef struct _per_thread_t {
    uint64 refs;
    htab_t heat;   /* (chunk, page) -> accesses */
    htab_t last;   /* (0, page) -> refs + 1 at last access */
    uint64 reuse[REUSE_BUCKETS];
} per_thread_t;

static client_id_t client_id;
static int tls_idx;
static const char *outdir = NULL;
static uint64 chunk_refs = DEFAULT_CHUNK_REFS;
static uint page_shift = DEFAULT_PAGE_SHIFT;

static uint64
hash_key(uint64 chunk, uint64 page)
{
    uint64 h = chunk * 0x9E3779B97F4A7C15ULL ^ (page + 0x632BE59BD9B4E019ULL);
    h ^= h >> 29;
    return h;
}

static void
htab_init(htab_t *h, size_t cap)
{
    h->cap = cap;
    h->used = 0;
    h->slots = dr_raw_mem_alloc(cap * sizeof(entry_t), DR_MEMPROT_READ | DR_MEMPROT_WRITE,
                                NULL);
    DR_ASSERT(h->slots != NULL);
    memset(h->slots, 0, cap * sizeof(entry_t));
}

static void htab_free(htab_t *h)
{
    dr_raw_mem_free(h->slots, h->cap * sizeof(entry_t));
}

static uint64 *htab_slot(htab_t *h, uint64 chunk, uint64 page);

static void
htab_grow(htab_t *h)
{
    entry_t *old = h->slots;
    size_t old_cap = h->cap;
    htab_init(h, old_cap * 2);
    for (size_t i = 0; i < old_cap; i++) {
        if (old[i].used) {
            uint64 *v = htab_slot(h, old[i].chunk, old[i].page);
            *v = old[i].count;
        }
    }
    dr_raw_mem_free(old, old_cap * sizeof(entry_t));
}

/* Returns a pointer to the counter for (chunk, page), inserting it if missing */
static uint64 *
htab_slot(htab_t *h, uint64 chunk, uint64 page)
{
    if ((h->used + 1) * 10 > h->cap * 7)
        htab_grow(h);
    size_t mask = h->cap - 1;
    size_t i = hash_key(chunk, page) & mask;
    while (h->slots[i].used) {
        if (h->slots[i].chunk == chunk && h->slots[i].page == page)
            return &h->slots[i].count;
        i = (i + 1) & mask;
    }
    h->slots[i].used = true;
    h->slots[i].chunk = chunk;
    h->slots[i].page = page;
    h->slots[i].count = 0;
    h->used++;
    return &h->slots[i].count;
}

static void
on_mem_ref(ptr_uint_t addr)
{
    void *drcontext = dr_get_current_drcontext();
    per_thread_t *d = drmgr_get_tls_field(drcontext, tls_idx);
    uint64 page = (uint64)addr >> page_shift;
    uint64 chunk = d->refs / chunk_refs;

    (*htab_slot(&d->heat, chunk, page))++;

    uint64 *last = htab_slot(&d->last, 0, page);
    if (*last != 0) {
        uint64 interval = d->refs - (*last - 1);
        uint bucket = 0;
        while ((interval >> bucket) > 1)
            bucket++;
        d->reuse[bucket]++;
    }
    *last = d->refs + 1;
    d->refs++;
}

static void
dump_thread(void *drcontext, per_thread_t *d)
{
    char path[512];
    uint64 tid = dr_get_thread_id(drcontext);
    file_t f;

    dr_snprintf(path, sizeof(path), "%s/pages_t%llu.csv", outdir, (unsigned long long)tid);
    f = dr_open_file(path, DR_FILE_WRITE_OVERWRITE);
    DR_ASSERT(f != INVALID_FILE);
    dr_fprintf(f, "chunk,page,accesses\n");
    for (size_t i = 0; i < d->heat.cap; i++) {
        entry_t *e = &d->heat.slots[i];
        if (e->used)
            dr_fprintf(f, "%llu,%llu,%llu\n", (unsigned long long)e->chunk,
                       (unsigned long long)e->page, (unsigned long long)e->count);
    }
    dr_close_file(f);

    dr_snprintf(path, sizeof(path), "%s/reuse_t%llu.csv", outdir, (unsigned long long)tid);
    f = dr_open_file(path, DR_FILE_WRITE_OVERWRITE);
    DR_ASSERT(f != INVALID_FILE);
    dr_fprintf(f, "log2_refs_since_last_access,count\n");
    for (int b = 0; b < REUSE_BUCKETS; b++) {
        if (d->reuse[b] != 0)
            dr_fprintf(f, "%d,%llu\n", b, (unsigned long long)d->reuse[b]);
    }
    dr_fprintf(f, "# total_refs=%llu chunk_refs=%llu page_shift=%u\n",
               (unsigned long long)d->refs, (unsigned long long)chunk_refs, page_shift);
    dr_close_file(f);
}

static void
event_thread_init(void *drcontext)
{
    per_thread_t *d = dr_thread_alloc(drcontext, sizeof(per_thread_t));
    DR_ASSERT(d != NULL);
    memset(d, 0, sizeof(*d));
    htab_init(&d->heat, 1 << 16);
    htab_init(&d->last, 1 << 16);
    drmgr_set_tls_field(drcontext, tls_idx, d);
}

static void
event_thread_exit(void *drcontext)
{
    per_thread_t *d = drmgr_get_tls_field(drcontext, tls_idx);
    dump_thread(drcontext, d);
    htab_free(&d->heat);
    htab_free(&d->last);
    dr_thread_free(drcontext, d, sizeof(per_thread_t));
}

static dr_emit_flags_t
event_bb_app2app(void *drcontext, void *tag, instrlist_t *bb, bool for_trace,
                 bool translating)
{
    if (!drutil_expand_rep_string(drcontext, bb))
        DR_ASSERT(false);
    if (!drx_expand_scatter_gather(drcontext, bb, NULL))
        DR_ASSERT(false);
    return DR_EMIT_DEFAULT;
}

static void
insert_mem_ref(void *drcontext, instrlist_t *bb, instr_t *where, opnd_t ref)
{
    reg_id_t reg_addr, reg_tmp;
    if (drreg_reserve_register(drcontext, bb, where, NULL, &reg_addr) != DRREG_SUCCESS ||
        drreg_reserve_register(drcontext, bb, where, NULL, &reg_tmp) != DRREG_SUCCESS)
        DR_ASSERT(false);
    if (!drutil_insert_get_mem_addr(drcontext, bb, where, ref, reg_addr, reg_tmp))
        DR_ASSERT(false);
    dr_insert_clean_call(drcontext, bb, where, (void *)on_mem_ref, false, 1,
                         opnd_create_reg(reg_addr));
    if (drreg_unreserve_register(drcontext, bb, where, reg_addr) != DRREG_SUCCESS ||
        drreg_unreserve_register(drcontext, bb, where, reg_tmp) != DRREG_SUCCESS)
        DR_ASSERT(false);
}

/* Only blocks in the application executable are instrumented. Libraries (MPI,
 * libc, UCX) would otherwise dominate the trace, e.g. MPI_Init alone is ~10^8 refs.
 * The range is read once at client init, since module lookups are not allowed
 * from the instrumentation events. */
static app_pc main_start = NULL;
static app_pc main_end = NULL;

static bool
in_main_module(app_pc pc)
{
    return main_start == NULL || (pc >= main_start && pc < main_end);
}

static dr_emit_flags_t
event_app_instruction(void *drcontext, void *tag, instrlist_t *bb, instr_t *where,
                      bool for_trace, bool translating, void *user_data)
{
    int i;
    instr_t *instr = drmgr_orig_app_instr_for_operands(drcontext);
    if (instr == NULL || (!instr_reads_memory(instr) && !instr_writes_memory(instr)))
        return DR_EMIT_DEFAULT;
    if (!in_main_module((app_pc)tag))
        return DR_EMIT_DEFAULT;
    DR_ASSERT(instr_is_app(instr));

    for (i = 0; i < instr_num_srcs(instr); i++) {
        opnd_t src = instr_get_src(instr, i);
        if (opnd_is_memory_reference(src))
            insert_mem_ref(drcontext, bb, where, src);
    }
    for (i = 0; i < instr_num_dsts(instr); i++) {
        opnd_t dst = instr_get_dst(instr, i);
        if (opnd_is_memory_reference(dst))
            insert_mem_ref(drcontext, bb, where, dst);
    }
    return DR_EMIT_DEFAULT;
}

static void
parse_options(int argc, const char *argv[])
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-outdir") == 0 && i + 1 < argc) {
            outdir = argv[++i];
        } else if (strcmp(argv[i], "-chunk_refs") == 0 && i + 1 < argc) {
            chunk_refs = strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-page_shift") == 0 && i + 1 < argc) {
            page_shift = (uint)strtoul(argv[++i], NULL, 10);
        } else {
            dr_fprintf(STDERR, "page_timeline: unknown option %s\n", argv[i]);
            dr_abort();
        }
    }
    if (outdir == NULL || chunk_refs == 0) {
        dr_fprintf(STDERR, "page_timeline: -outdir and a nonzero -chunk_refs are required\n");
        dr_abort();
    }
}

DR_EXPORT void
dr_client_main(client_id_t id, int argc, const char *argv[])
{
    drreg_options_t ops = { sizeof(ops), 3, false };
    client_id = id;
    dr_set_client_name("DynamoRIO Client 'page_timeline'", "https://dynamorio.org");
    parse_options(argc, argv);

    if (!drmgr_init() || drreg_init(&ops) != DRREG_SUCCESS || !drutil_init() ||
        !drx_init())
        DR_ASSERT(false);

    if (!drmgr_register_thread_init_event(event_thread_init) ||
        !drmgr_register_thread_exit_event(event_thread_exit) ||
        !drmgr_register_bb_app2app_event(event_bb_app2app, NULL) ||
        !drmgr_register_bb_instrumentation_event(NULL, event_app_instruction, NULL))
        DR_ASSERT(false);

    tls_idx = drmgr_register_tls_field();
    DR_ASSERT(tls_idx != -1);

    module_data_t *main_mod = dr_get_main_module();
    if (main_mod != NULL) {
        main_start = main_mod->start;
        main_end = main_mod->end;
        dr_free_module_data(main_mod);
    } else {
        dr_fprintf(STDERR, "page_timeline: main module unknown, tracing all code\n");
    }
}
