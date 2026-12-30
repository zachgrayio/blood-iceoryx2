// Adapter for the pinned 64-bit iceoryx2 C ABI. Only the native visitor can
// inspect a borrowed ID/name. The Blood callback needs no ambient FFI provider.
#include <stddef.h>
#include <stdint.h>

typedef int (*node_cb)(int, const void *, const char *, const void *, const void *, void *);
typedef int (*visitor)(int, uint64_t, uint64_t, uintptr_t, const uint8_t *, size_t, void *);
extern int iox2_node_list(int, const void *, node_cb, void *);
extern void iox2_unique_node_id_clone_from_ptr(void *, const void *, void **);
extern uint64_t iox2_unique_node_id_value_high(void **);
extern uint64_t iox2_unique_node_id_value_low(void **);
extern void iox2_unique_node_id_drop(void *);
extern const char *iox2_node_name_as_chars(const void *, size_t *);

struct scan {
    visitor visit;
    void *context;
    int failed;
};

static int visit_node(int state, const void *id, const char *exe, const void *name,
                      const void *config, void *context) {
    (void)exe;
    (void)config;
    struct scan *s = context;
    void *owned = NULL;
    if (id) iox2_unique_node_id_clone_from_ptr(NULL, id, &owned);
    if (!owned) {
        s->failed = 1;
        return 0; // stop enumeration
    }
    size_t len = 0;
    const char *text = name ? iox2_node_name_as_chars(name, &len) : NULL;
    if (!text || len > 128) { text = ""; len = 0; }
    uint64_t high = iox2_unique_node_id_value_high(&owned);
    uint64_t low = iox2_unique_node_id_value_low(&owned);
    if (!s->visit(state, high, low, (uintptr_t)owned, (const uint8_t *)text, len, s->context))
        iox2_unique_node_id_drop(owned);
    return 1; // continue
}

int blood_iox_list(int kind, const void *config, visitor visit, void *context) {
    struct scan s = {visit, context, 0};
    int result = iox2_node_list(kind, config, visit_node, &s);
    return s.failed ? -1 : result;
}
