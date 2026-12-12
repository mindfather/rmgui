/* Optional, diagnostic frames only. Mesa exposes pipeline registers without
 * requiring system-wide OA access. Invocations are not retired instructions. */
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

static struct {
    PFNGLBEGINPERFQUERYINTELPROC begin;
    PFNGLENDPERFQUERYINTELPROC end;
    PFNGLGETPERFQUERYDATAINTELPROC read;
    PFNGLDELETEPERFQUERYINTELPROC destroy;
    GLuint handle, bytes, vertex, fragment;
    unsigned char *data;
} pipeline_stats;

static const char *pipeline_stats_open(void)
{
    if (!has_extension("GL_INTEL_performance_query")) return "GL_INTEL_performance_query unavailable";
    PFNGLGETFIRSTPERFQUERYIDINTELPROC first =
        (PFNGLGETFIRSTPERFQUERYIDINTELPROC)eglGetProcAddress("glGetFirstPerfQueryIdINTEL");
    PFNGLGETNEXTPERFQUERYIDINTELPROC next =
        (PFNGLGETNEXTPERFQUERYIDINTELPROC)eglGetProcAddress("glGetNextPerfQueryIdINTEL");
    PFNGLGETPERFQUERYINFOINTELPROC info =
        (PFNGLGETPERFQUERYINFOINTELPROC)eglGetProcAddress("glGetPerfQueryInfoINTEL");
    PFNGLGETPERFCOUNTERINFOINTELPROC counter =
        (PFNGLGETPERFCOUNTERINFOINTELPROC)eglGetProcAddress("glGetPerfCounterInfoINTEL");
    PFNGLCREATEPERFQUERYINTELPROC create =
        (PFNGLCREATEPERFQUERYINTELPROC)eglGetProcAddress("glCreatePerfQueryINTEL");
    pipeline_stats.begin = (PFNGLBEGINPERFQUERYINTELPROC)eglGetProcAddress("glBeginPerfQueryINTEL");
    pipeline_stats.end = (PFNGLENDPERFQUERYINTELPROC)eglGetProcAddress("glEndPerfQueryINTEL");
    pipeline_stats.read = (PFNGLGETPERFQUERYDATAINTELPROC)eglGetProcAddress("glGetPerfQueryDataINTEL");
    pipeline_stats.destroy = (PFNGLDELETEPERFQUERYINTELPROC)eglGetProcAddress("glDeletePerfQueryINTEL");
    if (!first || !next || !info || !counter || !create || !pipeline_stats.begin ||
        !pipeline_stats.end || !pipeline_stats.read || !pipeline_stats.destroy)
        return "incomplete performance query API";

    FATAL(glGetError() == GL_NO_ERROR);
    GLuint id = 0;
    first(&id);
    if (!id && glGetError() == GL_INVALID_OPERATION) return "no performance queries";
    for (; id; next(id, &id)) {
        char name[128];
        GLuint bytes, count, active, caps;
        info(id, sizeof name, name, &bytes, &count, &active, &caps);
        if (caps != GL_PERFQUERY_SINGLE_CONTEXT_INTEL || strcmp(name, "Pipeline Statistics Registers"))
            continue;
        GLuint vertex = bytes, fragment = bytes;
        for (GLuint i = 1; i <= count; ++i) {
            GLuint offset, size, type, format;
            GLuint64 maximum;
            char desc[128];
            counter(id, i, sizeof name, name, sizeof desc, desc, &offset, &size, &type, &format, &maximum);
            if (format != GL_PERFQUERY_COUNTER_DATA_UINT64_INTEL || size != sizeof(uint64_t) ||
                size > bytes || offset > bytes - size) continue;
            if (!strcmp(name, "N vertex shader invocations")) vertex = offset;
            if (!strcmp(name, "N fragment shader invocations")) fragment = offset;
        }
        if (vertex == bytes || fragment == bytes) return "shader invocation counters unavailable";
        create(id, &pipeline_stats.handle);
        FATAL(pipeline_stats.handle && glGetError() == GL_NO_ERROR);
        pipeline_stats.bytes = bytes;
        pipeline_stats.data = malloc(bytes);
        FATAL(pipeline_stats.data);
        pipeline_stats.vertex = vertex;
        pipeline_stats.fragment = fragment;
        return NULL;
    }
    return "no per-context pipeline statistics";
}

static void pipeline_stats_finish(void)
{
    GLuint written = 0;
    pipeline_stats.end(pipeline_stats.handle);
    pipeline_stats.read(pipeline_stats.handle, GL_PERFQUERY_WAIT_INTEL, pipeline_stats.bytes,
        pipeline_stats.data, &written);
    FATAL(written == pipeline_stats.bytes);
}

static uint64_t pipeline_stats_counter(GLuint offset)
{
    uint64_t value;
    memcpy(&value, pipeline_stats.data + offset, sizeof value);
    return value;
}

static void pipeline_stats_json(FILE *out)
{
    fprintf(out, "{\"vertex_shader_invocations\":%" PRIu64 ",\"fragment_shader_invocations\":%" PRIu64 "}",
        pipeline_stats_counter(pipeline_stats.vertex), pipeline_stats_counter(pipeline_stats.fragment));
}

static void pipeline_stats_close(void)
{
    if (pipeline_stats.handle) pipeline_stats.destroy(pipeline_stats.handle);
    free(pipeline_stats.data);
}
