/* SPDX-License-Identifier: MIT */
#ifndef RUBRAGET_RG_QUEUE_H
#define RUBRAGET_RG_QUEUE_H

#include "proven/allocator.h"
#include "proven/error.h"
#include "proven/u8str.h"

#define RG_QUEUE_HEADER "# rubraget queue 1"

typedef enum {
    RG_TASK_PENDING = 0,
    RG_TASK_RUNNING,
    RG_TASK_ASK_HTTP,
    RG_TASK_DONE,
    RG_TASK_FAILED,
    RG_TASK_CANCELED,
} rg_task_state_t;

typedef struct {
    proven_u64 id;
    rg_task_state_t state;
    bool selected;
    bool checksum_mismatch;
    bool auto_install;
    unsigned retry_count;
    proven_u64 bytes_done;
    proven_i64 total_bytes;     /* -1 when unknown */
    proven_u8str_t url;
    proven_u8str_t filename;
    proven_u8str_t dest_path;
    proven_u8str_t part_path;
    proven_u8str_t expected_checksum;
    proven_u8str_t validator;
    proven_u8str_t allowed_http_origin;
    proven_u8str_t error_msg;
} rg_queue_item_t;

typedef struct {
    rg_queue_item_t *items;
    proven_size_t count;
    proven_size_t cap;
    proven_u64 next_id;
} rg_queue_t;

void rg_queue_item_init(rg_queue_item_t *item);
void rg_queue_item_destroy(proven_allocator_t alloc, rg_queue_item_t *item);

void rg_queue_init(rg_queue_t *q);
void rg_queue_destroy(proven_allocator_t alloc, rg_queue_t *q);

/** @brief Enqueue a new download item (assigned a sequential id and RG_TASK_PENDING). */
[[nodiscard]] proven_err_t rg_queue_enqueue(
    proven_allocator_t alloc,
    rg_queue_t *q,
    proven_u8str_view_t url,
    proven_u8str_view_t filename,
    proven_u8str_view_t dest_path,
    proven_u8str_view_t expected_checksum,
    bool auto_install,
    proven_u64 *out_id);

/** @brief Return next RG_TASK_PENDING item, or nullptr if any item is currently RG_TASK_RUNNING. */
[[nodiscard]] rg_queue_item_t *rg_queue_next_pending(rg_queue_t *q);

/** @brief Remove item at index `idx` and free its strings. */
[[nodiscard]] proven_err_t rg_queue_remove_at(
    proven_allocator_t alloc,
    rg_queue_t *q,
    proven_size_t idx);

/** @brief Remove all items with `selected == true`. Returns number removed. */
proven_size_t rg_queue_remove_selected(proven_allocator_t alloc, rg_queue_t *q);

/** @brief Serialize queue items to INI/TOML text. */
[[nodiscard]] proven_err_t rg_queue_serialize(
    const rg_queue_t *q,
    proven_allocator_t alloc,
    proven_u8str_t *out);

/** @brief Parse persisted queue; any item saved as RUNNING becomes FAILED (interrupted). */
[[nodiscard]] proven_err_t rg_queue_parse(
    proven_u8str_view_t text,
    proven_allocator_t alloc,
    rg_queue_t *out);

#endif /* RUBRAGET_RG_QUEUE_H */
