extends "res://test_case.gd"
# The additions belong to .gdp files. This is a .gd file, so to it they do not exist.

const Shapes := preload("res://lib/shapes.gdp")


func run() -> bool:
	var additions := {
		"sized type": "var x: int8",
		"sized cast": "func f(): return uint8(1)",
		"struct_copy()": "func f(): return struct_copy(1)",
		"struct": "struct P:\n\tvar x: int",
		"union": "union U:\n\tvar x: int",
		"packed struct": "@packed struct P:\n\tvar x: int8",
		"@public": "@public var x := 1",
		"@protected": "@protected var x := 1",
		"@private": "@private var x := 1",
		"overloading": "func f(a: int): pass\nfunc f(a: String): pass",
		"@overload": "func f(): pass\n@overload func f(a): pass",
		"operator function": "func operator+(other): return other",
	}
	for feature: String in additions:
		var source: String = additions[feature]
		check("%s in GDScript++" % feature, rejected(source), false)
		check("%s in GDScript" % feature, rejected_by_gdscript(source), true)

	var plus: Script = load("res://lib/shapes.gdp")
	var plain: Script = load("res://test_case.gd")
	check("class of a .gdp script", plus.get_class(), "GDScriptPlus")
	check("class of a .gd script", plain.get_class(), "GDScript")
	check("a .gdp script is a GDScript", plus is GDScript, true)
	var plus_extensions := ResourceSaver.get_recognized_extensions(plus)
	check(".gdp saves as .gdp, never as .gd", ["gdp" in plus_extensions, "gd" in plus_extensions], [true, false])
	check(".gd can be saved", "gd" in ResourceSaver.get_recognized_extensions(plain), true)

	# Plain GDScript may use what a .gdp file declares.
	var shapes := Shapes.new()
	check("sized member from GDScript", [shapes.get("level"), Shapes.half(258)], [0, 1])
	check("overloads from GDScript", [shapes.name_of(1), shapes.name_of("a")], ["int", "string"])
	var sum: Variant = Shapes.Point.new(1, 2) + Shapes.Point.new(3, 4)
	check("operator from GDScript", sum.x, 4)
	return true
