def can_build(env, platform):
    # The editor compiles scripts with the Blood toolchain. Export templates only
    # load the library that the export compiled. The editor is Linux only.
    if env.editor_build:
        return platform == "linuxbsd"
    return platform in ["linuxbsd", "windows", "macos", "android"]


def configure(env):
    pass
