#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "gui_compare_accounting.h"

#include <errno.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

static gui_accounting_error result(enum gui_accounting_code code, int error)
{
    gui_accounting_error value = {code, error};
    return value;
}

static int native_ns(time_t seconds, long fraction, uint64_t scale,
    long fraction_limit, uint64_t *out)
{
    if (seconds < 0 || fraction < 0 || fraction >= fraction_limit)
        return 0;
    uint64_t sec = (uint64_t)seconds;
    uint64_t part = (uint64_t)fraction * scale;
    if (sec > (UINT64_MAX - part) / UINT64_C(1000000000))
        return 0;
    *out = sec * UINT64_C(1000000000) + part;
    return 1;
}

static void convert_clock(gui_accounting_clock *clock)
{
    if (!native_ns(clock->native.tv_sec, clock->native.tv_nsec, 1,
            1000000000L, &clock->ns)) {
        clock->result = result(GUI_ACCOUNTING_UNREPRESENTABLE, 0);
        return;
    }
    clock->converted = 1;
    clock->result = result(GUI_ACCOUNTING_OK, 0);
}

static void acquire_clock(clockid_t id, gui_accounting_clock *clock)
{
    clock->attempted = 1;
    if (clock_gettime(id, &clock->native) != 0) {
        clock->result = result(GUI_ACCOUNTING_SYSTEM, errno);
        return;
    }
    clock->acquired = 1;
    convert_clock(clock);
}

static void acquire_usage(gui_accounting_usage *usage)
{
    usage->attempted = 1;
    if (getrusage(RUSAGE_SELF, &usage->native) != 0) {
        usage->result = result(GUI_ACCOUNTING_SYSTEM, errno);
        return;
    }
    usage->acquired = 1;
    const struct rusage *r = &usage->native;
    if (!native_ns(r->ru_utime.tv_sec, r->ru_utime.tv_usec, 1000,
            1000000L, &usage->user_ns) ||
        !native_ns(r->ru_stime.tv_sec, r->ru_stime.tv_usec, 1000,
            1000000L, &usage->system_ns) ||
        r->ru_minflt < 0 || r->ru_majflt < 0 ||
        r->ru_nvcsw < 0 || r->ru_nivcsw < 0) {
        usage->result = result(GUI_ACCOUNTING_UNREPRESENTABLE, 0);
        return;
    }
    usage->minflt = (uint64_t)r->ru_minflt;
    usage->majflt = (uint64_t)r->ru_majflt;
    usage->nvcsw = (uint64_t)r->ru_nvcsw;
    usage->nivcsw = (uint64_t)r->ru_nivcsw;
    usage->converted = 1;
    usage->result = result(GUI_ACCOUNTING_OK, 0);
}

static pid_t current_tid(void)
{
    return (pid_t)syscall(SYS_gettid);
}

static int config_valid(const gui_accounting_config *config)
{
    return config->exclude_kernel <= 1 && config->exclude_hv <= 1 &&
        config->coverage_id <= 99;
}

static void copy_config(gui_accounting_config *to,
    const gui_accounting_config *from)
{
    to->exclude_kernel = from->exclude_kernel;
    to->exclude_hv = from->exclude_hv;
    to->coverage_id = from->coverage_id;
}

static gui_accounting_error owner(const gui_accounting_state *state)
{
    if (state->lifecycle != 1)
        return result(GUI_ACCOUNTING_LIFECYCLE, 0);
    if (getpid() != state->session.pid)
        return result(GUI_ACCOUNTING_WRONG_PROCESS_THREAD, 0);
    pid_t tid = current_tid();
    if (tid < 0)
        return result(GUI_ACCOUNTING_SYSTEM, errno);
    if (tid != state->session.main_tid)
        return result(GUI_ACCOUNTING_WRONG_PROCESS_THREAD, 0);
    return result(GUI_ACCOUNTING_OK, 0);
}

gui_accounting_error gui_accounting_init(gui_accounting_state *state,
    const gui_accounting_config *config, gui_accounting_session *session)
{
    if (session != NULL)
        memset(session, 0, sizeof *session);
    if (state == NULL || config == NULL || session == NULL)
        return result(GUI_ACCOUNTING_ARGUMENT, 0);
    if (state->lifecycle != 0)
        return result(GUI_ACCOUNTING_LIFECYCLE, 0);
    if (!config_valid(config))
        return result(GUI_ACCOUNTING_ARGUMENT, 0);
    pid_t pid = getpid();
    pid_t tid = current_tid();
    if (tid < 0)
        return result(GUI_ACCOUNTING_SYSTEM, errno);
    if (pid != tid)
        return result(GUI_ACCOUNTING_WRONG_PROCESS_THREAD, 0);

    memset(state, 0, sizeof *state);
    state->lifecycle = 1;
    state->fds[0] = state->fds[1] = -1;
    gui_accounting_session *s = &state->session;
    s->storage_identity = (uintptr_t)state;
    s->pid = pid;
    s->main_tid = tid;
    copy_config(&s->config, config);
    s->monotonic_resolution.attempted = 1;
    if (clock_getres(CLOCK_MONOTONIC, &s->monotonic_resolution.native) != 0)
        s->monotonic_resolution.result = result(GUI_ACCOUNTING_SYSTEM, errno);
    else {
        s->monotonic_resolution.acquired = 1;
        convert_clock(&s->monotonic_resolution);
    }
    for (unsigned int i = 0; i < GUI_ACCOUNTING_EVENT_COUNT; ++i) {
        struct perf_event_attr *a = &s->attributes[i];
        a->type = PERF_TYPE_HARDWARE;
        a->size = (uint32_t)sizeof *a;
        a->config = i == GUI_ACCOUNTING_CYCLES ?
            PERF_COUNT_HW_CPU_CYCLES : PERF_COUNT_HW_INSTRUCTIONS;
        a->inherit = 1;
        a->inherit_thread = 1;
        a->exclude_kernel = config->exclude_kernel != 0;
        a->exclude_hv = config->exclude_hv != 0;
        a->read_format = PERF_FORMAT_TOTAL_TIME_ENABLED |
            PERF_FORMAT_TOTAL_TIME_RUNNING;
        s->setup[i].attempted = 1;
        int fd = (int)syscall(SYS_perf_event_open, a, tid, -1, -1,
            PERF_FLAG_FD_CLOEXEC);
        if (fd < 0)
            s->setup[i].result = result(GUI_ACCOUNTING_SYSTEM, errno);
        else {
            state->fds[i] = fd;
            s->setup[i].established = 1;
            s->setup[i].result = result(GUI_ACCOUNTING_OK, 0);
        }
    }
    memcpy(session, s, sizeof *session);
    return result(GUI_ACCOUNTING_OK, 0);
}

static void acquire_counter(int fd, gui_accounting_counter *counter)
{
    counter->attempted = 1;
    counter->native_return = read(fd, counter->prefix, sizeof counter->prefix);
    if (counter->native_return < 0) {
        counter->result = result(GUI_ACCOUNTING_SYSTEM, errno);
        return;
    }
    counter->acquired = 1;
    counter->prefix_length = (size_t)counter->native_return;
    if (counter->prefix_length > sizeof counter->prefix)
        counter->prefix_length = sizeof counter->prefix;
    if (counter->native_return != (ssize_t)sizeof counter->prefix) {
        counter->result = result(GUI_ACCOUNTING_SHORT_READ, 0);
        return;
    }
    uint64_t tuple[3];
    memcpy(tuple, counter->prefix, sizeof tuple);
    counter->count = tuple[0];
    counter->enabled_ns = tuple[1];
    counter->running_ns = tuple[2];
    counter->converted = 1;
    counter->result = result(GUI_ACCOUNTING_OK, 0);
}

gui_accounting_error gui_accounting_take_sample(gui_accounting_state *state,
    gui_accounting_sample *sample)
{
    if (sample != NULL)
        memset(sample, 0, sizeof *sample);
    if (state == NULL || sample == NULL)
        return result(GUI_ACCOUNTING_ARGUMENT, 0);
    gui_accounting_error check = owner(state);
    if (check.code != GUI_ACCOUNTING_OK)
        return check;
    if (state->ordinal == UINT64_MAX)
        return result(GUI_ACCOUNTING_UNREPRESENTABLE, 0);
    memcpy(&sample->session, &state->session, sizeof sample->session);
    sample->ordinal = ++state->ordinal;
    acquire_clock(CLOCK_MONOTONIC, &sample->edge);
    acquire_clock(CLOCK_PROCESS_CPUTIME_ID, &sample->cpu);
    acquire_clock(CLOCK_MONOTONIC, &sample->cpu_read);
    acquire_usage(&sample->usage);
    acquire_clock(CLOCK_MONOTONIC, &sample->usage_read);
    for (unsigned int i = 0; i < GUI_ACCOUNTING_EVENT_COUNT; ++i) {
        if (state->fds[i] < 0)
            continue;
        acquire_counter(state->fds[i], &sample->events[i]);
        acquire_clock(CLOCK_MONOTONIC, &sample->event_read[i]);
    }
    return result(GUI_ACCOUNTING_OK, 0);
}

static int clock_ok(const gui_accounting_clock *clock)
{
    return clock->attempted && clock->acquired && clock->converted &&
        clock->result.code == GUI_ACCOUNTING_OK;
}

static gui_accounting_error clock_error(const gui_accounting_clock *clock)
{
    if (clock_ok(clock))
        return result(GUI_ACCOUNTING_OK, 0);
    if (clock->result.code == GUI_ACCOUNTING_OK ||
        clock->result.code == GUI_ACCOUNTING_NOT_ATTEMPTED)
        return result(GUI_ACCOUNTING_COUNTER_INCONSISTENT, 0);
    return clock->result;
}

static const gui_accounting_clock *read_clock(const gui_accounting_sample *s,
    unsigned int index)
{
    switch (index) {
    case 0: return &s->edge;
    case 1: return &s->cpu_read;
    case 2: return &s->usage_read;
    default: return &s->event_read[index - 3];
    }
}

static int sample_ordered(const gui_accounting_sample *s)
{
    uint64_t previous = 0;
    for (unsigned int i = 0; i < 5; ++i) {
        const gui_accounting_clock *c = read_clock(s, i);
        if (!clock_ok(c))
            continue;
        if (c->ns < previous)
            return 0;
        previous = c->ns;
    }
    return 1;
}

static uint64_t last_read(const gui_accounting_sample *s)
{
    for (unsigned int i = 5; i > 0; --i) {
        const gui_accounting_clock *c = read_clock(s, i - 1);
        if (clock_ok(c))
            return c->ns;
    }
    return 0;
}

static gui_accounting_component component(enum gui_accounting_status status,
    gui_accounting_error error, int selected_errno)
{
    gui_accounting_component c = {status, error, selected_errno};
    return c;
}

static gui_accounting_component failure(gui_accounting_error error, int first)
{
    return component(GUI_ACCOUNTING_ERROR, error, first ? first : error.system_errno);
}

static gui_accounting_error common_error(const gui_accounting_sample *b,
    const gui_accounting_sample *e)
{
    gui_accounting_error error = clock_error(&b->session.monotonic_resolution);
    if (error.code != GUI_ACCOUNTING_OK)
        return error;
    error = clock_error(&b->edge);
    if (error.code != GUI_ACCOUNTING_OK)
        return error;
    error = clock_error(&e->edge);
    if (error.code != GUI_ACCOUNTING_OK)
        return error;
    if (!sample_ordered(b) || !sample_ordered(e) || last_read(b) > e->edge.ns)
        return result(GUI_ACCOUNTING_ORDER, 0);
    return result(GUI_ACCOUNTING_OK, 0);
}

static gui_accounting_component classify_cpu(const gui_accounting_sample *b,
    const gui_accounting_sample *e, gui_accounting_error common)
{
    const gui_accounting_clock *clocks[] = {&b->cpu, &b->cpu_read,
        &e->cpu, &e->cpu_read};
    gui_accounting_error error = common;
    int first = b->session.monotonic_resolution.result.system_errno;
    if (!first) first = b->edge.result.system_errno;
    for (unsigned int i = 0; i < 4; ++i) {
        if (!first) first = clocks[i]->result.system_errno;
        if (error.code == GUI_ACCOUNTING_OK)
            error = clock_error(clocks[i]);
        if (i == 1 && !first) first = e->edge.result.system_errno;
    }
    if (error.code != GUI_ACCOUNTING_OK)
        return failure(error, first);
    if (e->cpu.ns < b->cpu.ns)
        return component(GUI_ACCOUNTING_RESET_WRAP,
            result(GUI_ACCOUNTING_ORDER, 0), 0);
    return component(GUI_ACCOUNTING_VALID, result(GUI_ACCOUNTING_OK, 0), 0);
}

static gui_accounting_error usage_error(const gui_accounting_usage *usage)
{
    if (usage->attempted && usage->acquired && usage->converted &&
        usage->result.code == GUI_ACCOUNTING_OK)
        return result(GUI_ACCOUNTING_OK, 0);
    if (usage->result.code == GUI_ACCOUNTING_OK ||
        usage->result.code == GUI_ACCOUNTING_NOT_ATTEMPTED)
        return result(GUI_ACCOUNTING_COUNTER_INCONSISTENT, 0);
    return usage->result;
}

static gui_accounting_component classify_usage(const gui_accounting_sample *b,
    const gui_accounting_sample *e, gui_accounting_error common)
{
    gui_accounting_error errors[] = {usage_error(&b->usage),
        clock_error(&b->usage_read), usage_error(&e->usage),
        clock_error(&e->usage_read)};
    int first = b->session.monotonic_resolution.result.system_errno;
    if (!first) first = b->edge.result.system_errno;
    gui_accounting_error error = common;
    for (unsigned int i = 0; i < 4; ++i) {
        if (!first) first = errors[i].system_errno;
        if (error.code == GUI_ACCOUNTING_OK && errors[i].code != GUI_ACCOUNTING_OK)
            error = errors[i];
        if (i == 1 && !first) first = e->edge.result.system_errno;
    }
    if (error.code != GUI_ACCOUNTING_OK)
        return failure(error, first);
    if (e->usage.user_ns < b->usage.user_ns ||
        e->usage.system_ns < b->usage.system_ns ||
        e->usage.minflt < b->usage.minflt || e->usage.majflt < b->usage.majflt ||
        e->usage.nvcsw < b->usage.nvcsw || e->usage.nivcsw < b->usage.nivcsw)
        return component(GUI_ACCOUNTING_RESET_WRAP, result(GUI_ACCOUNTING_ORDER, 0), 0);
    return component(GUI_ACCOUNTING_VALID, result(GUI_ACCOUNTING_OK, 0), 0);
}

static gui_accounting_error counter_error(const gui_accounting_counter *c)
{
    if (!c->attempted || !c->acquired || !c->converted ||
        c->native_return != 24 || c->prefix_length != 24 ||
        c->result.code != GUI_ACCOUNTING_OK) {
        if (c->result.code != GUI_ACCOUNTING_NOT_ATTEMPTED &&
            c->result.code != GUI_ACCOUNTING_OK)
            return c->result;
        return result(GUI_ACCOUNTING_COUNTER_INCONSISTENT, 0);
    }
    if (c->running_ns > c->enabled_ns)
        return result(GUI_ACCOUNTING_COUNTER_INCONSISTENT, 0);
    return result(GUI_ACCOUNTING_OK, 0);
}

static gui_accounting_component classify_event(const gui_accounting_sample *b,
    const gui_accounting_sample *e, unsigned int i,
    gui_accounting_error common, unsigned int qualified)
{
    const gui_accounting_setup *setup = &b->session.setup[i];
    const gui_accounting_counter *bc = &b->events[i], *ec = &e->events[i];
    int first = b->session.monotonic_resolution.result.system_errno;
    if (!first) first = setup->result.system_errno;
    if (!first) first = b->edge.result.system_errno;
    if (!first) first = bc->result.system_errno;
    if (!first) first = b->event_read[i].result.system_errno;
    if (!first) first = e->edge.result.system_errno;
    if (!first) first = ec->result.system_errno;
    if (!first) first = e->event_read[i].result.system_errno;
    if (common.code != GUI_ACCOUNTING_OK)
        return failure(common, first);
    if (!setup->established) {
        if (!setup->attempted || setup->result.code != GUI_ACCOUNTING_SYSTEM ||
            bc->attempted || ec->attempted || b->event_read[i].attempted ||
            e->event_read[i].attempted)
            return failure(result(GUI_ACCOUNTING_COUNTER_INCONSISTENT, 0), first);
        return component(GUI_ACCOUNTING_UNAVAILABLE, setup->result, first);
    }
    if (!setup->attempted || setup->result.code != GUI_ACCOUNTING_OK)
        return failure(result(GUI_ACCOUNTING_COUNTER_INCONSISTENT, 0), first);
    gui_accounting_error errors[] = {counter_error(bc),
        clock_error(&b->event_read[i]), counter_error(ec),
        clock_error(&e->event_read[i])};
    for (unsigned int n = 0; n < 4; ++n)
        if (errors[n].code != GUI_ACCOUNTING_OK)
            return failure(errors[n], first);
    if (ec->running_ns == bc->running_ns && ec->count > bc->count)
        return failure(result(GUI_ACCOUNTING_COUNTER_INCONSISTENT, 0), first);
    if (ec->enabled_ns < bc->enabled_ns || ec->running_ns < bc->running_ns)
        return component(GUI_ACCOUNTING_RESET_WRAP, result(GUI_ACCOUNTING_ORDER, 0), first);
    uint64_t enabled = ec->enabled_ns - bc->enabled_ns;
    uint64_t running = ec->running_ns - bc->running_ns;
    if (running > enabled)
        return failure(result(GUI_ACCOUNTING_COUNTER_INCONSISTENT, 0), first);
    if (ec->count < bc->count)
        return component(GUI_ACCOUNTING_RESET_WRAP, result(GUI_ACCOUNTING_ORDER, 0), first);
    if (running == 0)
        return component(GUI_ACCOUNTING_UNAVAILABLE,
            result(GUI_ACCOUNTING_NO_RUNNING_TIME, 0), first);
    if (!qualified)
        return component(GUI_ACCOUNTING_COVERAGE_UNVERIFIED,
            result(GUI_ACCOUNTING_UNVERIFIED, 0), first);
    return component(running == enabled ? GUI_ACCOUNTING_VALID :
        GUI_ACCOUNTING_MULTIPLEXED_ESTIMATE, result(GUI_ACCOUNTING_OK, 0), first);
}

gui_accounting_error gui_accounting_classify(const gui_accounting_sample *begin,
    const gui_accounting_sample *end, gui_accounting_interval *interval)
{
    if (interval != NULL)
        memset(interval, 0, sizeof *interval);
    if (begin == NULL || end == NULL || interval == NULL)
        return result(GUI_ACCOUNTING_ARGUMENT, 0);
    if (begin->session.storage_identity == 0 || begin->ordinal == 0 ||
        end->ordinal <= begin->ordinal ||
        memcmp(&begin->session, &end->session, sizeof begin->session) != 0) {
        gui_accounting_error error = result(GUI_ACCOUNTING_ORDER, 0);
        interval->cpu = interval->usage = failure(error, 0);
        for (unsigned int i = 0; i < GUI_ACCOUNTING_EVENT_COUNT; ++i)
            interval->events[i] = failure(error, 0);
        return error;
    }
    gui_accounting_error common = common_error(begin, end);
    interval->qualification_matches = begin->session.config.coverage_id != 0;
    interval->cpu = classify_cpu(begin, end, common);
    interval->usage = classify_usage(begin, end, common);
    for (unsigned int i = 0; i < GUI_ACCOUNTING_EVENT_COUNT; ++i) {
        interval->events[i] = classify_event(begin, end, i, common,
            interval->qualification_matches);
        if (interval->qualification_matches && begin->session.setup[i].established)
            interval->perf_scope = 1;
    }
    interval->mandatory_eligible = interval->cpu.status == GUI_ACCOUNTING_VALID &&
        interval->usage.status == GUI_ACCOUNTING_VALID;
    return result(GUI_ACCOUNTING_OK, 0);
}

gui_accounting_error gui_accounting_close(gui_accounting_state *state,
    gui_accounting_close_result *closed)
{
    if (closed != NULL) {
        memset(closed, 0, sizeof *closed);
        for (unsigned int i = 0; i < GUI_ACCOUNTING_EVENT_COUNT; ++i)
            closed->events[i].original_fd = -1;
    }
    if (state == NULL || closed == NULL)
        return result(GUI_ACCOUNTING_ARGUMENT, 0);
    gui_accounting_error check = owner(state);
    if (check.code != GUI_ACCOUNTING_OK)
        return check;
    for (unsigned int i = 0; i < GUI_ACCOUNTING_EVENT_COUNT; ++i) {
        if (state->fds[i] < 0)
            continue;
        gui_accounting_closed_fd *c = &closed->events[i];
        c->attempted = 1;
        c->original_fd = state->fds[i];
        c->native_return = close(state->fds[i]);
        int error = c->native_return == 0 ? 0 : errno;
        state->fds[i] = -1;
        c->result = result(c->native_return == 0 ? GUI_ACCOUNTING_OK :
            GUI_ACCOUNTING_SYSTEM, error);
    }
    state->lifecycle = 2;
    return result(GUI_ACCOUNTING_OK, 0);
}
