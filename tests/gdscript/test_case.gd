extends SceneTree
# Base for the language tests: run one with
#   godot --headless --path tests/gdscript --script res://<name>.gd

var checks := 0
var failures := 0


func _init() -> void:
	# A script error ends run() early, which then returns false.
	if not run():
		failures += 1
		print("  FAIL the tests stopped before the end")
	print("%s: %d checks, %d failed" % ["FAIL" if failures or not checks else "PASS", checks, failures])
	quit(1 if failures or not checks else 0)


func run() -> bool:
	return true


func check(what: String, got: Variant, want: Variant) -> void:
	checks += 1
	if typeof(got) != typeof(want) or got != want:
		failures += 1
		print("  FAIL %s: got %s, want %s" % [what, var_to_str(got), var_to_str(want)])


## True when GDScript++ source is rejected by the compiler. The errors it prints are expected.
func rejected(source: String) -> bool:
	var script := GDScriptPlus.new()
	script.source_code = "extends RefCounted\n" + source
	return script.reload() != OK


## The same for plain GDScript, as in a .gd file.
func rejected_by_gdscript(source: String) -> bool:
	var script := GDScript.new()
	script.source_code = "extends RefCounted\n" + source
	return script.reload() != OK
