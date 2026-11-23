/* Linux benchmark main thread only: userspace instructions include its driver
 * calls, not driver helper threads, kernel execution, or GPU work. */

typedef struct {
    uint64_t instructions, enabled, running;
} cpu_work_sample_t;

static int cpu_work_fd = -1;
static int cpu_work_cpu = -1;
static char cpu_work_model[256];
static int cpu_work_error;
static int cpu_work_pinned;
static int cpu_work_active;
static cpu_set_t cpu_work_original_mask;
static cpu_work_sample_t cpu_work_previous;

static void cpu_work_read_model(int cpu)
{
    FILE *file = fopen("/proc/cpuinfo", "re");
    if (!file) return;
    char line[sizeof cpu_work_model + 32];
    int selected = 0;
    while (fgets(line, sizeof line, file)) {
        int processor;
        if (sscanf(line, "processor : %d", &processor) == 1) {
            selected = processor == cpu;
            continue;
        }
        const char key[] = "model name";
        if (!selected || strncmp(line, key, sizeof key - 1) != 0) continue;
        const char *value = line + sizeof key - 1;
        value += strspn(value, " \t");
        if (*value != ':') continue;
        ++value;
        value += strspn(value, " \t");
        size_t length = strcspn(value, "\n");
        if (value[length] == '\n' && length < sizeof cpu_work_model) {
            memcpy(cpu_work_model, value, length);
            cpu_work_model[length] = '\0';
        }
        break;
    }
    if (fclose(file) != 0) cpu_work_model[0] = '\0';
}

static int cpu_work_open_event(int cpu)
{
    struct perf_event_attr attr = {
        .type = PERF_TYPE_HARDWARE, .size = sizeof attr,
        .config = PERF_COUNT_HW_INSTRUCTIONS,
        .disabled = 1, .pinned = 1, .exclude_kernel = 1, .exclude_hv = 1,
        .read_format = PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING
    };
    int fd = (int)syscall(SYS_perf_event_open, &attr, 0, cpu, -1, PERF_FLAG_FD_CLOEXEC);
    if (fd >= 0 || errno != ENOENT) return fd;

    /* On x86 hybrid kernels the default PMU may not support this CPU. The
     * extended config selects a PMU without changing the generic event ID.
     * The CPU argument makes the kernel reject a PMU for the other core type. */
    const char *const pmu_types[] = {
        "/sys/bus/event_source/devices/cpu_atom/type",
        "/sys/bus/event_source/devices/cpu_core/type"
    };
    for (size_t i = 0; i < sizeof pmu_types / sizeof *pmu_types; ++i) {
        FILE *file = fopen(pmu_types[i], "re");
        if (!file) {
            if (errno == ENOENT) continue;
            return -1;
        }
        unsigned int type;
        int parsed = fscanf(file, "%u", &type);
        if (fclose(file) != 0) return -1;
        if (parsed != 1 || type == 0) {
            errno = EIO;
            return -1;
        }
        attr.config = ((uint64_t)type << PERF_PMU_TYPE_SHIFT) | PERF_COUNT_HW_INSTRUCTIONS;
        fd = (int)syscall(SYS_perf_event_open, &attr, 0, cpu, -1, PERF_FLAG_FD_CLOEXEC);
        if (fd >= 0 || errno != ENOENT) return fd;
    }
    errno = ENOENT;
    return -1;
}

static void cpu_work_close(void)
{
    cpu_work_active = 0;
    if (cpu_work_fd >= 0) {
        if (close(cpu_work_fd) != 0 && !cpu_work_error) cpu_work_error = errno;
        cpu_work_fd = -1;
    }
    if (cpu_work_pinned) {
        if (sched_setaffinity(0, sizeof cpu_work_original_mask, &cpu_work_original_mask) != 0 &&
            !cpu_work_error) cpu_work_error = errno;
        cpu_work_pinned = 0;
    }
}

static void cpu_work_open(void)
{
    cpu_work_error = 0;
    cpu_work_cpu = -1;
    cpu_work_model[0] = '\0';
    if (sched_getaffinity(0, sizeof cpu_work_original_mask, &cpu_work_original_mask) != 0) {
        cpu_work_error = errno;
        return;
    }
    int cpu = 0;
    while (cpu < CPU_SETSIZE && !CPU_ISSET(cpu, &cpu_work_original_mask)) ++cpu;
    if (cpu == CPU_SETSIZE) {
        cpu_work_error = ENODEV;
        return;
    }
    cpu_set_t mask;
    CPU_ZERO(&mask);
    CPU_SET(cpu, &mask);
    if (sched_setaffinity(0, sizeof mask, &mask) != 0) {
        cpu_work_error = errno;
        return;
    }
    cpu_work_pinned = 1;
    cpu_work_cpu = cpu;
    cpu_work_read_model(cpu);
    cpu_work_fd = cpu_work_open_event(cpu);
    if (cpu_work_fd < 0) {
        cpu_work_error = errno;
        cpu_work_close();
        return;
    }
    cpu_work_previous = (cpu_work_sample_t){0};
}

static void cpu_work_begin(void)
{
    if (cpu_work_error) return;
    if (cpu_work_fd < 0 || cpu_work_active) {
        cpu_work_error = cpu_work_fd < 0 ? EBADF : EALREADY;
        return;
    }
    if (ioctl(cpu_work_fd, PERF_EVENT_IOC_ENABLE, 0) != 0) {
        cpu_work_error = errno;
        return;
    }
    cpu_work_active = 1;
}

static uint64_t cpu_work_end(void)
{
    if (!cpu_work_active) {
        if (!cpu_work_error) cpu_work_error = EINVAL;
        return 0;
    }
    cpu_work_active = 0;
    if (ioctl(cpu_work_fd, PERF_EVENT_IOC_DISABLE, 0) != 0) {
        if (!cpu_work_error) cpu_work_error = errno;
        return 0;
    }
    if (cpu_work_error) return 0;

    /* Disabled events retain cumulative totals. Compare interval deltas;
     * PERF_EVENT_IOC_RESET would not reset the scheduling times. */
    cpu_work_sample_t sample;
    ssize_t n = read(cpu_work_fd, &sample, sizeof sample);
    if (n != (ssize_t)sizeof sample) {
        cpu_work_error = n < 0 ? errno : EIO;
        return 0;
    }
    if (sample.instructions <= cpu_work_previous.instructions ||
        sample.enabled <= cpu_work_previous.enabled || sample.running <= cpu_work_previous.running) {
        cpu_work_error = EIO;
        return 0;
    }
    if (sample.enabled - cpu_work_previous.enabled != sample.running - cpu_work_previous.running) {
        cpu_work_error = EBUSY;
        return 0;
    }
    uint64_t instructions = sample.instructions - cpu_work_previous.instructions;
    cpu_work_previous = sample;
    return instructions;
}
