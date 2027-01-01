#pragma once

#include "editor/import/3d/resource_importer_scene.h"

// .vrma (VRMC_vrm_animation 1.0): humanoid motion, expressions and eye gaze.
// The result is a scene whose animations play on any VRM model imported here;
// import it as an Animation Library to add them to a model's AnimationPlayer.
class EditorSceneFormatImporterVRMA : public EditorSceneFormatImporter {
	GDCLASS(EditorSceneFormatImporterVRMA, EditorSceneFormatImporter);

public:
	virtual void get_extensions(List<String> *r_extensions) const override;
	virtual Node *import_scene(const String &p_path, uint32_t p_flags, const HashMap<StringName, Variant> &p_options, List<String> *r_missing_deps, Error *r_err = nullptr) override;
};
