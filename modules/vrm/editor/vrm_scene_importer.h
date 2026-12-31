#pragma once

#include "vrm_import.h"

#include "editor/import/3d/resource_importer_scene.h"

// Hooks the VRM import into the glTF import of one file.
class VRMDocumentExtension : public GLTFDocumentExtension {
	GDCLASS(VRMDocumentExtension, GLTFDocumentExtension);

public:
	int head_hiding = VRM_HIDE_THIRD_PERSON_ONLY;
	int first_person_layers = 2;
	int third_person_layers = 4;
	bool failed = false;

	virtual Error import_preflight(Ref<GLTFState> p_state, const Vector<String> &p_extensions) override;
	virtual Vector<String> get_supported_extensions() override;
	virtual Error import_post_parse(Ref<GLTFState> p_state) override;
	virtual Error import_post(Ref<GLTFState> p_state, Node *p_node) override;
};

class EditorSceneFormatImporterVRM : public EditorSceneFormatImporter {
	GDCLASS(EditorSceneFormatImporterVRM, EditorSceneFormatImporter);

public:
	virtual void get_extensions(List<String> *r_extensions) const override;
	virtual Node *import_scene(const String &p_path, uint32_t p_flags, const HashMap<StringName, Variant> &p_options, List<String> *r_missing_deps, Error *r_err = nullptr) override;
	virtual void get_import_options(const String &p_path, List<ResourceImporter::ImportOption> *r_options) override;
};
