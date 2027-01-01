#include "register_types.h"

#include "vrm_constraints_3d.h"
#include "vrm_expressions_node.h"
#include "vrm_look_at_3d.h"
#include "vrm_spring_bones_3d.h"

#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/mtoon_shader.h"
#include "editor/vrm_animation_importer.h"
#include "editor/vrm_exporter.h"
#include "editor/vrm_scene_importer.h"

#include "editor/editor_node.h"
#include "editor/inspector/editor_resource_picker.h"

static void _editor_init() {
	Ref<EditorSceneFormatImporterVRM> importer;
	importer.instantiate();
	ResourceImporterScene::add_scene_importer(importer);

	Ref<EditorSceneFormatImporterVRMA> animation_importer;
	animation_importer.instantiate();
	ResourceImporterScene::add_scene_importer(animation_importer);

	Ref<MToonConversionPlugin> conversion;
	conversion.instantiate();
	EditorNode::get_singleton()->add_resource_conversion_plugin(conversion);
	EditorResourcePicker::add_material_preset("MToon Material", MToon::create_default);
}
#endif // TOOLS_ENABLED

void initialize_vrm_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(VRMSpringJoint);
		GDREGISTER_CLASS(VRMSpringCollider);
		GDREGISTER_CLASS(VRMSpringColliderGroup);
		GDREGISTER_CLASS(VRMSpring);
		GDREGISTER_CLASS(VRMSpringBones3D);
		GDREGISTER_CLASS(VRMConstraint);
		GDREGISTER_CLASS(VRMConstraints3D);
		GDREGISTER_CLASS(VRMExpressions);
		GDREGISTER_CLASS(VRMLookAt3D);
	}
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_CLASS(VRMDocumentExtension);
		GDREGISTER_CLASS(EditorSceneFormatImporterVRM);
		GDREGISTER_CLASS(EditorSceneFormatImporterVRMA);
		GDREGISTER_CLASS(MToonConversionPlugin);
		vrm_register_export_classes();
		// Before the editor exists: plugins added later are not created.
		EditorPlugins::add_by_type<VRMExportPlugin>();
		EditorNode::add_init_callback(_editor_init);
	}
#endif // TOOLS_ENABLED
}

void uninitialize_vrm_module(ModuleInitializationLevel p_level) {
}
