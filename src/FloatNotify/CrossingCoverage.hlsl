// Restore faint coverage left by feathering an isolated stroke intersection.
// The outer WPF opacity mask clips the result to the underlying bright stroke.
sampler2D intersection : register(s0);
float4 main(float2 uv:TEXCOORD0):COLOR0{
    float coverage=sqrt(tex2D(intersection,uv).a);
    return coverage*float4(21.0/255,40.0/255,60.0/255,1);
}
