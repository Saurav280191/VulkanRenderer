#version 450
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Color;

layout(push_constant) uniform Push
{
    mat4 mvp;
} pc;

layout(location = 0) out vec3 v_Color;

void main()
{
    gl_Position = pc.mvp * vec4(a_Position, 1.0);
    v_Color = a_Color;
}