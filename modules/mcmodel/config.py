def can_build(env, platform):
    # The loader runs in games too, for mods; the FileSystem menu is editor only.
    return not env["disable_3d"]


def configure(env):
    pass
