// The engine side of the table in sdk/shim.h.
#include "blood_runtime.h"

#include "core/input/input.h"
#include "core/object/object.h"
#include "core/string/print_string.h"
#include "core/variant/variant_parser.h"
#include "scene/main/node.h"

static String _s(const uint8_t *p, size_t n) {
	return String::utf8((const char *)p, (int)n);
}

static Object *_obj(uint64_t p_id) {
	return ObjectDB::get_instance(ObjectID(p_id));
}

static thread_local CharString held_text;

static uint64_t _hold(const String &p_text) {
	held_text = p_text.utf8();
	return held_text.length();
}

static String _to_text(const Variant &p_value) {
	// Objects have no useful text form, so hand back the id a script can use.
	if (p_value.get_type() == Variant::OBJECT) {
		Object *o = p_value;
		return o ? itos((uint64_t)o->get_instance_id()) : String("0");
	}
	String s;
	VariantWriter::write_to_string(p_value, s, false);
	return s;
}

static bool _from_text(const String &p_text, Variant &r_value) {
	VariantParser::StreamString stream;
	stream.s = p_text;
	String error;
	int line = 0;
	return VariantParser::parse(&stream, r_value, error, line) == OK;
}

static bool _get(uint64_t p_id, const uint8_t *p_name, size_t n, Variant &r_value) {
	Object *o = _obj(p_id);
	if (!o) {
		return false;
	}
	bool valid = false;
	r_value = o->get(_s(p_name, n), &valid);
	return valid;
}

static bool _set(uint64_t p_id, const uint8_t *p_name, size_t n, const Variant &p_value) {
	Object *o = _obj(p_id);
	if (!o) {
		return false;
	}
	bool valid = false;
	o->set(_s(p_name, n), p_value, &valid);
	return valid;
}

static void api_print(const uint8_t *s, size_t n) {
	print_line(_s(s, n));
}

static void api_error(const uint8_t *s, size_t n) {
	ERR_PRINT(_s(s, n));
}

static uint64_t api_get_node(uint64_t id, const uint8_t *path, size_t n) {
	Node *node = Object::cast_to<Node>(_obj(id));
	if (!node) {
		return 0;
	}
	Node *found = node->get_node_or_null(NodePath(_s(path, n)));
	return found ? (uint64_t)found->get_instance_id() : 0;
}

static bool api_get_f64(uint64_t id, const uint8_t *s, size_t n, double *o) {
	Variant v;
	if (!_get(id, s, n, v) || (v.get_type() != Variant::FLOAT && v.get_type() != Variant::INT)) {
		return false;
	}
	*o = v;
	return true;
}

static bool api_set_f64(uint64_t id, const uint8_t *s, size_t n, double v) {
	return _set(id, s, n, v);
}

static bool api_get_i64(uint64_t id, const uint8_t *s, size_t n, int64_t *o) {
	Variant v;
	if (!_get(id, s, n, v) || (v.get_type() != Variant::FLOAT && v.get_type() != Variant::INT)) {
		return false;
	}
	*o = v;
	return true;
}

static bool api_set_i64(uint64_t id, const uint8_t *s, size_t n, int64_t v) {
	return _set(id, s, n, v);
}

static bool api_get_bool(uint64_t id, const uint8_t *s, size_t n, bool *o) {
	Variant v;
	if (!_get(id, s, n, v) || v.get_type() != Variant::BOOL) {
		return false;
	}
	*o = v;
	return true;
}

static bool api_set_bool(uint64_t id, const uint8_t *s, size_t n, bool v) {
	return _set(id, s, n, v);
}

static bool api_get_vec2(uint64_t id, const uint8_t *s, size_t n, GdbVec2 *o) {
	Variant v;
	if (!_get(id, s, n, v) || (v.get_type() != Variant::VECTOR2 && v.get_type() != Variant::VECTOR2I)) {
		return false;
	}
	const Vector2 r = v;
	o->x = r.x;
	o->y = r.y;
	return true;
}

static bool api_set_vec2(uint64_t id, const uint8_t *s, size_t n, const GdbVec2 *v) {
	return _set(id, s, n, Vector2(v->x, v->y));
}

static bool api_get_vec3(uint64_t id, const uint8_t *s, size_t n, GdbVec3 *o) {
	Variant v;
	if (!_get(id, s, n, v) || (v.get_type() != Variant::VECTOR3 && v.get_type() != Variant::VECTOR3I)) {
		return false;
	}
	const Vector3 r = v;
	o->x = r.x;
	o->y = r.y;
	o->z = r.z;
	return true;
}

static bool api_set_vec3(uint64_t id, const uint8_t *s, size_t n, const GdbVec3 *v) {
	return _set(id, s, n, Vector3(v->x, v->y, v->z));
}

static uint64_t api_get_text(uint64_t id, const uint8_t *s, size_t n) {
	Variant v;
	return _get(id, s, n, v) ? _hold(_to_text(v)) : _hold(String());
}

static uint64_t api_get_str(uint64_t id, const uint8_t *s, size_t n) {
	Variant v;
	return _get(id, s, n, v) ? _hold(v.operator String()) : _hold(String());
}

static uint64_t api_call(uint64_t id, const uint8_t *m, size_t n, const uint8_t *a, size_t an) {
	Object *o = _obj(id);
	if (!o) {
		return _hold(String());
	}
	const String method = _s(m, n);
	Array args;
	if (an > 0) {
		Variant parsed;
		if (!_from_text(_s(a, an), parsed) || parsed.get_type() != Variant::ARRAY) {
			ERR_PRINT("Blood: call(\"" + method + "\") needs its arguments as an array, such as \"[1, 2]\".");
			return _hold(String());
		}
		args = parsed;
	}
	Vector<const Variant *> ptrs;
	for (int i = 0; i < args.size(); i++) {
		ptrs.push_back(&args[i]);
	}
	Callable::CallError ce;
	const Variant result = o->callp(method, (const Variant **)ptrs.ptr(), ptrs.size(), ce);
	if (ce.error != Callable::CallError::CALL_OK) {
		ERR_PRINT("Blood: could not call \"" + method + "\" on " + o->get_class() + " with those arguments.");
		return _hold(String());
	}
	return _hold(_to_text(result));
}

static void api_take_text(uint8_t *out, size_t cap) {
	const size_t len = MIN((size_t)held_text.length(), cap);
	if (len > 0) {
		memcpy(out, held_text.get_data(), len);
	}
}

static bool api_set_text(uint64_t id, const uint8_t *s, size_t n, const uint8_t *v, size_t vn) {
	Variant value;
	return _from_text(_s(v, vn), value) && _set(id, s, n, value);
}

static bool api_set_str(uint64_t id, const uint8_t *s, size_t n, const uint8_t *v, size_t vn) {
	return _set(id, s, n, _s(v, vn));
}

static bool api_call_node(uint64_t id, const uint8_t *m, size_t n, uint64_t other) {
	Object *o = _obj(id);
	Object *arg = _obj(other);
	if (!o || !arg) {
		return false;
	}
	const Variant value = arg;
	const Variant *ptr = &value;
	Callable::CallError ce;
	o->callp(_s(m, n), &ptr, 1, ce);
	return ce.error == Callable::CallError::CALL_OK;
}

static bool api_action_pressed(const uint8_t *s, size_t n) {
	return Input::get_singleton()->is_action_pressed(_s(s, n));
}

static bool api_action_just_pressed(const uint8_t *s, size_t n) {
	return Input::get_singleton()->is_action_just_pressed(_s(s, n));
}

static double api_action_strength(const uint8_t *s, size_t n) {
	return Input::get_singleton()->get_action_strength(_s(s, n));
}

const GdbApi *BloodRuntime::get_api() {
	static const GdbApi api = {
		api_print, api_error, api_get_node,
		api_get_f64, api_set_f64, api_get_i64, api_set_i64, api_get_bool, api_set_bool,
		api_get_vec2, api_set_vec2, api_get_vec3, api_set_vec3,
		api_get_text, api_get_str, api_call, api_take_text,
		api_set_text, api_set_str, api_call_node,
		api_action_pressed, api_action_just_pressed, api_action_strength
	};
	return &api;
}
