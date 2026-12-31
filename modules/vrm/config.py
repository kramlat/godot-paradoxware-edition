def can_build(env, platform):
    # The spring bones run in games, so this is not editor only; the importer
    # in editor/ is.
    env.module_add_dependencies("vrm", ["gltf"])
    return not env["disable_3d"]


def configure(env):
    pass
