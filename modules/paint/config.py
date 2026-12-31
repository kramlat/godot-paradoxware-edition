def can_build(env, platform):
    # An image editor inside the Godot editor; nothing of it goes into games.
    env.module_add_dependencies("paint", ["zip", "noise"])
    return env.editor_build


def configure(env):
    pass
