// Linear model-local volume. Camera axes are orthonormal; phase wraps at 2*pi.
@vs cloud_vs
layout(location=0) in vec2 position;
out vec2 v_ndc;
void main() {
    v_ndc = position;
    gl_Position = vec4(position, 0.0, 1.0);
}
@end

@fs cloud_fs
layout(binding=0) uniform cloud_params {
    vec4 camera_origin;
    vec4 camera_right;
    vec4 camera_up;
    vec4 camera_forward;
    vec4 light_dir;
    vec4 dark_color;
    vec4 light_color;
    vec4 motion;
};
in vec2 v_ndc;
out vec4 frag_color;

vec4 rmgui_gpu_cloud_hash4(vec4 p) {
    p = fract(p * 0.1031);
    p *= p + 33.33;
    return fract(p * (p + p));
}

float rmgui_gpu_cloud_noise(vec3 p) {
    vec3 cell = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n = dot(cell, vec3(1.0, 157.0, 113.0));
    vec4 low = rmgui_gpu_cloud_hash4(n + vec4(0.0, 1.0, 157.0, 158.0));
    vec4 high = rmgui_gpu_cloud_hash4(n + vec4(113.0, 114.0, 270.0, 271.0));
    vec4 z = mix(low, high, f.z);
    return mix(mix(z.x, z.y, f.x), mix(z.z, z.w, f.x), f.y);
}

float rmgui_gpu_cloud_fbm(vec3 q) {
    const mat3 turn = mat3(0.0, 0.8, 0.6, -0.8, 0.36, -0.48, -0.6, -0.48, 0.64);
    float value = 0.57 * rmgui_gpu_cloud_noise(q);
    q = turn * q * 2.03 + vec3(7.1, 3.7, 1.9);
    value += 0.28 * rmgui_gpu_cloud_noise(q);
    q = turn * q * 2.01 + vec3(2.3, 9.2, 4.1);
    value += 0.15 * rmgui_gpu_cloud_noise(q);
    return value;
}

float rmgui_gpu_cloud_density(vec3 p, vec3 drift, vec3 bend, float detail, vec3 envelope) {
    float r2 = dot(p, p);
    if (r2 >= 1.0) {
        return 0.0;
    }
    vec3 q = p * detail + drift;
    q += 0.38 * sin(q.yzx * 0.87 + bend)
       + 0.18 * sin(q.zxy * 1.61 - bend.yzx);
    float billows = rmgui_gpu_cloud_fbm(q);
    float threshold = 0.45 + envelope.z * smoothstep(0.32, 1.0, r2);
    float lobes = smoothstep(threshold, threshold + 0.19, billows);
    return 1.7 * lobes * (1.0 - smoothstep(envelope.x, envelope.y, r2));
}

// p and distances are normalized to the volume radius.
float rmgui_gpu_cloud_light_visibility(vec3 p, vec3 toward_light, vec3 drift, vec3 bend,
                                       float detail, float extinction, vec3 envelope) {
    float along = dot(p, toward_light);
    float to_edge = max(0.0, -along + sqrt(max(0.0, along * along + 1.0 - dot(p, p))));
    float step_length = to_edge * 0.25;
    vec3 sample_position = p + toward_light * (step_length * 0.5);
    vec3 advance = toward_light * step_length;
    float optical_depth = 0.0;
    for (int j = 0; j < 4; j++) {
        optical_depth += rmgui_gpu_cloud_density(sample_position, drift, bend, detail, envelope) * step_length;
        sample_position += advance;
    }
    return exp(-optical_depth * extinction);
}

void main() {
    frag_color = vec4(0.0);
    float radius = camera_forward.w;
    vec3 eye = camera_origin.xyz / radius;
    vec3 ray = normalize(camera_forward.xyz
        + v_ndc.x * camera_right.w * camera_right.xyz
        + v_ndc.y * camera_up.w * camera_up.xyz);
    float along = dot(eye, ray);
    float discriminant = along * along - dot(eye, eye) + 1.0;
    if (discriminant <= 0.0) {
        return;
    }
    float root = sqrt(discriminant);
    float start = max(0.0, -along - root);
    float end = -along + root;
    if (end <= start) {
        return;
    }
    int steps = int(clamp(motion.w, 16.0, 64.0) + 0.5);
    float step_length = (end - start) / float(steps);
    vec3 advance = ray * step_length;
    vec3 p = eye + ray * (start + 0.5 * step_length);
    float phase = motion.x;
    vec4 cycle = vec4(sin(phase), cos(phase), sin(2.0 * phase), cos(2.0 * phase));
    float contact = smoothstep(0.25, 0.9, cycle.z);
    vec3 envelope = mix(vec3(0.55, 0.94, 0.12), vec3(0.96, 1.0, 0.0), contact);
    float activity = clamp(motion.y, 0.0, 1.0);
    vec3 drift = vec3(cycle.y, cycle.x, cycle.z) * 0.57;
    vec3 bend = vec3(cycle.x, cycle.w, cycle.y) * (1.15 + 0.18 * activity);
    float detail = clamp(motion.z, 1.0, 12.0);
    vec3 toward_light = normalize(light_dir.xyz);
    float strength = max(light_dir.w, 0.0);
    float extinction = max(light_color.w, 0.0) * radius;
    float haze = max(dark_color.w, 0.0) * radius;
    vec3 dark = max(dark_color.rgb, vec3(0.0));
    vec3 light = max(light_color.rgb, vec3(0.0));
    float forward_scatter = pow(max(dot(ray, toward_light), 0.0), 4.0);
    float directional_gain = strength * (0.72 + 0.5 * forward_scatter);
    vec3 ambient_light = dark * 0.09 + light * (0.047 + 0.008 * activity);
    vec3 direct_light = dark * 0.10 + light * directional_gain;
    float transmittance = 1.0;
    vec3 radiance = vec3(0.0);
    for (int i = 0; i < 64; i++) {
        if (i >= steps || transmittance < 0.008) {
            break;
        }
        float density = rmgui_gpu_cloud_density(p, drift, bend, detail, envelope);
        float radial_haze = haze * (1.0 - smoothstep(0.25, 0.94, dot(p, p)));
        float sigma = density * extinction + radial_haze;
        if (sigma > 0.00001) {
            float visibility = 1.0;
            if (density > 0.002) {
                visibility = rmgui_gpu_cloud_light_visibility(p, toward_light, drift, bend, detail, extinction, envelope);
            }
            vec3 scattered = ambient_light + direct_light * visibility;
            float absorbed = 1.0 - exp(-sigma * step_length);
            radiance += transmittance * absorbed * scattered;
            transmittance *= 1.0 - absorbed;
        }
        p += advance;
    }
    float alpha = 1.0 - transmittance;
    // Straight LINEAR RGBA: the pipeline, not the shader, premultiplies RGB.
    frag_color = alpha > 0.000001 ? vec4(radiance / alpha, alpha) : vec4(0.0);
}
@end

@program orb cloud_vs cloud_fs
