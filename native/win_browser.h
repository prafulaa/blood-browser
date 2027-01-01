#ifndef BLOOD_WIN_BROWSER_H
#define BLOOD_WIN_BROWSER_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    BB_EV_NONE = 0,
    BB_EV_QUIT = 1,
    BB_EV_NAVIGATE = 2,
    BB_EV_BACK = 3,
    BB_EV_FORWARD = 4,
    BB_EV_RELOAD = 5,
    BB_EV_HOME = 6,
    BB_EV_NEW_TAB = 7,
    BB_EV_NEW_PRIVATE_TAB = 8,
    BB_EV_CLOSE_TAB = 9,
    BB_EV_SWITCH_TAB = 10,
    BB_EV_TOGGLE_BOOKMARK = 11,
    BB_EV_TOGGLE_DRAWER = 12,
    BB_EV_TOGGLE_ADDON = 13,
    BB_EV_TOGGLE_SETTING = 14,
    BB_EV_CLEAR_HISTORY = 15,
    BB_EV_FIND = 16,
    BB_EV_NEXT_TAB = 17,
    BB_EV_PREV_TAB = 18,
    BB_EV_DEVTOOLS = 19,
    BB_EV_PAGE_LOADED = 20,
    BB_EV_SUBRESOURCE_BLOCKED = 21,
};

#define BB_WIN_MIN 100
#define BB_WIN_MAX 101
#define BB_WIN_CLOSE 102

uint64_t blood_browser_init_window(const char* title, size_t title_len);
int32_t blood_browser_poll_event(uint64_t handle, int32_t* ev_type, int32_t* ev_idx, char* text_buf, int32_t text_cap, int32_t* text_len);
void blood_browser_begin_frame(
    uint64_t handle,
    int32_t is_dark,
    int32_t is_private,
    int32_t can_back,
    int32_t can_forward,
    int32_t is_bookmarked,
    uint64_t blocked_total,
    uint64_t addons_active,
    int32_t drawer_kind,
    uint64_t active_tab_id,
    const char* url, size_t url_len,
    const char* title, size_t title_len,
    const char* status, size_t status_len
);
void blood_browser_push_tab(uint64_t handle, uint64_t tab_id, int32_t idx, int32_t active, int32_t is_private, const char* title, size_t title_len);
void blood_browser_push_bookmark(uint64_t handle, int32_t idx, const char* title, size_t title_len, const char* url, size_t url_len);
void blood_browser_push_block(uint64_t handle, int32_t kind, const char* text, size_t text_len, const char* href, size_t href_len);
void blood_browser_push_drawer_item(uint64_t handle, int32_t idx, int32_t active, const char* title, size_t title_len, const char* sub, size_t sub_len, const char* action_id, size_t action_len);
void blood_browser_end_frame(uint64_t handle);
void blood_browser_close_tab_view(uint64_t handle, uint64_t tab_id);
void blood_browser_wv_back(uint64_t handle, uint64_t tab_id);
void blood_browser_wv_forward(uint64_t handle, uint64_t tab_id);
void blood_browser_wv_reload(uint64_t handle, uint64_t tab_id);
void blood_browser_close_window(uint64_t handle);

int32_t blood_browser_http_get(
    const char* url, size_t url_len,
    char* out_buf, int32_t out_cap,
    int32_t* out_len, int32_t* out_status
);

#ifdef __cplusplus
}
#endif

#endif
