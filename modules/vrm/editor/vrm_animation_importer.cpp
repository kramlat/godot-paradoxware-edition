#include "vrm_animation_importer.h"

#include "../vrm_expressions_node.h"
#include "../vrm_look_at_3d.h"

#include "modules/gltf/gltf_document.h"
#include "modules/gltf/structures/gltf_animation.h"
#include "modules/gltf/structures/gltf_node.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/resources/skeleton_profile.h"

// The value of a glTF channel at a time.
template <typename T>
static T _sample(const GLTFAnimation::Channel<T> &p_channel, double p_time) {
	const bool cubic = p_channel.interpolation == GLTFAnimation::INTERP_CUBIC_SPLINE;
	// Cubic splines hold an in tangent, the value and an out tangent per key.
	const int stride = cubic ? 3 : 1;
	const int middle = cubic ? 1 : 0;
	int before = 0;
	while (before + 1 < p_channel.times.size() && p_channel.times[before + 1] <= p_time) {
		before++;
	}
	const T from = p_channel.values[before * stride + middle];
	if (before + 1 >= p_channel.times.size() || p_time <= p_channel.times[before] || p_channel.interpolation == GLTFAnimation::INTERP_STEP) {
		return from;
	}
	const T to = p_channel.values[(before + 1) * stride + middle];
	const double span = p_channel.times[before + 1] - p_channel.times[before];
	const float t = (p_time - p_channel.times[before]) / span;
	if constexpr (std::is_same_v<T, Quaternion>) {
		return from.normalized().slerp(to.normalized(), t);
	} else {
		return from.lerp(to, t);
	}
}

// The times to key: the file's own, or for splines a steady 30 a second.
template <typename T>
static Vector<double> _times(const GLTFAnimation::Channel<T> &p_channel) {
	if (p_channel.interpolation != GLTFAnimation::INTERP_CUBIC_SPLINE || p_channel.times.size() < 2) {
		return p_channel.times;
	}
	Vector<double> times;
	const double end = p_channel.times[p_channel.times.size() - 1];
	for (double time = p_channel.times[0]; time < end; time += 1.0 / 30.0) {
		times.push_back(time);
	}
	times.push_back(end);
	return times;
}

struct VRMAnimationSource {
	Vector<Ref<GLTFNode>> nodes;
	Vector<Transform3D> world;
	HashMap<int, int> human; // Node to profile bone.
	HashMap<String, int> expressions; // Name to node.
	int look_at = -1;

	Transform3D world_of(int p_node) const {
		Transform3D transform;
		for (int node = p_node, steps = 0; node >= 0 && node < nodes.size() && steps <= nodes.size(); node = nodes[node]->get_parent(), steps++) {
			transform = nodes[node]->get_xform() * transform;
		}
		return transform;
	}
};

static int _interpolation(GLTFAnimation::Interpolation p_from) {
	return p_from == GLTFAnimation::INTERP_STEP ? Animation::INTERPOLATION_NEAREST : Animation::INTERPOLATION_LINEAR;
}

static int _track(const Ref<Animation> &p_animation, Animation::TrackType p_type, const String &p_path, GLTFAnimation::Interpolation p_interpolation) {
	const int track = p_animation->add_track(p_type);
	p_animation->track_set_path(track, NodePath(p_path));
	p_animation->track_set_interpolation_type(track, Animation::InterpolationType(_interpolation(p_interpolation)));
	return track;
}

static String _profile_name(const String &p_vrm_name) {
	return p_vrm_name.left(1).to_upper() + p_vrm_name.substr(1);
}

void EditorSceneFormatImporterVRMA::get_extensions(List<String> *r_extensions) const {
	r_extensions->push_back("vrma");
}

Node *EditorSceneFormatImporterVRMA::import_scene(const String &p_path, uint32_t p_flags, const HashMap<StringName, Variant> &p_options, List<String> *r_missing_deps, Error *r_err) {
	const auto fail = [&](Error p_error) -> Node * {
		if (r_err) {
			*r_err = p_error;
		}
		return nullptr;
	};

	Ref<GLTFDocument> document;
	document.instantiate();
	Ref<GLTFState> state;
	state.instantiate();
	const Error err = document->append_from_file(p_path, state, p_flags);
	if (err != OK) {
		return fail(err);
	}

	const Dictionary extensions = state->get_json().get("extensions", Dictionary());
	const Dictionary data = extensions.get("VRMC_vrm_animation", Dictionary());
	ERR_FAIL_COND_V_MSG(data.is_empty(), fail(ERR_INVALID_DATA), "VRMA: the file has no VRMC_vrm_animation.");

	Ref<SkeletonProfileHumanoid> profile;
	profile.instantiate();

	VRMAnimationSource source;
	source.nodes = state->get_nodes();
	for (int i = 0; i < source.nodes.size(); i++) {
		source.world.push_back(source.world_of(i));
	}

	const Dictionary humanoid = data.get("humanoid", Dictionary());
	const Dictionary bones = humanoid.get("humanBones", Dictionary());
	for (const KeyValue<Variant, Variant> &E : bones) {
		const int node = Dictionary(E.value).get("node", -1);
		const int bone = profile->find_bone(_profile_name(E.key));
		if (node >= 0 && node < source.nodes.size() && bone >= 0) {
			source.human.insert(node, bone);
		}
	}
	const Dictionary expression_data = data.get("expressions", Dictionary());
	for (const char *group : { "preset", "custom" }) {
		const Dictionary entries = expression_data.get(group, Dictionary());
		for (const KeyValue<Variant, Variant> &E : entries) {
			const int node = Dictionary(E.value).get("node", -1);
			if (node >= 0 && node < source.nodes.size()) {
				source.expressions.insert(E.key, node);
			}
		}
	}
	const Dictionary look_data = data.get("lookAt", Dictionary());
	source.look_at = look_data.get("node", -1);

	// The rest orientation each profile bone has on a retargeted skeleton.
	Vector<Basis> reference;
	reference.resize(profile->get_bone_size());
	Vector<bool> known;
	known.resize_initialized(profile->get_bone_size());
	for (int pass = 0; pass < profile->get_bone_size(); pass++) {
		for (int i = 0; i < profile->get_bone_size(); i++) {
			const int parent = profile->find_bone(profile->get_bone_parent(i));
			if (!known[i] && (parent < 0 || known[parent])) {
				reference.write[i] = (parent < 0 ? Basis() : reference[parent]) * profile->get_reference_pose(i).basis;
				known.write[i] = true;
			}
		}
	}

	Node3D *root = memnew(Node3D);
	root->set_name("VRMAnimation");
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->set_name("GeneralSkeleton");
	root->add_child(skeleton);
	skeleton->set_owner(root);
	skeleton->set_unique_name_in_owner(true);

	// The humanoid as a skeleton of its own, for previewing. The profile lists
	// parents before children.
	skeleton->add_bone("Root");
	Vector<Transform3D> rests = { Transform3D() };
	HashMap<int, int> node_of_profile;
	for (const KeyValue<int, int> &E : source.human) {
		node_of_profile.insert(E.value, E.key);
	}
	real_t height = 1.0;
	for (int i = 0; i < profile->get_bone_size(); i++) {
		const int *node = node_of_profile.getptr(i);
		if (!node) {
			continue;
		}
		int parent = 0;
		for (int up = profile->find_bone(profile->get_bone_parent(i)); up >= 0; up = profile->find_bone(profile->get_bone_parent(up))) {
			const int found = skeleton->find_bone(profile->get_bone_name(up));
			if (found >= 0) {
				parent = found;
				break;
			}
		}
		const Transform3D global(reference[i], source.world[*node].origin);
		const int bone = skeleton->add_bone(profile->get_bone_name(i));
		skeleton->set_bone_parent(bone, parent);
		skeleton->set_bone_rest(bone, rests[parent].affine_inverse() * global);
		rests.push_back(global);
		if (profile->get_bone_name(i) == StringName("Hips") && Math::abs(global.origin.y) > 0.0001) {
			height = Math::abs(global.origin.y);
		}
	}
	skeleton->reset_bone_poses();
	skeleton->set_motion_scale(height);

	VRMLookAt3D *look_at = memnew(VRMLookAt3D);
	look_at->set_name("VRMLookAt");
	skeleton->add_child(look_at);
	look_at->set_owner(root);
	look_at->set_unique_name_in_owner(true);

	VRMExpressions *expressions = memnew(VRMExpressions);
	expressions->set_name("VRMExpressions");
	root->add_child(expressions);
	expressions->set_owner(root);
	expressions->set_unique_name_in_owner(true);
	expressions->set_animation_player(NodePath());

	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("AnimationPlayer");
	root->add_child(player);
	player->set_owner(root);
	Ref<AnimationLibrary> library;
	library.instantiate();

	const Vector<Ref<GLTFAnimation>> &animations = state->get_animations();
	for (int a = 0; a < animations.size(); a++) {
		Ref<GLTFAnimation> from = animations[a];
		Ref<Animation> animation;
		animation.instantiate();
		double length = 0.0;
		const auto reach = [&](const Vector<double> &p_times) {
			if (!p_times.is_empty()) {
				length = MAX(length, p_times[p_times.size() - 1]);
			}
		};

		for (const KeyValue<int, GLTFAnimation::NodeTrack> &E : from->get_node_tracks()) {
			const int node = E.key;
			if (node < 0 || node >= source.nodes.size()) {
				continue;
			}
			const int parent = source.nodes[node]->get_parent();
			const int *bone = source.human.getptr(node);
			if (bone) {
				const String path = "%GeneralSkeleton:" + String(profile->get_bone_name(*bone));
				const auto &rotation = E.value.rotation_track;
				if (!rotation.times.is_empty()) {
					// Out of the source's bone axes into the model's, then into
					// the retargeted bone's.
					const Quaternion world = source.world[node].basis.get_rotation_quaternion();
					const Quaternion local = source.nodes[node]->get_xform().basis.get_rotation_quaternion();
					const int up = profile->find_bone(profile->get_bone_parent(*bone));
					const Quaternion above = up < 0 ? Quaternion() : reference[up].get_rotation_quaternion();
					const Quaternion own = reference[*bone].get_rotation_quaternion();
					const int track = _track(animation, Animation::TYPE_ROTATION_3D, path, rotation.interpolation);
					const Vector<double> times = _times(rotation);
					for (const double time : times) {
						const Quaternion posed = _sample(rotation, time).normalized();
						const Quaternion normal = world * local.inverse() * posed * world.inverse();
						animation->rotation_track_insert_key(track, time, (above.inverse() * normal * own).normalized());
					}
					reach(times);
				}
				const auto &position = E.value.position_track;
				if (!position.times.is_empty() && profile->get_bone_name(*bone) == StringName("Hips")) {
					const Transform3D to_model = parent < 0 ? Transform3D() : source.world[parent];
					const int track = _track(animation, Animation::TYPE_POSITION_3D, path, position.interpolation);
					const Vector<double> times = _times(position);
					for (const double time : times) {
						// Godot scales this by the playing skeleton's hip height.
						animation->position_track_insert_key(track, time, to_model.xform(_sample(position, time)) / height);
					}
					reach(times);
				}
			}

			const auto &moved = E.value.position_track;
			for (const KeyValue<String, int> &expression : source.expressions) {
				if (expression.value != node || moved.times.is_empty()) {
					continue;
				}
				// The weight is how far along X the node is.
				const int track = _track(animation, Animation::TYPE_VALUE, "%VRMExpressions:expressions/" + expression.key, moved.interpolation);
				const Vector<double> times = _times(moved);
				for (const double time : times) {
					animation->track_insert_key(track, time, CLAMP(_sample(moved, time).x, 0.0f, 1.0f));
				}
				reach(times);
			}

			const auto &gaze = E.value.rotation_track;
			if (node == source.look_at && !gaze.times.is_empty()) {
				const int yaw = _track(animation, Animation::TYPE_VALUE, "%VRMLookAt:yaw", gaze.interpolation);
				const int pitch = _track(animation, Animation::TYPE_VALUE, "%VRMLookAt:pitch", gaze.interpolation);
				const Vector<double> times = _times(gaze);
				for (const double time : times) {
					const Vector3 euler = Basis(_sample(gaze, time).normalized()).get_euler(EulerOrder::YXZ);
					animation->track_insert_key(yaw, time, Math::rad_to_deg(euler.y));
					animation->track_insert_key(pitch, time, Math::rad_to_deg(euler.x));
				}
				reach(times);
			}
		}

		if (animation->get_track_count() == 0) {
			continue;
		}
		animation->set_length(MAX(length, 0.001));
		String name = from->get_original_name();
		if (name.is_empty()) {
			name = p_path.get_file().get_basename();
		}
		for (const String &c : { String("/"), String(":"), String(","), String("[") }) {
			name = name.replace(c, "_");
		}
		while (library->has_animation(name)) {
			name += "_";
		}
		library->add_animation(name, animation);
	}
	player->add_animation_library("", library);

	if (r_err) {
		*r_err = OK;
	}
	return root;
}
