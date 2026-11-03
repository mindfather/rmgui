#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifdef NDEBUG
#error gui_compare_fence_test requires assertions
#endif
#include <errno.h>
#include <time.h>
static int test_clock_gettime(clockid_t clock, struct timespec *time);
#define clock_gettime test_clock_gettime
#include "gui_compare_fence.c"
#undef clock_gettime
#include <EGL/eglext.h>
#include <assert.h>
#include <semaphore.h>
#include <stdatomic.h>

static _Thread_local unsigned clock_reads_until_failure;

static int test_clock_gettime(clockid_t clock, struct timespec *time)
{
    if (clock_reads_until_failure && --clock_reads_until_failure==0) {
        errno=EIO;
        return -1;
    }
    return clock_gettime(clock,time);
}

static EGLDisplay test_display=EGL_NO_DISPLAY;
static EGLContext test_context=EGL_NO_CONTEXT;
static EGLSurface test_surface=EGL_NO_SURFACE;
static EGLConfig test_config;
static PFNEGLCREATESYNCKHRPROC create_reusable;
static PFNEGLSIGNALSYNCKHRPROC signal_reusable;

static uint64_t now_ns(void)
{
    uint64_t now=0;
    assert(monotonic_ns(&now)==0);
    return now;
}

static struct timespec after_ns(uint64_t interval)
{
    uint64_t deadline=now_ns()+interval;
    struct timespec t={(time_t)(deadline/UINT64_C(1000000000)),
        (long)(deadline%UINT64_C(1000000000))};
    return t;
}

static int extension_present(const char *list, const char *name)
{
    size_t length=strlen(name);
    for (const char *p=list;p && *p;) {
        const char *end=strchr(p,' ');
        size_t n=end?(size_t)(end-p):strlen(p);
        if (n==length && !memcmp(p,name,n)) return 1;
        p=end?end+1:NULL;
    }
    return 0;
}

static int open_context(void)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform_display=
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (!get_platform_display) return 0;
    test_display=get_platform_display(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL);
    EGLint major=0,minor=0,count=0;
    if (test_display==EGL_NO_DISPLAY || !eglInitialize(test_display,&major,&minor)) return 0;
    printf("EGL version=%d.%d vendor=%s\n",major,minor,eglQueryString(test_display,EGL_VENDOR));
    if (major<1 || (major==1 && minor<5) || !eglBindAPI(EGL_OPENGL_ES_API)) return 0;
    const EGLint config_attributes[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,
        EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    const EGLint context_attributes[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    const EGLint surface_attributes[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
    if (!eglChooseConfig(test_display,config_attributes,&test_config,1,&count) || count!=1)
        return 0;
    test_context=eglCreateContext(test_display,test_config,EGL_NO_CONTEXT,context_attributes);
    test_surface=eglCreatePbufferSurface(test_display,test_config,surface_attributes);
    if (test_context==EGL_NO_CONTEXT || test_surface==EGL_NO_SURFACE ||
        !eglMakeCurrent(test_display,test_surface,test_surface,test_context)) return 0;
    printf("GL version=%s\nGL renderer=%s\nGL vendor=%s\n",
        (const char *)glGetString(GL_VERSION),(const char *)glGetString(GL_RENDERER),
        (const char *)glGetString(GL_VENDOR));
    GLint gl_major=0;
    glGetIntegerv(GL_MAJOR_VERSION,&gl_major);
    if (gl_major<3 || glGetError()!=GL_NO_ERROR) return 0;
    const char *extensions=eglQueryString(test_display,EGL_EXTENSIONS);
    if (!extensions || !extension_present(extensions,"EGL_KHR_reusable_sync")) {
        fprintf(stderr,"REQUIRED gate unavailable: EGL_KHR_reusable_sync for real unsignaled paths\n");
        return 0;
    }
    create_reusable=(PFNEGLCREATESYNCKHRPROC)eglGetProcAddress("eglCreateSyncKHR");
    signal_reusable=(PFNEGLSIGNALSYNCKHRPROC)eglGetProcAddress("eglSignalSyncKHR");
    printf("EGL_KHR_reusable_sync=present; software correctness only, no hardware qualification\n");
    return create_reusable && signal_reusable;
}

static void close_context(void)
{
    if (test_display==EGL_NO_DISPLAY) return;
    assert(eglMakeCurrent(test_display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    if (test_surface!=EGL_NO_SURFACE) assert(eglDestroySurface(test_display,test_surface));
    if (test_context!=EGL_NO_CONTEXT) assert(eglDestroyContext(test_display,test_context));
    assert(eglTerminate(test_display));
}

typedef struct {
    sem_t ready,release;
    gui_fence_observer *observer;
    atomic_int blocking, context_free, self_join_refused;
} notification;

static void await_sem(sem_t *semaphore)
{
    struct timespec deadline=after_ns(UINT64_C(2000000000));
    int error;
    do error=sem_clockwait(semaphore,CLOCK_MONOTONIC,&deadline);
    while (error && errno==EINTR);
    assert(error==0);
}

static void notify(void *data)
{
    notification *n=data;
    int free_context=eglGetCurrentContext()==EGL_NO_CONTEXT &&
        eglGetCurrentDisplay()==EGL_NO_DISPLAY;
    atomic_store(&n->context_free,free_context);
    gui_fence_identity id=gui_fence_get_identity(n->observer);
    assert(id.observer_tid==(int64_t)gettid());
    gui_fence_error e=gui_fence_join(n->observer,now_ns()+UINT64_C(1000000));
    atomic_store(&n->self_join_refused,e.code==GUI_FENCE_SELF_JOIN);
    assert(sem_post(&n->ready)==0);
    if (atomic_load(&n->blocking)) await_sem(&n->release);
}

static void start_observer(gui_fence_storage *storage, notification *n)
{
    memset(n,0,sizeof *n);
    atomic_init(&n->blocking,0);
    atomic_init(&n->context_free,0);
    atomic_init(&n->self_join_refused,0);
    assert(sem_init(&n->ready,0,0)==0);
    assert(sem_init(&n->release,0,0)==0);
    gui_fence_error e=gui_fence_start(storage,UINT64_C(0x124),notify,n,&n->observer);
    assert(e.code==GUI_FENCE_OK);
}

static void finish_observer(notification *n)
{
    gui_fence_error e=gui_fence_join(n->observer,now_ns()+UINT64_C(2000000000));
    assert(e.code==GUI_FENCE_OK);
    assert(gui_fence_join(n->observer,now_ns()).code==GUI_FENCE_OK);
    assert(gui_fence_close(n->observer)==GUI_FENCE_OK);
    assert(sem_destroy(&n->ready)==0);
    assert(sem_destroy(&n->release)==0);
}

static gui_fence_frame frame_at(uint32_t id)
{
    gui_fence_frame f={0};
    f.frame_id=id;
    f.generation=17;
    f.frontier=23;
    f.width=16;
    f.height=16;
    f.dpr256=256;
    f.state_digest=UINT64_C(0x124abcde);
    f.post_ns=now_ns();
    f.deadline_ns=f.post_ns+UINT64_C(2000000000);
    f.sync_ns=f.post_ns;
    f.record_end_ns=now_ns();
    f.present_call_ns=now_ns();
    assert(eglSwapBuffers(test_display,test_surface));
    f.present_return_ns=now_ns();
    f.times=GUI_FENCE_SYNC_TIME|GUI_FENCE_RECORD_TIME|
        GUI_FENCE_PRESENT_CALL_TIME|GUI_FENCE_PRESENT_RETURN_TIME;
    f.boundary=GUI_FENCE_GLFW_SWAP_RETURN;
    return f;
}

static gui_fence_result take_notified(notification *n)
{
    await_sem(&n->ready);
    gui_fence_result r;
    assert(gui_fence_take(n->observer,&r)==GUI_FENCE_OK);
    assert(atomic_load(&n->context_free));
    assert(atomic_load(&n->self_join_refused));
    assert(r.destroy_error==EGL_SUCCESS);
    assert(r.destroy_failed_sync==EGL_NO_SYNC);
    return r;
}

static void assert_frame_equal(const gui_fence_frame *actual, const gui_fence_frame *expected)
{
    assert(actual->frame_id==expected->frame_id);
    assert(actual->generation==expected->generation);
    assert(actual->frontier==expected->frontier);
    assert(actual->width==expected->width);
    assert(actual->height==expected->height);
    assert(actual->dpr256==expected->dpr256);
    assert(actual->state_digest==expected->state_digest);
    assert(actual->post_ns==expected->post_ns);
    assert(actual->deadline_ns==expected->deadline_ns);
    assert(actual->sync_ns==expected->sync_ns);
    assert(actual->record_end_ns==expected->record_end_ns);
    assert(actual->present_call_ns==expected->present_call_ns);
    assert(actual->present_return_ns==expected->present_return_ns);
    assert(actual->present_queue_ns==expected->present_queue_ns);
    assert(actual->times==expected->times);
    assert(actual->boundary==expected->boundary);
}

static void test_real_clear_and_frozen_snapshot(void)
{
    gui_fence_storage storage;
    notification n;
    start_observer(&storage,&n);
    glViewport(0,0,16,16);
    glClearColor(0.25f,0.5f,0.75f,1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    assert(glGetError()==GL_NO_ERROR);
    atomic_store(&n.blocking,1);
    gui_fence_frame warm=frame_at(1);
    gui_fence_result submitted;
    assert(gui_fence_submit(n.observer,&warm,0x124,&submitted)==GUI_FENCE_OK);
    await_sem(&n.ready);
    gui_fence_result warm_result;
    assert(gui_fence_take(n.observer,&warm_result)==GUI_FENCE_OK);
    assert(warm_result.status==GUI_FENCE_COMPLETED);
    gui_fence_frame f=frame_at(2),frozen=f;
    assert(gui_fence_submit(n.observer,&f,0x124,&submitted)==GUI_FENCE_OK);
    assert(submitted.status==GUI_FENCE_PENDING);
    assert(submitted.context_matches);
    memset(&f,0xa5,sizeof f);
    atomic_store(&n.blocking,0);
    assert(sem_post(&n.release)==0);
    gui_fence_result r=take_notified(&n);
    assert(r.status==GUI_FENCE_COMPLETED);
    assert_frame_equal(&r.frame,&frozen);
    assert(r.fence_ns>=frozen.present_return_ns);
    assert(r.wait_begin_ns>=r.fence_ns && r.complete_ns>=r.wait_begin_ns);
    assert(r.wait_return==EGL_CONDITION_SATISFIED && r.wait_return_ns==r.complete_ns);
    assert((r.times&(GUI_FENCE_INSERT_TIME|GUI_FENCE_WAIT_BEGIN_TIME|GUI_FENCE_COMPLETE_TIME|
        GUI_FENCE_WAIT_RETURN_TIME))==(GUI_FENCE_INSERT_TIME|GUI_FENCE_WAIT_BEGIN_TIME|
        GUI_FENCE_COMPLETE_TIME|GUI_FENCE_WAIT_RETURN_TIME));
    gui_fence_identity id=gui_fence_get_identity(n.observer);
    assert(id.display==test_display && id.context==test_context);
    assert(id.producer_tid==(int64_t)gettid() && id.observer_tid!=id.producer_tid);
    assert(id.observer_tid>0 && id.observer_context_free && id.lifetime_token==0x124);
    EGLint config_id=0;
    assert(eglQueryContext(test_display,test_context,EGL_CONFIG_ID,&config_id));
    assert(id.config_id==config_id);
    unsigned char pixels[16*16*4];
    glReadPixels(0,0,16,16,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    assert(glGetError()==GL_NO_ERROR);
    for (size_t i=0;i<sizeof pixels;i+=4) {
        assert(pixels[i]>=63 && pixels[i]<=64);
        assert(pixels[i+1]>=127 && pixels[i+1]<=128);
        assert(pixels[i+2]>=191 && pixels[i+2]<=192);
        assert(pixels[i+3]==255);
    }
    finish_observer(&n);
    puts("PASS actual clear/swap/fence, context-free observer, immutable frame, readback");
}

static void test_capacity_retention(void)
{
    gui_fence_storage storage;
    notification n;
    start_observer(&storage,&n);
    gui_fence_result submitted;
    for (uint32_t id=1;id<=GUI_FENCE_CAPACITY;++id) {
        gui_fence_frame f=frame_at(id);
        assert(gui_fence_submit(n.observer,&f,0x124,&submitted)==GUI_FENCE_OK);
    }
    for (size_t i=0;i<GUI_FENCE_CAPACITY;++i) await_sem(&n.ready);
    gui_fence_frame refused=frame_at(33);
    assert(gui_fence_submit(n.observer,&refused,0x124,&submitted)==GUI_FENCE_FULL);
    assert(submitted.status==GUI_FENCE_CAPACITY_FAILED);
    assert(submitted.context_matches && !(submitted.times&GUI_FENCE_INSERT_TIME));
    assert_frame_equal(&submitted.frame,&refused);
    assert(gui_fence_close(n.observer)==GUI_FENCE_BUSY);
    for (uint32_t id=1;id<=GUI_FENCE_CAPACITY;++id) {
        gui_fence_result r;
        assert(gui_fence_take(n.observer,&r)==GUI_FENCE_OK);
        assert(r.frame.frame_id==id && r.status==GUI_FENCE_COMPLETED);
        assert(r.times&GUI_FENCE_COMPLETE_TIME);
    }
    gui_fence_result sentinel;
    memset(&sentinel,0xa5,sizeof sentinel);
    unsigned char unchanged[sizeof sentinel];
    memcpy(unchanged,&sentinel,sizeof sentinel);
    assert(gui_fence_take(n.observer,&sentinel)==GUI_FENCE_EMPTY);
    assert(memcmp(&sentinel,unchanged,sizeof sentinel)==0);
    gui_fence_frame next=frame_at(34);
    assert(gui_fence_submit(n.observer,&next,0x124,&submitted)==GUI_FENCE_OK);
    assert(take_notified(&n).frame.frame_id==34);
    finish_observer(&n);
    puts("PASS exactly 32 terminal-but-uncollected slots, explicit 33rd refusal, no data loss");
}

typedef struct {
    gui_fence_observer *observer;
    gui_fence_frame frame;
    gui_fence_result result;
    gui_fence_code code;
} wrong_thread_call;

static void *submit_wrong_thread(void *data)
{
    wrong_thread_call *call=data;
    call->code=gui_fence_submit(call->observer,&call->frame,0x124,&call->result);
    return NULL;
}

static void test_source_refusals(void)
{
    for (unsigned mode=0;mode<5;++mode) {
        gui_fence_storage storage;
        notification n;
        start_observer(&storage,&n);
        gui_fence_frame f=frame_at(1);
        EGLContext frozen_context=test_context;
        gui_fence_result r;
        gui_fence_code expected=GUI_FENCE_CONTEXT,code;
        EGLContext other=EGL_NO_CONTEXT;
        if (mode==0) {
            assert(eglMakeCurrent(test_display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
            code=gui_fence_submit(n.observer,&f,0x124,&r);
        } else if (mode==1) {
            const EGLint attributes[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
            other=eglCreateContext(test_display,test_config,EGL_NO_CONTEXT,attributes);
            assert(other!=EGL_NO_CONTEXT);
            assert(eglMakeCurrent(test_display,test_surface,test_surface,other));
            code=gui_fence_submit(n.observer,&f,0x124,&r);
        } else if (mode==2) {
            wrong_thread_call call={.observer=n.observer,.frame=f};
            pthread_t thread;
            assert(pthread_create(&thread,NULL,submit_wrong_thread,&call)==0);
            struct timespec deadline=after_ns(UINT64_C(2000000000));
            assert(pthread_clockjoin_np(thread,NULL,CLOCK_MONOTONIC,&deadline)==0);
            r=call.result;
            code=call.code;
            expected=GUI_FENCE_THREAD;
        } else if (mode==3) {
            code=gui_fence_submit(n.observer,&f,0x125,&r);
            expected=GUI_FENCE_LIFETIME;
        } else {
            gui_fence_invalidate(n.observer);
            assert(eglMakeCurrent(test_display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
            assert(eglDestroyContext(test_display,test_context));
            const EGLint attributes[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
            test_context=eglCreateContext(test_display,test_config,EGL_NO_CONTEXT,attributes);
            assert(test_context!=EGL_NO_CONTEXT);
            assert(eglMakeCurrent(test_display,test_surface,test_surface,test_context));
            code=gui_fence_submit(n.observer,&f,0x124,&r);
            expected=GUI_FENCE_LIFETIME;
        }
        assert(code==expected && r.status==GUI_FENCE_FAILED);
        assert(!r.context_matches);
        assert(!(r.times&GUI_FENCE_INSERT_TIME));
        assert(eglMakeCurrent(test_display,test_surface,test_surface,test_context));
        if (other!=EGL_NO_CONTEXT) assert(eglDestroyContext(test_display,other));
        f.frame_id=2;
        assert(gui_fence_submit(n.observer,&f,0x124,&r)==expected);
        assert(r.status==GUI_FENCE_FAILED && !(r.times&GUI_FENCE_INSERT_TIME));
        gui_fence_identity id=gui_fence_get_identity(n.observer);
        assert(id.context==frozen_context && id.lifetime_token==0x124);
        finish_observer(&n);
    }
    gui_fence_storage storage;
    gui_fence_observer *observer=NULL;
    assert(eglMakeCurrent(test_display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    assert(gui_fence_start(&storage,0x124,NULL,NULL,&observer).code==GUI_FENCE_CONTEXT);
    assert(observer==NULL);
    assert(eglMakeCurrent(test_display,test_surface,test_surface,test_context));
    puts("PASS absent/wrong current context, wrong producer TID/token, explicit lifetime invalidation, sticky identities");
}

static EGLSync reusable_sync(void)
{
    const EGLint attributes[]={EGL_NONE};
    EGLSync sync=(EGLSync)create_reusable(test_display,EGL_SYNC_REUSABLE_KHR,attributes);
    assert(sync!=EGL_NO_SYNC);
    return sync;
}

static void assert_destroyed(EGLSync sync)
{
    EGLAttrib type=0;
    assert(!eglGetSyncAttrib(test_display,sync,EGL_SYNC_TYPE,&type));
    assert(eglGetError()==EGL_BAD_PARAMETER);
}

static void test_wait_return_clock_failure(void)
{
    for (unsigned native_error=0;native_error<2;++native_error) {
        gui_fence_frame f=frame_at(1);
        gui_fence_result r=new_result(&f);
        EGLSync sync=reusable_sync();
        wait_once(test_display,sync,&r);
        assert(r.status==GUI_FENCE_PENDING && r.wait_return==EGL_TIMEOUT_EXPIRED);
        assert((r.times&(GUI_FENCE_WAIT_BEGIN_TIME|GUI_FENCE_UNSIGNALED_TIME|
            GUI_FENCE_WAIT_RETURN_TIME))==(GUI_FENCE_WAIT_BEGIN_TIME|
            GUI_FENCE_UNSIGNALED_TIME|GUI_FENCE_WAIT_RETURN_TIME));
        uint64_t first_wait=r.wait_begin_ns,last_timeout=r.last_unsignaled_ns;
        assert(signal_reusable(test_display,(EGLSyncKHR)sync,EGL_SIGNALED_KHR));
        clock_reads_until_failure=2;
        wait_once(test_display,native_error?EGL_NO_SYNC:sync,&r);
        assert(clock_reads_until_failure==0);
        assert(r.status==GUI_FENCE_FAILED && r.error.code==GUI_FENCE_SYSTEM);
        assert(r.error.system_error==EIO);
        assert(r.wait_return==(native_error?EGL_FALSE:EGL_CONDITION_SATISFIED));
        assert(r.error.egl_error==(native_error?EGL_BAD_PARAMETER:EGL_SUCCESS));
        assert(!(r.times&(GUI_FENCE_WAIT_RETURN_TIME|GUI_FENCE_COMPLETE_TIME)));
        assert((r.times&(GUI_FENCE_WAIT_BEGIN_TIME|GUI_FENCE_UNSIGNALED_TIME))==
            (GUI_FENCE_WAIT_BEGIN_TIME|GUI_FENCE_UNSIGNALED_TIME));
        assert(r.wait_begin_ns==first_wait && r.last_unsignaled_ns==last_timeout);
        destroy_sync(test_display,sync,&r);
        assert(r.destroy_error==EGL_SUCCESS);
        assert_destroyed(sync);
    }
    puts("PASS injected return-clock EIO: real EGL token/error retained, stale return clock absent, earlier observations intact");
}

static void test_real_wait_primitive(void)
{
    gui_fence_frame f=frame_at(1);
    gui_fence_result r=new_result(&f);
    EGLSync sync=reusable_sync();
    wait_once(test_display,sync,&r);
    assert(r.status==GUI_FENCE_PENDING && r.wait_return==EGL_TIMEOUT_EXPIRED);
    assert((r.times&GUI_FENCE_UNSIGNALED_TIME) && !(r.times&GUI_FENCE_COMPLETE_TIME));
    uint64_t first_wait=r.wait_begin_ns,first_timeout=r.last_unsignaled_ns;
    wait_once(test_display,sync,&r);
    assert(r.wait_begin_ns==first_wait && r.last_unsignaled_ns>=first_timeout);
    assert(signal_reusable(test_display,(EGLSyncKHR)sync,EGL_SIGNALED_KHR));
    wait_once(test_display,sync,&r);
    assert(r.status==GUI_FENCE_COMPLETED && r.wait_begin_ns==first_wait);
    assert(r.last_unsignaled_ns>=first_timeout && r.complete_ns>=r.last_unsignaled_ns);
    destroy_sync(test_display,sync,&r);
    assert(r.destroy_error==EGL_SUCCESS);
    assert_destroyed(sync);

    sync=reusable_sync();
    r=new_result(&f);
    r.frame.deadline_ns=now_ns();
    wait_once(test_display,sync,&r);
    assert(r.status==GUI_FENCE_DEADLINE && r.error.code==GUI_FENCE_EXPIRED);
    assert(r.wait_return==EGL_TIMEOUT_EXPIRED && !(r.times&GUI_FENCE_COMPLETE_TIME));
    destroy_sync(test_display,sync,&r);
    assert_destroyed(sync);

    sync=reusable_sync();
    assert(signal_reusable(test_display,(EGLSyncKHR)sync,EGL_SIGNALED_KHR));
    r=new_result(&f);
    r.frame.deadline_ns=now_ns()-1;
    wait_once(test_display,sync,&r);
    assert(r.status==GUI_FENCE_DEADLINE && (r.times&GUI_FENCE_COMPLETE_TIME));
    assert(r.complete_ns>r.frame.deadline_ns);
    destroy_sync(test_display,sync,&r);
    assert_destroyed(sync);

    r=new_result(&f);
    wait_once(test_display,EGL_NO_SYNC,&r);
    assert(r.status==GUI_FENCE_FAILED && r.error.code==GUI_FENCE_EGL);
    assert(r.error.egl_error==EGL_BAD_PARAMETER && r.wait_return==EGL_FALSE);
    assert((r.times&GUI_FENCE_WAIT_RETURN_TIME) && !(r.times&GUI_FENCE_COMPLETE_TIME));
    for (unsigned i=0;i<2;++i) {
        sync=reusable_sync();
        r=new_result(&f);
        r.status=i?GUI_FENCE_UNFINISHED:GUI_FENCE_DEADLINE;
        r.error.code=i?GUI_FENCE_STOPPED:GUI_FENCE_EXPIRED;
        gui_fence_status terminal=r.status;
        gui_fence_code reason=r.error.code;
        destroy_sync(EGL_NO_DISPLAY,sync,&r);
        assert(r.destroy_error==EGL_BAD_DISPLAY && r.destroy_failed_sync==sync);
        assert(r.status==terminal && r.error.code==reason);
        assert(eglDestroySync(test_display,r.destroy_failed_sync));
        assert_destroyed(sync);
    }
    puts("PASS real reusable-sync waits: timeout, first/last wait times, signal, late success and actual EGL error");
}

static void enqueue_reusable(gui_fence_observer *o, EGLSync sync, uint32_t id,
    uint64_t deadline)
{
    gui_fence_frame f=frame_at(id);
    f.deadline_ns=deadline;
    gui_fence_result r=new_result(&f);
    r.context_matches=1;
    lock(o);
    assert(o->count<GUI_FENCE_CAPACITY);
    publish_sync(o,sync,&r);
    unlock(o);
}

static void test_oldest_deadline_and_shutdown(void)
{
    gui_fence_storage storage;
    notification n;
    start_observer(&storage,&n);
    EGLSync first=reusable_sync(),second=reusable_sync();
    assert(signal_reusable(test_display,(EGLSyncKHR)second,EGL_SIGNALED_KHR));
    uint64_t deadline=now_ns()+UINT64_C(20000000);
    enqueue_reusable(n.observer,first,1,deadline);
    enqueue_reusable(n.observer,second,2,now_ns()+UINT64_C(2000000000));
    gui_fence_result a=take_notified(&n),b=take_notified(&n);
    assert(a.frame.frame_id==1 && a.status==GUI_FENCE_DEADLINE);
    assert(a.wait_return==EGL_TIMEOUT_EXPIRED && (a.times&GUI_FENCE_UNSIGNALED_TIME));
    assert(!(a.times&GUI_FENCE_COMPLETE_TIME));
    assert(b.frame.frame_id==2 && b.status==GUI_FENCE_COMPLETED);
    assert(b.wait_begin_ns>=a.last_unsignaled_ns);
    assert(!(b.times&GUI_FENCE_UNSIGNALED_TIME));
    assert_destroyed(first);
    assert_destroyed(second);
    finish_observer(&n);

    start_observer(&storage,&n);
    first=reusable_sync();
    second=reusable_sync();
    enqueue_reusable(n.observer,first,1,now_ns()+UINT64_C(2000000000));
    enqueue_reusable(n.observer,second,2,now_ns()+UINT64_C(2000000000));
    gui_fence_request_stop(n.observer);
    assert(gui_fence_join(n.observer,now_ns()+UINT64_C(2000000000)).code==GUI_FENCE_OK);
    assert(gui_fence_close(n.observer)==GUI_FENCE_BUSY);
    a=take_notified(&n);
    b=take_notified(&n);
    assert(a.status==GUI_FENCE_UNFINISHED && b.status==GUI_FENCE_UNFINISHED);
    assert(!(a.times&GUI_FENCE_COMPLETE_TIME) && !(b.times&GUI_FENCE_COMPLETE_TIME));
    assert_destroyed(first);
    assert_destroyed(second);
    finish_observer(&n);

    start_observer(&storage,&n);
    first=reusable_sync();
    enqueue_reusable(n.observer,first,1,now_ns()+UINT64_C(2000000000));
    gui_fence_invalidate(n.observer);
    a=take_notified(&n);
    assert(a.status==GUI_FENCE_FAILED && a.error.code==GUI_FENCE_LIFETIME);
    assert(!(a.times&GUI_FENCE_COMPLETE_TIME));
    assert_destroyed(first);
    finish_observer(&n);
    puts("PASS reusable-sync control paths (not GPU completion): oldest deadline, shutdown/invalidation, retained records, destruction");
}

static void test_submission_deadline_and_join_ownership(void)
{
    gui_fence_storage storage;
    notification n;
    start_observer(&storage,&n);
    gui_fence_frame f=frame_at(1);
    f.post_ns=now_ns()-UINT64_C(2000000001);
    f.deadline_ns=f.post_ns+UINT64_C(2000000000);
    gui_fence_result r;
    assert(gui_fence_submit(n.observer,&f,0x124,&r)==GUI_FENCE_EXPIRED);
    assert(r.status==GUI_FENCE_DEADLINE && !(r.times&GUI_FENCE_INSERT_TIME));
    assert(r.frame.post_ns==f.post_ns && r.frame.deadline_ns==f.deadline_ns);
    atomic_store(&n.blocking,1);
    f=frame_at(2);
    assert(gui_fence_submit(n.observer,&f,0x124,&r)==GUI_FENCE_OK);
    await_sem(&n.ready);
    gui_fence_error e=gui_fence_join(n.observer,now_ns()+UINT64_C(1000000));
    assert(e.code==GUI_FENCE_JOIN_TIMEOUT && e.system_error==ETIMEDOUT);
    assert(gui_fence_close(n.observer)==GUI_FENCE_BUSY);
    assert(gui_fence_take(n.observer,&r)==GUI_FENCE_OK && r.status==GUI_FENCE_COMPLETED);
    gui_fence_identity id=gui_fence_get_identity(n.observer);
    assert(id.context==test_context && id.observer_tid>0);
    assert(sem_post(&n.release)==0);
    finish_observer(&n);

    start_observer(&storage,&n);
    lock(n.observer);
    e=gui_fence_join(n.observer,now_ns()+UINT64_C(1000000));
    assert(e.code==GUI_FENCE_JOIN_TIMEOUT && e.system_error==ETIMEDOUT);
    assert(!n.observer->stopping);
    unlock(n.observer);
    finish_observer(&n);
    puts("PASS original-post deadline, bounded join timeout retains live storage/thread/display, retry reaps");
}

int main(int argc, char **argv)
{
    if (argc>2 || (argc==2 && strcmp(argv[1],"--preflight"))) {
        fprintf(stderr,"usage: %s [--preflight]\n",argv[0]);
        return 2;
    }
    if (!open_context()) {
        fprintf(stderr,"REQUIRED EGL1.5/GLES3/reusable-sync runtime gate unavailable, EGL error=0x%x\n",
            (unsigned)eglGetError());
        close_context();
        return 1;
    }
    if (argc==1) {
        test_real_clear_and_frozen_snapshot();
        test_capacity_retention();
        test_source_refusals();
        test_real_wait_primitive();
        test_wait_return_clock_failure();
        test_oldest_deadline_and_shutdown();
        test_submission_deadline_and_join_ownership();
    }
    close_context();
    puts(argc==1?"PASS common EGL observer correctness gates":"PASS EGL observer runtime preflight");
    return 0;
}
