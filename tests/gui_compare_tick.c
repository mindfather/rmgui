#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "gui_compare_tick.h"
#include "gui_compare_fixture.h"
#include <errno.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { TICK_MUTEX=1, TICK_COND=2, TICK_ATTR=4 };

#ifdef GUI_COMPARE_TICK_TEST
enum tick_test_operation {
    TEST_MUTEX_INIT, TEST_ATTR_INIT, TEST_ATTR_CLOCK, TEST_COND_INIT,
    TEST_ATTR_DESTROY, TEST_CREATE, TEST_WAIT, TEST_COND_DESTROY,
    TEST_MUTEX_DESTROY, TEST_WORKER_LOCK, TEST_WORKER_UNLOCK, TEST_OPERATION_COUNT
};
static struct {
    int fail[TEST_OPERATION_COUNT], calls[TEST_OPERATION_COUNT];
    unsigned clock_tick;
    int clock_stage, clock_mode;
    unsigned spurious_waits, premature_timeouts;
    int unlock_after_release;
} tick_test;
static int tick_fault(enum tick_test_operation operation)
{
    ++tick_test.calls[operation];
    if (tick_test.fail[operation]==tick_test.calls[operation]) return EIO;
    return 0;
}
#define TICK_CALL(op, call) (tick_fault(op) ? EIO : (call))
#else
#define TICK_CALL(op, call) (call)
#endif

static gui_tick_error tick_error(gui_tick_code code, int native_error)
{
    gui_tick_error error={code,native_error};
    return error;
}

static int tick_timespec(uint64_t ns, struct timespec *out)
{
    uint64_t seconds=ns/UINT64_C(1000000000);
    time_t native_seconds=(time_t)seconds;
    if (native_seconds<0 || (uint64_t)native_seconds!=seconds) return EOVERFLOW;
    out->tv_sec=native_seconds;
    out->tv_nsec=(long)(ns%UINT64_C(1000000000));
    return 0;
}

static gui_tick_error tick_clock(unsigned tick, int stage, uint64_t previous,
    int have_previous, uint64_t *out)
{
    struct timespec time;
    if (clock_gettime(CLOCK_MONOTONIC,&time))
        return tick_error(GUI_TICK_SYSTEM,errno);
    if (time.tv_sec<0 || time.tv_nsec<0 || time.tv_nsec>=1000000000L ||
        (uint64_t)time.tv_sec>(UINT64_MAX-(uint64_t)time.tv_nsec)/UINT64_C(1000000000))
        return tick_error(GUI_TICK_SYSTEM,EOVERFLOW);
    uint64_t now=(uint64_t)time.tv_sec*UINT64_C(1000000000)+(uint64_t)time.tv_nsec;
#ifdef GUI_COMPARE_TICK_TEST
    if (tick_test.clock_tick==tick && tick_test.clock_stage==stage) {
        if (tick_test.clock_mode==1) return tick_error(GUI_TICK_SYSTEM,EIO);
        if (tick_test.clock_mode==2 && have_previous && previous) now=previous-1;
        if (tick_test.clock_mode==3 && have_previous) now=previous;
    }
#else
    (void)tick;
    (void)stage;
#endif
    if (have_previous && now<previous) return tick_error(GUI_TICK_CLOCK_ORDER,0);
    *out=now;
    return tick_error(GUI_TICK_OK,0);
}

static void tick_suffix(gui_tick_source *source, size_t first,
    gui_tick_status status, gui_tick_error error)
{
    for (size_t i=first;i<GUI_TICK_COUNT;++i) {
        source->state.records[i].status=status;
        source->state.records[i].committed=0;
        source->state.records[i].error=error;
    }
    source->state.error=error;
    source->state.outcome=status==GUI_TICK_STOPPED ?
        GUI_TICK_PRODUCTION_STOPPED : GUI_TICK_PRODUCTION_FAILED;
}

static int tick_transport_error(gui_tick_source *source)
{
    return __atomic_load_n(&source->worker_transport_error,__ATOMIC_ACQUIRE);
}

static void tick_transport_fail(gui_tick_source *source, int error,
    const gui_tick_record *completion)
{
    if (completion) {
        source->worker_completion=*completion;
        source->worker_completion_present=1;
    }
    __atomic_store_n(&source->worker_transport_error,error,__ATOMIC_RELEASE);
}

static int tick_worker_lock(gui_tick_source *source)
{
    return TICK_CALL(TEST_WORKER_LOCK,pthread_mutex_lock(&source->mutex));
}

static int tick_worker_unlock(gui_tick_source *source)
{
#ifdef GUI_COMPARE_TICK_TEST
    if (tick_fault(TEST_WORKER_UNLOCK)) {
        if (!tick_test.unlock_after_release) return EIO;
        int error=pthread_mutex_unlock(&source->mutex);
        return error ? error : EIO;
    }
#endif
    return pthread_mutex_unlock(&source->mutex);
}
static int tick_native_wait(gui_tick_source *source, const struct timespec *deadline)
{
#ifdef GUI_COMPARE_TICK_TEST
    if (tick_fault(TEST_WAIT)) return EIO;
    if (tick_test.spurious_waits) {
        --tick_test.spurious_waits;
        return 0;
    }
    if (tick_test.premature_timeouts) {
        --tick_test.premature_timeouts;
        return ETIMEDOUT;
    }
#endif
    return pthread_cond_timedwait(&source->changed,&source->mutex,deadline);
}


static gui_tick_error tick_wait(gui_tick_source *source, size_t index,
    uint64_t *previous, int *have_previous)
{
    const gui_tick_record *record=&source->state.records[index];
    while (!source->state.stop_requested) {
        uint64_t now;
        gui_tick_error error=tick_clock(record->tick_id,0,*previous,*have_previous,&now);
        if (error.code!=GUI_TICK_OK) return error;
        *previous=now;
        *have_previous=1;
        if (now>=source->state.cutoff_ns) return tick_error(GUI_TICK_EXPIRED,0);
        if (now>=record->scheduled_ns) return tick_error(GUI_TICK_OK,0);
        uint64_t wake=record->scheduled_ns<source->state.cutoff_ns ?
            record->scheduled_ns : source->state.cutoff_ns;
        struct timespec deadline;
        int native_error=tick_timespec(wake,&deadline);
        if (native_error) return tick_error(GUI_TICK_SYSTEM,native_error);
        native_error=tick_native_wait(source,&deadline);
        if (native_error && native_error!=ETIMEDOUT)
            return tick_error(GUI_TICK_SYSTEM,native_error);
    }
    return tick_error(GUI_TICK_CANCELLED,0);
}

static gui_tick_record tick_post(gui_tick_source *source, gui_tick_record record,
    uint64_t *previous, int *have_previous)
{
    uint64_t before=0,after=0;
    gui_tick_error error=tick_clock(record.tick_id,1,*previous,*have_previous,&before);
    if (error.code==GUI_TICK_OK && before>=source->state.cutoff_ns)
        error=tick_error(GUI_TICK_EXPIRED,0);
    if (error.code==GUI_TICK_OK && (int64_t)gettid()!=source->state.producer_tid)
        error=tick_error(GUI_TICK_IDENTITY,0);
    if (error.code!=GUI_TICK_OK) {
        record.committed=0;
        record.error=error;
        record.status=error.code==GUI_TICK_EXPIRED ? GUI_TICK_DEADLINE : GUI_TICK_FAILED;
        return record;
    }
    *previous=before;
    *have_previous=1;
    gui_tick_post_result result=source->post(source->context,record.tick_id,
        source->state.cutoff_ns);
    record.committed=result.committed!=0;
    record.native_error=result.error;
    record.error=result.error;
    if (record.committed) {
        record.status=GUI_TICK_POSTED;
        record.time_present=result.time_present!=0;
        if (record.time_present) record.post_ns=result.post_ns;
    } else {
        record.status=result.error.code==GUI_TICK_EXPIRED ? GUI_TICK_DEADLINE : GUI_TICK_FAILED;
        if (record.error.code==GUI_TICK_OK) record.error=tick_error(GUI_TICK_NATIVE,0);
    }
    record.bracket_error=tick_clock(record.tick_id,2,before,1,&after);
    if (record.bracket_error.code==GUI_TICK_OK) {
        *previous=after;
        if (record.committed && record.time_present &&
            (record.post_ns<before || record.post_ns>after))
            record.bracket_error=tick_error(GUI_TICK_CLOCK_ORDER,0);
    }
    if (record.committed && !record.time_present && record.bracket_error.code==GUI_TICK_OK)
        record.bracket_error=tick_error(GUI_TICK_MISSING_TIME,0);
    if (record.committed && record.time_present && record.post_ns>=source->state.cutoff_ns &&
        record.bracket_error.code==GUI_TICK_OK)
        record.bracket_error=tick_error(GUI_TICK_EXPIRED,0);
    record.time_valid=record.committed && record.time_present &&
        record.bracket_error.code==GUI_TICK_OK;
    if (record.error.code==GUI_TICK_OK) record.error=record.bracket_error;
    return record;
}

static void *tick_produce(void *data)
{
    gui_tick_source *source=data;
    int64_t tid=(int64_t)gettid();
    int transport_error=tick_worker_lock(source);
    if (transport_error) {
        tick_transport_fail(source,transport_error,NULL);
        return NULL;
    }
    if (!source->startup_ready || tid<=0) {
        tick_suffix(source,0,GUI_TICK_FAILED,tick_error(GUI_TICK_IDENTITY,0));
        transport_error=tick_worker_unlock(source);
        if (transport_error) tick_transport_fail(source,transport_error,NULL);
        return NULL;
    }
    source->state.producer_tid=tid;
    source->state.identity_present=1;
    uint64_t previous=0;
    int have_previous=0;
    for (size_t i=0;i<GUI_TICK_COUNT;++i) {
        gui_tick_error error=tick_wait(source,i,&previous,&have_previous);
        if (error.code!=GUI_TICK_OK) {
            gui_tick_status status=error.code==GUI_TICK_CANCELLED ? GUI_TICK_STOPPED :
                error.code==GUI_TICK_EXPIRED ? GUI_TICK_DEADLINE : GUI_TICK_FAILED;
            tick_suffix(source,i,status,error);
            break;
        }
        source->state.records[i].status=GUI_TICK_IN_FLIGHT;
        gui_tick_record record=source->state.records[i];
        transport_error=tick_worker_unlock(source);
        if (transport_error) {
            record.status=GUI_TICK_FAILED;
            record.committed=0;
            record.error=tick_error(GUI_TICK_SYSTEM,transport_error);
            tick_transport_fail(source,transport_error,&record);
            return NULL;
        }
        record=tick_post(source,record,&previous,&have_previous);
        transport_error=tick_worker_lock(source);
        if (transport_error) {
            tick_transport_fail(source,transport_error,&record);
            return NULL;
        }
        source->state.records[i]=record;
        if (record.error.code!=GUI_TICK_OK) {
            gui_tick_status status=record.error.code==GUI_TICK_EXPIRED ?
                GUI_TICK_DEADLINE : GUI_TICK_FAILED;
            tick_suffix(source,i+1,status,record.error);
            break;
        }
        if (i+1==GUI_TICK_COUNT) source->state.outcome=GUI_TICK_COMPLETE;
    }
    transport_error=tick_worker_unlock(source);
    if (transport_error) tick_transport_fail(source,transport_error,NULL);
    return NULL;
}

static gui_tick_error tick_release(gui_tick_source *source)
{
    gui_tick_error first=tick_error(GUI_TICK_OK,0);
    if (source->resources&TICK_ATTR) {
        int error=TICK_CALL(TEST_ATTR_DESTROY,pthread_condattr_destroy(&source->attributes));
        if (!error) source->resources&=~(unsigned)TICK_ATTR;
        else {
            source->cleanup_errors[0]=error;
            first=tick_error(GUI_TICK_SYSTEM,error);
        }
    }
    if (source->resources&TICK_COND) {
        int error=TICK_CALL(TEST_COND_DESTROY,pthread_cond_destroy(&source->changed));
        if (!error) source->resources&=~(unsigned)TICK_COND;
        else {
            source->cleanup_errors[1]=error;
            if (first.code==GUI_TICK_OK) first=tick_error(GUI_TICK_SYSTEM,error);
        }
    }
    if (source->resources&TICK_MUTEX) {
        int error=TICK_CALL(TEST_MUTEX_DESTROY,pthread_mutex_destroy(&source->mutex));
        if (!error) source->resources&=~(unsigned)TICK_MUTEX;
        else {
            source->cleanup_errors[2]=error;
            if (first.code==GUI_TICK_OK) first=tick_error(GUI_TICK_SYSTEM,error);
        }
    }
    return first;
}

gui_tick_error gui_tick_start(gui_tick_source *source, uint64_t epoch_start_ns,
    uint64_t cutoff_ns, gui_tick_native_post post, void *context, gui_tick_source **out)
{
    if (!source || !post || !out) return tick_error(GUI_TICK_ARGUMENT,0);
    if (source->resources || source->thread_created) return tick_error(GUI_TICK_BUSY,0);
    struct timespec checked;
    if (epoch_start_ns>UINT64_MAX-GUI_TICK_EPOCH_NS ||
        tick_timespec(epoch_start_ns+GUI_TICK_EPOCH_NS,&checked) ||
        tick_timespec(cutoff_ns,&checked)) return tick_error(GUI_TICK_ARGUMENT,EOVERFLOW);
    memset(source,0,sizeof *source);
    source->post=post;
    source->context=context;
    source->state.epoch_start_ns=epoch_start_ns;
    source->state.cutoff_ns=cutoff_ns;
    source->state.outcome=GUI_TICK_RUNNING;
    *out=source;
    for (size_t i=0;i<GUI_TICK_COUNT;++i) {
        gui_fixture_event event;
        if (gui_fixture_event_at(GUI_FIXTURE_DENSE,GUI_FIXTURE_DENSE_ANIMATION,i,&event)!=
            GUI_FIXTURE_OK || event.kind!=GUI_FIXTURE_TICK ||
            event.offset_ns>GUI_TICK_EPOCH_NS || event.input.tick!=i+1 ||
            event.role!=GUI_FIXTURE_PRIMARY) {
            tick_suffix(source,0,GUI_TICK_FAILED,tick_error(GUI_TICK_ARGUMENT,0));
            return source->state.error;
        }
        gui_tick_record *record=&source->state.records[i];
        record->tick_id=event.input.tick;
        record->primary_ordinal=event.primary_ordinal;
        record->scheduled_ns=epoch_start_ns+event.offset_ns;
        record->committed=-1;
    }
    int error=TICK_CALL(TEST_MUTEX_INIT,pthread_mutex_init(&source->mutex,NULL));
    if (!error) {
        source->resources|=TICK_MUTEX;
        error=TICK_CALL(TEST_ATTR_INIT,pthread_condattr_init(&source->attributes));
    }
    if (!error) {
        source->resources|=TICK_ATTR;
        error=TICK_CALL(TEST_ATTR_CLOCK,
            pthread_condattr_setclock(&source->attributes,CLOCK_MONOTONIC));
    }
    if (!error) error=TICK_CALL(TEST_COND_INIT,
        pthread_cond_init(&source->changed,&source->attributes));
    if (!error) {
        source->resources|=TICK_COND;
        error=TICK_CALL(TEST_ATTR_DESTROY,pthread_condattr_destroy(&source->attributes));
        if (!error) source->resources&=~(unsigned)TICK_ATTR;
        else source->cleanup_errors[0]=error;
    }
    if (!error) error=pthread_mutex_lock(&source->mutex);
    if (!error) {
        error=TICK_CALL(TEST_CREATE,pthread_create(&source->thread,NULL,tick_produce,source));
        if (!error) {
            source->thread_created=1;
            source->startup_ready=1;
        }
        int unlock_error=pthread_mutex_unlock(&source->mutex);
        if (unlock_error && !error) error=unlock_error;
    }
    if (!error) return tick_error(GUI_TICK_OK,0);
    gui_tick_error result=tick_error(GUI_TICK_SYSTEM,error);
    if (!source->thread_created) {
        tick_suffix(source,0,GUI_TICK_FAILED,result);
        (void)tick_release(source);
    }
    return result;
}

gui_tick_error gui_tick_snapshot_read(gui_tick_source *source, gui_tick_snapshot *out,
    uint64_t absolute_deadline_ns)
{
    if (!source || !out) return tick_error(GUI_TICK_ARGUMENT,0);
    struct timespec deadline;
    int error=tick_timespec(absolute_deadline_ns,&deadline);
    if (error) return tick_error(GUI_TICK_ARGUMENT,error);
    error=tick_transport_error(source);
    if (error) return tick_error(GUI_TICK_SYSTEM,error);
    if (source->resources&TICK_MUTEX) {
        error=pthread_mutex_clocklock(&source->mutex,CLOCK_MONOTONIC,&deadline);
        if (error) return tick_error(error==ETIMEDOUT ? GUI_TICK_TIMEOUT : GUI_TICK_SYSTEM,error);
    }
    int transport_error=tick_transport_error(source);
    gui_tick_snapshot copy;
    if (!transport_error) copy=source->state;
    copy.retained_resources=source->resources;
    memcpy(copy.cleanup_errors,source->cleanup_errors,sizeof copy.cleanup_errors);
    if (source->resources&TICK_MUTEX) {
        error=pthread_mutex_unlock(&source->mutex);
        if (error) return tick_error(GUI_TICK_SYSTEM,error);
    }
    if (!transport_error) transport_error=tick_transport_error(source);
    if (transport_error) return tick_error(GUI_TICK_SYSTEM,transport_error);
    *out=copy;
    return tick_error(GUI_TICK_OK,0);
}

static gui_tick_error tick_reconcile(gui_tick_source *source,
    const struct timespec *deadline)
{
    int transport_error=tick_transport_error(source);
    if (!transport_error) return tick_error(GUI_TICK_OK,0);
    int error=pthread_mutex_clocklock(&source->mutex,CLOCK_MONOTONIC,deadline);
    if (error) return tick_error(error==ETIMEDOUT ? GUI_TICK_TIMEOUT : GUI_TICK_SYSTEM,error);
    if (source->worker_completion_present) {
        gui_tick_record record=source->worker_completion;
        source->state.records[record.tick_id-1]=record;
    }
    gui_tick_error failure=tick_error(GUI_TICK_SYSTEM,transport_error);
    for (size_t i=0;i<GUI_TICK_COUNT;++i) {
        gui_tick_record *record=&source->state.records[i];
        if (record->status!=GUI_TICK_PENDING && record->status!=GUI_TICK_IN_FLIGHT)
            continue;
        record->status=GUI_TICK_FAILED;
        record->committed=0;
        record->error=failure;
    }
    source->state.error=failure;
    source->state.outcome=GUI_TICK_PRODUCTION_FAILED;
    error=pthread_mutex_unlock(&source->mutex);
    if (error) return tick_error(GUI_TICK_SYSTEM,error);
    source->worker_completion_present=0;
    __atomic_store_n(&source->worker_transport_error,0,__ATOMIC_RELEASE);
    return failure;
}

gui_tick_error gui_tick_join(gui_tick_source *source, uint64_t absolute_deadline_ns)
{
    if (!source) return tick_error(GUI_TICK_ARGUMENT,0);
    if (!source->thread_created) return tick_error(GUI_TICK_OK,0);
    if (!source->joined && pthread_equal(pthread_self(),source->thread))
        return tick_error(GUI_TICK_SELF_JOIN,0);
    if (source->joined && !tick_transport_error(source)) return tick_error(GUI_TICK_OK,0);
    struct timespec deadline;
    int error=tick_timespec(absolute_deadline_ns,&deadline);
    if (error) return tick_error(GUI_TICK_ARGUMENT,error);
    if (source->joined) return tick_reconcile(source,&deadline);
    int signal_error=0;
    if (!tick_transport_error(source)) {
        error=pthread_mutex_clocklock(&source->mutex,CLOCK_MONOTONIC,&deadline);
        if (error) return tick_error(error==ETIMEDOUT ? GUI_TICK_TIMEOUT : GUI_TICK_SYSTEM,error);
        if (!tick_transport_error(source)) {
            if (source->state.outcome==GUI_TICK_RUNNING) source->state.stop_requested=1;
            signal_error=pthread_cond_signal(&source->changed);
        }
        int unlock_error=pthread_mutex_unlock(&source->mutex);
        if (unlock_error) return tick_error(GUI_TICK_SYSTEM,unlock_error);
    }
    error=pthread_clockjoin_np(source->thread,NULL,CLOCK_MONOTONIC,&deadline);
    if (!error) source->joined=1;
    if (error) return tick_error(error==ETIMEDOUT ? GUI_TICK_TIMEOUT : GUI_TICK_SYSTEM,error);
    gui_tick_error reconciliation=tick_reconcile(source,&deadline);
    if (reconciliation.code!=GUI_TICK_OK) return reconciliation;
    if (signal_error) return tick_error(GUI_TICK_SYSTEM,signal_error);
    return tick_error(GUI_TICK_OK,0);
}

gui_tick_error gui_tick_close(gui_tick_source *source)
{
    if (!source) return tick_error(GUI_TICK_ARGUMENT,0);
    if (source->thread_created && !source->joined) return tick_error(GUI_TICK_BUSY,0);
    int transport_error=tick_transport_error(source);
    if (transport_error) return tick_error(GUI_TICK_SYSTEM,transport_error);
    gui_tick_error result=tick_release(source);
    if (result.code==GUI_TICK_OK) {
        source->thread_created=0;
        source->joined=0;
        source->startup_ready=0;
    }
    return result;
}
