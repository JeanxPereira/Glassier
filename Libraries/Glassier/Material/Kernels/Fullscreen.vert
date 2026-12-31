// One triangle that covers the render target, with the target's normalized coordinate as `texcoord0`: at the centre of pixel
// (x, y) of a w x h target it is ((x + 0.5) / w, (y + 0.5) / h), the stage-in a full-target pass of the blur kernels reads.
#version 450

layout(location = 0) out vec2 texcoord0;

//@own: the pass's geometry; Apple's vertex functions draw the context's quads, which Glassier does not keep
void main()
{
    vec2 corner = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    texcoord0 = corner;
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
