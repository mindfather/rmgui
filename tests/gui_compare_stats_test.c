/* Standalone translation unit: inclusion keeps reproducibility primitives
 * private while testing their frozen vectors and rejection boundaries. */
#include "gui_compare_stats.c"
#include <stdio.h>
#include <stdlib.h>

static size_t checks,failures;
static gui_compare_stats_input matrix;
static gui_compare_stats_sample samples[GUI_COMPARE_STATS_CELLS]
    [GUI_COMPARE_STATS_BLOCKS][GUI_COMPARE_STATS_LIBRARIES][MAX_EVENTS];
static gui_compare_stats_result result;
static void *workspace;
static size_t workspace_bytes;
/* Independently supplied valid populations; do not derive the test census
 * from the implementation's query, which could hide a wrong admitted count. */
static const size_t census[14]={110,110,200,200,100,100,20,20,200,200,200,200,600,600};

static void assertion(int condition, const char *name)
{
    ++checks;
    if (!condition) { ++failures; fprintf(stderr,"FAIL gui compare stats: %s\n",name); }
}

static int equal_ratio(gui_compare_stats_ratio a, uint64_t n, uint64_t d)
{
    return (__uint128_t)a.numerator*d==(__uint128_t)n*a.denominator;
}

static void fill(void)
{
    static const uint64_t latencies[3]={99,90,110};
    for (size_t c=0;c<GUI_COMPARE_STATS_CELLS;++c) {
        size_t count=census[c];
        for (size_t b=0;b<GUI_COMPARE_STATS_BLOCKS;++b)
            for (size_t l=0;l<GUI_COMPARE_STATS_LIBRARIES;++l) {
                matrix.populations[c][b][l]=(gui_compare_stats_population){
                    (gui_compare_stats_cell)c,b,(gui_compare_stats_library)l,
                    samples[c][b][l],count};
                for (size_t i=0;i<count;++i)
                    samples[c][b][l][i]=(gui_compare_stats_sample){
                        (uint32_t)(count-1-i),latencies[l]};
            }
    }
}

static void constant_population(size_t cell, size_t block, size_t library, uint64_t value)
{
    size_t count=matrix.populations[cell][block][library].count;
    for (size_t i=0;i<count;++i) samples[cell][block][library][i].elapsed_ns=value;
}

static uint64_t input_fingerprint(void)
{
    uint64_t hash=UINT64_C(14695981039346656037);
    for (size_t c=0;c<GUI_COMPARE_STATS_CELLS;++c)
        for (size_t b=0;b<GUI_COMPARE_STATS_BLOCKS;++b)
            for (size_t l=0;l<GUI_COMPARE_STATS_LIBRARIES;++l) {
                const gui_compare_stats_population *p=&matrix.populations[c][b][l];
                hash=(hash^(uint64_t)p->cell)*UINT64_C(1099511628211);
                hash=(hash^p->block)*UINT64_C(1099511628211);
                hash=(hash^(uint64_t)p->library)*UINT64_C(1099511628211);
                hash=(hash^p->count)*UINT64_C(1099511628211);
                hash=(hash^(uintptr_t)p->samples)*UINT64_C(1099511628211);
                size_t count=census[c];
                for (size_t i=0;i<count;++i) {
                    hash=(hash^samples[c][b][l][i].event_id)*UINT64_C(1099511628211);
                    hash=(hash^samples[c][b][l][i].elapsed_ns)*UINT64_C(1099511628211);
                }
            }
    return hash;
}

static void expect_error(gui_compare_stats_status expected, const char *name)
{
    unsigned char before[sizeof result];
    memset(&result,0xa5,sizeof result);
    memcpy(before,&result,sizeof result);
    uint64_t fingerprint=input_fingerprint();
    assertion(gui_compare_stats_analyze(&matrix,workspace,workspace_bytes,&result)==expected,name);
    assertion(memcmp(before,&result,sizeof result)==0,"failure leaves result unchanged");
    assertion(input_fingerprint()==fingerprint,"failure preserves input");
}

/* Separate arithmetic expression and a materialized reference, not prefix
 * counts, weighted selection, engine sorting or engine PRNG helpers. */
static uint64_t reference_random(uint64_t *state)
{
    *state=*state+UINT64_C(0x9e3779b97f4a7c15);
    uint64_t value=*state;
    value^=value>>30; value*=UINT64_C(0xbf58476d1ce4e5b9);
    value^=value>>27; value*=UINT64_C(0x94d049bb133111eb);
    value^=value>>31;
    return value;
}

static void random_vectors(void)
{
    static const uint64_t frozen[]={
        UINT64_C(0xe220a8397b1dcdaf),UINT64_C(0x6e789e6aa1b965f4),
        UINT64_C(0x06c45d188009454f),UINT64_C(0xf88bb8a8724c81ec),
        UINT64_C(0x1b39896a51a8749b)
    };
    uint64_t engine=0,reference=0;
    for (size_t i=0;i<sizeof frozen/sizeof frozen[0];++i) {
        assertion(random_next(&engine)==frozen[i],"SplitMix64 frozen seed-zero vector");
        assertion(reference_random(&reference)==frozen[i],"independent reference frozen vector");
    }
    for (uint64_t draw=0;draw<4;++draw) {
        uint8_t block=77;
        assertion(!map_block(draw,&block) && block==77,"reject draws 0..3 without output mutation");
    }
    static const uint8_t mapped[12]={4,5,6,7,8,9,10,11,0,1,2,3};
    for (uint64_t draw=4;draw<16;++draw) {
        uint8_t block=77;
        assertion(map_block(draw,&block) && block==mapped[draw-4],"unbiased modulo boundary mapping");
    }
    uint8_t block=77;
    assertion(map_block(UINT64_MAX,&block) && block==3,"maximum unsigned draw mapping");
}

static int value_order(const void *a, const void *b)
{
    uint64_t x=*(const uint64_t *)a,y=*(const uint64_t *)b;
    return (x>y)-(x<y);
}

static int reference_ratio_order(const void *a, const void *b)
{
    const gui_compare_stats_ratio *x=a,*y=b;
    /* Reference fixtures are below 10000ns, so these products fit uint64_t. */
    uint64_t left=x->numerator*y->denominator,right=y->numerator*x->denominator;
    return (left>right)-(left<right);
}

/* Each half-block is constant. Materializing its two representatives is
 * exactly equivalent to repeating each value count/2 times in the full even
 * census, including the middle pair. Sorting 24 values is independent of the
 * engine's one-time sorted arrays, block labels and weighted prefix search. */
static void materialized_medians(const uint64_t profile[12][3][2],
    const size_t selected[12], uint64_t medians[3])
{
    for (size_t l=0;l<3;++l) {
        uint64_t values[24];
        for (size_t b=0;b<12;++b) {
            values[2*b]=profile[selected[b]][l][0];
            values[2*b+1]=profile[selected[b]][l][1];
        }
        qsort(values,24,sizeof values[0],value_order);
        medians[l]=values[11]+values[12];
    }
}

static void reference_cell(size_t cell)
{
    static gui_compare_stats_ratio reference[2][100000];
    uint64_t profile[12][3][2],medians[3];
    size_t selected[12];
    for (size_t b=0;b<12;++b) {
        selected[b]=b;
        for (size_t l=0;l<3;++l) {
            size_t count=matrix.populations[cell][b][l].count;
            profile[b][l][0]=samples[cell][b][l][0].elapsed_ns;
            profile[b][l][1]=samples[cell][b][l][count/2].elapsed_ns;
        }
    }
    /* C11 does not implicitly add const through nested array pointers. */
    materialized_medians((const uint64_t (*)[3][2])profile,selected,medians);
    for (size_t k=0;k<2;++k)
        assertion(equal_ratio(result.cells[cell][k].point,medians[0],medians[k+1]),
            "point estimate agrees with independent materialization");
    uint64_t state=UINT64_C(0x524d475549313234);
    for (size_t r=0;r<100000;++r) {
        for (size_t b=0;b<12;++b) {
            uint64_t draw;
            do { draw=reference_random(&state); } while (draw<UINT64_C(4));
            selected[b]=(size_t)(draw%UINT64_C(12));
        }
        materialized_medians((const uint64_t (*)[3][2])profile,selected,medians);
        for (size_t k=0;k<2;++k)
            reference[k][r]=(gui_compare_stats_ratio){medians[0],medians[k+1]};
    }
    for (size_t k=0;k<2;++k) {
        qsort(reference[k],100000,sizeof reference[k][0],reference_ratio_order);
        gui_compare_stats_ratio upper=reference[k][94999];
        assertion(equal_ratio(result.cells[cell][k].upper,upper.numerator,upper.denominator),
            "rank-95000 UCB agrees with independent materialized resampling");
    }
}

static void exact_targets(void)
{
    fill();
    /* Correlated block multipliers preserve both target ratios under every
     * shared resample; independent library draws would inflate their UCBs. */
    for (size_t b=0;b<12;++b) {
        constant_population(4,b,0,99*(b+1));
        constant_population(4,b,1,90*(b+1));
        constant_population(4,b,2,110*(b+1));
    }
    uint64_t fingerprint=input_fingerprint();
    gui_compare_stats_status status=gui_compare_stats_analyze(&matrix,workspace,workspace_bytes,&result);
    assertion(status==GUI_COMPARE_STATS_OK,"complete target-boundary analysis succeeds");
    if (status!=GUI_COMPARE_STATS_OK) return;
    assertion(result.all_targets_met,"all 28 exact target equalities pass");
    for (size_t c=0;c<14;++c) {
        assertion(equal_ratio(result.cells[c][0].point,99,90),"pooled Qt exact target point");
        assertion(equal_ratio(result.cells[c][1].point,99,110),"pooled ImGui exact target point");
        assertion(equal_ratio(result.cells[c][0].upper,99,90),"shared Qt exact target UCB");
        assertion(equal_ratio(result.cells[c][1].upper,99,110),"shared ImGui exact target UCB");
    }
    assertion(input_fingerprint()==fingerprint,"successful analysis preserves arrays and descriptors");

    /* One miss, not failure of both families, must break the conjunction. */
    for (size_t b=0;b<12;++b) constant_population(13,b,1,89);
    status=gui_compare_stats_analyze(&matrix,workspace,workspace_bytes,&result);
    assertion(status==GUI_COMPARE_STATS_OK,"single-component miss is a valid analysis");
    if (status!=GUI_COMPARE_STATS_OK) return;
    size_t misses=0;
    for (size_t c=0;c<14;++c) for (size_t k=0;k<2;++k)
        misses+=(size_t)!result.cells[c][k].target_met;
    assertion(!result.all_targets_met && misses==1,"one of 28 misses rejects statistical conjunction");
}

static void pooled_and_reference(void)
{
    fill();
    for (size_t b=0;b<12;++b) {
        constant_population(1,b,0,100); /* 100/90 exceeds Qt target. */
        constant_population(1,b,2,120);
        constant_population(2,b,0,100); /* 100/110 exceeds ImGui target. */
        constant_population(2,b,1,100);
        constant_population(3,b,0,b<6 ? 2 : 200);
        constant_population(3,b,1,b<6 ? 2 : 20);
        constant_population(5,b,0,0); /* Zero numerator remains legal. */
        for (size_t l=0;l<3;++l) {
            size_t count=matrix.populations[6][b][l].count;
            for (size_t i=0;i<count;++i)
                samples[6][b][l][i].elapsed_ns=l==0 ? (uint64_t)(i%2) : 2;
            constant_population(9,b,l,GUI_COMPARE_STATS_DEADLINE_NS);
        }
        static const size_t reference_cells[2]={7,13};
        for (size_t c=0;c<2;++c) for (size_t l=0;l<3;++l) {
            size_t cell=reference_cells[c],count=matrix.populations[cell][b][l].count;
            for (size_t i=0;i<count;++i) {
                size_t half=i/(count/2);
                samples[cell][b][l][i].elapsed_ns=
                    1+((b*37+l*53+half*101+c*211)*(b+3+half*7))%2003;
            }
        }
    }
    gui_compare_stats_status status=gui_compare_stats_analyze(&matrix,workspace,workspace_bytes,&result);
    assertion(status==GUI_COMPARE_STATS_OK,"heterogeneous reference matrix succeeds");
    if (status!=GUI_COMPARE_STATS_OK) return;
    assertion(!result.cells[1][0].target_met && result.cells[1][1].target_met,
        "100/90 fails Qt alone");
    assertion(result.cells[2][0].target_met && !result.cells[2][1].target_met,
        "100/110 fails ImGui alone");
    assertion(equal_ratio(result.cells[3][0].point,101,11),"pooled median ratio is 101/11");
    assertion(!equal_ratio(result.cells[3][0].point,11,2),"mean block ratio 5.5 is not the estimator");
    assertion(result.cells[5][0].point.numerator==0 && result.cells[5][1].upper.numerator==0,
        "zero observations and zero numerator are legal");
    assertion(equal_ratio(result.cells[6][0].point,1,4) &&
        result.cells[6][0].point.numerator==1,"half-nanosecond median is retained exactly");
    assertion(equal_ratio(result.cells[9][0].point,1,1) &&
        result.cells[9][0].point.numerator==UINT64_C(4000000000),
        "inclusive deadline and maximum twice-median avoid overflow");
    assertion(!result.all_targets_met,"heterogeneous failed targets do not pass conjunction");
    reference_cell(7);
    reference_cell(13);
}

static void malformed_populations(void)
{
    fill();
    for (size_t c=0;c<14;++c) for (size_t l=0;l<3;++l)
        matrix.populations[c][11][l].count=0;
    expect_error(GUI_COMPARE_STATS_COUNT,"missing whole final block across every cell and library");
    fill(); matrix.populations[0][0][0].count=109;
    expect_error(GUI_COMPARE_STATS_COUNT,"wrong count is not silently selected");
    fill(); matrix.populations[0][0][0].count=111;
    expect_error(GUI_COMPARE_STATS_COUNT,"extra observation is not silently removed");
    fill(); samples[0][0][0][1].event_id=samples[0][0][0][0].event_id;
    expect_error(GUI_COMPARE_STATS_EVENT_ID,"duplicate plus missing ID at unchanged length");
    fill(); samples[0][0][0][0].event_id=110;
    expect_error(GUI_COMPARE_STATS_EVENT_ID,"out-of-range primary ordinal");
    fill(); matrix.populations[0][0][0].cell=GUI_COMPARE_CONTROLS_HOVER_DPR2;
    expect_error(GUI_COMPARE_STATS_POPULATION,"wrong cell tag despite same population width");
    fill(); matrix.populations[0][0][0].block=1;
    expect_error(GUI_COMPARE_STATS_POPULATION,"wrong block tag despite same population width");
    fill(); matrix.populations[0][0][0].library=GUI_COMPARE_QT;
    expect_error(GUI_COMPARE_STATS_POPULATION,"wrong library tag despite same population width");
    fill(); matrix.populations[0][0][0].samples=NULL;
    expect_error(GUI_COMPARE_STATS_ARGUMENT,"missing sample array");
    fill(); samples[0][0][0][0].elapsed_ns=GUI_COMPARE_STATS_DEADLINE_NS+1;
    expect_error(GUI_COMPARE_STATS_DEADLINE,"operational deadline overflow");
    fill(); samples[0][0][0][0].elapsed_ns=UINT64_MAX;
    expect_error(GUI_COMPARE_STATS_DEADLINE,"integer-overflow-sized latency rejected before arithmetic");
    fill();
    for (size_t b=0;b<12;++b) constant_population(0,b,1,0);
    expect_error(GUI_COMPARE_STATS_DENOMINATOR,"zero comparator point median");
    fill();
    for (size_t b=0;b<5;++b) constant_population(0,b,2,0);
    expect_error(GUI_COMPARE_STATS_DENOMINATOR,"positive point but zero resampled comparator median");
}

static void bad_arguments(void)
{
    fill();
    assertion(gui_compare_stats_analyze(NULL,workspace,workspace_bytes,&result)==
        GUI_COMPARE_STATS_ARGUMENT,"null input rejected");
    assertion(gui_compare_stats_analyze(&matrix,NULL,workspace_bytes,&result)==
        GUI_COMPARE_STATS_ARGUMENT,"null workspace rejected");
    assertion(gui_compare_stats_analyze(&matrix,workspace,workspace_bytes,NULL)==
        GUI_COMPARE_STATS_ARGUMENT,"null result rejected");
    assertion(gui_compare_stats_analyze(&matrix,workspace,workspace_bytes-1,&result)==
        GUI_COMPARE_STATS_WORKSPACE,"undersized caller workspace rejected");
    assertion(gui_compare_stats_analyze(&matrix,(unsigned char *)workspace+1,
        workspace_bytes,&result)==GUI_COMPARE_STATS_WORKSPACE,"misaligned caller workspace rejected");
    assertion(gui_compare_stats_expected_count((gui_compare_stats_cell)-1)==0 &&
        gui_compare_stats_expected_count((gui_compare_stats_cell)14)==0,"invalid cell census query");
}

int main(void)
{
    workspace_bytes=gui_compare_stats_workspace_size();
    workspace=malloc(workspace_bytes+gui_compare_stats_workspace_alignment());
    if (!workspace) { fputs("FAIL allocating statistics test workspace\n",stderr); return 1; }
    random_vectors(); bad_arguments(); malformed_populations();
    exact_targets(); pooled_and_reference();
    free(workspace);
    printf("gui compare stats: %zu checks, %zu failures\n",checks,failures);
    return failures ? 1 : 0;
}
