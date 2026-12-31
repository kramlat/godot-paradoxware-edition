// A NoiseTexture2D turned into a shader by Godot, ParadoxWare Edition. The
// numbers of the noise are uniforms, so they can be changed or animated. What
// kind of noise it is stays constant: the GPU then compiles only what is used.
shader_type canvas_item;

#include "fastnoiselite.gdshaderinc"

// The size of the picture, in its own pixels.
uniform ivec2 pixels = ivec2(@width@, @height@);
// Off: the noise is also worked out between those pixels, for sharp scaling.
uniform bool snap = true;
// Moves through the noise, in pixels.
uniform vec2 scroll = vec2(0.0);

const int noise_type = @noise_type@;
uniform int noise_seed = @seed@;
uniform float frequency = @frequency@;
uniform vec3 noise_offset = vec3(@offset_x@, @offset_y@, @offset_z@);
const bool in_3d_space = @in_3d_space@;

const int fractal_type = @fractal_type@;
uniform int fractal_octaves = @fractal_octaves@;
uniform float fractal_lacunarity = @fractal_lacunarity@;
uniform float fractal_gain = @fractal_gain@;
uniform float fractal_weighted_strength = @fractal_weighted_strength@;
uniform float fractal_ping_pong_strength = @fractal_ping_pong_strength@;

const int cellular_distance_function = @cellular_distance_function@;
const int cellular_return_type = @cellular_return_type@;
uniform float cellular_jitter = @cellular_jitter@;

const bool domain_warp = @domain_warp@;
const int domain_warp_type = @domain_warp_type@;
uniform float domain_warp_amplitude = @domain_warp_amplitude@;
uniform float domain_warp_frequency = @domain_warp_frequency@;
const int domain_warp_fractal_type = @domain_warp_fractal_type@;
uniform int domain_warp_fractal_octaves = @domain_warp_fractal_octaves@;
uniform float domain_warp_fractal_lacunarity = @domain_warp_fractal_lacunarity@;
uniform float domain_warp_fractal_gain = @domain_warp_fractal_gain@;

// The noise values that become black and white.
uniform float value_low = @value_low@;
uniform float value_high = @value_high@;
uniform bool invert = @invert@;

// The colour ramp of the original, if it had one.
uniform bool use_ramp = false;
uniform sampler2D ramp : filter_linear, repeat_disable;

const bool seamless = @seamless@;
uniform float seamless_blend_skirt = @seamless_blend_skirt@;
const bool as_normal_map = @as_normal_map@;
uniform float bump_strength = @bump_strength@;

float noise_at(vec2 p) {
	fnl_state state = fnlCreateState(noise_seed);
	state.noise_type = noise_type;
	state.frequency = frequency;
	state.fractal_type = fractal_type;
	state.octaves = fractal_octaves;
	state.lacunarity = fractal_lacunarity;
	state.gain = fractal_gain;
	state.weighted_strength = fractal_weighted_strength;
	state.ping_pong_strength = fractal_ping_pong_strength;
	state.cellular_distance_func = cellular_distance_function;
	state.cellular_return_type = cellular_return_type;
	state.cellular_jitter_mod = cellular_jitter;

	fnl_state warp = fnlCreateState(noise_seed);
	warp.domain_warp_type = domain_warp_type;
	warp.domain_warp_amp = domain_warp_amplitude;
	warp.frequency = domain_warp_frequency;
	warp.fractal_type = domain_warp_fractal_type;
	warp.octaves = domain_warp_fractal_octaves;
	warp.lacunarity = domain_warp_fractal_lacunarity;
	warp.gain = domain_warp_fractal_gain;

	float x = p.x + noise_offset.x;
	float y = p.y + noise_offset.y;
	if (in_3d_space) {
		float z = noise_offset.z;
		if (domain_warp) {
			fnlDomainWarp3D(warp, x, y, z);
		}
		return fnlGetNoise3D(state, x, y, z);
	}
	if (domain_warp) {
		fnlDomainWarp2D(warp, x, y);
	}
	return fnlGetNoise2D(state, x, y);
}

int blend_levels(int under, int over, int alpha) {
	return ((alpha + 1) * over + (256 - alpha) * under) >> 8;
}

int seam_alpha(int into, int skirt) {
	return int(255.0 * (1.0 - smoothstep(0.1, 0.9, float(into) / float(skirt))));
}

// The grey level from 0 to 255 that Godot stores for the pixel at a place. To
// make noise tile, Godot takes a larger picture, swaps its quarters and blends
// the extra strip over the seams that leaves, so up to four places are needed.
int level_at(vec2 place) {
	vec2 from[4];
	from[0] = place + scroll;
	int count = 1;
	bool across = false;
	bool down = false;
	ivec2 alpha = ivec2(0);
	if (seamless) {
		ivec2 at = ((ivec2(floor(place + scroll)) % pixels) + pixels) % pixels;
		ivec2 skirt = max(ivec2(1), ivec2(vec2(pixels) * seamless_blend_skirt));
		ivec2 half = pixels / 2;
		ivec2 near = (at + half) % pixels;
		ivec2 far = (at + half) % (pixels + skirt);
		across = at.x >= half.x && at.x < half.x + skirt.x;
		down = at.y >= half.y && at.y < half.y + skirt.y;
		from[0] = vec2(near);
		if (across) {
			alpha.x = seam_alpha(at.x - half.x, skirt.x);
			from[count++] = vec2(float(far.x), float(near.y));
		}
		if (down) {
			alpha.y = seam_alpha(at.y - half.y, skirt.y);
			from[count++] = vec2(float(near.x), float(far.y));
		}
		if (across && down) {
			from[count++] = vec2(far);
		}
	}

	int level[4];
	float range = value_high - value_low;
	for (int i = 0; i < count; i++) {
		level[i] = range > 0.0 ? int(clamp((noise_at(from[i]) - value_low) / range * 255.0, 0.0, 255.0)) : 0;
		if (invert) {
			level[i] = 255 - level[i];
		}
	}

	if (across && down) {
		int top = blend_levels(level[2], level[3], alpha.x);
		int bottom = blend_levels(level[0], level[1], alpha.x);
		return blend_levels(bottom, top, alpha.y);
	}
	if (across) {
		return blend_levels(level[0], level[1], alpha.x);
	}
	if (down) {
		return blend_levels(level[0], level[1], alpha.y);
	}
	return level[0];
}

vec4 colour_of(int level, sampler2D colours) {
	if (use_ramp) {
		return texture(colours, vec2((float(level) + 0.5) / 256.0, 0.5));
	}
	return vec4(vec3(float(level) / 255.0), 1.0);
}

void fragment() {
	vec2 place = UV * vec2(pixels);
	place = snap || seamless || as_normal_map ? floor(place) : place - vec2(0.5);

	// A normal map also needs the heights to the right and below.
	float height[3];
	vec4 colour = vec4(0.0);
	int samples = as_normal_map ? 3 : 1;
	for (int i = 0; i < samples; i++) {
		vec2 here = place;
		if (i == 1) {
			here.x = float((int(here.x) + 1) % pixels.x);
		} else if (i == 2) {
			here.y = float((int(here.y) + 1) % pixels.y);
		}
		colour = colour_of(level_at(here), ramp);
		height[i] = colour.r;
	}

	if (as_normal_map) {
		vec3 normal = normalize(cross(vec3(1.0, 0.0, (height[1] - height[0]) * bump_strength), vec3(0.0, 1.0, (height[0] - height[2]) * bump_strength)));
		colour = vec4(floor(vec3(127.5) + normal * 127.5) / 255.0, 1.0);
	}
	COLOR = colour;
}
