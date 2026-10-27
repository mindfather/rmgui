'use strict';

/*
 * Shared browser platform shim for the CPU and GPU showcase. The same C core
 * owns pages, painters, layout, input, receipts and declaration validation.
 * Only presentation changes: CPU canvas blits, or GPU rasterization of the
 * core's recorded draws with taskbar meshes and the cloud orb. Browser
 * transports and wake pacing are shared.
 */
(function () {
  var canvas = document.getElementById('rmgui-canvas');
  var importer = document.getElementById('rmgui-import');
  var errorBox = document.getElementById('rmgui-error');
  var presentationWarning = '';

  function report(state, text) {
    if (state !== 'failed' && state !== 'refused') return;
    errorBox.textContent = presentationWarning && text !== presentationWarning
        ? presentationWarning + '\n' + text : text;
    errorBox.hidden = false;
  }
  function clearReport() {
    errorBox.hidden = !presentationWarning;
    errorBox.textContent = presentationWarning;
  }

  /*
   * Key codes are rmgui_showcase_key_t's declaration order
   * (showcase/rmgui_showcase.h): the C enum is the ABI. Shift+Tab is Tab with
   * the SHIFT modifier, so position 1 is never sent from here.
   */
  var KEYS = {
    Tab: 0, ArrowLeft: 2, ArrowRight: 3,
    Home: 4, End: 5, ' ': 6, Enter: 7,
    Backspace: 8, Delete: 9, Escape: 10,
    ArrowUp: 11, ArrowDown: 12, PageUp: 13, PageDown: 14,
  };
  /* RMGUI_INPUT_MOD_SHIFT and RMGUI_INPUT_MOD_CTRL (rmgui/core/input.h). */
  var MOD_SHIFT = 1;
  var MOD_CTRL = 2;
  /* rmgui_showcase_command_t (showcase/rmgui_showcase.h), by the key that
   * asks for it with Ctrl (Cmd on a Mac). */
  var COMMANDS = {a: 0, c: 1};
  var COMMAND_COPY = 1;

  function modsOf(event) {
    return (event.shiftKey ? MOD_SHIFT : 0) | (event.ctrlKey ? MOD_CTRL : 0);
  }

  /*
   * The renderer mode comes from the URL's `mode` query: cpu, exact-replay
   * or native. gpu.html defaults to exact-replay, index.html to cpu. The
   * numbers are rmgui_showcase_gpu_mode's argument.
   */
  var GPU_MODES = {'exact-replay': 0, native: 1};
  /* rmgui_showcase_gpu_init's result when no WebGL2 context can be made: the
   * only GPU failure the CPU showcase may take over for a native request. */
  var GPU_INIT_NO_WEBGL2 = -2;
  var gpuPage = document.body.dataset.renderer === 'gpu';
  var modeQuery = new URLSearchParams(window.location.search).get('mode');
  var requestedMode = modeQuery !== null ? modeQuery : gpuPage ? 'exact-replay' : 'cpu';

  function isMode(mode) {
    return mode === 'cpu' || Object.prototype.hasOwnProperty.call(GPU_MODES, mode);
  }

  /* The URL that loads `mode`: GPU modes need gpu.html's module, cpu runs on
   * either page. Throws for an unknown mode. */
  function modeURL(mode) {
    if (!isMode(mode))
      throw new Error('renderer mode must be cpu, exact-replay or native');
    var url = new URL(gpuPage || mode === 'cpu' ? window.location.href : 'gpu.html',
                      window.location.href);
    url.searchParams.set('mode', mode);
    return url.href;
  }

  function boot(module) {
    var width;
    var height;
    /* An ImageData over the framebuffer's bytes in the module's memory: the
     * canvas reads the pixels where the host painted them. It is made again
     * whenever the sheet's size, its base or the memory's buffer (which a
     * memory growth replaces) differs from the one it was made over. */
    var image = null;
    var imageBuffer = null;
    var imageBase = 0;
    var context = null;
    var requestedRenderer = requestedMode === 'cpu' ? 'cpu' : 'gpu';
    /* 'gpu' or 'cpu' while presenting; 'none' after a native start failure,
     * which presents nothing rather than taking over with the CPU. */
    var renderer = 'cpu';
    /* Persistent GPU diagnostics: the startup or context-loss CPU takeover,
     * a native start failure or context loss (no takeover), and the last
     * runtime presentation refusal (the renderer stays GPU). */
    var gpuError = '';
    var frameError = '';
    var frameFailures = 0;
    function warn() {
      presentationWarning = [gpuError, frameError].filter(Boolean).join('\n');
      report('failed', presentationWarning);
    }
    var canvasListeners = [];
    function onCanvas(name, handler, options) {
      canvasListeners.push([name, handler, options]);
      canvas.addEventListener(name, handler, options);
    }
    function cpuFallback(message) {
      if (module._rmgui_showcase_gpu_shutdown)
        module._rmgui_showcase_gpu_shutdown();
      module._rmgui_showcase_mesh_presenter(0);
      gpuError = 'GPU unavailable; using the full CPU showcase. ' +
          (message || 'The GPU host reported no diagnostic.');
      warn();
      /* A canvas cannot change context type. Every event closure uses this
       * current variable, and the replacement receives the same listeners. */
      var replacement = canvas.cloneNode(false);
      canvas.replaceWith(replacement);
      canvas = replacement;
      module.canvas = canvas;
      canvasListeners.forEach(function (entry) {
        canvas.addEventListener(entry[0], entry[1], entry[2]);
      });
      context = canvas.getContext('2d', {alpha: false});
      renderer = 'cpu';
      presentWhole = true;
      image = null;
      canvas.style.cursor = cursorHidden ? 'none' : '';
      canvas.focus();
    }
    function gpuDiagnostic() {
      return module._rmgui_showcase_gpu_diagnostic
          ? module.UTF8ToString(module._rmgui_showcase_gpu_diagnostic()) : '';
    }
    /* The renderer receipt: the presenting host's own fields, then the
     * requested and actual renderer and mode and the persistent errors. */
    function describe(info) {
      info.renderer = renderer;
      info.requested = requestedRenderer;
      info.requestedMode = requestedMode;
      info.fallback = requestedRenderer === 'gpu' && renderer === 'cpu';
      info.error = gpuError;
      info.frameError = frameError;
      info.frameFailures = frameFailures;
      return info;
    }
    /*
     * Select the GPU host's mode before its init. Exact replay keeps its
     * CPU takeover on any start failure. Native takes over only when no
     * WebGL2 context exists; any other failure is shown and nothing is
     * presented. Returns 0 to boot on, -1 after a native start failure,
     * whose host receipt is kept in `refusedInfo`.
     */
    var refusedInfo = null;
    function startGpu() {
      var native = requestedMode === 'native';
      var result;
      var message;
      if (!module._rmgui_showcase_gpu_init) {
        result = -1;
        message = 'The GPU module did not publish its presenter.';
      } else if (module._rmgui_showcase_gpu_mode
          ? module._rmgui_showcase_gpu_mode(GPU_MODES[requestedMode]) !== 0 : native) {
        result = -1;
        message = gpuDiagnostic() || 'The GPU module refused the ' + requestedMode + ' mode.';
      } else {
        result = module._rmgui_showcase_gpu_init();
        message = gpuDiagnostic();
      }
      if (result === 0) {
        renderer = 'gpu';
        module._rmgui_showcase_mesh_presenter(1);
        return 0;
      }
      if (!native || result === GPU_INIT_NO_WEBGL2) {
        cpuFallback(message);
        return 0;
      }
      refusedInfo = module._rmgui_showcase_gpu_info
          ? JSON.parse(module.UTF8ToString(module._rmgui_showcase_gpu_info()))
          : {replay: false, regions: [], frames: 0};
      if (module._rmgui_showcase_gpu_shutdown)
        module._rmgui_showcase_gpu_shutdown();
      renderer = 'none';
      gpuError = 'The native GPU renderer failed to start; there is no CPU fallback. ' +
          (message || 'The GPU host reported no diagnostic.');
      warn();
      return -1;
    }
    /*
     * The frame loop's state. `due` is the wake the last presented frame
     * reported (rmgui_showcase_advance: 0 idle, 1 next frame, N ms); `last`
     * is that frame's rAF time while a next frame is due, 0 once idle.
     */
    var last = 0;
    var due = 0;
    var timer = 0;
    var scheduled = false;
    var animation = 0;
    var frozen = false;
    var presented = 0;
    var resizeFailed = false;
    var presentationWake = 0;

    /*
     * The sheet is the canvas's backing store at the screen's real device
     * resolution, presented 1:1: `devicePixelRatio` device pixels per CSS
     * pixel, and the C host lays out and paints at the matching UI scale
     * (percent, 100..400) so the UI keeps its physical size and is sharp.
     */
    function ratio() {
      return window.devicePixelRatio > 0 ? window.devicePixelRatio : 1;
    }

    function scaleOf(dpr) {
      return Math.min(400, Math.max(100, Math.round(dpr * 100)));
    }

    if (module._rmgui_showcase_init(0, 0, scaleOf(ratio())) !== 0) {
      report('failed', 'the RMGui showcase host refused to initialise: ' +
          module.UTF8ToString(module._rmgui_showcase_diagnostic()));
      return;
    }
    if (requestedRenderer === 'cpu') {
      context = canvas.getContext('2d', {alpha: false});
    } else if (startGpu() !== 0) {
      /* Nothing presents, paints or takes input: the page keeps its error
       * and the receipt and mode switch stay readable. */
      window.__rmguiShowcase = {
        module: module,
        rendererInfo: function () { return describe(Object.assign({}, refusedInfo)); },
        mode: function (newMode) { window.location.assign(modeURL(newMode)); },
      };
      return;
    }
    /*
     * The page is sized by the WINDOW, on boot, on every resize and on every
     * change of the device pixel ratio: the C host re-arranges at the size
     * and scale it is handed, so the layout follows the screen instead of
     * being fixed at load. Nothing here decides a layout.
     */
    function sheetSize() {
      return {width: window.innerWidth, height: window.innerHeight};
    }

    /* The blit target follows the host's sheet: a backing store of exactly
     * its pixels, shown at that size in CSS pixels divided by the ratio.
     * Sizing clears the canvas, so the next present puts the whole sheet. */
    function follow(dpr) {
      width = module._rmgui_showcase_width();
      height = module._rmgui_showcase_height();
      canvas.width = width;
      canvas.height = height;
      canvas.style.width = width / dpr + 'px';
      canvas.style.height = height / dpr + 'px';
      presentWhole = true;
    }

    /* The canvas holds every frame presented so far; each present puts only
     * the rect rmgui_showcase_damage reports the frames since the last one
     * changed (x, y, w, h in the four ints at damageRect), none when it
     * reports 0. */
    var presentWhole = true;
    var damageRect = module._malloc(16);
    if (damageRect === 0) {
      report('failed', 'the RMGui showcase module is out of memory');
      return;
    }
    function presentSheet(dt) {
      presentationWake = 0;
      var changed = module._rmgui_showcase_damage(damageRect, damageRect + 4, damageRect + 8,
                                                  damageRect + 12);
      var rect = new Int32Array(module.HEAPU8.buffer, damageRect, 4);
      if (renderer === 'gpu') {
        var result = module._rmgui_showcase_gpu_present(
            presentWhole ? 0 : rect[0], presentWhole ? 0 : rect[1],
            presentWhole ? width : changed ? rect[2] : 0,
            presentWhole ? height : changed ? rect[3] : 0, dt);
        if (result >= 0) {
          presentWhole = false;
          presentationWake = result;
          return;
        }
        /* A refused replay or failed present is this frame's visible error,
         * not a CPU takeover: the canvas keeps the last GPU frame and the
         * next present replays the whole sheet. */
        presentWhole = true;
        ++frameFailures;
        frameError = 'GPU frame ' + (presented + 1) + ' failed (' + frameFailures +
            ' failed so far): ' +
            (module.UTF8ToString(module._rmgui_showcase_gpu_diagnostic()) ||
             'the GPU host reported no diagnostic');
        warn();
        return;
      }
      if (presentWhole) {
        context.putImageData(sheetImage(), 0, 0);
        presentWhole = false;
      } else if (changed !== 0) {
        context.putImageData(sheetImage(), 0, 0, rect[0], rect[1], rect[2], rect[3]);
      }
    }
    /* A restored context starts cleared: the next present puts the whole
     * sheet. */
    onCanvas('contextrestored', function () {
      presentWhole = true;
      kick();
    });
    onCanvas('webglcontextlost', function (event) {
      event.preventDefault();
      if (requestedMode === 'native') {
        /* No takeover after a native start: frames fail visibly. */
        gpuError = 'The WebGL2 context was lost; the native GPU renderer has no CPU fallback.';
        warn();
      } else {
        cpuFallback('The WebGL2 context was lost.');
      }
      kick();
    });
    window.addEventListener('pagehide', function (event) {
      if (!event.persisted && module._rmgui_showcase_gpu_shutdown)
        module._rmgui_showcase_gpu_shutdown();
    });

    function sheetImage() {
      var base = module._rmgui_showcase_pixels();
      var buffer = module.HEAPU8.buffer;
      if (image === null || imageBuffer !== buffer || imageBase !== base ||
          image.width !== width || image.height !== height) {
        image = new ImageData(new Uint8ClampedArray(buffer, base, width * height * 4),
                              width, height);
        imageBuffer = buffer;
        imageBase = base;
      }
      return image;
    }

    var adoptedRatio;
    function adopt() {
      var dpr = ratio();
      var want = sheetSize();
      var wantedWidth = Math.round(want.width * dpr);
      var wantedHeight = Math.round(want.height * dpr);
      var wantedScale = scaleOf(dpr);
      var currentScale = /percent=([0-9]+)/.exec(
          module.UTF8ToString(module._rmgui_showcase_scale_line()));
      var unchanged = module._rmgui_showcase_width() === wantedWidth &&
          module._rmgui_showcase_height() === wantedHeight &&
          currentScale && +currentScale[1] === wantedScale;
      if (!unchanged && module._rmgui_showcase_resize(wantedWidth, wantedHeight, wantedScale) !== 0) {
        resizeFailed = true;
        report('failed', 'the RMGui showcase host refused this viewport: ' +
            module.UTF8ToString(module._rmgui_showcase_diagnostic()));
        return;
      }
      resizeFailed = false;
      clearReport();
      if (!unchanged || dpr !== adoptedRatio || width === undefined || height === undefined) follow(dpr);
      adoptedRatio = dpr;
      return !unchanged;
    }

    var adoptPending = false;
    var adoptAnimation = 0;
    function flushAdopt() {
      if (!adoptPending) return false;
      adoptPending = false;
      window.cancelAnimationFrame(adoptAnimation);
      adoptAnimation = 0;
      flushPointer();
      return adopt();
    }
    function queueAdopt() {
      adoptPending = true;
      if (ratio() !== adoptedRatio)
        flushAdopt();
      else if (frozen && adoptAnimation === 0)
        adoptAnimation = window.requestAnimationFrame(flushAdopt);
      kick();
    }

    /* A media query matches only the ratio it was made for, so it is made
     * again for the new ratio every time it stops matching. */
    function watchRatio() {
      window.matchMedia('(resolution: ' + ratio() + 'dppx)')
          .addEventListener('change', function () {
            queueAdopt();
            watchRatio();
          }, {once: true});
    }

    adopt();
    window.addEventListener('resize', queueAdopt);
    watchRatio();

    /* The C host bumps a serial whenever the in-canvas control produced a
     * declaration; delivering on the change keeps the transport out of the
     * input path and needs no DOM control of its own. */
    var deliveredSerial = 0;

    function deliver() {
      var serial = module._rmgui_showcase_export_serial();
      var text;
      var name;
      var link;
      if (serial === deliveredSerial) return;
      deliveredSerial = serial;
      if (module._rmgui_showcase_export_ok() !== 1) return;
      text = module.UTF8ToString(module._rmgui_showcase_export_text());
      if (text.length === 0) return;
      name = module.UTF8ToString(module._rmgui_showcase_export_filename());
      link = document.createElement('a');
      link.href = URL.createObjectURL(new Blob([text], {type: 'text/plain'}));
      link.download = name;
      link.rel = 'noopener';
      link.click();
      URL.revokeObjectURL(link.href);
      if (navigator.clipboard && navigator.clipboard.writeText)
        navigator.clipboard.writeText(text).catch(function () {
          /* A denied clipboard permission is not an export failure: the
           * download already delivered the same bytes. */
        });
    }

    /* The inverse transport of `deliver`: bytes in. The host owns the decode,
     * the validation, the install and the refusal — this moves a string into
     * the module's memory and reads nothing out of it. */
    function accept(text, pasted) {
      var bytes = module.lengthBytesUTF8(text);
      var buffer = module._malloc(bytes + 1);
      if (buffer === 0) {
        report('failed', 'the RMGui showcase module is out of memory');
        return;
      }
      module.stringToUTF8(text, buffer, bytes + 1);
      if (pasted)
        module._rmgui_showcase_paste_text(buffer, bytes);
      else
        module._rmgui_showcase_install_text(buffer, bytes);
      module._free(buffer);
      settle();
    }

    /* Ask for one presented frame at the next animation frame. */
    function kick() {
      if (scheduled || frozen) return;
      scheduled = true;
      clearTimeout(timer);
      timer = 0;
      animation = window.requestAnimationFrame(present);
    }

    /*
     * One presented frame: the clock moves by the real time since the last
     * one — at most max(due, 100) ms, so a stalled tab resumes rather than
     * replays — then the host renders and the canvas takes its pixels. The
     * wake decides what follows: the next animation frame, a timer for a
     * change N ms away (the caret's blink), or nothing until an event.
     */
    function present(now, step) {
      var wake;
      var resized = false;
      var dt = typeof step === 'number' ? step :
          last ? Math.min(Math.round(now - last), Math.max(due, 100)) : 0;
      scheduled = false;
      animation = 0;
      flushPointer();
      wake = module._rmgui_showcase_advance(Math.max(dt, 0)) >>> 0;
      resized = flushAdopt();
      if (resizeFailed) return;
      if (!resized && module._rmgui_showcase_frame() !== 0) {
        report('failed', 'the RMGui showcase host failed a frame: ' +
            module.UTF8ToString(module._rmgui_showcase_diagnostic()));
        return;
      }
      if (module._rmgui_showcase_width() !== width ||
          module._rmgui_showcase_height() !== height) {
        /* The host re-arranged at a new size: the blit target follows it
         * before a single pixel is presented. */
        follow(ratio());
      }
      presentSheet(Math.max(dt, 0));
      if (presentationWake === 1) wake = 1;
      deliver();
      syncClipboard();
      syncCursor();
      ++presented;
      due = wake;
      if (wake === 0 || frozen) {
        last = 0;
        return;
      }
      last = now;
      if (wake === 1)
        kick();
      else
        timer = setTimeout(kick, wake);
    }

    /* Canvas pixels, not CSS pixels: the C host's coordinates are the
     * framebuffer's device pixels, and this is the only arithmetic this
     * file performs on an event. */
    function at(event) {
      var box = canvas.getBoundingClientRect();
      return {
        x: Math.round((event.clientX - box.left) * (canvas.width / box.width)),
        y: Math.round((event.clientY - box.top) * (canvas.height / box.height)),
      };
    }

    /*
     * The host's clipboard reaches the system clipboard once per copy: the
     * serial changes on every copy the host makes, and whatever handled the
     * input that made it (or the frame after it) writes the text. A refused
     * write is reported on the status line until a later write succeeds.
     */
    var clipboardSerial = module._rmgui_showcase_clipboard_serial() >>> 0;
    var clipboardRefusal = '';

    function syncClipboard() {
      var serial = module._rmgui_showcase_clipboard_serial() >>> 0;
      var text;
      if (serial === clipboardSerial) return;
      clipboardSerial = serial;
      text = module.UTF8ToString(module._rmgui_showcase_clipboard());
      if (typeof navigator === 'undefined' ||
          !navigator.clipboard || !navigator.clipboard.writeText) {
        clipboardRefusal = 'this browser offers no clipboard to copy to';
        report('refused', clipboardRefusal);
        return;
      }
      try {
        navigator.clipboard.writeText(text).then(function () {
          clipboardRefusal = '';
          clearReport();
        }, function (error) {
          clipboardRefusal = 'the browser refused the clipboard write: ' + error;
          report('refused', clipboardRefusal);
        });
      } catch (error) {
        clipboardRefusal = 'the browser refused the clipboard write: ' + error;
        report('refused', clipboardRefusal);
      }
    }

    /*
     * A page that paints its own cursor (TARGET's crosshair while targeting
     * is armed) asks for the system one to go: the canvas hides it while
     * the host says so, and shows it again the frame the host stops.
     */
    var cursorHidden = 0;

    function syncCursor() {
      var hidden = module._rmgui_showcase_cursor_hidden();
      if (hidden === cursorHidden) return;
      cursorHidden = hidden;
      canvas.style.cursor = hidden ? 'none' : '';
    }

    /* After an event reached the host: its copy, if it made one, and one
     * frame. */
    function settle() {
      syncClipboard();
      kick();
    }

    /* The chooser needs the trusted event's activation, not a later frame. */
    var requestedSerial = module._rmgui_showcase_import_serial() >>> 0;
    function requestImport() {
      var serial = module._rmgui_showcase_import_serial() >>> 0;
      if (serial === requestedSerial) return;
      requestedSerial = serial;
      importer.click();
    }

    canvas.style.touchAction = 'none';
    /* A single Pointer Events pipeline keeps the pressed pointer captured
     * across the canvas edge, delivering raw out-of-bounds coordinates for
     * docking float previews and the eventual release. A lost capture ends
     * the gesture without committing a half-finished dock drag. */
    var heldPointer = null;
    var heldButton = -1;
    var pendingPointer = null;
    function flushPointer() {
      if (pendingPointer === null) return;
      var point = pendingPointer;
      pendingPointer = null;
      module._rmgui_showcase_pointer_mods(point.mods);
      module._rmgui_showcase_pointer_move_repaints(point.x, point.y);
    }
    function cancelPointer() {
      if (heldPointer === null) return;
      flushPointer();
      var id = heldPointer;
      heldPointer = null;
      heldButton = -1;
      if (canvas.hasPointerCapture(id)) canvas.releasePointerCapture(id);
      if (module.UTF8ToString(module._rmgui_showcase_page_label(
        module._rmgui_showcase_page())) === 'DOCKING')
        module._rmgui_showcase_key(KEYS.Escape, 0);
      module._rmgui_showcase_pointer_leave();
      settle();
    }
    function releasePointer(event) {
      flushPointer();
      var point = at(event);
      var button = heldButton;
      heldPointer = null;
      heldButton = -1;
      module._rmgui_showcase_pointer_mods(modsOf(event));
      if (button === 1)
        module._rmgui_showcase_pointer_middle(point.x, point.y, 0);
      else
        module._rmgui_showcase_pointer_button(point.x, point.y, 0);
      if (canvas.hasPointerCapture(event.pointerId))
        canvas.releasePointerCapture(event.pointerId);
      requestImport();
      settle();
    }
    onCanvas('pointermove', function (event) {
      if (heldPointer !== null && event.pointerId !== heldPointer) return;
      if (heldPointer !== null &&
          (event.buttons & (heldButton === 0 ? 1 : 4)) === 0) {
        releasePointer(event);
        return;
      }
      var point = at(event);
      point.mods = modsOf(event);
      pendingPointer = point;
      kick();
    });
    onCanvas('pointerdown', function (event) {
      flushPointer();
      if (heldPointer !== null || (event.button !== 0 && event.button !== 1))
        return;
      var point = at(event);
      canvas.focus();
      if (event.button === 1) event.preventDefault();
      heldPointer = event.pointerId;
      heldButton = event.button;
      canvas.setPointerCapture(event.pointerId);
      module._rmgui_showcase_pointer_mods(modsOf(event));
      if (event.button === 1)
        module._rmgui_showcase_pointer_middle(point.x, point.y, 1);
      else
        module._rmgui_showcase_pointer_button(point.x, point.y, 1);
      settle();
    });
    onCanvas('pointerup', function (event) {
      if (event.pointerId !== heldPointer || event.button !== heldButton) return;
      releasePointer(event);
    });
    onCanvas('pointercancel', cancelPointer);
    onCanvas('lostpointercapture', cancelPointer);
    window.addEventListener('blur', cancelPointer);
    onCanvas('contextmenu', function (event) {
      flushPointer();
      var point = at(event);
      event.preventDefault();
      module._rmgui_showcase_pointer_mods(modsOf(event));
      module._rmgui_showcase_pointer_move(point.x, point.y);
      module._rmgui_showcase_context_click(point.x, point.y);
      settle();
    });
    onCanvas('pointerleave', function () {
      flushPointer();
      if (heldPointer !== null) return;
      module._rmgui_showcase_pointer_leave();
      settle();
    });
    /* Wheel axes stay independent: positive detents move content toward
     * each axis' end, as rmgui_input_t's WHEEL says. */
    onCanvas('wheel', function (event) {
      flushPointer();
      var point = at(event);
      var notchesX = Math.sign(event.deltaX);
      var notchesY = Math.sign(event.deltaY);
      event.preventDefault();
      if (notchesX === 0 && notchesY === 0) return;
      module._rmgui_showcase_wheel(point.x, point.y, notchesX, notchesY);
      settle();
    }, {passive: false});
    /* Printable input goes to the host as UTF-8 bytes: a length-1 `key` is a
     * codepoint the focused field should receive, and the host drops it when
     * nothing on the page holds a caret. */
    function type(text) {
      var bytes = module.lengthBytesUTF8(text);
      var buffer = module._malloc(bytes + 1);
      if (buffer === 0) return;
      module.stringToUTF8(text, buffer, bytes + 1);
      module._rmgui_showcase_text(buffer);
      module._free(buffer);
    }

    /* Ctrl/Cmd+A and Ctrl/Cmd+C are the live page's commands when it takes
     * them; the browser keeps them otherwise. */
    onCanvas('keydown', function (event) {
      flushPointer();
      var name = event.key;
      var command = name.toLowerCase();
      if ((event.ctrlKey || event.metaKey) && !event.altKey && command in COMMANDS) {
        if (module._rmgui_showcase_command(COMMANDS[command]) === 1)
          event.preventDefault();
        settle();
        return;
      }
      if (name in KEYS) {
        event.preventDefault();
        module._rmgui_showcase_key(KEYS[name], modsOf(event));
        requestImport();
        settle();
        return;
      }
      if (event.ctrlKey || event.altKey || event.metaKey) return;
      if (Array.from(event.key).length !== 1) return;
      event.preventDefault();
      type(event.key);
      settle();
    });
    window.addEventListener('keyup', function (event) {
      flushPointer();
      if (heldPointer === null) return;
      module._rmgui_showcase_pointer_mods(modsOf(event));
      settle();
    });
    /* The browser's own Copy (its menu bar, or a key it handled) while the
     * sheet has the keyboard is the page's COPY when the page takes it. */
    document.addEventListener('copy', function (event) {
      if (document.activeElement !== canvas) return;
      if (module._rmgui_showcase_command(COMMAND_COPY) === 1)
        event.preventDefault();
      settle();
    });

    /* The two ways a browser can hand a file's bytes to a page. Both end in
     * `accept`; neither looks at what it is carrying. */
    importer.addEventListener('change', function () {
      var file = importer.files && importer.files[0];
      var reader;
      if (!file) return;
      reader = new FileReader();
      reader.addEventListener('load', function () {
        importer.value = '';
        clearReport();
        accept(String(reader.result));
      });
      reader.addEventListener('error', function () {
        importer.value = '';
        report('failed', 'the browser could not read the selected file');
      });
      reader.readAsText(file);
    });
    document.addEventListener('paste', function (event) {
      if (document.activeElement !== canvas || event.target !== canvas) return;
      var text = event.clipboardData
          ? event.clipboardData.getData('text/plain') : '';
      if (!text) return;
      event.preventDefault();
      accept(text, true);
    });

    /* A receipt reader for browser tests. It returns the C host's own
     * receipt lines: the page format lives in one place, in C. */
    window.__rmguiShowcase = {
      module: module,
      summary: function () {
        return module.UTF8ToString(module._rmgui_showcase_summary_line());
      },
      specimens: function () {
        var lines = [];
        var count = module._rmgui_showcase_specimen_count();
        for (var i = 0; i < count; ++i)
          lines.push(module.UTF8ToString(module._rmgui_showcase_specimen_line(i)));
        return lines;
      },
      exposure: function () {
        var lines = [];
        var count = module._rmgui_showcase_exposure_count();
        for (var i = 0; i < count; ++i)
          lines.push(module.UTF8ToString(module._rmgui_showcase_exposure_line(i)));
        return lines;
      },
      hotspots: function () {
        var lines = [];
        var count = module._rmgui_showcase_hotspot_count();
        for (var i = 0; i < count; ++i)
          lines.push(module.UTF8ToString(module._rmgui_showcase_hotspot_line(i)));
        return lines;
      },
      /* The playground's own receipt, formatted in C for the same reason:
       * the page's variable state has exactly one description. */
      playground: function () {
        return module.UTF8ToString(module._rmgui_showcase_playground_line());
      },
      variables: function () {
        var lines = [];
        var count = module._rmgui_showcase_variable_count();
        for (var i = 0; i < count; ++i)
          lines.push(module.UTF8ToString(module._rmgui_showcase_variable_line(i)));
        return lines;
      },
      exportLine: function () {
        return module.UTF8ToString(module._rmgui_showcase_export_line());
      },
      exportText: function () {
        return module.UTF8ToString(module._rmgui_showcase_export_text());
      },
      exportSerial: function () { return module._rmgui_showcase_export_serial(); },
      importSerial: function () { return module._rmgui_showcase_import_serial(); },
      group: function () { return module._rmgui_showcase_group(); },
      groupLabel: function (group) {
        return module.UTF8ToString(module._rmgui_showcase_group_label(group));
      },
      diagnostic: function () {
        return module.UTF8ToString(module._rmgui_showcase_diagnostic());
      },
      page: function () { return module._rmgui_showcase_page(); },
      pageCount: function () { return module._rmgui_showcase_page_count(); },
      pageLabel: function (page) {
        return module.UTF8ToString(module._rmgui_showcase_page_label(page));
      },
      nodeCount: function () { return module._rmgui_showcase_node_count(); },
      liveState: function () { return module._rmgui_showcase_live_state(); },
      liveLine: function () {
        return module.UTF8ToString(module._rmgui_showcase_live_line());
      },
      layout: function () {
        return module.UTF8ToString(module._rmgui_showcase_layout_line());
      },
      texts: function () {
        var lines = [];
        var count = module._rmgui_showcase_text_count();
        for (var i = 0; i < count; ++i)
          lines.push(module.UTF8ToString(module._rmgui_showcase_text_line(i)));
        return lines;
      },
      kernel: function () {
        var lines = [];
        var count = module._rmgui_showcase_kernel_count();
        for (var i = 0; i < count; ++i)
          lines.push(module.UTF8ToString(module._rmgui_showcase_kernel_line(i)));
        return lines;
      },
      emissions: function () {
        var lines = [];
        var count = module._rmgui_showcase_emit_count();
        for (var i = 0; i < count; ++i)
          lines.push(module.UTF8ToString(module._rmgui_showcase_emit_line(i)));
        return lines;
      },
      pixel: function (x, y) {
        return module._rmgui_showcase_pixel(x, y) >>> 0;
      },
      size: function () { return {width: width, height: height}; },
      /* The SCALE receipt: the UI scale the host lays out at. */
      scale: function () {
        return module.UTF8ToString(module._rmgui_showcase_scale_line());
      },
      /* Frames presented since boot: constant while the page is idle. */
      presented: function () { return presented; },
      /* Deterministic presentation without a second browser input path. */
      freeze: function (enabled) {
        frozen = !!enabled;
        clearTimeout(timer);
        window.cancelAnimationFrame(animation);
        timer = animation = 0;
        scheduled = false;
        last = 0;
        if (!frozen) kick();
      },
      render: function (dt) {
        if (!frozen) throw new Error('freeze the showcase before stepping it');
        if (!Number.isFinite(dt) || dt < 0)
          throw new Error('frame duration must be finite nonnegative milliseconds');
        present(0, Math.round(dt));
      },
      /* The GPU host's replay receipt (or the CPU blit's), with the
       * requested renderer and mode and the persistent diagnostics this file
       * shows. The GPU host reports its own mode; the CPU blit's is cpu. */
      rendererInfo: function () {
        return describe(renderer === 'gpu'
            ? JSON.parse(module.UTF8ToString(module._rmgui_showcase_gpu_info()))
            : {replay: false, regions: [], frames: presented, mode: 'cpu'});
      },
      /* The GPU host's negative control (0 normal, 1 drop a recorded
       * command, 2 shift a clip by 1px; native mode also 3 swap recorded
       * command order, 4 wrong blend, 5 baseline manufactured fixture); the
       * next present replays the whole sheet under it. Returns the host's
       * result. */
      gpuControl: function (mode) {
        if (renderer !== 'gpu' || !module._rmgui_showcase_gpu_control)
          throw new Error('the GPU renderer and its control are not active');
        if (requestedMode === 'native'
            ? !(Number.isInteger(mode) && mode >= 0 && mode <= 5)
            : mode !== 0 && mode !== 1 && mode !== 2)
          throw new Error(requestedMode === 'native'
              ? 'native GPU control mode must be an integer 0..5'
              : 'GPU control mode must be 0, 1 or 2');
        presentWhole = true;
        return module._rmgui_showcase_gpu_control(mode);
      },
      /* Reload this showcase in renderer mode cpu, exact-replay or native;
       * throws for any other value. */
      mode: function (newMode) { window.location.assign(modeURL(newMode)); },
    };
    kick();
  }

  if (!isMode(requestedMode)) {
    report('refused', 'unknown renderer mode ' + JSON.stringify(requestedMode) +
        ' in the URL; expected cpu, exact-replay or native');
    return;
  }
  if (!gpuPage && requestedMode !== 'cpu') {
    window.location.replace(modeURL(requestedMode));
    return;
  }
  document.querySelectorAll('a[data-mode]').forEach(function (link) {
    if (link.dataset.mode === requestedMode) link.setAttribute('aria-current', 'page');
  });

  if (typeof createRmguiShowcase !== 'function') {
    report('failed', 'rmgui-showcase.js did not publish createRmguiShowcase');
    return;
  }
  createRmguiShowcase({canvas: canvas}).then(boot).catch(function (error) {
    report('failed', 'RMGui showcase module failed to load: ' + error);
  });
})();
