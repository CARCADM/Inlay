#version 430 core
layout(local_size_x = 128) in;

// The output uses the same packed position, normal and UV layout as a static VAO.
struct Influence {
    uvec4 joints;
    vec4 weights;
};
layout(std430, binding = 0) readonly buffer Rest { float source[]; };
layout(std430, binding = 1) readonly buffer Weights { Influence influences[]; };
layout(std430, binding = 2) readonly buffer Bones { mat4 palette[]; };
layout(std430, binding = 3) writeonly buffer Animated { float vertices[]; };

void main()
{
    for (uint i = gl_GlobalInvocationID.x; i < influences.length();
         i += gl_NumWorkGroups.x * gl_WorkGroupSize.x) {
        Influence inf = influences[i];
        mat4 skin = mat4(0);
        for (int j = 0; j < 4; ++j)
            skin += palette[inf.joints[j]] * inf.weights[j];
        uint v = 8u * i;
        vec3 p = vec3(source[v], source[v+1], source[v+2]);
        vec3 n = vec3(source[v+3], source[v+4], source[v+5]);
        p = (skin * vec4(p, 1)).xyz;
        mat3 linear = mat3(skin);
        if (abs(determinant(linear)) > 1e-10)
            n = normalize(transpose(inverse(linear)) * n);
        vertices[v] = p.x;
        vertices[v+1] = p.y;
        vertices[v+2] = p.z;
        vertices[v+3] = n.x;
        vertices[v+4] = n.y;
        vertices[v+5] = n.z;
        vertices[v+6] = source[v+6];
        vertices[v+7] = source[v+7];
    }
}
