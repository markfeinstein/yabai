#ifndef SA_H
#define SA_H

extern unsigned char __src_osax_payload[];
extern unsigned int __src_osax_payload_len;
extern unsigned char __src_osax_loader[];
extern unsigned int __src_osax_loader_len;

int scripting_addition_load(void);
int scripting_addition_uninstall(void);

enum scripting_addition_runtime_status
{
    SA_RUNTIME_UNREACHABLE,
    SA_RUNTIME_CURRENT,
    SA_RUNTIME_OUTDATED,
    SA_RUNTIME_INCOMPLETE
};

enum scripting_addition_runtime_status scripting_addition_classify_runtime(
    bool reachable, const char *version, uint32_t attributes,
    long macos_major, long macos_minor);
enum scripting_addition_runtime_status scripting_addition_probe_runtime(void);

bool scripting_addition_create_space(uint64_t sid);
bool scripting_addition_destroy_space(uint64_t sid);
bool scripting_addition_focus_space(uint64_t sid);
bool scripting_addition_move_space_to_display(uint64_t src_sid, uint64_t dst_sid, uint64_t src_prev_sid, bool focus);
bool scripting_addition_move_space_after_space(uint64_t src_sid, uint64_t dst_sid, bool focus);
bool scripting_addition_move_window(uint32_t wid, int x, int y);
enum sa_opacity_result { SA_OPACITY_FAILED, SA_OPACITY_ACKNOWLEDGED, SA_OPACITY_REJECTED, SA_OPACITY_UNCONFIRMED };
bool scripting_addition_set_opacity(uint32_t wid, float opacity, float duration);
enum sa_opacity_result scripting_addition_set_opacity_until(uint32_t wid, float opacity, float duration,
                                                          uint64_t deadline);
bool scripting_addition_set_layer(uint32_t wid, int layer);
bool scripting_addition_set_sticky(uint32_t wid, bool sticky);
bool scripting_addition_set_shadow(uint32_t wid, bool shadow);
bool scripting_addition_focus_window(uint32_t wid);
bool scripting_addition_scale_window(uint32_t wid, float x, float y, float w, float h);
bool scripting_addition_swap_window_proxy_in(struct window_animation *animation_list, int animation_count);
bool scripting_addition_swap_window_proxy_out(struct window_animation *animation_list, int animation_count);
bool scripting_addition_order_window(uint32_t a_wid, int order, uint32_t b_wid);
bool scripting_addition_order_window_in(uint32_t *window_list, int window_count);
bool scripting_addition_move_window_list_to_space(uint64_t sid, uint32_t *window_list, int window_count);

#endif
