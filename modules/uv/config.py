def can_build(env, platform):
    # An editor tool: nothing here is needed by a running game.
    return env.editor_build and not env["disable_3d"]


def configure(env):
    pass
