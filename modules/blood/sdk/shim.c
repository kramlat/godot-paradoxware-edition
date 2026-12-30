/* Forwards Blood's extern calls to the table the engine hands over at load. */
#include "shim.h"

static const GdbApi *api;

void gdb_set_api(uint64_t a) { api = (const GdbApi *)(uintptr_t)a; }

void gdb_print(const uint8_t *s, size_t n) { api->print(s, n); }
void gdb_error(const uint8_t *s, size_t n) { api->error(s, n); }
uint64_t gdb_get_node(uint64_t i, const uint8_t *p, size_t n) { return api->get_node(i, p, n); }

bool gdb_get_f64(uint64_t i, const uint8_t *s, size_t n, double *o) { return api->get_f64(i, s, n, o); }
bool gdb_set_f64(uint64_t i, const uint8_t *s, size_t n, double v) { return api->set_f64(i, s, n, v); }
bool gdb_get_i64(uint64_t i, const uint8_t *s, size_t n, int64_t *o) { return api->get_i64(i, s, n, o); }
bool gdb_set_i64(uint64_t i, const uint8_t *s, size_t n, int64_t v) { return api->set_i64(i, s, n, v); }
bool gdb_get_bool(uint64_t i, const uint8_t *s, size_t n, bool *o) { return api->get_bool(i, s, n, o); }
bool gdb_set_bool(uint64_t i, const uint8_t *s, size_t n, bool v) { return api->set_bool(i, s, n, v); }
bool gdb_get_vec2(uint64_t i, const uint8_t *s, size_t n, GdbVec2 *o) { return api->get_vec2(i, s, n, o); }
bool gdb_set_vec2(uint64_t i, const uint8_t *s, size_t n, const GdbVec2 *v) { return api->set_vec2(i, s, n, v); }
bool gdb_get_vec3(uint64_t i, const uint8_t *s, size_t n, GdbVec3 *o) { return api->get_vec3(i, s, n, o); }
bool gdb_set_vec3(uint64_t i, const uint8_t *s, size_t n, const GdbVec3 *v) { return api->set_vec3(i, s, n, v); }

uint64_t gdb_get_text(uint64_t i, const uint8_t *s, size_t n) { return api->get_text(i, s, n); }
uint64_t gdb_get_str(uint64_t i, const uint8_t *s, size_t n) { return api->get_str(i, s, n); }
uint64_t gdb_call(uint64_t i, const uint8_t *m, size_t n, const uint8_t *a, size_t an) { return api->call(i, m, n, a, an); }
void gdb_take_text(uint8_t *o, size_t cap) { api->take_text(o, cap); }

bool gdb_set_text(uint64_t i, const uint8_t *s, size_t n, const uint8_t *v, size_t vn) { return api->set_text(i, s, n, v, vn); }
bool gdb_set_str(uint64_t i, const uint8_t *s, size_t n, const uint8_t *v, size_t vn) { return api->set_str(i, s, n, v, vn); }
bool gdb_call_node(uint64_t i, const uint8_t *m, size_t n, uint64_t o) { return api->call_node(i, m, n, o); }

bool gdb_action_pressed(const uint8_t *s, size_t n) { return api->action_pressed(s, n); }
bool gdb_action_just_pressed(const uint8_t *s, size_t n) { return api->action_just_pressed(s, n); }
double gdb_action_strength(const uint8_t *s, size_t n) { return api->action_strength(s, n); }
