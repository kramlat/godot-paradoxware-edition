def can_build(env, platform):
    # Scripts are compiled with the Blood toolchain at run time, so this is an
    # editor build feature on Linux for now; export templates come later.
    return env.editor_build and platform == "linuxbsd"


def configure(env):
    pass
