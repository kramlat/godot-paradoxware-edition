# GDScript++

GDScript++ is the fourth scripting language of the ParadoxWare Edition, beside
GDScript, C# and Blood. It is for when GDScript is what you want to write but
plain GDScript will not cut it: GDScript with number sizes, access levels,
overloading, operator functions, structs and unions added.

## Using it

GDScript++ lives in **`.gdp` files**. In **Create Script** choose the language
**GDScript++**. The editor marks these files with a gear over `++`.

Every GDScript script is also valid GDScript++, so to upgrade a script, rename it
from `.gd` to `.gdp`. Renaming in the FileSystem dock updates the scenes that use
it; change `preload()`, `load()` and `extends` paths yourself.

## Existing projects

- **`.gd` files need no changes.** They are read exactly as official Godot reads
  them: none of the additions on this page exist in them.
- The two kinds of script use each other freely. A `.gdp` class can extend a
  `.gd` class, and `.gd` code can create, extend and call a `.gdp` class.
- The add-on (GDExtension) API has everything official 4.8 has, unchanged.

**`.gdp` scripts only run on this edition.** Official Godot does not open them,
and games exported with the official export templates cannot load them. Export with
[this edition's templates](../README.md#export-templates). A GDScript++ script
cannot be built into a scene, because it is the file name that makes it GDScript++.

Already in Godot, and unchanged: `enum`, `static`, `const`, virtual methods (every
method can be overridden, and `@abstract` declares one without a body) and packed
arrays such as `PackedByteArray`.

## Number types

`int8` `int16` `int32` `int64` `uint8` `uint16` `uint32` `uint64` `float32`
`float64`

```gdscript
var health: uint8 = 250
health += 10                  # 4: wraps as in C
var mix: uint32 = 2166136261
mix = (mix ^ 97) * 16777619   # stays in 32 bits
print(int8(200))              # -56: the type names are also casts
```

- The size applies when a value is stored in a variable, member, constant,
  parameter or return value declared with it. Arithmetic in between is ordinary
  64-bit arithmetic.
- `var b := health` keeps the type. `var b = health` is untyped.
- `uint64` keeps all 64 bits, but values from 2^63 up compare and print as
  negative.
- Typed arrays and dictionaries cannot hold these types. Use `int` or `float`,
  or a packed array.
- `@export` of a sized integer limits the Inspector to its range.

## Access levels

`@public` (the default), `@protected` and `@private`, on variables, constants,
signals, functions, enums and inner classes.

```gdscript
class Account:
	@private var balance := 0
	@protected var owner_name := ""

	@private func _init() -> void:   # only Account can call Account.new()
		pass
```

Private members belong to the code of their class, inner classes included.
Protected members are also open to subclasses. This is checked when scripts are
compiled: `get()`, `call()` and access through untyped variables are not
restricted.

## Overloading

Functions in one class may share a name when their parameter types differ.

```gdscript
func show(value: int) -> String: ...
func show(value: String) -> String: ...
func _init() -> void: ...
func _init(x: int, y: int) -> void: ...
```

- The call runs the signature that fits the arguments best. With untyped
  arguments this is decided while the game runs.
- Integer sizes do not tell signatures apart: `f(int8)` and `f(uint8)` are the
  same.
- A subclass method with an inherited name overrides it, and must be compatible
  as before. Mark it `@overload` to add a new signature instead.

## Operators

```gdscript
func operator+(other: Vec) -> Vec: ...
func operator-() -> Vec: ...           # unary minus
func operator*(factor: float) -> Vec: ...
```

`+ - * / % ** == != < <= > >= << >> & | ^ ~`, plus unary `+ -`. `+=` and the other
compound forms follow from them.

- The left operand's function is called.
- Without their own functions, `!=` is the opposite of `==`, and `a > b` and
  `a >= b` ask `b < a` and `b <= a`.
- `and`, `or`, `not`, `in` and `[]` cannot be overloaded.
- `Array.find()`, dictionary keys and `sort()` do not use operator functions.

## Structs

```gdscript
struct Point:
	var x: int
	var y: int

var a := Point.new(1, 2)   # fields in order, all optional
var b := a                 # a copy
b.x = 10                   # a.x is still 1
print(a == b, a)           # false Point(x: 1, y: 2)
```

- A struct is copied when it is stored in something declared with its type:
  variables, members, parameters, return values and elements of typed arrays.
- A declared struct variable without a value is a new struct, not `null`.
- `var c = a` (untyped) shares the same struct. So do `append()` and array
  literals.
- `==` compares the fields.
- Arrays and dictionaries inside a struct are shared by its copies.
- Structs may have methods, operators and their own `_init()`. They cannot
  extend, or be extended.

## Packed structs and unions

```gdscript
@packed struct Channels:
	var r: uint8
	var g: uint8
	var b: uint8
	var a: uint8

union Color32:
	var value: uint32
	var channels: Channels

var c := Color32.new()
c.value = 0x11223344
print(c.channels.r)        # 68 (0x44)
```

- A `@packed struct` stores its fields one after another, little-endian, with no
  padding. A `union` stores them all at the same place.
- Fields are number types (`int` and `float` take 8 bytes), packed structs or
  unions. Union fields cannot have initial values or setters.
- Both have `to_bytes()`, `from_bytes(bytes, offset = 0)` and `byte_size()`,
  which suit file formats and network messages.
