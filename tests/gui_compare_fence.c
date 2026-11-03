#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "gui_compare_fence.h"
#include <GLES3/gl3.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static gui_fence_error fence_error(gui_fence_code code)
{
    gui_fence_error e={code,EGL_SUCCESS,GL_NO_ERROR,0};
    return e;
}

static void thread_require(int error)
{
    if (error) abort();
}

static void lock(gui_fence_observer *o) { thread_require(pthread_mutex_lock(&o->mutex)); }
static void unlock(gui_fence_observer *o) { thread_require(pthread_mutex_unlock(&o->mutex)); }
static void wake(gui_fence_observer *o) { thread_require(pthread_cond_signal(&o->changed)); }

static int monotonic_ns(uint64_t *out)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC,&t)) return errno;
    *out=(uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;
    return 0;
}

static gui_fence_result new_result(const gui_fence_frame *frame)
{
    gui_fence_result r={0};
    r.frame=*frame;
    r.status=GUI_FENCE_PENDING;
    r.error=fence_error(GUI_FENCE_OK);
    r.destroy_error=EGL_SUCCESS;
    r.times=frame->times&(GUI_FENCE_SYNC_TIME|GUI_FENCE_RECORD_TIME|
        GUI_FENCE_PRESENT_CALL_TIME|GUI_FENCE_PRESENT_RETURN_TIME|GUI_FENCE_PRESENT_QUEUE_TIME);
    return r;
}

static void fail_result(gui_fence_result *r, gui_fence_error error)
{
    if (r->status!=GUI_FENCE_DEADLINE && r->status!=GUI_FENCE_UNFINISHED)
        r->status=GUI_FENCE_FAILED;
    r->error.code=error.code;
    if (error.egl_error!=EGL_SUCCESS) r->error.egl_error=error.egl_error;
    if (error.gl_error!=GL_NO_ERROR) r->error.gl_error=error.gl_error;
    if (error.system_error) r->error.system_error=error.system_error;
}

static int stamp(uint64_t *out, unsigned bit, gui_fence_result *r)
{
    int error=monotonic_ns(out);
    if (!error) {
        r->times|=bit;
        return 1;
    }
    gui_fence_error e=fence_error(GUI_FENCE_SYSTEM);
    e.system_error=error;
    fail_result(r,e);
    return 0;
}

static void expire_result(gui_fence_result *r)
{
    r->status=GUI_FENCE_DEADLINE;
    r->error.code=GUI_FENCE_EXPIRED;
}

static int frame_ordered(const gui_fence_frame *f, uint64_t now)
{
    unsigned base=GUI_FENCE_SYNC_TIME|GUI_FENCE_RECORD_TIME;
    unsigned swap=GUI_FENCE_PRESENT_CALL_TIME|GUI_FENCE_PRESENT_RETURN_TIME;
    unsigned allowed=base|swap|GUI_FENCE_PRESENT_QUEUE_TIME;
    if (!f->frame_id || f->frame_id>8192 || f->generation>65535 ||
        f->frontier>2048 || !f->width || f->width>9999 || !f->height ||
        f->height>9999 || !f->dpr256 || f->dpr256>65535 ||
        (f->times&~allowed) || (f->times&base)!=base ||
        f->deadline_ns<f->post_ns || f->post_ns>now ||
        f->sync_ns>f->record_end_ns || f->record_end_ns>now)
        return 0;
    if ((f->times&GUI_FENCE_PRESENT_QUEUE_TIME) && f->present_queue_ns>now)
        return 0;
    if (f->boundary==GUI_FENCE_QT_FRAME_END) return !(f->times&swap);
    return f->boundary==GUI_FENCE_GLFW_SWAP_RETURN && (f->times&swap)==swap &&
        f->record_end_ns<=f->present_call_ns &&
        f->present_call_ns<=f->present_return_ns && f->present_return_ns<=now;
}

static void wait_once(EGLDisplay display, EGLSync sync, gui_fence_result *r)
{
    uint64_t begin=0;
    if (!stamp(&begin,GUI_FENCE_WAIT_BEGIN_TIME,r)) return;
    if (!(r->times&GUI_FENCE_WAIT_RETURN_TIME)) r->wait_begin_ns=begin;
    EGLint returned=eglClientWaitSync(display,sync,0,UINT64_C(1000000));
    uint64_t returned_ns=0;
    int clock_error=monotonic_ns(&returned_ns);
    EGLint egl_error=returned==EGL_FALSE?eglGetError():EGL_SUCCESS;
    r->wait_return=returned;
    if (clock_error) {
        r->times&=~GUI_FENCE_WAIT_RETURN_TIME;
        gui_fence_error e=fence_error(GUI_FENCE_SYSTEM);
        e.system_error=clock_error;
        e.egl_error=egl_error;
        fail_result(r,e);
        return;
    }
    r->wait_return_ns=returned_ns;
    r->times|=GUI_FENCE_WAIT_RETURN_TIME;
    if (returned==EGL_CONDITION_SATISFIED) {
        r->complete_ns=returned_ns;
        r->times|=GUI_FENCE_COMPLETE_TIME;
        r->status=GUI_FENCE_COMPLETED;
        if (returned_ns>r->frame.deadline_ns) expire_result(r);
    } else if (returned==EGL_TIMEOUT_EXPIRED) {
        r->last_unsignaled_ns=returned_ns;
        r->times|=GUI_FENCE_UNSIGNALED_TIME;
        if (returned_ns>=r->frame.deadline_ns) expire_result(r);
    } else {
        gui_fence_error e=fence_error(GUI_FENCE_EGL);
        e.egl_error=egl_error;
        fail_result(r,e);
    }
}

static void destroy_sync(EGLDisplay display, EGLSync sync, gui_fence_result *r)
{
    if (sync!=EGL_NO_SYNC && !eglDestroySync(display,sync)) {
        r->destroy_error=eglGetError();
        r->destroy_failed_sync=sync;
        if (r->error.code==GUI_FENCE_OK) {
            gui_fence_error e=fence_error(GUI_FENCE_EGL);
            e.egl_error=r->destroy_error;
            r->error=e;
        }
        if (r->status!=GUI_FENCE_DEADLINE && r->status!=GUI_FENCE_UNFINISHED)
            r->status=GUI_FENCE_FAILED;
    }
}

static gui_fence_slot *oldest_pending(gui_fence_observer *o)
{
    for (size_t i=0;i<o->count;++i) {
        gui_fence_slot *s=&o->slots[(o->head+i)%GUI_FENCE_CAPACITY];
        if (!s->terminal) return s;
    }
    return NULL;
}

static void publish_sync(gui_fence_observer *o, EGLSync sync,
    const gui_fence_result *r)
{
    gui_fence_slot *s=&o->slots[(o->head+o->count)%GUI_FENCE_CAPACITY];
    s->result=*r;
    s->sync=sync;
    s->terminal=0;
    ++o->count;
    wake(o);
}

static void *observe(void *data)
{
    gui_fence_observer *o=data;
    lock(o);
    o->identity.observer_tid=(int64_t)gettid();
    o->identity.observer_context_free=
        eglGetCurrentContext()==EGL_NO_CONTEXT && eglGetCurrentDisplay()==EGL_NO_DISPLAY;
    if (!o->identity.observer_context_free) o->invalid=fence_error(GUI_FENCE_CONTEXT);
    for (;;) {
        gui_fence_slot *s=oldest_pending(o);
        if (!s) {
            if (o->stopping) break;
            int error=pthread_cond_wait(&o->changed,&o->mutex);
            if (error) {
                o->invalid=fence_error(GUI_FENCE_SYSTEM);
                o->invalid.system_error=error;
                o->stopping=1;
            }
            continue;
        }
        gui_fence_result *r=&s->result;
        EGLSync sync=s->sync;
        if ((int64_t)gettid()!=o->identity.observer_tid)
            o->invalid=fence_error(GUI_FENCE_THREAD);
        if (o->invalid.code!=GUI_FENCE_OK) fail_result(r,o->invalid);
        else if (o->stopping) {
            r->status=GUI_FENCE_UNFINISHED;
            r->error.code=GUI_FENCE_STOPPED;
        }
        unlock(o);
        if (r->status==GUI_FENCE_PENDING) {
            uint64_t now=0;
            if (stamp(&now,0,r)) {
                if (now>=r->frame.deadline_ns) expire_result(r);
                else wait_once(o->identity.display,sync,r);
            }
        }
        lock(o);
        if (o->invalid.code!=GUI_FENCE_OK) fail_result(r,o->invalid);
        if (r->status==GUI_FENCE_PENDING && o->stopping) {
            r->status=GUI_FENCE_UNFINISHED;
            r->error.code=GUI_FENCE_STOPPED;
        }
        if (r->status==GUI_FENCE_PENDING) continue;
        unlock(o);
        destroy_sync(o->identity.display,sync,r);
        lock(o);
        s->sync=EGL_NO_SYNC;
        s->terminal=1;
        gui_fence_notify notify=o->notify;
        void *notify_data=o->notify_data;
        unlock(o);
        if (notify) notify(notify_data);
        lock(o);
    }
    unlock(o);
    return NULL;
}

static gui_fence_error current_identity(uint64_t token, gui_fence_identity *id)
{
    memset(id,0,sizeof *id);
    id->display=eglGetCurrentDisplay();
    id->context=eglGetCurrentContext();
    id->producer_tid=(int64_t)gettid();
    id->lifetime_token=token;
    if (id->display==EGL_NO_DISPLAY || id->context==EGL_NO_CONTEXT)
        return fence_error(GUI_FENCE_CONTEXT);
    const char *version=eglQueryString(id->display,EGL_VERSION);
    if (!version) {
        gui_fence_error e=fence_error(GUI_FENCE_EGL);
        e.egl_error=eglGetError();
        return e;
    }
    int major=0,minor=0;
    if (sscanf(version,"%d.%d",&major,&minor)!=2 || major<1 || (major==1 && minor<5))
        return fence_error(GUI_FENCE_UNAVAILABLE);
    EGLint type=0;
    if (!eglQueryContext(id->display,id->context,EGL_CONTEXT_CLIENT_TYPE,&type) ||
        !eglQueryContext(id->display,id->context,EGL_CONFIG_ID,&id->config_id)) {
        gui_fence_error e=fence_error(GUI_FENCE_EGL);
        e.egl_error=eglGetError();
        return e;
    }
    if (type!=EGL_OPENGL_ES_API) return fence_error(GUI_FENCE_UNAVAILABLE);
    GLint gl_major=0;
    glGetIntegerv(GL_MAJOR_VERSION,&gl_major);
    unsigned gl_error=glGetError();
    if (gl_error!=GL_NO_ERROR) {
        gui_fence_error e=fence_error(GUI_FENCE_GL);
        e.gl_error=gl_error;
        return e;
    }
    if (gl_major<3) return fence_error(GUI_FENCE_UNAVAILABLE);
    return fence_error(GUI_FENCE_OK);
}

gui_fence_error gui_fence_start(gui_fence_storage *storage, uint64_t token,
    gui_fence_notify notify, void *data, gui_fence_observer **out)
{
    if (!storage || !out || !token) return fence_error(GUI_FENCE_ARGUMENT);
    gui_fence_identity id;
    gui_fence_error e=current_identity(token,&id);
    if (e.code!=GUI_FENCE_OK) return e;
    gui_fence_observer *o=storage;
    memset(o,0,sizeof *o);
    o->identity=id;
    o->notify=notify;
    o->notify_data=data;
    o->invalid=fence_error(GUI_FENCE_OK);
    int error=pthread_mutex_init(&o->mutex,NULL);
    if (!error) {
        error=pthread_cond_init(&o->changed,NULL);
        if (error) thread_require(pthread_mutex_destroy(&o->mutex));
        else {
            error=pthread_create(&o->thread,NULL,observe,o);
            if (error) {
                thread_require(pthread_cond_destroy(&o->changed));
                thread_require(pthread_mutex_destroy(&o->mutex));
            }
        }
    }
    if (error) {
        e=fence_error(GUI_FENCE_SYSTEM);
        e.system_error=error;
        return e;
    }
    *out=o;
    return e;
}

gui_fence_identity gui_fence_get_identity(gui_fence_observer *o)
{
    lock(o);
    gui_fence_identity id=o->identity;
    unlock(o);
    return id;
}

static gui_fence_error verify_source(gui_fence_observer *o, uint64_t token,
    gui_fence_result *r)
{
    EGLDisplay display=eglGetCurrentDisplay();
    EGLContext context=eglGetCurrentContext();
    int64_t tid=(int64_t)gettid();
    gui_fence_error e=fence_error(GUI_FENCE_OK);
    if (token!=o->identity.lifetime_token) e.code=GUI_FENCE_LIFETIME;
    else if (tid!=o->identity.producer_tid) e.code=GUI_FENCE_THREAD;
    else if (display!=o->identity.display || context!=o->identity.context)
        e.code=GUI_FENCE_CONTEXT;
    r->context_matches=e.code==GUI_FENCE_OK && o->invalid.code==GUI_FENCE_OK;
    if (e.code!=GUI_FENCE_OK && o->invalid.code==GUI_FENCE_OK) o->invalid=e;
    return e;
}

gui_fence_code gui_fence_submit(gui_fence_observer *o, const gui_fence_frame *frame,
    uint64_t token, gui_fence_result *out)
{
    if (!o || !frame || !out) return GUI_FENCE_ARGUMENT;
    gui_fence_result r=new_result(frame);
    lock(o);
    gui_fence_error e=verify_source(o,token,&r);
    if (o->invalid.code!=GUI_FENCE_OK) e=o->invalid;
    if (e.code==GUI_FENCE_OK && o->stopping) e.code=GUI_FENCE_STOPPED;
    uint64_t now=0;
    if (e.code==GUI_FENCE_OK) {
        e.system_error=monotonic_ns(&now);
        if (e.system_error) e.code=GUI_FENCE_SYSTEM;
        else if (!frame_ordered(frame,now) || frame->frame_id<=o->last_frame)
            e.code=GUI_FENCE_ORDER;
        else o->last_frame=frame->frame_id;
    }
    if (e.code!=GUI_FENCE_OK) {
        fail_result(&r,e);
        if (e.code==GUI_FENCE_STOPPED) r.status=GUI_FENCE_UNFINISHED;
    } else if (o->count==GUI_FENCE_CAPACITY) {
        r.status=GUI_FENCE_CAPACITY_FAILED;
        r.error.code=GUI_FENCE_FULL;
    } else if (now>=frame->deadline_ns) expire_result(&r);
    else {
        EGLSync sync=eglCreateSync(o->identity.display,EGL_SYNC_FENCE,NULL);
        int stamped=stamp(&r.fence_ns,GUI_FENCE_INSERT_TIME,&r);
        if (sync==EGL_NO_SYNC) {
            e=fence_error(GUI_FENCE_EGL);
            e.egl_error=eglGetError();
            fail_result(&r,e);
        } else {
            glFlush();
            unsigned gl_error=glGetError();
            if (gl_error!=GL_NO_ERROR) {
                e=fence_error(GUI_FENCE_GL);
                e.gl_error=gl_error;
                fail_result(&r,e);
            }
            if (stamped && r.status==GUI_FENCE_PENDING) publish_sync(o,sync,&r);
            else destroy_sync(o->identity.display,sync,&r);
        }
    }
    unlock(o);
    *out=r;
    return r.error.code;
}

gui_fence_code gui_fence_take(gui_fence_observer *o, gui_fence_result *out)
{
    if (!o || !out) return GUI_FENCE_ARGUMENT;
    lock(o);
    if (!o->count || !o->slots[o->head].terminal) {
        unlock(o);
        return GUI_FENCE_EMPTY;
    }
    *out=o->slots[o->head].result;
    o->head=(o->head+1)%GUI_FENCE_CAPACITY;
    --o->count;
    unlock(o);
    return GUI_FENCE_OK;
}

void gui_fence_invalidate(gui_fence_observer *o)
{
    lock(o);
    o->invalid=fence_error(GUI_FENCE_LIFETIME);
    wake(o);
    unlock(o);
}

void gui_fence_request_stop(gui_fence_observer *o)
{
    lock(o);
    o->stopping=1;
    wake(o);
    unlock(o);
}

gui_fence_error gui_fence_join(gui_fence_observer *o, uint64_t deadline_ns)
{
    if (!o) return fence_error(GUI_FENCE_ARGUMENT);
    if (o->joined) return fence_error(GUI_FENCE_OK);
    if (pthread_equal(pthread_self(),o->thread)) return fence_error(GUI_FENCE_SELF_JOIN);
    uint64_t seconds=deadline_ns/UINT64_C(1000000000);
    time_t native_seconds=(time_t)seconds;
    if (native_seconds<0 || (uint64_t)native_seconds!=seconds)
        return fence_error(GUI_FENCE_ARGUMENT);
    struct timespec deadline={native_seconds,(long)(deadline_ns%UINT64_C(1000000000))};
    int error=pthread_mutex_clocklock(&o->mutex,CLOCK_MONOTONIC,&deadline);
    if (!error) {
        o->stopping=1;
        wake(o);
        unlock(o);
        error=pthread_clockjoin_np(o->thread,NULL,CLOCK_MONOTONIC,&deadline);
    }
    gui_fence_error e=fence_error(GUI_FENCE_OK);
    if (error) {
        e.code=error==ETIMEDOUT?GUI_FENCE_JOIN_TIMEOUT:GUI_FENCE_SYSTEM;
        e.system_error=error;
    } else o->joined=1;
    return e;
}

gui_fence_code gui_fence_close(gui_fence_observer *o)
{
    if (!o) return GUI_FENCE_ARGUMENT;
    lock(o);
    int busy=!o->joined || o->count;
    unlock(o);
    if (busy) return GUI_FENCE_BUSY;
    thread_require(pthread_cond_destroy(&o->changed));
    thread_require(pthread_mutex_destroy(&o->mutex));
    return GUI_FENCE_OK;
}
