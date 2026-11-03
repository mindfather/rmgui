#include "gui_compare_stats.h"
#include <string.h>

/* Every admitted population is even and has at most 600 observations/block. */
enum { MAX_EVENTS=600, MAX_POOLED=MAX_EVENTS*GUI_COMPARE_STATS_BLOCKS };

/* Latencies are copied once, retaining their complete-block provenance. */
typedef struct {
    uint64_t value;
    uint8_t block;
} sorted_sample;

/* One fixed caller-owned allocation. Prefix counts are per original block;
 * multiplicities are shared by every cell/library, never independently drawn. */
typedef struct {
    uint8_t weights[GUI_COMPARE_STATS_RESAMPLES][GUI_COMPARE_STATS_BLOCKS];
    sorted_sample sorted[GUI_COMPARE_STATS_LIBRARIES][MAX_POOLED];
    uint16_t prefix[GUI_COMPARE_STATS_LIBRARIES][MAX_POOLED+1]
        [GUI_COMPARE_STATS_BLOCKS];
    gui_compare_stats_ratio ratios[GUI_COMPARE_STATS_COMPARATORS]
        [GUI_COMPARE_STATS_RESAMPLES];
} stats_workspace;

_Static_assert(MAX_POOLED<=UINT16_MAX,"prefix counts must fit");
_Static_assert(GUI_COMPARE_STATS_BLOCKS<=UINT8_MAX,"weights must fit");
_Static_assert(GUI_COMPARE_STATS_DEADLINE_NS<=UINT64_MAX/2,
    "twice-median addition must fit");
_Static_assert(GUI_COMPARE_STATS_UCB_RANK>0 &&
    GUI_COMPARE_STATS_UCB_RANK<=GUI_COMPARE_STATS_RESAMPLES,"valid UCB rank");

size_t gui_compare_stats_expected_count(gui_compare_stats_cell cell)
{
    static const uint16_t counts[GUI_COMPARE_STATS_CELLS]={
        GUI_COMPARE_PRIMARY_CONTROLS_HOVER,GUI_COMPARE_PRIMARY_CONTROLS_HOVER,
        GUI_COMPARE_PRIMARY_CONTROLS_EDIT,GUI_COMPARE_PRIMARY_CONTROLS_EDIT,
        GUI_COMPARE_PRIMARY_DOCUMENT_SCROLL,GUI_COMPARE_PRIMARY_DOCUMENT_SCROLL,
        GUI_COMPARE_PRIMARY_DENSE_HOVER,GUI_COMPARE_PRIMARY_DENSE_HOVER,
        GUI_COMPARE_PRIMARY_DENSE_DRAG,GUI_COMPARE_PRIMARY_DENSE_DRAG,
        GUI_COMPARE_PRIMARY_DENSE_RESIZE,GUI_COMPARE_PRIMARY_DENSE_RESIZE,
        GUI_COMPARE_PRIMARY_DENSE_ANIMATION,GUI_COMPARE_PRIMARY_DENSE_ANIMATION
    };
    if ((unsigned)cell>=GUI_COMPARE_STATS_CELLS) return 0;
    return counts[cell];
}

size_t gui_compare_stats_workspace_size(void)
{
    return sizeof(stats_workspace);
}

size_t gui_compare_stats_workspace_alignment(void)
{
    return _Alignof(stats_workspace);
}

static gui_compare_stats_status validate(const gui_compare_stats_input *input)
{
    for (size_t c=0;c<GUI_COMPARE_STATS_CELLS;++c) {
        size_t count=gui_compare_stats_expected_count((gui_compare_stats_cell)c);
        for (size_t b=0;b<GUI_COMPARE_STATS_BLOCKS;++b)
            for (size_t l=0;l<GUI_COMPARE_STATS_LIBRARIES;++l) {
                const gui_compare_stats_population *p=&input->populations[c][b][l];
                uint8_t seen[MAX_EVENTS]={0};
                if (p->cell!=(gui_compare_stats_cell)c || p->block!=b ||
                    p->library!=(gui_compare_stats_library)l)
                    return GUI_COMPARE_STATS_POPULATION;
                if (p->count!=count) return GUI_COMPARE_STATS_COUNT;
                if (!p->samples) return GUI_COMPARE_STATS_ARGUMENT;
                for (size_t i=0;i<count;++i) {
                    uint32_t id=p->samples[i].event_id;
                    if (id>=count || seen[id]) return GUI_COMPARE_STATS_EVENT_ID;
                    seen[id]=1;
                    if (p->samples[i].elapsed_ns>GUI_COMPARE_STATS_DEADLINE_NS)
                        return GUI_COMPARE_STATS_DEADLINE;
                }
                /* Exact length plus unique in-range IDs proves completeness. */
            }
    }
    return GUI_COMPARE_STATS_OK;
}

static uint64_t random_next(uint64_t *state)
{
    uint64_t z=(*state+=UINT64_C(0x9e3779b97f4a7c15));
    z=(z^(z>>30))*UINT64_C(0xbf58476d1ce4e5b9);
    z=(z^(z>>27))*UINT64_C(0x94d049bb133111eb);
    return z^(z>>31);
}

static int map_block(uint64_t draw, uint8_t *block)
{
    if (draw<4) return 0;
    *block=(uint8_t)(draw%GUI_COMPARE_STATS_BLOCKS);
    return 1;
}

static int make_weights(stats_workspace *w)
{
    uint64_t state=GUI_COMPARE_STATS_SEED;
    memset(w->weights,0,sizeof w->weights);
    for (size_t r=0;r<GUI_COMPARE_STATS_RESAMPLES;++r)
        for (size_t n=0;n<GUI_COMPARE_STATS_BLOCKS;++n) {
            uint8_t block=0;
            int accepted=0;
            /* SplitMix is a permutation and its state increment is odd:
             * distinct successive draws admit at most four rejected values. */
            for (size_t attempt=0;attempt<5 && !accepted;++attempt)
                accepted=map_block(random_next(&state),&block);
            if (!accepted) return 0;
            ++w->weights[r][block];
        }
    return 1;
}

static int sample_less(sorted_sample a, sorted_sample b)
{
    return a.value<b.value || (a.value==b.value && a.block<b.block);
}

static void sample_sift(sorted_sample *a, size_t root, size_t n)
{
    while (root<n/2) {
        size_t child=2*root+1;
        if (child+1<n && sample_less(a[child],a[child+1])) ++child;
        if (!sample_less(a[root],a[child])) return;
        sorted_sample swap=a[root]; a[root]=a[child]; a[child]=swap;
        root=child;
    }
}

static void sample_sort(sorted_sample *a, size_t n)
{
    for (size_t i=n/2;i>0;--i) sample_sift(a,i-1,n);
    for (size_t end=n;end>1;--end) {
        sorted_sample swap=a[0]; a[0]=a[end-1]; a[end-1]=swap;
        sample_sift(a,0,end-1);
    }
}

static void prepare_cell(const gui_compare_stats_input *input, size_t cell,
    stats_workspace *w, size_t count, size_t groups[GUI_COMPARE_STATS_LIBRARIES])
{
    for (size_t l=0;l<GUI_COMPARE_STATS_LIBRARIES;++l) {
        sorted_sample *sorted=w->sorted[l];
        for (size_t b=0;b<GUI_COMPARE_STATS_BLOCKS;++b) {
            const gui_compare_stats_sample *samples=input->populations[cell][b][l].samples;
            for (size_t i=0;i<count;++i)
                sorted[b*count+i]=(sorted_sample){samples[i].elapsed_ns,(uint8_t)b};
        }
        size_t n=count*GUI_COMPARE_STATS_BLOCKS;
        sample_sort(sorted,n);
        memset(w->prefix[l][0],0,sizeof w->prefix[l][0]);
        size_t group=0;
        for (size_t i=0;i<n;) {
            uint64_t value=sorted[i].value;
            memcpy(w->prefix[l][group+1],w->prefix[l][group],
                sizeof w->prefix[l][group]);
            do {
                ++w->prefix[l][group+1][sorted[i].block];
                ++i;
            } while (i<n && sorted[i].value==value);
            /* Equal values share a prefix endpoint; no rank distinguishes
             * their ordering. Compaction never overwrites unread samples. */
            sorted[group++].value=value;
        }
        groups[l]=group;
    }
}

static size_t weighted_prefix(const stats_workspace *w, size_t library,
    size_t end, const uint8_t weights[GUI_COMPARE_STATS_BLOCKS])
{
    size_t count=0;
    for (size_t b=0;b<GUI_COMPARE_STATS_BLOCKS;++b)
        count+=(size_t)w->prefix[library][end][b]*weights[b];
    return count;
}

/* Return the first one-based prefix containing the requested one-based rank. */
static size_t weighted_rank(const stats_workspace *w, size_t library, size_t n,
    const uint8_t weights[GUI_COMPARE_STATS_BLOCKS], size_t rank, size_t first)
{
    size_t lo=first,hi=n;
    while (lo<hi) {
        size_t mid=lo+(hi-lo)/2;
        if (weighted_prefix(w,library,mid,weights)>=rank) hi=mid;
        else lo=mid+1;
    }
    return lo;
}

static int twice_median(const stats_workspace *w, size_t library, size_t n,
    size_t groups, const uint8_t weights[GUI_COMPARE_STATS_BLOCKS], uint64_t *median)
{
    size_t lower=weighted_rank(w,library,groups,weights,n/2,1);
    size_t upper=lower;
    if (weighted_prefix(w,library,lower,weights)<n/2+1)
        upper=weighted_rank(w,library,groups,weights,n/2+1,lower+1);
    uint64_t a=w->sorted[library][lower-1].value;
    uint64_t b=w->sorted[library][upper-1].value;
    if (a>UINT64_MAX-b) return 0;
    *median=a+b;
    return 1;
}

/* Validation bounds each operand by 2*deadline, so checked maximum products
 * below cover every later sort comparison and exact threshold comparison. */
static int ratio_arithmetic_fits(void)
{
    __uint128_t max=(__uint128_t)-1;
    __uint128_t bound=(__uint128_t)GUI_COMPARE_STATS_DEADLINE_NS*2;
    return bound<=max/bound && bound<=max/11;
}

static int ratio_less(gui_compare_stats_ratio a, gui_compare_stats_ratio b)
{
    return (__uint128_t)a.numerator*b.denominator<
        (__uint128_t)b.numerator*a.denominator;
}

static void ratio_sift(gui_compare_stats_ratio *a, size_t root, size_t n)
{
    while (root<n/2) {
        size_t child=2*root+1;
        if (child+1<n && ratio_less(a[child],a[child+1])) ++child;
        if (!ratio_less(a[root],a[child])) return;
        gui_compare_stats_ratio swap=a[root]; a[root]=a[child]; a[child]=swap;
        root=child;
    }
}

static void ratio_sort(gui_compare_stats_ratio *a, size_t n)
{
    for (size_t i=n/2;i>0;--i) ratio_sift(a,i-1,n);
    for (size_t end=n;end>1;--end) {
        gui_compare_stats_ratio swap=a[0]; a[0]=a[end-1]; a[end-1]=swap;
        ratio_sift(a,0,end-1);
    }
}

static gui_compare_stats_status analyze_cell(const gui_compare_stats_input *input,
    size_t cell, stats_workspace *w, gui_compare_stats_result *result)
{
    size_t count=gui_compare_stats_expected_count((gui_compare_stats_cell)cell);
    size_t n=count*GUI_COMPARE_STATS_BLOCKS;
    uint8_t unit[GUI_COMPARE_STATS_BLOCKS];
    uint64_t medians[GUI_COMPARE_STATS_LIBRARIES];
    size_t groups[GUI_COMPARE_STATS_LIBRARIES];
    memset(unit,1,sizeof unit);
    prepare_cell(input,cell,w,count,groups);
    for (size_t l=0;l<GUI_COMPARE_STATS_LIBRARIES;++l)
        if (!twice_median(w,l,n,groups[l],unit,&medians[l]))
            return GUI_COMPARE_STATS_OVERFLOW;
    for (size_t k=0;k<GUI_COMPARE_STATS_COMPARATORS;++k) {
        if (!medians[k+1]) return GUI_COMPARE_STATS_DENOMINATOR;
        result->cells[cell][k].point=(gui_compare_stats_ratio){medians[0],medians[k+1]};
    }
    for (size_t r=0;r<GUI_COMPARE_STATS_RESAMPLES;++r) {
        for (size_t l=0;l<GUI_COMPARE_STATS_LIBRARIES;++l)
            if (!twice_median(w,l,n,groups[l],w->weights[r],&medians[l]))
                return GUI_COMPARE_STATS_OVERFLOW;
        for (size_t k=0;k<GUI_COMPARE_STATS_COMPARATORS;++k) {
            if (!medians[k+1]) return GUI_COMPARE_STATS_DENOMINATOR;
            w->ratios[k][r]=(gui_compare_stats_ratio){medians[0],medians[k+1]};
        }
    }
    for (size_t k=0;k<GUI_COMPARE_STATS_COMPARATORS;++k) {
        gui_compare_stats_component *component=&result->cells[cell][k];
        ratio_sort(w->ratios[k],GUI_COMPARE_STATS_RESAMPLES);
        component->upper=w->ratios[k][GUI_COMPARE_STATS_UCB_RANK-1];
        component->target_met=(__uint128_t)10*component->upper.numerator<=
            (__uint128_t)(k==0 ? 11 : 9)*component->upper.denominator;
        result->all_targets_met &= component->target_met;
    }
    return GUI_COMPARE_STATS_OK;
}

gui_compare_stats_status gui_compare_stats_analyze(
    const gui_compare_stats_input *input, void *workspace, size_t workspace_size,
    gui_compare_stats_result *result)
{
    if (!input || !workspace || !result) return GUI_COMPARE_STATS_ARGUMENT;
    if (workspace_size<sizeof(stats_workspace) ||
        (uintptr_t)workspace%_Alignof(stats_workspace)) return GUI_COMPARE_STATS_WORKSPACE;
    gui_compare_stats_status status=validate(input);
    if (status!=GUI_COMPARE_STATS_OK) return status;
    if (!ratio_arithmetic_fits()) return GUI_COMPARE_STATS_OVERFLOW;
    stats_workspace *w=workspace;
    if (!make_weights(w)) return GUI_COMPARE_STATS_OVERFLOW;
    gui_compare_stats_result calculated={.all_targets_met=1};
    for (size_t c=0;c<GUI_COMPARE_STATS_CELLS;++c) {
        status=analyze_cell(input,c,w,&calculated);
        if (status!=GUI_COMPARE_STATS_OK) return status;
    }
    *result=calculated;
    return GUI_COMPARE_STATS_OK;
}
