// Turns a NoiseTexture2D, which only keeps settings, into a picture to paint on
// or into a shader that works out the same noise on the GPU.
#pragma once

#include "editor/inspector/editor_inspector.h"
#include "modules/noise/noise_texture_2d.h"

// Writes a shader at p_path, the noise library it includes beside it, and a
// material that uses them. On failure r_message says why.
Error paint_noise_to_shader(const Ref<NoiseTexture2D> &p_texture, const String &p_path, String &r_message);

// The two buttons at the top of a NoiseTexture2D in the inspector.
class PaintNoiseInspector : public EditorInspectorPlugin {
	GDCLASS(PaintNoiseInspector, EditorInspectorPlugin);

	Callable picture_callback;
	Callable shader_callback;

	void _to_picture(const Ref<NoiseTexture2D> &p_texture);
	void _to_shader(const Ref<NoiseTexture2D> &p_texture);

protected:
	static void _bind_methods() {}

public:
	void set_callbacks(const Callable &p_picture, const Callable &p_shader);
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
};
