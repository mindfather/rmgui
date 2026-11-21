#ifndef RMGUI_UI_INTERNAL_H
#define RMGUI_UI_INTERNAL_H

#include <string.h>

#include "skin.h"
#include "target_font.h"
#include "ui_context.h"

static inline const rmgui_style_snapshot_t *rmgui__ui_theme(const rmgui_ui_t *ui)
{
    return ui != NULL && ui->theme != NULL ? ui->theme : rmgui_style_builtin();
}

static inline int rmgui__ui_scale(const rmgui_ui_t *ui)
{
    return ui != NULL && ui->scale_percent != 0 ? ui->scale_percent : 100;
}

static inline int rmgui__ui_font_px(const rmgui_ui_t *ui)
{
    return ui != NULL && ui->font_px != 0 ? ui->font_px : 17;
}

static inline int rmgui__ui_resolve(const rmgui_ui_t *ui, rmgui_style_class_t kind,
                                   rmgui_style_states_t states, rmgui_style_resolved_t *out)
{
    const rmgui_style_snapshot_t *theme = rmgui__ui_theme(ui);
    int px = rmgui__ui_font_px(ui), scale = rmgui__ui_scale(ui);
    if (ui != NULL && ui->skins != NULL)
        return rmgui_style_resolve_with_skins(theme, ui->skins, kind, states, px, scale, out);
    return rmgui_style_resolve(theme, kind, states, px, scale, out);
}

static inline int rmgui__ui_has_record_font(const rmgui_ui_t *ui)
{
    return ui != NULL && ui->target != NULL && ui->target->kind == RMGUI_TARGET_RECORD &&
           ui->font != NULL;
}

static inline int rmgui__ui_prepare_text(const rmgui_ui_t *ui, const char *text,
                                        size_t length, int device_px)
{
    if (ui == NULL || ui->target == NULL)
        return -1;
    if (!rmgui__ui_has_record_font(ui) || text == NULL || length == 0)
        return 0;
    return rmgui_font_prepare_to(ui->font, ui->target, text, length, device_px);
}

static inline int rmgui__ui_prepare_label(const rmgui_ui_t *ui, rmgui_style_class_t kind,
                                         rmgui_style_states_t states, const char *label)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL)
        return -1;
    if (!rmgui__ui_has_record_font(ui) || label == NULL || label[0] == '\0')
        return 0;
    /* Font metrics are independent of the skin. */
    if (rmgui_style_resolve(rmgui__ui_theme(ui), kind, states, rmgui__ui_font_px(ui),
                            rmgui__ui_scale(ui), &style) != 0)
        return -1;
    return rmgui_font_prepare_to(ui->font, ui->target, label, strlen(label), style.font_px);
}

#endif /* RMGUI_UI_INTERNAL_H */
