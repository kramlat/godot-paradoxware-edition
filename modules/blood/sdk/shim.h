/* The engine functions a Blood script can reach. Shared between the engine
 * module (which fills the table) and the C shim built into each script library. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
	float x, y;
} GdbVec2;

typedef struct {
	float x, y, z;
} GdbVec3;

typedef struct {
	void (*print)(const uint8_t *s, size_t n);
	void (*error)(const uint8_t *s, size_t n);
	uint64_t (*get_node)(uint64_t id, const uint8_t *path, size_t n);

	bool (*get_f64)(uint64_t id, const uint8_t *name, size_t n, double *out);
	bool (*set_f64)(uint64_t id, const uint8_t *name, size_t n, double v);
	bool (*get_i64)(uint64_t id, const uint8_t *name, size_t n, int64_t *out);
	bool (*set_i64)(uint64_t id, const uint8_t *name, size_t n, int64_t v);
	bool (*get_bool)(uint64_t id, const uint8_t *name, size_t n, bool *out);
	bool (*set_bool)(uint64_t id, const uint8_t *name, size_t n, bool v);
	bool (*get_vec2)(uint64_t id, const uint8_t *name, size_t n, GdbVec2 *out);
	bool (*set_vec2)(uint64_t id, const uint8_t *name, size_t n, const GdbVec2 *v);
	bool (*get_vec3)(uint64_t id, const uint8_t *name, size_t n, GdbVec3 *out);
	bool (*set_vec3)(uint64_t id, const uint8_t *name, size_t n, const GdbVec3 *v);

	/* Text results are held by the engine; these return the length, and take_text copies it out. */
	uint64_t (*get_text)(uint64_t id, const uint8_t *name, size_t n);
	uint64_t (*get_str)(uint64_t id, const uint8_t *name, size_t n);
	uint64_t (*call)(uint64_t id, const uint8_t *method, size_t n, const uint8_t *args, size_t an);
	void (*take_text)(uint8_t *out, size_t cap);

	bool (*set_text)(uint64_t id, const uint8_t *name, size_t n, const uint8_t *v, size_t vn);
	bool (*set_str)(uint64_t id, const uint8_t *name, size_t n, const uint8_t *v, size_t vn);
	bool (*call_node)(uint64_t id, const uint8_t *method, size_t n, uint64_t other);

	bool (*action_pressed)(const uint8_t *name, size_t n);
	bool (*action_just_pressed)(const uint8_t *name, size_t n);
	double (*action_strength)(const uint8_t *name, size_t n);
} GdbApi;
