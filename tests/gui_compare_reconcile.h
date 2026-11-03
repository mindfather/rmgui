#ifndef GUI_COMPARE_RECONCILE_H
#define GUI_COMPARE_RECONCILE_H

#include "gui_compare_record.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Internal record-consistency result, never native correctness or eligibility. */
typedef enum {
    GUI_RECONCILE_OK, GUI_RECONCILE_CONSISTENT, GUI_RECONCILE_ARGUMENT,
    GUI_RECONCILE_SEQUENCE, GUI_RECONCILE_CODEC, GUI_RECONCILE_CAPACITY,
    GUI_RECONCILE_REFERENCE, GUI_RECONCILE_IDENTITY, GUI_RECONCILE_CLOCK,
    GUI_RECONCILE_ASSOCIATION, GUI_RECONCILE_ACCOUNTING,
    GUI_RECONCILE_FAILURE_EVIDENCE, GUI_RECONCILE_INCOMPLETE
} gui_reconcile_code;
/** Complete source inventory and explicit failed-process retention are distinct. */
typedef enum {
    GUI_RECONCILE_UNFINISHED, GUI_RECONCILE_COMPLETE_SOURCE_RECORDS,
    GUI_RECONCILE_RETAINED_FAILED_PROCESS
} gui_reconcile_closure;
/** First rejection is sticky until begin. row is one-based; related_id is a
 * referenced identity when applicable. codec preserves the decoder diagnostic. */
typedef struct {
    gui_reconcile_code code;
    gui_reconcile_closure closure;
    gui_record_family family;
    uint16_t row, related_id;
    gui_record_result codec;
} gui_reconcile_result;
/** Streaming callback join; implementation-private fields. */
typedef struct {
    gui_record_o64 earliest_receipt;
    uint16_t matched_count;
} gui_reconcile_receipts;
/** Implementation-private bounded stream controls; no native observations. */
typedef struct {
    gui_reconcile_result result;
    size_t bytes, file_bytes;
    uint16_t counts[8], planned_events, scheduled_checkpoints, planned_epochs;
    uint16_t prefix, checkpoint_prefix;
    gui_record_o64 prefix_application;
    uint8_t next_file, open, finished, failed, reserve_seen;
    uint8_t cohort, scene, dpr;
} gui_reconcile_control;
/** Fixed caller-owned storage, at most 2MiB including padding. Fields are private
 * by contract. One serialized owner; independent instances are reentrant. begin
 * initializes controls, not unread retained arrays. No allocation or I/O. */
typedef struct {
    gui_record_e events[2048];
    gui_record_f frames[8192];
    gui_record_c checkpoints[128];
    gui_record_p epochs[5];
    gui_record_m metadata[84];
    gui_record_l errors[64];
    gui_record_v environment[128];
    gui_reconcile_receipts receipts[2048];
    gui_record decoded;
    char payload[995];
    unsigned char string[160];
    gui_reconcile_control control;
} gui_reconcile_storage;

/** Start/restart one dataset in valid disjoint caller storage. Returns OK or
 * ARGUMENT for null; does not inspect previous contents or clear unread arrays. */
gui_reconcile_result gui_reconcile_begin(gui_reconcile_storage *storage);
/** Open exactly one family in M,E,A,F,C,P,L,V order, including empty files.
 * Requires begin. Wrong order/repetition rejects stickily. */
gui_reconcile_result gui_reconcile_file_begin(gui_reconcile_storage *storage,
    gui_record_family family);
/** Borrow one complete LF-terminated row for this call only. Requires open file;
 * disjoint nonnull row/storage. Codec, bounds and cross-row errors are sticky. */
gui_reconcile_result gui_reconcile_row(gui_reconcile_storage *storage,
    const char *row, size_t length);
/** Close the open family; checks completed joins and mandatory inventory. */
gui_reconcile_result gui_reconcile_file_end(gui_reconcile_storage *storage);
/** Close the dataset after all eight file ends. Only this returns CONSISTENT;
 * closure distinguishes complete source records from a retained failed process.
 * Hash/source truth, physical inventory, native correctness and eligibility are
 * external. Repeated finish and any later stream operation reject stickily. */
gui_reconcile_result gui_reconcile_finish(gui_reconcile_storage *storage);

#ifdef __cplusplus
}
#endif
#endif
