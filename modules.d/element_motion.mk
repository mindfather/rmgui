# One element's authored interaction motion (hover glow, press pop, drag
# lift, shakes), the store that keys them for immediate-mode hosts.
RMGUI_MODULES += element_motion
RMGUI_MOD_element_motion_SRCS = \
    rmgui/effects/motion/element_motion.c rmgui/effects/motion/motion_store.c
RMGUI_MOD_element_motion_HEADERS = \
    rmgui/effects/motion/element_motion.h rmgui/effects/motion/motion_store.h
RMGUI_MOD_element_motion_PRIVATE =
RMGUI_MOD_element_motion_DEPS = base motion render style
