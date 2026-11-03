#define _GNU_SOURCE
#include "gui_compare_accounting.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#define REQUIRE(expression) do { if (!(expression)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
    exit(1); \
} } while (0)
#define OK(expression) REQUIRE((expression).code == GUI_ACCOUNTING_OK)

static struct {
    int active, open_index, open_error[2], pipe_fixture[2];
    int read_fd, read_error, short_length, read_calls;
    int clock_index, clock_fail, clock_malformed, usage_fail, resolution_fail;
    int usage_calls;
    int close_error[2], close_fd[2], close_calls[2], sentinel_source, sentinel_fd;
} fault;

static gui_accounting_config default_config(void)
{
    gui_accounting_config c = {0};
    c.exclude_kernel = 1;
    c.exclude_hv = 1;
    return c;
}

static void reset_fault(void)
{
    memset(&fault, 0, sizeof fault);
    fault.read_fd = -1;
    fault.short_length = -1;
    fault.close_fd[0] = fault.close_fd[1] = -1;
    fault.sentinel_source = fault.sentinel_fd = -1;
}

static long test_syscall(long number, ...)
{
    va_list args;
    va_start(args, number);
    if (number == SYS_gettid) {
        va_end(args);
        return syscall(SYS_gettid);
    }
    REQUIRE(number == SYS_perf_event_open);
    struct perf_event_attr *attr = va_arg(args, struct perf_event_attr *);
    int tid = va_arg(args, int);
    int cpu = va_arg(args, int);
    int group = va_arg(args, int);
    unsigned long flags = va_arg(args, unsigned long);
    va_end(args);
    REQUIRE(attr->type == PERF_TYPE_HARDWARE && attr->size == sizeof *attr);
    REQUIRE(attr->inherit == 1 && attr->inherit_thread == 1 && attr->disabled == 0);
    REQUIRE(attr->read_format == (PERF_FORMAT_TOTAL_TIME_ENABLED |
        PERF_FORMAT_TOTAL_TIME_RUNNING));
    REQUIRE(attr->exclude_kernel == 1 && attr->exclude_hv == 1);
    REQUIRE(tid == getpid() && cpu == -1 && group == -1 && flags == PERF_FLAG_FD_CLOEXEC);
    if (!fault.active)
        return syscall(number, attr, tid, cpu, group, flags);
    int index = fault.open_index++;
    REQUIRE(index < 2);
    REQUIRE(attr->config == (index == 0 ? PERF_COUNT_HW_CPU_CYCLES : PERF_COUNT_HW_INSTRUCTIONS));
    if (fault.open_error[index]) {
        errno = fault.open_error[index];
        return -1;
    }
    if (fault.pipe_fixture[index]) {
        int fds[2];
        uint64_t bytes[3] = {UINT64_C(0x1020304050607080), 100, 100};
        REQUIRE(pipe2(fds, O_CLOEXEC) == 0);
        REQUIRE(write(fds[1], bytes, sizeof bytes) == (ssize_t)sizeof bytes);
        REQUIRE(close(fds[1]) == 0);
        return fds[0];
    }
    return syscall(number, attr, tid, cpu, group, flags);
}

static int test_clock_gettime(clockid_t id, struct timespec *value)
{
    if (fault.active) {
        int index = ++fault.clock_index;
        if (index == fault.clock_fail) {
            errno = EINTR;
            return -1;
        }
        if (index == fault.clock_malformed) {
            value->tv_sec = (time_t)INT64_MAX;
            value->tv_nsec = 999999999;
            return 0;
        }
    }
    return clock_gettime(id, value);
}

static int test_clock_getres(clockid_t id, struct timespec *value)
{
    if (fault.active && fault.resolution_fail) {
        errno = EIO;
        return -1;
    }
    return clock_getres(id, value);
}

static int test_getrusage(int who, struct rusage *usage)
{
    REQUIRE(who == RUSAGE_SELF);
    if (fault.active)
        ++fault.usage_calls;
    if (fault.active && fault.usage_fail == 1) {
        errno = EINTR;
        return -1;
    }
    int rc = getrusage(who, usage);
    if (rc == 0 && fault.active) {
        if (fault.usage_fail == 2) usage->ru_utime.tv_usec = 1000000;
        if (fault.usage_fail == 3) usage->ru_minflt = -1;
        if (fault.usage_fail == 4) usage->ru_stime.tv_sec = (time_t)INT64_MAX;
    }
    return rc;
}

static ssize_t test_read(int fd, void *bytes, size_t length)
{
    if (fault.active && fd == fault.read_fd) {
        ++fault.read_calls;
        if (fault.read_error) {
            errno = fault.read_error;
            return -1;
        }
        if (fault.short_length >= 0)
            return read(fd, bytes, (size_t)fault.short_length);
    }
    return read(fd, bytes, length);
}

static int test_close(int fd)
{
    if (fault.active) {
        for (int i = 0; i < 2; ++i) {
            if (fd != fault.close_fd[i])
                continue;
            ++fault.close_calls[i];
            if (fault.close_error[i]) {
                int error = fault.close_error[i];
                REQUIRE(close(fd) == 0);
                if (fault.close_error[i] == EINTR) {
                    REQUIRE(dup2(fault.sentinel_source, fd) == fd);
                    fault.sentinel_fd = fd;
                    fault.close_error[i] = 0;
                }
                errno = error;
                return -1;
            }
        }
    }
    return close(fd);
}

#define syscall test_syscall
#define clock_gettime test_clock_gettime
#define clock_getres test_clock_getres
#define getrusage test_getrusage
#define read test_read
#define close test_close
#include "gui_compare_accounting.c"
#undef syscall
#undef clock_gettime
#undef clock_getres
#undef getrusage
#undef read
#undef close

static uint64_t ns(struct timespec t)
{
    REQUIRE(t.tv_sec >= 0 && t.tv_nsec >= 0 && t.tv_nsec < 1000000000L);
    return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
}

static uint64_t microseconds(struct timeval t)
{
    REQUIRE(t.tv_sec >= 0 && t.tv_usec >= 0 && t.tv_usec < 1000000L);
    return (uint64_t)t.tv_sec * UINT64_C(1000000) + (uint64_t)t.tv_usec;
}

static uint64_t usage_cpu_us(const struct rusage *u)
{
    return microseconds(u->ru_utime) + microseconds(u->ru_stime);
}

static uint64_t thread_cpu(void)
{
    struct timespec t;
    REQUIRE(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) == 0);
    return ns(t);
}

static uint64_t process_cpu(void)
{
    struct timespec t;
    REQUIRE(clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) == 0);
    return ns(t);
}

static void close_state(gui_accounting_state *s)
{
    gui_accounting_close_result closed;
    OK(gui_accounting_close(s, &closed));
    for (unsigned int i = 0; i < 2; ++i)
        if (closed.events[i].attempted)
            REQUIRE(closed.events[i].result.code == GUI_ACCOUNTING_OK);
}

static void enclose(gui_accounting_state *s, gui_accounting_sample *sample)
{
    struct rusage before, after;
    uint64_t begin = process_cpu();
    REQUIRE(getrusage(RUSAGE_SELF, &before) == 0);
    OK(gui_accounting_take_sample(s, sample));
    uint64_t end = process_cpu();
    REQUIRE(getrusage(RUSAGE_SELF, &after) == 0);
    REQUIRE(sample->cpu.converted && sample->cpu.ns == ns(sample->cpu.native) &&
        sample->cpu.ns >= begin && sample->cpu.ns <= end);
    REQUIRE(sample->usage.converted);
    REQUIRE(sample->usage.user_ns == microseconds(sample->usage.native.ru_utime) * 1000 &&
        sample->usage.user_ns >= microseconds(before.ru_utime) * 1000 &&
        sample->usage.user_ns <= microseconds(after.ru_utime) * 1000);
    REQUIRE(sample->usage.system_ns == microseconds(sample->usage.native.ru_stime) * 1000 &&
        sample->usage.system_ns >= microseconds(before.ru_stime) * 1000 &&
        sample->usage.system_ns <= microseconds(after.ru_stime) * 1000);
#define CONTAIN(field, normalized) REQUIRE(sample->usage.native.field >= before.field && \
    sample->usage.native.field <= after.field && \
    sample->usage.normalized == (uint64_t)sample->usage.native.field)
    CONTAIN(ru_minflt, minflt);
    CONTAIN(ru_majflt, majflt);
    CONTAIN(ru_nvcsw, nvcsw);
    CONTAIN(ru_nivcsw, nivcsw);
#undef CONTAIN
}

static uint64_t dependent_work(uint64_t seed)
{
    volatile uint64_t value = seed;
    for (uint64_t i = 0; i < UINT64_C(12000000); ++i) {
        value ^= value >> 12;
        value ^= value << 25;
        value ^= value >> 27;
        value = value * UINT64_C(2685821657736338717) + i;
    }
    return value;
}

typedef struct {
    int fd;
    int open_errno, read_errno;
    uint64_t begin[3], end[3];
    int begin_ok, end_ok;
} reference_counter;

static void reference_open(reference_counter *r, unsigned int event)
{
    memset(r, 0, sizeof *r);
    struct perf_event_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.type = PERF_TYPE_HARDWARE;
    attr.size = (uint32_t)sizeof attr;
    attr.config = event == 0 ? PERF_COUNT_HW_CPU_CYCLES : PERF_COUNT_HW_INSTRUCTIONS;
    attr.exclude_kernel = 1;
    attr.exclude_hv = 1;
    attr.read_format = PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING;
    r->fd = (int)syscall(SYS_perf_event_open, &attr, 0, -1, -1, PERF_FLAG_FD_CLOEXEC);
    if (r->fd < 0)
        r->open_errno = errno;
}

static void reference_read(reference_counter *r, int end)
{
    if (r->fd < 0)
        return;
    uint64_t *tuple = end ? r->end : r->begin;
    ssize_t size = read(r->fd, tuple, 24);
    int error = size < 0 ? errno : 0;
    if (size != 24) {
        r->read_errno = error;
        return;
    }
    if (end) r->end_ok = 1;
    else r->begin_ok = 1;
}

static int reference_full(const reference_counter *r)
{
    return r->begin_ok && r->end_ok && r->end[0] >= r->begin[0] &&
        r->begin[2] <= r->begin[1] && r->end[2] <= r->end[1] &&
        r->end[1] > r->begin[1] && r->end[2] >= r->begin[2] &&
        r->end[2] - r->begin[2] == r->end[1] - r->begin[1];
}

static void reference_close(reference_counter *r)
{
    if (r->fd >= 0)
        REQUIRE(close(r->fd) == 0);
}

typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t condition;
    int ready, go, done, release;
    uint64_t cpu_begin, cpu_end, checksum;
    struct rusage ru_begin, ru_end;
    reference_counter perf[2];
} worker;

static struct timespec deadline(void)
{
    struct timespec t;
    REQUIRE(clock_gettime(CLOCK_MONOTONIC, &t) == 0);
    t.tv_sec += 10;
    return t;
}

static void await(worker *w, const int *flag)
{
    struct timespec limit = deadline();
    while (!*flag)
        REQUIRE(pthread_cond_timedwait(&w->condition, &w->mutex, &limit) == 0);
}

static void worker_init(worker *w)
{
    memset(w, 0, sizeof *w);
    pthread_condattr_t attr;
    REQUIRE(pthread_mutex_init(&w->mutex, NULL) == 0);
    REQUIRE(pthread_condattr_init(&attr) == 0);
    REQUIRE(pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0);
    REQUIRE(pthread_cond_init(&w->condition, &attr) == 0);
    REQUIRE(pthread_condattr_destroy(&attr) == 0);
}

static void *worker_run(void *argument)
{
    worker *w = argument;
    for (unsigned int i = 0; i < 2; ++i)
        reference_open(&w->perf[i], i);
    REQUIRE(pthread_mutex_lock(&w->mutex) == 0);
    w->ready = 1;
    REQUIRE(pthread_cond_broadcast(&w->condition) == 0);
    await(w, &w->go);
    REQUIRE(pthread_mutex_unlock(&w->mutex) == 0);
    for (unsigned int i = 0; i < 2; ++i)
        reference_read(&w->perf[i], 0);
    w->cpu_begin = thread_cpu();
    REQUIRE(getrusage(RUSAGE_THREAD, &w->ru_begin) == 0);
    w->checksum = dependent_work(UINT64_C(0x124));
    REQUIRE(getrusage(RUSAGE_THREAD, &w->ru_end) == 0);
    w->cpu_end = thread_cpu();
    for (unsigned int i = 0; i < 2; ++i) {
        reference_read(&w->perf[i], 1);
        reference_close(&w->perf[i]);
    }
    REQUIRE(pthread_mutex_lock(&w->mutex) == 0);
    w->done = 1;
    REQUIRE(pthread_cond_broadcast(&w->condition) == 0);
    await(w, &w->release);
    REQUIRE(pthread_mutex_unlock(&w->mutex) == 0);
    return NULL;
}

static void release_worker(worker *w, pthread_t thread)
{
    REQUIRE(pthread_mutex_lock(&w->mutex) == 0);
    w->release = 1;
    REQUIRE(pthread_cond_broadcast(&w->condition) == 0);
    REQUIRE(pthread_mutex_unlock(&w->mutex) == 0);
    REQUIRE(pthread_join(thread, NULL) == 0);
}

static void report_perf(const char *role, int exited, unsigned int event,
    const gui_accounting_sample *b, const gui_accounting_sample *e,
    const reference_counter *main_ref, const reference_counter *worker_ref)
{
    const char *name = event == 0 ? "cycles" : "instructions";
    const gui_accounting_counter *bc = &b->events[event], *ec = &e->events[event];
    if (!b->session.setup[event].established || !reference_full(main_ref) ||
        !reference_full(worker_ref) || !bc->converted || !ec->converted ||
        ec->count < bc->count || ec->enabled_ns <= bc->enabled_ns ||
        ec->running_ns < bc->running_ns ||
        ec->running_ns - bc->running_ns != ec->enabled_ns - bc->enabled_ns) {
        printf("PERF %s %s %s coverage=UNAVAILABLE acquisition=unavailable-or-not-fully-running setup_errno=%d main_errno=%d/%d worker_errno=%d/%d\n",
            name, role, exited ? "exited" : "live",
            b->session.setup[event].result.system_errno,
            main_ref->open_errno, main_ref->read_errno,
            worker_ref->open_errno, worker_ref->read_errno);
        return;
    }
    uint64_t main_count = main_ref->end[0] - main_ref->begin[0];
    uint64_t worker_count = worker_ref->end[0] - worker_ref->begin[0];
    if (worker_count == 0 || worker_count <= main_count) {
        printf("PERF %s %s %s coverage=UNAVAILABLE acquisition=non-discriminating main=%" PRIu64 " worker=%" PRIu64 "\n",
            name, role, exited ? "exited" : "live", main_count, worker_count);
        return;
    }
    REQUIRE(ec->count - bc->count >= worker_count);
    gui_accounting_interval interval;
    OK(gui_accounting_classify(b, e, &interval));
    REQUIRE(!interval.qualification_matches && !interval.perf_scope);
    REQUIRE(interval.events[event].status == GUI_ACCOUNTING_COVERAGE_UNVERIFIED);
    printf("PERF %s %s %s coverage=UNAVAILABLE acquisition=discriminating-unqualified main=%" PRIu64 " worker=%" PRIu64 " inherited=%" PRIu64 "\n",
        name, role, exited ? "exited" : "live", main_count, worker_count, ec->count - bc->count);
}

static void worker_scope(gui_accounting_state *state, const char *role, int exited)
{
    worker w;
    worker_init(&w);
    reference_counter main_ref[2];
    for (unsigned int i = 0; i < 2; ++i) {
        reference_open(&main_ref[i], i);
        reference_read(&main_ref[i], 0);
    }
    uint64_t main_begin = thread_cpu();
    struct rusage main_ru_begin, main_ru_end;
    REQUIRE(getrusage(RUSAGE_THREAD, &main_ru_begin) == 0);
    gui_accounting_sample b, e;
    enclose(state, &b);
    gui_accounting_sample old;
    memcpy(&old, &b, sizeof old);
    pthread_t thread;
    REQUIRE(pthread_create(&thread, NULL, worker_run, &w) == 0);
    REQUIRE(pthread_mutex_lock(&w.mutex) == 0);
    await(&w, &w.ready);
    w.go = 1;
    REQUIRE(pthread_cond_broadcast(&w.condition) == 0);
    await(&w, &w.done);
    REQUIRE(pthread_mutex_unlock(&w.mutex) == 0);
    if (exited)
        release_worker(&w, thread);
    enclose(state, &e);
    REQUIRE(getrusage(RUSAGE_THREAD, &main_ru_end) == 0);
    uint64_t main_end = thread_cpu();
    for (unsigned int i = 0; i < 2; ++i) {
        reference_read(&main_ref[i], 1);
        reference_close(&main_ref[i]);
    }
    REQUIRE(memcmp(&b, &old, sizeof b) == 0 && e.ordinal > b.ordinal);
    uint64_t worker_ns = w.cpu_end - w.cpu_begin;
    uint64_t main_ns = main_end - main_begin;
    REQUIRE(worker_ns > 0 && worker_ns > main_ns);
    REQUIRE(e.cpu.ns - b.cpu.ns >= worker_ns);
    uint64_t worker_us = usage_cpu_us(&w.ru_end) - usage_cpu_us(&w.ru_begin);
    uint64_t main_us = usage_cpu_us(&main_ru_end) - usage_cpu_us(&main_ru_begin);
    uint64_t process_us = usage_cpu_us(&e.usage.native) - usage_cpu_us(&b.usage.native);
    REQUIRE(worker_us > 0 && worker_us > main_us + 4);
    REQUIRE(process_us + 4 >= worker_us);
    REQUIRE(w.checksum == dependent_work(UINT64_C(0x124)));
    gui_accounting_interval interval;
    OK(gui_accounting_classify(&b, &e, &interval));
    REQUIRE(interval.mandatory_eligible);
    for (unsigned int i = 0; i < 2; ++i)
        report_perf(role, exited, i, &b, &e, &main_ref[i], &w.perf[i]);
    if (!exited)
        release_worker(&w, thread);
    REQUIRE(pthread_cond_destroy(&w.condition) == 0);
    REQUIRE(pthread_mutex_destroy(&w.mutex) == 0);
    printf("CPU_RUSAGE %s %s PASS worker_cpu_ns=%" PRIu64 " main_cpu_ns=%" PRIu64 " worker_ru_us=%" PRIu64 " main_ru_us=%" PRIu64 " process_ru_us=%" PRIu64 " truncation_bound_us=4\n",
        role, exited ? "exited" : "live", worker_ns, main_ns, worker_us, main_us, process_us);
}

static void real_scope(gui_accounting_state *state)
{
    gui_accounting_sample b, e;
    enclose(state, &b);
    uint64_t main_begin = thread_cpu();
    struct rusage main_begin_ru, main_end_ru;
    REQUIRE(getrusage(RUSAGE_THREAD, &main_begin_ru) == 0);
    uint64_t checksum = dependent_work(77);
    REQUIRE(getrusage(RUSAGE_THREAD, &main_end_ru) == 0);
    uint64_t main_end = thread_cpu();
    enclose(state, &e);
    REQUIRE(checksum == dependent_work(77));
    REQUIRE(main_end > main_begin && e.cpu.ns - b.cpu.ns >= main_end - main_begin);
    uint64_t inner_us = usage_cpu_us(&main_end_ru) - usage_cpu_us(&main_begin_ru);
    REQUIRE(inner_us > 0);
    REQUIRE(usage_cpu_us(&e.usage.native) - usage_cpu_us(&b.usage.native) + 4 >= inner_us);
    worker_scope(state, "render-role", 0);
    worker_scope(state, "observer-source-role", 0);
    worker_scope(state, "new-worker", 0);
    worker_scope(state, "new-worker", 1);
}

static void fixture_state(gui_accounting_state *state)
{
    reset_fault();
    fault.active = 1;
    fault.pipe_fixture[0] = fault.pipe_fixture[1] = 1;
    gui_accounting_session session;
    gui_accounting_config c = default_config();
    OK(gui_accounting_init(state, &c, &session));
    REQUIRE(state->fds[0] >= 0 && state->fds[1] >= 0);
}

static void fault_acquisition(void)
{
    puts("NON_PERF_OWNERSHIP real pipe descriptors: not hardware acquisition or coverage proof");
    for (int event = 0; event < 2; ++event) {
        for (int mode = 0; mode < 5; ++mode) {
            gui_accounting_state s = GUI_ACCOUNTING_STATE_INIT;
            fixture_state(&s);
            fault.read_fd = s.fds[event];
            fault.read_error = mode < 2 ? (mode == 0 ? EINTR : EIO) : 0;
            fault.short_length = mode == 2 ? 0 : mode == 3 ? 7 : mode == 4 ? 23 : -1;
            gui_accounting_sample sample;
            memset(&sample, 0xa5, sizeof sample);
            OK(gui_accounting_take_sample(&s, &sample));
            const gui_accounting_counter *counter = &sample.events[event];
            REQUIRE(fault.read_calls == 1 && counter->attempted && !counter->converted);
            REQUIRE(sample.events[1 - event].converted);
            REQUIRE(sample.event_read[event].converted && sample.cpu.converted && sample.usage.converted);
            if (mode < 2) {
                REQUIRE(counter->native_return == -1 && !counter->acquired);
                REQUIRE(counter->result.system_errno == fault.read_error && counter->prefix_length == 0);
            } else {
                REQUIRE(counter->acquired && counter->result.code == GUI_ACCOUNTING_SHORT_READ);
                REQUIRE(counter->native_return == fault.short_length &&
                    counter->prefix_length == (size_t)fault.short_length);
                uint64_t bytes[3] = {UINT64_C(0x1020304050607080), 100, 100};
                REQUIRE(memcmp(counter->prefix, bytes, counter->prefix_length) == 0);
            }
            REQUIRE(counter->count == 0 && counter->enabled_ns == 0 && counter->running_ns == 0);
            fault.read_fd = -1;
            gui_accounting_sample saved;
            memcpy(&saved, &sample, sizeof saved);
            gui_accounting_sample next;
            OK(gui_accounting_take_sample(&s, &next));
            if (mode <= 2)
                REQUIRE(next.events[event].converted);
            else {
                REQUIRE(next.events[event].result.code == GUI_ACCOUNTING_SHORT_READ);
                REQUIRE(!next.events[event].converted);
            }
            REQUIRE(memcmp(&sample, &saved, sizeof sample) == 0);
            close_state(&s);
        }
    }
    for (int position = 1; position <= 6; ++position) {
        gui_accounting_state s = GUI_ACCOUNTING_STATE_INIT;
        fixture_state(&s);
        fault.clock_fail = position;
        gui_accounting_sample b, e;
        OK(gui_accounting_take_sample(&s, &b));
        REQUIRE(fault.clock_index == 6 && b.events[0].converted && b.events[1].converted);
        const gui_accounting_clock *clocks[] = {&b.edge, &b.cpu, &b.cpu_read,
            &b.usage_read, &b.event_read[0], &b.event_read[1]};
        REQUIRE(clocks[position - 1]->result.system_errno == EINTR);
        REQUIRE(!clocks[position - 1]->acquired);
        fault.clock_fail = 0;
        OK(gui_accounting_take_sample(&s, &e));
        gui_accounting_interval interval;
        OK(gui_accounting_classify(&b, &e, &interval));
        if (position <= 4)
            REQUIRE(!interval.mandatory_eligible);
        if (position >= 5) {
            REQUIRE(interval.events[position - 5].status == GUI_ACCOUNTING_ERROR);
            REQUIRE(interval.events[position - 5].selected_errno == EINTR);
        }
        close_state(&s);
    }
    for (int which = 0; which < 6; ++which) {
        gui_accounting_state s = GUI_ACCOUNTING_STATE_INIT;
        fixture_state(&s);
        fault.usage_fail = which == 0 ? 1 : which >= 3 ? which - 1 : 0;
        fault.clock_malformed = which == 1 ? 2 : which == 2 ? 4 : 0;
        gui_accounting_sample sample;
        OK(gui_accounting_take_sample(&s, &sample));
        REQUIRE(fault.usage_calls == 1);
        REQUIRE(sample.events[0].converted && sample.events[1].converted);
        if (which == 0) {
            REQUIRE(sample.usage.result.system_errno == EINTR && !sample.usage.acquired);
            REQUIRE(sample.cpu.converted && sample.usage_read.converted);
        } else if (which <= 2) {
            const gui_accounting_clock *clock = which == 1 ? &sample.cpu : &sample.usage_read;
            REQUIRE(clock->acquired && !clock->converted);
            REQUIRE(clock->native.tv_sec == (time_t)INT64_MAX);
            REQUIRE(clock->result.code == GUI_ACCOUNTING_UNREPRESENTABLE);
        } else {
            REQUIRE(sample.usage.attempted && sample.usage.acquired && !sample.usage.converted);
            REQUIRE(sample.usage.result.code == GUI_ACCOUNTING_UNREPRESENTABLE);
            if (which == 3) REQUIRE(sample.usage.native.ru_utime.tv_usec == 1000000);
            if (which == 4) REQUIRE(sample.usage.native.ru_minflt == -1);
            if (which == 5) REQUIRE(sample.usage.native.ru_stime.tv_sec == (time_t)INT64_MAX);
        }
        fault.usage_fail = fault.clock_malformed = 0;
        gui_accounting_sample end;
        OK(gui_accounting_take_sample(&s, &end));
        gui_accounting_interval interval;
        OK(gui_accounting_classify(&sample, &end, &interval));
        REQUIRE(!interval.mandatory_eligible);
        close_state(&s);
    }
    reset_fault();
}

static void partial_opens(void)
{
    for (int failed = 0; failed < 2; ++failed) {
        gui_accounting_state s = GUI_ACCOUNTING_STATE_INIT;
        reset_fault();
        fault.active = 1;
        fault.open_error[failed] = failed == 0 ? EINTR : EACCES;
        gui_accounting_session session;
        gui_accounting_config c = default_config();
        OK(gui_accounting_init(&s, &c, &session));
        REQUIRE(fault.open_index == 2);
        REQUIRE(session.setup[failed].result.system_errno == fault.open_error[failed]);
        gui_accounting_sample sample;
        OK(gui_accounting_take_sample(&s, &sample));
        REQUIRE(!sample.events[failed].attempted && !sample.event_read[failed].attempted);
        if (session.setup[1 - failed].established)
            REQUIRE(sample.events[1 - failed].attempted);
        else
            printf("PERF partial-open counterpart=UNAVAILABLE errno=%d\n",
                session.setup[1 - failed].result.system_errno);
        close_state(&s);
    }
    for (int failed = 0; failed < 2; ++failed) {
        gui_accounting_state s = GUI_ACCOUNTING_STATE_INIT;
        reset_fault();
        fault.active = 1;
        fault.open_error[failed] = EACCES;
        fault.pipe_fixture[1 - failed] = 1;
        gui_accounting_config c = default_config();
        gui_accounting_session session;
        OK(gui_accounting_init(&s, &c, &session));
        int fd = s.fds[1 - failed];
        REQUIRE(fd >= 0 && s.fds[failed] == -1);
        close_state(&s);
        REQUIRE(fcntl(fd, F_GETFD) == -1 && errno == EBADF);
    }
    reset_fault();
}

static void close_faults(void)
{
    for (int mask = 0; mask < 4; ++mask) {
        gui_accounting_state s = GUI_ACCOUNTING_STATE_INIT;
        fixture_state(&s);
        for (int i = 0; i < 2; ++i) {
            fault.close_fd[i] = s.fds[i];
            fault.close_error[i] = mask & (1 << i) ? EIO : 0;
        }
        gui_accounting_close_result closed;
        OK(gui_accounting_close(&s, &closed));
        for (int i = 0; i < 2; ++i) {
            REQUIRE(fault.close_calls[i] == 1 && closed.events[i].attempted);
            REQUIRE(closed.events[i].original_fd == fault.close_fd[i]);
            REQUIRE(closed.events[i].result.system_errno == fault.close_error[i]);
            REQUIRE(fcntl(fault.close_fd[i], F_GETFD) == -1 && errno == EBADF);
            REQUIRE(s.fds[i] == -1);
        }
        REQUIRE(gui_accounting_close(&s, &closed).code == GUI_ACCOUNTING_LIFECYCLE);
        REQUIRE(!closed.events[0].attempted && !closed.events[1].attempted);
    }
    for (int event = 0; event < 2; ++event) {
        gui_accounting_state s = GUI_ACCOUNTING_STATE_INIT;
        fixture_state(&s);
        fault.sentinel_source = open("/dev/null", O_RDONLY | O_CLOEXEC);
        REQUIRE(fault.sentinel_source >= 0);
        fault.close_fd[event] = s.fds[event];
        fault.close_error[event] = EINTR;
        gui_accounting_close_result closed;
        OK(gui_accounting_close(&s, &closed));
        REQUIRE(closed.events[event].result.system_errno == EINTR);
        REQUIRE(closed.events[1 - event].attempted);
        REQUIRE(fault.close_calls[event] == 1 && fault.sentinel_fd == fault.close_fd[event]);
        REQUIRE(fcntl(fault.sentinel_fd, F_GETFD) >= 0);
        REQUIRE(close(fault.sentinel_fd) == 0);
        REQUIRE(close(fault.sentinel_source) == 0);
    }
    int saved = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 100);
    REQUIRE(saved >= 0 || errno == EBADF);
    if (saved >= 0)
        REQUIRE(close(STDIN_FILENO) == 0);
    gui_accounting_state s = GUI_ACCOUNTING_STATE_INIT;
    fixture_state(&s);
    REQUIRE(s.fds[0] == 0);
    gui_accounting_close_result closed;
    OK(gui_accounting_close(&s, &closed));
    REQUIRE(closed.events[0].attempted && closed.events[0].original_fd == 0);
    REQUIRE(fcntl(0, F_GETFD) == -1 && errno == EBADF);
    if (saved >= 0) {
        REQUIRE(dup2(saved, STDIN_FILENO) == STDIN_FILENO);
        REQUIRE(close(saved) == 0);
    }
    reset_fault();
}

static void set_clock(gui_accounting_clock *c, uint64_t value)
{
    memset(c, 0, sizeof *c);
    c->attempted = c->acquired = c->converted = 1;
    c->native.tv_sec = (time_t)(value / UINT64_C(1000000000));
    c->native.tv_nsec = (long)(value % UINT64_C(1000000000));
    c->ns = value;
    c->result.code = GUI_ACCOUNTING_OK;
}

static void set_counter(gui_accounting_counter *c, uint64_t count,
    uint64_t enabled, uint64_t running)
{
    memset(c, 0, sizeof *c);
    c->attempted = c->acquired = c->converted = 1;
    c->native_return = 24;
    c->prefix_length = 24;
    c->count = count;
    c->enabled_ns = enabled;
    c->running_ns = running;
    uint64_t tuple[3] = {count, enabled, running};
    memcpy(c->prefix, tuple, sizeof tuple);
    c->result.code = GUI_ACCOUNTING_OK;
}

static void classifier_pair(gui_accounting_sample *b, gui_accounting_sample *e)
{
    memset(b, 0, sizeof *b);
    b->session.storage_identity = (uintptr_t)b;
    b->session.pid = b->session.main_tid = getpid();
    b->session.config = default_config();
    b->session.config.coverage_id = 7;
    set_clock(&b->session.monotonic_resolution, 1);
    b->ordinal = 1;
    set_clock(&b->edge, 100);
    set_clock(&b->cpu, 10);
    set_clock(&b->cpu_read, 101);
    set_clock(&b->usage_read, 102);
    b->usage.attempted = b->usage.acquired = b->usage.converted = 1;
    b->usage.result.code = GUI_ACCOUNTING_OK;
    for (unsigned int i = 0; i < 2; ++i) {
        b->session.setup[i].attempted = b->session.setup[i].established = 1;
        b->session.setup[i].result.code = GUI_ACCOUNTING_OK;
        set_counter(&b->events[i], 0, 100, 50);
        set_clock(&b->event_read[i], 103 + i);
    }
    *e = *b;
    e->ordinal = 2;
    set_clock(&e->edge, 200);
    set_clock(&e->cpu, 20);
    set_clock(&e->cpu_read, 201);
    set_clock(&e->usage_read, 202);
    for (unsigned int i = 0; i < 2; ++i) {
        set_clock(&e->event_read[i], 203 + i);
        set_counter(&e->events[i], 0, 150, 100);
    }
}

static gui_accounting_interval classify_pair(const gui_accounting_sample *b,
    const gui_accounting_sample *e)
{
    gui_accounting_interval interval;
    OK(gui_accounting_classify(b, e, &interval));
    return interval;
}

static void classifier_tests(void)
{
    puts("CLASSIFIER manufactured snapshots: not acquisition or coverage proof");
    gui_accounting_sample b, e;
    classifier_pair(&b, &e);
    gui_accounting_interval interval = classify_pair(&b, &e);
    REQUIRE(interval.events[0].status == GUI_ACCOUNTING_VALID && interval.mandatory_eligible);
    REQUIRE(interval.perf_scope && interval.qualification_matches);
    set_counter(&e.events[0], 0, 200, 100);
    interval = classify_pair(&b, &e);
    REQUIRE(interval.events[0].status == GUI_ACCOUNTING_MULTIPLEXED_ESTIMATE);
    set_counter(&e.events[0], 0, 100, 50);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_UNAVAILABLE);
    set_counter(&e.events[0], 0, 120, 50);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_UNAVAILABLE);
    set_counter(&e.events[0], 1, 120, 50);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_ERROR);
    set_counter(&e.events[0], 0, 150, 110);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_ERROR);
    set_counter(&e.events[0], 0, 50, 51);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_ERROR);
    set_counter(&b.events[0], UINT64_MAX, 100, 50);
    set_counter(&e.events[0], 0, 150, 100);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_RESET_WRAP);
    classifier_pair(&b, &e);
    set_counter(&e.events[0], 0, 99, 49);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_RESET_WRAP);
    for (unsigned int qualified = 0; qualified < 2; ++qualified) {
        classifier_pair(&b, &e);
        b.session.config.coverage_id = qualified ? 7 : 0;
        e.session = b.session;
        set_counter(&b.events[0], 100, 100, 50);
        set_counter(&e.events[0], 99, 150, 110);
        interval = classify_pair(&b, &e);
        REQUIRE(interval.events[0].status == GUI_ACCOUNTING_ERROR &&
            interval.events[0].reason.code == GUI_ACCOUNTING_COUNTER_INCONSISTENT);
        set_counter(&e.events[0], 101, 90, 50);
        interval = classify_pair(&b, &e);
        REQUIRE(interval.events[0].status == GUI_ACCOUNTING_ERROR &&
            interval.events[0].reason.code == GUI_ACCOUNTING_COUNTER_INCONSISTENT);
        set_counter(&e.events[0], 99, 150, 50);
        REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_RESET_WRAP);
        set_counter(&e.events[0], 101, 99, 49);
        REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_RESET_WRAP);
    }
    classifier_pair(&b, &e);
    set_counter(&b.events[0], 0, 0, 0);
    set_counter(&e.events[0], 0, 0, 0);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_UNAVAILABLE);
    set_counter(&e.events[0], 0, 10, 0);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_UNAVAILABLE);
    set_counter(&e.events[0], 1, 10, 0);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_ERROR);
    set_counter(&b.events[0], 0, UINT64_MAX - 10, UINT64_MAX - 10);
    set_counter(&e.events[0], 0, UINT64_MAX, UINT64_MAX);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_VALID);
    classifier_pair(&b, &e);
    b.session.config.coverage_id = 0;
    e.session = b.session;
    interval = classify_pair(&b, &e);
    REQUIRE(!interval.qualification_matches && !interval.perf_scope);
    REQUIRE(interval.events[0].status == GUI_ACCOUNTING_COVERAGE_UNVERIFIED);
    set_counter(&e.events[0], 0, 100, 50);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_UNAVAILABLE);
    set_counter(&e.events[0], 1, 100, 50);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_ERROR);
    set_counter(&e.events[0], 0, 99, 49);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_RESET_WRAP);
    classifier_pair(&b, &e);
    memset(&b.events[0], 0, sizeof b.events[0]);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_ERROR);
    classifier_pair(&b, &e);
    b.events[0].converted = 0;
    b.events[0].native_return = 0;
    b.events[0].prefix_length = 0;
    b.events[0].result.code = GUI_ACCOUNTING_SHORT_READ;
    interval = classify_pair(&b, &e);
    REQUIRE(interval.events[0].status == GUI_ACCOUNTING_ERROR &&
        interval.events[0].reason.code == GUI_ACCOUNTING_SHORT_READ);
    classifier_pair(&b, &e);
    b.session.setup[0].established = 0;
    b.session.setup[0].result = result(GUI_ACCOUNTING_SYSTEM, EACCES);
    e.session = b.session;
    memset(&b.events[0], 0, sizeof b.events[0]);
    memset(&e.events[0], 0, sizeof e.events[0]);
    memset(&b.event_read[0], 0, sizeof b.event_read[0]);
    memset(&e.event_read[0], 0, sizeof e.event_read[0]);
    interval = classify_pair(&b, &e);
    REQUIRE(interval.events[0].status == GUI_ACCOUNTING_UNAVAILABLE &&
        interval.events[0].selected_errno == EACCES && interval.perf_scope);
    classifier_pair(&b, &e);
    b.events[0].result = result(GUI_ACCOUNTING_SYSTEM, EIO);
    b.events[0].converted = b.events[0].acquired = 0;
    b.event_read[0].result = result(GUI_ACCOUNTING_SYSTEM, EINTR);
    b.event_read[0].converted = b.event_read[0].acquired = 0;
    interval = classify_pair(&b, &e);
    REQUIRE(interval.events[0].selected_errno == EIO &&
        interval.events[0].status == GUI_ACCOUNTING_ERROR);
    classifier_pair(&b, &e);
    set_clock(&b.cpu_read, 100);
    set_clock(&b.usage_read, 100);
    set_clock(&b.event_read[0], 100);
    set_clock(&b.event_read[1], 100);
    set_clock(&e.edge, 100);
    REQUIRE(classify_pair(&b, &e).cpu.status == GUI_ACCOUNTING_VALID);
    set_clock(&e.cpu_read, 99);
    REQUIRE(classify_pair(&b, &e).cpu.status == GUI_ACCOUNTING_ERROR);
    classifier_pair(&b, &e);
    set_clock(&e.cpu, 9);
    e.usage.minflt = 0;
    b.usage.minflt = 1;
    interval = classify_pair(&b, &e);
    REQUIRE(interval.cpu.status == GUI_ACCOUNTING_RESET_WRAP &&
        interval.usage.status == GUI_ACCOUNTING_RESET_WRAP && !interval.mandatory_eligible);
    classifier_pair(&b, &e);
    set_clock(&e.edge, 103);
    REQUIRE(classify_pair(&b, &e).events[0].status == GUI_ACCOUNTING_ERROR);
    classifier_pair(&b, &e);
    e.session.config.exclude_hv = 0;
    REQUIRE(gui_accounting_classify(&b, &e, &interval).code == GUI_ACCOUNTING_ORDER);
    classifier_pair(&b, &e);
    REQUIRE(gui_accounting_classify(&e, &b, &interval).code == GUI_ACCOUNTING_ORDER);
    uint64_t converted = 123;
    REQUIRE(!native_ns((time_t)INT64_MAX, 0, 1, 1000000000L, &converted));
    REQUIRE(!native_ns(0, 1000000000L, 1, 1000000000L, &converted));
    REQUIRE(!native_ns(0, -1, 1000, 1000000L, &converted));
    REQUIRE(native_ns(0, 0, 1, 1000000000L, &converted) && converted == 0);
}

typedef struct {
    gui_accounting_state *state;
    enum gui_accounting_code sample_code, close_code, init_code;
} wrong_owner;

static void *wrong_thread(void *argument)
{
    wrong_owner *w = argument;
    gui_accounting_sample sample;
    gui_accounting_close_result closed;
    w->sample_code = gui_accounting_take_sample(w->state, &sample).code;
    w->close_code = gui_accounting_close(w->state, &closed).code;
    REQUIRE(!sample.cpu.attempted && !closed.events[0].attempted);
    gui_accounting_state own = GUI_ACCOUNTING_STATE_INIT;
    gui_accounting_session session;
    gui_accounting_config c = default_config();
    w->init_code = gui_accounting_init(&own, &c, &session).code;
    return NULL;
}

static void lifecycle(gui_accounting_state *state)
{
    gui_accounting_state virgin = GUI_ACCOUNTING_STATE_INIT;
    gui_accounting_sample sample;
    REQUIRE(gui_accounting_take_sample(&virgin, &sample).code == GUI_ACCOUNTING_LIFECYCLE);
    REQUIRE(!sample.edge.attempted && !sample.cpu.attempted);
    gui_accounting_config c = default_config();
    gui_accounting_session session;
    gui_accounting_close_result rejected;
    REQUIRE(gui_accounting_close(&virgin, &rejected).code == GUI_ACCOUNTING_LIFECYCLE);
    REQUIRE(!rejected.events[0].attempted && !rejected.events[1].attempted);
    c.exclude_kernel = 2;
    REQUIRE(gui_accounting_init(&virgin, &c, &session).code == GUI_ACCOUNTING_ARGUMENT);
    REQUIRE(virgin.lifecycle == 0 && !session.setup[0].attempted);
    c = default_config();
    REQUIRE(gui_accounting_init(state, &c, &session).code == GUI_ACCOUNTING_LIFECYCLE);
    REQUIRE(!session.setup[0].attempted);
    wrong_owner w = {state, GUI_ACCOUNTING_NOT_ATTEMPTED,
        GUI_ACCOUNTING_NOT_ATTEMPTED, GUI_ACCOUNTING_NOT_ATTEMPTED};
    pthread_t thread;
    REQUIRE(pthread_create(&thread, NULL, wrong_thread, &w) == 0);
    REQUIRE(pthread_join(thread, NULL) == 0);
    REQUIRE(w.sample_code == GUI_ACCOUNTING_WRONG_PROCESS_THREAD &&
        w.close_code == GUI_ACCOUNTING_WRONG_PROCESS_THREAD &&
        w.init_code == GUI_ACCOUNTING_WRONG_PROCESS_THREAD);
    pid_t child = fork();
    REQUIRE(child >= 0);
    if (child == 0) {
        gui_accounting_close_result closed;
        int good = gui_accounting_take_sample(state, &sample).code == GUI_ACCOUNTING_WRONG_PROCESS_THREAD &&
            gui_accounting_close(state, &closed).code == GUI_ACCOUNTING_WRONG_PROCESS_THREAD &&
            !sample.edge.attempted && !closed.events[0].attempted;
        _Exit(good ? 0 : 1);
    }
    int status;
    REQUIRE(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    gui_accounting_sample b, e;
    enclose(state, &b);
    enclose(state, &e);
    gui_accounting_sample saved_b, saved_e;
    memcpy(&saved_b, &b, sizeof saved_b);
    memcpy(&saved_e, &e, sizeof saved_e);
    close_state(state);
    REQUIRE(memcmp(&b, &saved_b, sizeof b) == 0 && memcmp(&e, &saved_e, sizeof e) == 0);
    REQUIRE(classify_pair(&b, &e).mandatory_eligible);
    REQUIRE(gui_accounting_take_sample(state, &sample).code == GUI_ACCOUNTING_LIFECYCLE);
    REQUIRE(!sample.edge.attempted);
    REQUIRE(gui_accounting_init(state, &c, &session).code == GUI_ACCOUNTING_LIFECYCLE);
    gui_accounting_interval interval;
    e.session.storage_identity ^= 1;
    REQUIRE(gui_accounting_classify(&b, &e, &interval).code == GUI_ACCOUNTING_ORDER);
}

static void setup_failure(void)
{
    gui_accounting_state s = GUI_ACCOUNTING_STATE_INIT;
    reset_fault();
    fault.active = 1;
    fault.resolution_fail = 1;
    fault.open_error[0] = EACCES;
    fault.open_error[1] = EINVAL;
    gui_accounting_config c = default_config();
    gui_accounting_session session;
    OK(gui_accounting_init(&s, &c, &session));
    REQUIRE(fault.open_index == 2 && session.monotonic_resolution.result.system_errno == EIO);
    gui_accounting_sample b, e;
    OK(gui_accounting_take_sample(&s, &b));
    OK(gui_accounting_take_sample(&s, &e));
    gui_accounting_interval interval = classify_pair(&b, &e);
    REQUIRE(!interval.mandatory_eligible && interval.cpu.status == GUI_ACCOUNTING_ERROR);
    REQUIRE(interval.events[0].selected_errno == EIO);
    REQUIRE(b.session.setup[0].result.system_errno == EACCES &&
        b.session.setup[1].result.system_errno == EINVAL);
    close_state(&s);
    reset_fault();
}

static void different_sessions(gui_accounting_state *first)
{
    gui_accounting_state second = GUI_ACCOUNTING_STATE_INIT;
    gui_accounting_config c = default_config();
    gui_accounting_session session;
    OK(gui_accounting_init(&second, &c, &session));
    gui_accounting_sample a, b;
    OK(gui_accounting_take_sample(first, &a));
    OK(gui_accounting_take_sample(&second, &b));
    gui_accounting_interval interval;
    REQUIRE(gui_accounting_classify(&a, &b, &interval).code == GUI_ACCOUNTING_ORDER);
    REQUIRE(interval.cpu.status == GUI_ACCOUNTING_ERROR && !interval.mandatory_eligible);
    close_state(&second);
}

int main(void)
{
    reset_fault();
    gui_accounting_state state = GUI_ACCOUNTING_STATE_INIT;
    gui_accounting_config c = default_config();
    gui_accounting_session session;
    OK(gui_accounting_init(&state, &c, &session));
    REQUIRE(session.pid == getpid() && session.main_tid == getpid());
    different_sessions(&state);
    real_scope(&state);
    lifecycle(&state);
    classifier_tests();
    partial_opens();
    fault_acquisition();
    close_faults();
    setup_failure();
    puts("ACCOUNTING ordinary correctness PASS; native performance and three-toolkit/host qualification NOT ESTABLISHED");
    return 0;
}
