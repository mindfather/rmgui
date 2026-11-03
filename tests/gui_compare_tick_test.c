#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#define GUI_COMPARE_TICK_TEST
#include "gui_compare_tick.c"
#include <stdio.h>
#include <stdlib.h>

#define NS_MS UINT64_C(1000000)
#define REQUIRE(expression) do { if (!(expression)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#expression); exit(1); \
} } while (0)

static uint64_t now_ns(void)
{
    struct timespec time;
    REQUIRE(clock_gettime(CLOCK_MONOTONIC,&time)==0);
    REQUIRE(time.tv_sec>=0);
    return (uint64_t)time.tv_sec*UINT64_C(1000000000)+(uint64_t)time.tv_nsec;
}

static struct timespec deadline_at(uint64_t ns)
{
    struct timespec time;
    REQUIRE(tick_timespec(ns,&time)==0);
    return time;
}

static void sleep_until(uint64_t ns)
{
    struct timespec time=deadline_at(ns);
    int error;
    do { error=clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&time,NULL); }
    while (error==EINTR);
    REQUIRE(error==0);
}

static void lock_mutex(pthread_mutex_t *mutex) { REQUIRE(pthread_mutex_lock(mutex)==0); }
static void unlock_mutex(pthread_mutex_t *mutex) { REQUIRE(pthread_mutex_unlock(mutex)==0); }
static void broadcast(pthread_cond_t *cond) { REQUIRE(pthread_cond_broadcast(cond)==0); }

static void init_cond(pthread_cond_t *condition)
{
    pthread_condattr_t attr;
    REQUIRE(pthread_condattr_init(&attr)==0);
    REQUIRE(pthread_condattr_setclock(&attr,CLOCK_MONOTONIC)==0);
    REQUIRE(pthread_cond_init(condition,&attr)==0);
    REQUIRE(pthread_condattr_destroy(&attr)==0);
}

typedef struct { unsigned id; } native_event;

typedef struct {
    pthread_mutex_t mutex, control;
    pthread_cond_t ready, control_changed;
    pthread_t consumer;
    gui_tick_source source_storage, *source, *started_out;
    native_event events[GUI_TICK_COUNT];
    uint64_t callback_entry[GUI_TICK_COUNT], operation_begin[GUI_TICK_COUNT];
    uint64_t publication[GUI_TICK_COUNT], receipt[GUI_TICK_COUNT];
    int64_t posting_tid[GUI_TICK_COUNT];
    unsigned attempts[GUI_TICK_COUNT], received[GUI_TICK_COUNT];
    unsigned application_ids[GUI_TICK_COUNT], checkpoints[11], markers[24];
    size_t head, count, published, applications, checkpoint_count;
    unsigned step;
    unsigned pre_barrier_id, after_barrier_id, barrier_arrived, operation_entered;
    unsigned consumer_observed;
    unsigned fail_before_id, fail_after_id, missing_time_id, bad_time_id, self_join_id;
    int barrier_released, consumer_open, producer_done, consumer_error;
    int observe_operation_entry, self_join_ok, context_ready;
    uint64_t consumer_deadline_ns;
} queue_fixture;

static int bounded_control_wait(queue_fixture *queue, const int *predicate)
{
    struct timespec deadline=deadline_at(queue->consumer_deadline_ns);
    while (!*predicate) {
        int error=pthread_cond_timedwait(&queue->control_changed,&queue->control,&deadline);
        if (error && error!=ETIMEDOUT) return error;
        if (error==ETIMEDOUT && now_ns()>=queue->consumer_deadline_ns) return ETIMEDOUT;
    }
    return 0;
}

static int callback_barrier(queue_fixture *queue, unsigned id, unsigned selected)
{
    if (id!=selected) return 0;
    lock_mutex(&queue->control);
    queue->barrier_arrived=id;
    broadcast(&queue->control_changed);
    int error=bounded_control_wait(queue,&queue->barrier_released);
    unlock_mutex(&queue->control);
    return error;
}

static gui_tick_post_result inbox_post(queue_fixture *queue, native_event event,
    uint64_t cutoff_ns)
{
    gui_tick_post_result result={0,0,0,{GUI_TICK_OK,0}};
    unsigned index=event.id-1;
    uint64_t begin=now_ns();
    queue->operation_begin[index]=begin;
    if (begin>=cutoff_ns) {
        result.error=tick_error(GUI_TICK_EXPIRED,0);
        return result;
    }
    if (queue->observe_operation_entry) {
        lock_mutex(&queue->control);
        queue->operation_entered=event.id;
        broadcast(&queue->control_changed);
        unlock_mutex(&queue->control);
    }
    if (event.id==queue->fail_before_id) {
        result.error=tick_error(GUI_TICK_NATIVE,EIO);
        return result;
    }
    lock_mutex(&queue->mutex);
    if (queue->head+queue->count>=GUI_TICK_COUNT) {
        unlock_mutex(&queue->mutex);
        result.error=tick_error(GUI_TICK_NATIVE,ENOSPC);
        return result;
    }
    queue->publication[index]=now_ns();
    queue->events[queue->head+queue->count]=event;
    ++queue->count;
    ++queue->published;
    result.committed=1;
    result.time_present=1;
    result.post_ns=begin;
    broadcast(&queue->ready);
    unlock_mutex(&queue->mutex);
    if (event.id==queue->fail_after_id) result.error=tick_error(GUI_TICK_NATIVE,EIO);
    if (event.id==queue->missing_time_id) result.time_present=0;
    if (event.id==queue->bad_time_id) result.post_ns=0;
    return result;
}

static gui_tick_post_result native_post(void *context, unsigned id, uint64_t cutoff_ns)
{
    queue_fixture *queue=context;
    REQUIRE(queue->context_ready);
    REQUIRE(queue->source==&queue->source_storage);
    REQUIRE(queue->started_out==&queue->source_storage);
    REQUIRE(queue->source->startup_ready && queue->source->thread_created);
    REQUIRE(pthread_equal(pthread_self(),queue->source->thread));
    REQUIRE(id>=1 && id<=GUI_TICK_COUNT);
    unsigned index=id-1;
    ++queue->attempts[index];
    queue->callback_entry[index]=now_ns();
    queue->posting_tid[index]=(int64_t)gettid();
    if (id==queue->self_join_id) {
        gui_tick_error error=gui_tick_join(queue->source,now_ns()+20*NS_MS);
        queue->self_join_ok=error.code==GUI_TICK_SELF_JOIN;
        gui_tick_snapshot snapshot;
        REQUIRE(gui_tick_snapshot_read(queue->source,&snapshot,now_ns()+20*NS_MS).code==GUI_TICK_OK);
        REQUIRE(!snapshot.stop_requested);
    }
    native_event event={id};
    int error=callback_barrier(queue,id,queue->pre_barrier_id);
    if (error) {
        gui_tick_post_result failed={0,0,0,{GUI_TICK_NATIVE,error}};
        return failed;
    }
    gui_tick_post_result result=inbox_post(queue,event,cutoff_ns);
    error=callback_barrier(queue,id,queue->after_barrier_id);
    if (error) result.error=tick_error(GUI_TICK_NATIVE,error);
    return result;
}

static void application_dispatch(queue_fixture *queue, native_event event)
{
    if (!event.id || event.id>GUI_TICK_COUNT) { queue->consumer_error=1; return; }
    unsigned index=event.id-1;
    if (queue->received[index]++ || event.id!=queue->applications+1)
        queue->consumer_error=1;
    queue->receipt[index]=now_ns();
    queue->application_ids[queue->applications++]=event.id;
    ++queue->step;
    for (unsigned i=0;i<24;++i) {
        unsigned phase=(queue->step+7*i)%240;
        queue->markers[i]=phase<=120 ? phase : 240-phase;
    }
    if (queue->step%60==0) queue->checkpoints[queue->checkpoint_count++]=queue->step;
    lock_mutex(&queue->control);
    queue->consumer_observed=event.id;
    broadcast(&queue->control_changed);
    unlock_mutex(&queue->control);
}

static void *consume(void *context)
{
    queue_fixture *queue=context;
    lock_mutex(&queue->control);
    int error=bounded_control_wait(queue,&queue->consumer_open);
    unlock_mutex(&queue->control);
    if (error) { queue->consumer_error=error; return NULL; }
    struct timespec deadline=deadline_at(queue->consumer_deadline_ns);
    for (unsigned i=0;i<GUI_TICK_COUNT;++i) {
        lock_mutex(&queue->mutex);
        while (!queue->count && !queue->producer_done) {
            error=pthread_cond_timedwait(&queue->ready,&queue->mutex,&deadline);
            if (error && error!=ETIMEDOUT) break;
            if (error==ETIMEDOUT && now_ns()>=queue->consumer_deadline_ns) break;
            error=0;
        }
        if (error) {
            queue->consumer_error=error;
            unlock_mutex(&queue->mutex);
            break;
        }
        if (!queue->count) { unlock_mutex(&queue->mutex); break; }
        native_event event=queue->events[queue->head++];
        --queue->count;
        unlock_mutex(&queue->mutex);
        application_dispatch(queue,event);
    }
    return NULL;
}

static void fixture_init(queue_fixture *queue, int consumer_open)
{
    memset(queue,0,sizeof *queue);
    memset(&tick_test,0,sizeof tick_test);
    REQUIRE(pthread_mutex_init(&queue->mutex,NULL)==0);
    REQUIRE(pthread_mutex_init(&queue->control,NULL)==0);
    init_cond(&queue->ready);
    init_cond(&queue->control_changed);
    queue->consumer_open=consumer_open;
    queue->consumer_deadline_ns=now_ns()+15*UINT64_C(1000000000);
    queue->source=&queue->source_storage;
    queue->checkpoints[0]=0;
    queue->checkpoint_count=1;
    for (unsigned i=0;i<24;++i) {
        unsigned phase=7*i%240;
        queue->markers[i]=phase<=120 ? phase : 240-phase;
    }
    queue->context_ready=1;
    REQUIRE(pthread_create(&queue->consumer,NULL,consume,queue)==0);
}

static void fixture_start(queue_fixture *queue, uint64_t epoch, uint64_t cutoff)
{
    REQUIRE(gui_tick_start(&queue->source_storage,epoch,cutoff,native_post,queue,
        &queue->started_out).code==GUI_TICK_OK);
}

static gui_tick_snapshot snapshot_of(queue_fixture *queue)
{
    gui_tick_snapshot snapshot;
    REQUIRE(gui_tick_snapshot_read(queue->source,&snapshot,now_ns()+200*NS_MS).code==GUI_TICK_OK);
    return snapshot;
}

static gui_tick_snapshot await_natural(queue_fixture *queue)
{
    for (unsigned i=0;i<200;++i) {
        gui_tick_snapshot snapshot=snapshot_of(queue);
        if (snapshot.outcome!=GUI_TICK_RUNNING) return snapshot;
        sleep_until(now_ns()+5*NS_MS);
    }
    REQUIRE(0 && "source did not terminate naturally within bounded observation");
    return snapshot_of(queue);
}

static void open_consumer(queue_fixture *queue)
{
    lock_mutex(&queue->control);
    queue->consumer_open=1;
    broadcast(&queue->control_changed);
    unlock_mutex(&queue->control);
}

static void wait_barrier(queue_fixture *queue, unsigned id)
{
    struct timespec deadline=deadline_at(now_ns()+2*UINT64_C(1000000000));
    lock_mutex(&queue->control);
    while (queue->barrier_arrived!=id) {
        int error=pthread_cond_timedwait(&queue->control_changed,&queue->control,&deadline);
        REQUIRE(error==0);
    }
    unlock_mutex(&queue->control);
}

static void release_barrier(queue_fixture *queue)
{
    lock_mutex(&queue->control);
    queue->barrier_released=1;
    broadcast(&queue->control_changed);
    unlock_mutex(&queue->control);
}

static void wait_operation(queue_fixture *queue, unsigned id)
{
    struct timespec deadline=deadline_at(now_ns()+2*UINT64_C(1000000000));
    lock_mutex(&queue->control);
    while (queue->operation_entered!=id) {
        int error=pthread_cond_timedwait(&queue->control_changed,&queue->control,&deadline);
        REQUIRE(error==0);
    }
    unlock_mutex(&queue->control);
}

static void wait_consumption(queue_fixture *queue, unsigned id)
{
    struct timespec deadline=deadline_at(now_ns()+2*UINT64_C(1000000000));
    lock_mutex(&queue->control);
    while (queue->consumer_observed!=id) {
        int error=pthread_cond_timedwait(&queue->control_changed,&queue->control,&deadline);
        REQUIRE(error==0);
    }
    unlock_mutex(&queue->control);
}

static void finish_consumer(queue_fixture *queue)
{
    open_consumer(queue);
    lock_mutex(&queue->mutex);
    queue->producer_done=1;
    broadcast(&queue->ready);
    unlock_mutex(&queue->mutex);
    struct timespec deadline=deadline_at(queue->consumer_deadline_ns);
    REQUIRE(pthread_clockjoin_np(queue->consumer,NULL,CLOCK_MONOTONIC,&deadline)==0);
    REQUIRE(queue->consumer_error==0);
}

static void fixture_close(queue_fixture *queue)
{
    REQUIRE(gui_tick_close(queue->source).code==GUI_TICK_OK);
    REQUIRE(pthread_cond_destroy(&queue->ready)==0);
    REQUIRE(pthread_cond_destroy(&queue->control_changed)==0);
    REQUIRE(pthread_mutex_destroy(&queue->mutex)==0);
    REQUIRE(pthread_mutex_destroy(&queue->control)==0);
}

static void assert_schedules(const gui_tick_snapshot *snapshot)
{
    for (unsigned i=0;i<GUI_TICK_COUNT;++i) {
        const gui_tick_record *record=&snapshot->records[i];
        gui_fixture_event event;
        REQUIRE(gui_fixture_event_at(GUI_FIXTURE_DENSE,GUI_FIXTURE_DENSE_ANIMATION,i,&event)==GUI_FIXTURE_OK);
        REQUIRE(record->tick_id==i+1 && record->tick_id==event.input.tick);
        REQUIRE(record->primary_ordinal==event.primary_ordinal);
        REQUIRE(record->scheduled_ns==snapshot->epoch_start_ns+event.offset_ns);
        REQUIRE(record->scheduled_ns==snapshot->epoch_start_ns+(uint64_t)i*UINT64_C(1000000000)/60);
    }
}

static void assert_prefix(queue_fixture *queue, const gui_tick_snapshot *snapshot,
    unsigned posted, gui_tick_status suffix)
{
    assert_schedules(snapshot);
    REQUIRE(queue->published==posted);
    REQUIRE(queue->applications==posted && queue->step==posted);
    REQUIRE(snapshot->identity_present && snapshot->producer_tid>0);
    for (unsigned i=0;i<GUI_TICK_COUNT;++i) {
        const gui_tick_record *record=&snapshot->records[i];
        if (i<posted) {
            REQUIRE(record->status==GUI_TICK_POSTED && record->committed);
            REQUIRE(queue->received[i]==1 && queue->attempts[i]==1);
            REQUIRE(queue->application_ids[i]==i+1);
            REQUIRE(queue->posting_tid[i]==snapshot->producer_tid);
            REQUIRE(record->time_present);
            REQUIRE(record->post_ns==queue->operation_begin[i]);
            REQUIRE(queue->callback_entry[i]<=queue->operation_begin[i]);
            REQUIRE(queue->operation_begin[i]<=queue->publication[i]);
            REQUIRE(queue->publication[i]<=queue->receipt[i]);
        } else {
            REQUIRE(record->status==suffix && !record->committed);
            REQUIRE(!record->time_present && !record->time_valid);
            REQUIRE(!queue->received[i] && !queue->publication[i]);
        }
    }
}

static void reap(queue_fixture *queue)
{
    REQUIRE(gui_tick_join(queue->source,now_ns()+500*NS_MS).code==GUI_TICK_OK);
}

static void full_epoch(int stalled, int late)
{
    queue_fixture queue;
    fixture_init(&queue,!stalled && !late);
    if (late) { queue.pre_barrier_id=1; queue.observe_operation_entry=1; }
    uint64_t epoch=now_ns();
    fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
    if (late) {
        wait_barrier(&queue,1);
        sleep_until(epoch+120*NS_MS);
        lock_mutex(&queue.mutex);
        release_barrier(&queue);
        wait_operation(&queue,1);
        sleep_until(now_ns()+100*NS_MS);
        unlock_mutex(&queue.mutex);
        sleep_until(now_ns()+120*NS_MS);
        open_consumer(&queue);
    }
    sleep_until(epoch+GUI_TICK_EPOCH_NS);
    gui_tick_snapshot snapshot=await_natural(&queue);
    REQUIRE(snapshot.outcome==GUI_TICK_COMPLETE && snapshot.error.code==GUI_TICK_OK);
    if (stalled) {
        lock_mutex(&queue.mutex);
        REQUIRE(queue.count==GUI_TICK_COUNT && queue.published==GUI_TICK_COUNT);
        unlock_mutex(&queue.mutex);
        REQUIRE(queue.applications==0 && queue.step==0);
    }
    reap(&queue);
    gui_tick_snapshot reaped=snapshot_of(&queue);
    REQUIRE(reaped.outcome==GUI_TICK_COMPLETE && !reaped.stop_requested);
    reap(&queue);
    finish_consumer(&queue);
    assert_prefix(&queue,&reaped,GUI_TICK_COUNT,GUI_TICK_PENDING);
    REQUIRE(queue.count==0 && queue.checkpoint_count==11);
    for (unsigned i=0;i<11;++i) REQUIRE(queue.checkpoints[i]==60*i);
    for (unsigned i=0;i<24;++i) {
        unsigned phase=(600+7*i)%240;
        REQUIRE(queue.markers[i]==(phase<=120 ? phase : 240-phase));
    }
    for (unsigned i=0;i<GUI_TICK_COUNT;++i) REQUIRE(reaped.records[i].time_valid);
    if (late) {
        REQUIRE(queue.callback_entry[0]<queue.operation_begin[0]);
        REQUIRE(reaped.records[0].scheduled_ns<queue.operation_begin[0]);
        REQUIRE(queue.operation_begin[0]<queue.publication[0]);
        REQUIRE(queue.publication[0]<queue.receipt[0]);
        REQUIRE(reaped.records[0].post_ns!=queue.callback_entry[0]);
        REQUIRE(reaped.records[0].post_ns!=reaped.records[0].scheduled_ns);
        REQUIRE(reaped.records[0].post_ns!=queue.publication[0]);
        REQUIRE(reaped.records[0].post_ns!=queue.receipt[0]);
        for (unsigned i=1;i<8;++i) REQUIRE(queue.operation_begin[i]>=queue.operation_begin[0]);
    }
    fixture_close(&queue);
}

static void normal_600_10s(void) { full_epoch(0,0); }
static void stalled_consumer_600_10s(void) { full_epoch(1,0); }
static void late_catchup_post_origin(void) { full_epoch(0,1); }

static void cutoff_cases(void)
{
    queue_fixture queue;
    fixture_init(&queue,1);
    uint64_t epoch=now_ns();
    fixture_start(&queue,epoch,epoch-1);
    gui_tick_snapshot snapshot=await_natural(&queue);
    REQUIRE(snapshot.outcome==GUI_TICK_PRODUCTION_FAILED && snapshot.error.code==GUI_TICK_EXPIRED);
    reap(&queue);
    finish_consumer(&queue);
    assert_prefix(&queue,&snapshot,0,GUI_TICK_DEADLINE);
    for (unsigned i=0;i<GUI_TICK_COUNT;++i) REQUIRE(!queue.attempts[i]);
    fixture_close(&queue);

    fixture_init(&queue,1);
    queue.pre_barrier_id=4;
    epoch=now_ns();
    uint64_t cutoff=epoch+150*NS_MS;
    fixture_start(&queue,epoch,cutoff);
    wait_barrier(&queue,4);
    sleep_until(cutoff+20*NS_MS);
    release_barrier(&queue);
    snapshot=await_natural(&queue);
    REQUIRE(snapshot.error.code==GUI_TICK_EXPIRED);
    reap(&queue);
    finish_consumer(&queue);
    assert_prefix(&queue,&snapshot,3,GUI_TICK_DEADLINE);
    REQUIRE(queue.attempts[3]==1);
    fixture_close(&queue);

    fixture_init(&queue,1);
    queue.pre_barrier_id=1;
    queue.observe_operation_entry=1;
    epoch=now_ns();
    cutoff=epoch+200*NS_MS;
    fixture_start(&queue,epoch,cutoff);
    wait_barrier(&queue,1);
    lock_mutex(&queue.mutex);
    release_barrier(&queue);
    wait_operation(&queue,1);
    sleep_until(cutoff+20*NS_MS);
    unlock_mutex(&queue.mutex);
    snapshot=await_natural(&queue);
    reap(&queue);
    finish_consumer(&queue);
    assert_prefix(&queue,&snapshot,1,GUI_TICK_DEADLINE);
    REQUIRE(snapshot.records[0].time_valid);
    REQUIRE(queue.operation_begin[0]<cutoff && queue.publication[0]>=cutoff);
    fixture_close(&queue);
}

static void ownership_cases(void)
{
    queue_fixture queue;
    fixture_init(&queue,1);
    queue.pre_barrier_id=4;
    queue.self_join_id=1;
    uint64_t epoch=now_ns();
    fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
    wait_barrier(&queue,4);
    REQUIRE(gui_tick_close(queue.source).code==GUI_TICK_BUSY);
    gui_tick_snapshot unchanged, sentinel;
    memset(&unchanged,0xa5,sizeof unchanged);
    sentinel=unchanged;
    lock_mutex(&queue.source->mutex);
    REQUIRE(gui_tick_snapshot_read(queue.source,&unchanged,now_ns()+20*NS_MS).code==GUI_TICK_TIMEOUT);
    REQUIRE(memcmp(&unchanged,&sentinel,sizeof unchanged)==0);
    REQUIRE(gui_tick_join(queue.source,now_ns()+20*NS_MS).code==GUI_TICK_TIMEOUT);
    REQUIRE(!queue.source->state.stop_requested);
    unlock_mutex(&queue.source->mutex);
    REQUIRE(gui_tick_join(queue.source,now_ns()+20*NS_MS).code==GUI_TICK_TIMEOUT);
    gui_tick_snapshot snapshot=snapshot_of(&queue);
    REQUIRE(snapshot.stop_requested && snapshot.outcome==GUI_TICK_RUNNING);
    REQUIRE(snapshot.records[3].status==GUI_TICK_IN_FLIGHT);
    REQUIRE(snapshot.records[3].committed==-1);
    REQUIRE(gui_tick_close(queue.source).code==GUI_TICK_BUSY);
    release_barrier(&queue);
    reap(&queue);
    snapshot=snapshot_of(&queue);
    REQUIRE(snapshot.outcome==GUI_TICK_PRODUCTION_STOPPED && queue.self_join_ok);
    finish_consumer(&queue);
    assert_prefix(&queue,&snapshot,4,GUI_TICK_STOPPED);
    fixture_close(&queue);

    fixture_init(&queue,1);
    queue.after_barrier_id=1;
    epoch=now_ns();
    fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
    wait_barrier(&queue,1);
    wait_consumption(&queue,1);
    snapshot=snapshot_of(&queue);
    REQUIRE(snapshot.records[0].status==GUI_TICK_IN_FLIGHT);
    REQUIRE(snapshot.records[0].committed==-1);
    lock_mutex(&queue.mutex);
    REQUIRE(queue.published==1);
    unlock_mutex(&queue.mutex);
    REQUIRE(gui_tick_join(queue.source,now_ns()+20*NS_MS).code==GUI_TICK_TIMEOUT);
    release_barrier(&queue);
    reap(&queue);
    snapshot=snapshot_of(&queue);
    finish_consumer(&queue);
    assert_prefix(&queue,&snapshot,1,GUI_TICK_STOPPED);
    REQUIRE(snapshot.records[0].time_valid);
    fixture_close(&queue);
}

static void clock_cases(void)
{
    for (int mode=1;mode<=3;++mode) {
        queue_fixture queue;
        fixture_init(&queue,1);
        tick_test.clock_tick=4;
        tick_test.clock_stage=1;
        tick_test.clock_mode=mode;
        if (mode==3) queue.fail_before_id=5;
        uint64_t epoch=now_ns();
        fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
        gui_tick_snapshot snapshot=await_natural(&queue);
        reap(&queue);
        finish_consumer(&queue);
        assert_prefix(&queue,&snapshot,mode==3?4:3,GUI_TICK_FAILED);
        REQUIRE(snapshot.error.code==(mode==1?GUI_TICK_SYSTEM:
            mode==2?GUI_TICK_CLOCK_ORDER:GUI_TICK_NATIVE));
        if (mode==1) REQUIRE(snapshot.error.system_error==EIO);
        if (mode==3) REQUIRE(snapshot.records[3].time_valid);
        fixture_close(&queue);
    }
    queue_fixture queue;
    fixture_init(&queue,1);
    tick_test.clock_tick=4;
    tick_test.clock_stage=2;
    tick_test.clock_mode=1;
    queue.fail_after_id=4;
    uint64_t epoch=now_ns();
    fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
    gui_tick_snapshot snapshot=await_natural(&queue);
    reap(&queue);
    finish_consumer(&queue);
    assert_prefix(&queue,&snapshot,4,GUI_TICK_FAILED);
    REQUIRE(!snapshot.records[3].time_valid && snapshot.records[3].time_present);
    REQUIRE(snapshot.records[3].bracket_error.system_error==EIO);
    REQUIRE(snapshot.records[3].native_error.system_error==EIO);
    fixture_close(&queue);
}

static void native_fault_cases(void)
{
    for (unsigned mode=0;mode<4;++mode) {
        queue_fixture queue;
        fixture_init(&queue,1);
        if (mode==0) queue.fail_before_id=4;
        if (mode==1) queue.fail_after_id=4;
        if (mode==2) queue.missing_time_id=4;
        if (mode==3) queue.bad_time_id=4;
        uint64_t epoch=now_ns();
        fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
        gui_tick_snapshot snapshot=await_natural(&queue);
        reap(&queue);
        finish_consumer(&queue);
        if (mode<2) {
            assert_prefix(&queue,&snapshot,mode==0?3:4,GUI_TICK_FAILED);
            REQUIRE(snapshot.records[3].native_error.code==GUI_TICK_NATIVE);
            REQUIRE(snapshot.records[3].native_error.system_error==EIO);
        } else {
            assert_schedules(&snapshot);
            REQUIRE(queue.published==4 && queue.applications==4);
            REQUIRE(snapshot.records[3].status==GUI_TICK_POSTED && snapshot.records[3].committed);
            REQUIRE(!snapshot.records[3].time_valid);
            REQUIRE(snapshot.records[3].time_present==(mode==3));
            REQUIRE(snapshot.records[3].post_ns==0);
            REQUIRE(snapshot.records[3].error.code==(mode==2?GUI_TICK_MISSING_TIME:GUI_TICK_CLOCK_ORDER));
            for (unsigned i=4;i<GUI_TICK_COUNT;++i)
                REQUIRE(snapshot.records[i].status==GUI_TICK_FAILED && !snapshot.records[i].committed);
        }
        REQUIRE(queue.attempts[3]==1);
        for (unsigned i=4;i<GUI_TICK_COUNT;++i) REQUIRE(!queue.attempts[i]);
        fixture_close(&queue);
    }
}

static void resource_fault_cases(void)
{
    const enum tick_test_operation failures[]={TEST_MUTEX_INIT,TEST_ATTR_INIT,
        TEST_ATTR_CLOCK,TEST_COND_INIT,TEST_ATTR_DESTROY,TEST_CREATE};
    for (size_t i=0;i<sizeof failures/sizeof failures[0];++i) {
        queue_fixture queue;
        fixture_init(&queue,1);
        tick_test.fail[failures[i]]=1;
        uint64_t epoch=now_ns();
        gui_tick_error error=gui_tick_start(&queue.source_storage,epoch,epoch+GUI_TICK_EPOCH_NS,
            native_post,&queue,&queue.source);
        REQUIRE(error.code==GUI_TICK_SYSTEM && error.system_error==EIO);
        gui_tick_snapshot snapshot=snapshot_of(&queue);
        REQUIRE(snapshot.outcome==GUI_TICK_PRODUCTION_FAILED && !snapshot.identity_present);
        REQUIRE(snapshot.retained_resources==0 && !queue.source->thread_created);
        finish_consumer(&queue);
        assert_schedules(&snapshot);
        for (unsigned j=0;j<GUI_TICK_COUNT;++j) {
            REQUIRE(snapshot.records[j].status==GUI_TICK_FAILED);
            REQUIRE(!snapshot.records[j].committed && !snapshot.records[j].time_present);
            REQUIRE(!queue.attempts[j] && !queue.received[j]);
        }
        fixture_close(&queue);
    }
    const enum tick_test_operation destroy_failures[]={TEST_ATTR_DESTROY,TEST_COND_DESTROY,TEST_MUTEX_DESTROY};
    const unsigned retained[]={TICK_ATTR,TICK_COND,TICK_MUTEX};
    for (unsigned i=0;i<3;++i) {
        queue_fixture queue;
        fixture_init(&queue,1);
        tick_test.fail[TEST_CREATE]=1;
        if (i==0) tick_test.fail[TEST_ATTR_CLOCK]=1;
        tick_test.fail[destroy_failures[i]]=1;
        uint64_t epoch=now_ns();
        REQUIRE(gui_tick_start(&queue.source_storage,epoch,epoch+GUI_TICK_EPOCH_NS,
            native_post,&queue,&queue.source).code==GUI_TICK_SYSTEM);
        gui_tick_snapshot snapshot=snapshot_of(&queue);
        REQUIRE(snapshot.retained_resources==retained[i]);
        REQUIRE(snapshot.cleanup_errors[i]==EIO);
        REQUIRE(gui_tick_start(&queue.source_storage,epoch,epoch+GUI_TICK_EPOCH_NS,
            native_post,&queue,&queue.source).code==GUI_TICK_BUSY);
        finish_consumer(&queue);
        fixture_close(&queue);
    }
    for (unsigned i=1;i<3;++i) {
        queue_fixture queue;
        fixture_init(&queue,1);
        uint64_t epoch=now_ns();
        fixture_start(&queue,epoch,epoch-1);
        (void)await_natural(&queue);
        reap(&queue);
        finish_consumer(&queue);
        tick_test.fail[destroy_failures[i]]=tick_test.calls[destroy_failures[i]]+1;
        REQUIRE(gui_tick_close(queue.source).code==GUI_TICK_SYSTEM);
        REQUIRE(queue.source->resources==retained[i]);
        gui_tick_snapshot snapshot=snapshot_of(&queue);
        REQUIRE(snapshot.cleanup_errors[i]==EIO && snapshot.retained_resources==retained[i]);
        fixture_close(&queue);
    }
    queue_fixture queue;
    fixture_init(&queue,1);
    tick_test.fail[TEST_WAIT]=1;
    uint64_t epoch=now_ns();
    fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
    gui_tick_snapshot snapshot=await_natural(&queue);
    reap(&queue);
    finish_consumer(&queue);
    REQUIRE(queue.published>=1 && queue.published<GUI_TICK_COUNT);
    assert_prefix(&queue,&snapshot,(unsigned)queue.published,GUI_TICK_FAILED);
    REQUIRE(tick_test.calls[TEST_WAIT]==1);
    REQUIRE(snapshot.error.code==GUI_TICK_SYSTEM && snapshot.error.system_error==EIO);
    fixture_close(&queue);

    fixture_init(&queue,1);
    tick_test.spurious_waits=2;
    tick_test.premature_timeouts=2;
    queue.fail_before_id=4;
    epoch=now_ns();
    fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
    snapshot=await_natural(&queue);
    reap(&queue);
    finish_consumer(&queue);
    assert_prefix(&queue,&snapshot,3,GUI_TICK_FAILED);
    for (unsigned i=0;i<3;++i)
        REQUIRE(queue.operation_begin[i]>=snapshot.records[i].scheduled_ns);
    REQUIRE(!tick_test.spurious_waits && !tick_test.premature_timeouts);
    fixture_close(&queue);

    gui_tick_source source={0}, *out=NULL;
    REQUIRE(gui_tick_start(&source,UINT64_MAX,UINT64_MAX,native_post,NULL,&out).code==GUI_TICK_ARGUMENT);
    REQUIRE(!out && !source.resources && !source.thread_created);
}

static void await_transport_failure(queue_fixture *queue)
{
    for (unsigned i=0;i<200;++i) {
        gui_tick_snapshot snapshot, sentinel;
        memset(&snapshot,0xa5,sizeof snapshot);
        memset(&sentinel,0xa5,sizeof sentinel);
        gui_tick_error error=gui_tick_snapshot_read(queue->source,&snapshot,now_ns()+2*NS_MS);
        if (error.code!=GUI_TICK_OK)
            REQUIRE(memcmp(&snapshot,&sentinel,sizeof snapshot)==0);
        if (error.code==GUI_TICK_SYSTEM) {
            REQUIRE(error.system_error==EIO);
            return;
        }
        REQUIRE(error.code==GUI_TICK_OK || error.code==GUI_TICK_TIMEOUT);
        sleep_until(now_ns()+2*NS_MS);
    }
    REQUIRE(0 && "worker transport failure was not exposed by snapshot");
}

static void worker_relock_cases(void)
{
    for (unsigned mode=0;mode<4;++mode) {
        queue_fixture queue;
        fixture_init(&queue,1);
        queue.after_barrier_id=4;
        if (mode==1) queue.fail_after_id=4;
        if (mode==2) queue.missing_time_id=4;
        if (mode==3) queue.bad_time_id=4;
        tick_test.fail[TEST_WORKER_LOCK]=5;
        uint64_t epoch=now_ns();
        fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
        wait_barrier(&queue,4);
        wait_consumption(&queue,4);
        gui_tick_snapshot snapshot=snapshot_of(&queue);
        REQUIRE(snapshot.records[3].status==GUI_TICK_IN_FLIGHT);
        REQUIRE(snapshot.records[3].committed==-1);
        release_barrier(&queue);
        await_transport_failure(&queue);
        REQUIRE(gui_tick_close(queue.source).code==GUI_TICK_BUSY);
        gui_tick_error error=gui_tick_join(queue.source,now_ns()+500*NS_MS);
        REQUIRE(error.code==GUI_TICK_SYSTEM && error.system_error==EIO);
        snapshot=snapshot_of(&queue);
        REQUIRE(snapshot.outcome==GUI_TICK_PRODUCTION_FAILED);
        REQUIRE(snapshot.error.code==GUI_TICK_SYSTEM && snapshot.error.system_error==EIO);
        finish_consumer(&queue);
        assert_schedules(&snapshot);
        REQUIRE(queue.published==4 && queue.applications==4 && queue.step==4);
        for (unsigned i=0;i<GUI_TICK_COUNT;++i) {
            const gui_tick_record *record=&snapshot.records[i];
            if (i<4) {
                REQUIRE(record->status==GUI_TICK_POSTED && record->committed==1);
                REQUIRE(queue.attempts[i]==1 && queue.received[i]==1);
                REQUIRE(queue.application_ids[i]==i+1);
                REQUIRE(queue.posting_tid[i]==snapshot.producer_tid);
                REQUIRE(record->time_present==(i!=3 || mode!=2));
                REQUIRE(record->time_valid==(i!=3 || mode<2));
                REQUIRE(record->post_ns==(i==3 && mode>=2 ? 0 : queue.operation_begin[i]));
            } else {
                REQUIRE(record->status==GUI_TICK_FAILED && record->committed==0);
                REQUIRE(record->error.code==GUI_TICK_SYSTEM && record->error.system_error==EIO);
                REQUIRE(!record->time_present && !record->time_valid);
                REQUIRE(!queue.attempts[i] && !queue.received[i] && !queue.publication[i]);
            }
        }
        const gui_tick_record *completed=&snapshot.records[3];
        REQUIRE(completed->native_error.code==(mode==1 ? GUI_TICK_NATIVE : GUI_TICK_OK));
        REQUIRE(completed->native_error.system_error==(mode==1 ? EIO : 0));
        REQUIRE(completed->bracket_error.code==(mode==2 ? GUI_TICK_MISSING_TIME :
            mode==3 ? GUI_TICK_CLOCK_ORDER : GUI_TICK_OK));
        REQUIRE(completed->error.code==(mode==1 ? GUI_TICK_NATIVE :
            mode==2 ? GUI_TICK_MISSING_TIME : mode==3 ? GUI_TICK_CLOCK_ORDER : GUI_TICK_OK));
        REQUIRE(tick_test.calls[TEST_WORKER_LOCK]==5);
        reap(&queue);
        fixture_close(&queue);
    }
}

static void worker_unlock_case(void)
{
    queue_fixture queue;
    fixture_init(&queue,1);
    queue.fail_after_id=4;
    tick_test.fail[TEST_WORKER_UNLOCK]=5;
    tick_test.unlock_after_release=1;
    uint64_t epoch=now_ns();
    fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
    await_transport_failure(&queue);
    gui_tick_error error=gui_tick_join(queue.source,now_ns()+500*NS_MS);
    REQUIRE(error.code==GUI_TICK_SYSTEM && error.system_error==EIO);
    gui_tick_snapshot snapshot=snapshot_of(&queue);
    REQUIRE(snapshot.outcome==GUI_TICK_PRODUCTION_FAILED);
    REQUIRE(snapshot.error.code==GUI_TICK_SYSTEM && snapshot.error.system_error==EIO);
    finish_consumer(&queue);
    assert_prefix(&queue,&snapshot,4,GUI_TICK_FAILED);
    for (unsigned i=3;i<GUI_TICK_COUNT;++i) {
        REQUIRE(snapshot.records[i].error.code==GUI_TICK_NATIVE);
        REQUIRE(snapshot.records[i].error.system_error==EIO);
    }
    REQUIRE(snapshot.records[3].native_error.code==GUI_TICK_NATIVE);
    REQUIRE(snapshot.records[3].time_valid);
    REQUIRE(tick_test.calls[TEST_WORKER_UNLOCK]==5);
    reap(&queue);
    fixture_close(&queue);
}

static void worker_retained_lock_case(void)
{
    /* Static ownership survives the unrecoverable native mutex until exit. */
    static queue_fixture queue;
    fixture_init(&queue,1);
    queue.fail_after_id=4;
    tick_test.fail[TEST_WORKER_UNLOCK]=5;
    uint64_t epoch=now_ns();
    fixture_start(&queue,epoch,epoch+GUI_TICK_EPOCH_NS);
    await_transport_failure(&queue);
    REQUIRE(gui_tick_close(queue.source).code==GUI_TICK_BUSY);
    REQUIRE(gui_tick_join(queue.source,now_ns()+20*NS_MS).code==GUI_TICK_TIMEOUT);
    REQUIRE(queue.source->joined);
    unsigned retained=queue.source->resources;
    REQUIRE(retained==(TICK_MUTEX|TICK_COND));
    await_transport_failure(&queue);
    gui_tick_error error=gui_tick_close(queue.source);
    REQUIRE(error.code==GUI_TICK_SYSTEM && error.system_error==EIO);
    REQUIRE(queue.source->resources==retained);
    REQUIRE(gui_tick_join(queue.source,now_ns()+20*NS_MS).code==GUI_TICK_TIMEOUT);
    REQUIRE(gui_tick_start(queue.source,epoch,epoch+GUI_TICK_EPOCH_NS,native_post,
        &queue,&queue.started_out).code==GUI_TICK_BUSY);
    finish_consumer(&queue);
    REQUIRE(queue.published==4 && queue.applications==4 && queue.step==4);
    REQUIRE(queue.source->resources==retained && tick_test.calls[TEST_WORKER_UNLOCK]==5);
}

typedef struct { const char *name; void (*run)(void); unsigned bound_seconds; } test_case;

int main(int argc, char **argv)
{
    const test_case cases[]={
        {"normal_600_10s",normal_600_10s,15},
        {"stalled_consumer_600_10s",stalled_consumer_600_10s,15},
        {"late_catchup_post_origin",late_catchup_post_origin,15},
        {"cutoff",cutoff_cases,6},
        {"ownership",ownership_cases,6},
        {"clocks",clock_cases,6},
        {"native_faults",native_fault_cases,6},
        {"resource_faults",resource_fault_cases,6},
        {"worker_relock",worker_relock_cases,6},
        {"worker_unlock",worker_unlock_case,6},
        {"worker_retained_lock",worker_retained_lock_case,6}
    };
    if (argc==2 && strcmp(argv[1],"--list")==0) {
        for (size_t i=0;i<sizeof cases/sizeof cases[0];++i)
            printf("%s\tordinary correctness\t%us process timeout\n",cases[i].name,cases[i].bound_seconds);
        puts("all: timeout 80s; real unchanged source epochs total >=30s; no native/host <=2ms, GPU or timing eligibility claim");
        return 0;
    }
    if (argc>2) { fprintf(stderr,"usage: %s [--list|CASE]\n",argv[0]); return 2; }
    int selected=0;
    for (size_t i=0;i<sizeof cases/sizeof cases[0];++i) {
        if (argc==2 && strcmp(argv[1],cases[i].name)!=0) continue;
        selected=1;
        cases[i].run();
        printf("PASS %s (ordinary source/queue correctness only)\n",cases[i].name);
    }
    if (!selected) { fprintf(stderr,"unknown closed case: %s\n",argv[1]); return 2; }
    puts("No Qt/GLFW routing, host/native <=2ms trace eligibility, accounting or GPU qualification claimed.");
    return 0;
}
