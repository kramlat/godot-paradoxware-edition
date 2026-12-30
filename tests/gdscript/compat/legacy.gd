# Valid GDScript 4.8 that reuses every word this edition adds. It must behave the
# same here and in official Godot, with shadowing warnings turned into errors.
extends SceneTree

var checks := 0
var failures := 0


class Reader:
	var uint8 := 1
	var float32 := 2.5
	const int16 := 3
	signal uint32(value)
	enum int64 { ZERO, ONE }

	func int8(value := 4) -> int:
		return value

	func uint16() -> int:
		return int8() + int8(1)

	func read() -> Array:
		return [uint8, float32, int16, int64.ONE]


class Child extends Reader:
	func more() -> Array:
		return [int8(9), uint16(), uint8]


class Words:
	var struct := 1
	var union := 2
	var operator := 3
	var overload := 4
	var packed := 5
	var private := 6
	var public := 7
	var protected := 8

	func struct_copy() -> String:
		return "mine"

	func to_bytes() -> String:
		return "also mine"

	func call_it() -> String:
		return struct_copy() + " " + to_bytes()


func _init() -> void:
	var reader := Reader.new()
	check("members named like the new types", reader.read(), [1, 2.5, 3, 1])
	check("methods named like casts", reader.uint16(), 5)
	check("and in a subclass", Child.new().more(), [9, 5, 1])
	var words := Words.new()
	check("new words as names", [words.struct, words.union, words.operator, words.overload, words.packed, words.private, words.public, words.protected], [1, 2, 3, 4, 5, 6, 7, 8])
	check("methods named like the new built-ins", words.call_it(), "mine also mine")

	var uint8 := 10
	var float64 := 1.5
	check("locals named like casts", [uint8, float64], [10, 1.5])
	var int32 := func(x: int) -> int: return x * 2
	check("a local callable", int32.call(4), 8)

	var plain := RefCounted.new()
	var other := RefCounted.new()
	check("object equality", [plain == plain, plain == other, plain != other, plain == null, null == plain], [true, false, true, false, false])
	var gone: Object = Object.new()
	gone.free()
	check("a freed object compared with null", gone == null, true)

	var loose = 300
	var copy = loose
	copy = "anything"
	check("untyped variables hold anything", [loose, copy], [300, "anything"])

	print("%s: %d checks, %d failed" % ["FAIL" if failures else "PASS", checks, failures])
	quit(1 if failures else 0)


func check(what: String, got: Variant, want: Variant) -> void:
	checks += 1
	if got != want:
		failures += 1
		print("  FAIL %s: got %s, want %s" % [what, var_to_str(got), var_to_str(want)])
