# Shader module contract

Shader sources are grouped by common decode, world vertex, opaque, alpha-test cutout, translucent, frustum/Hi-Z compute and retained UI. PackedVertex is two uint32 words at the Vulkan vertex interface; GLSL/HLSL decode masks must match `PackedVertex` constants and reserved bits must be zero. Every shader binary is built and reflection-checked in CI before a Vulkan milestone is accepted.
