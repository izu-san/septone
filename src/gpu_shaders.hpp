#pragma once

namespace skin::shaders {
inline constexpr auto vertex = R"(#version 300 es
layout(location=0) in vec4 position;
layout(location=1) in vec4 color;
out highp vec2 uv;
out highp vec4 tint;
void main(){
 gl_Position=vec4(position.xy,0,1);
 uv=position.zw;
 tint=color;
})";
inline constexpr auto fragment = R"(#version 300 es
precision highp float;
uniform highp sampler2D atlas;
uniform int mode;
uniform vec2 stepSize;
in vec2 uv;
in vec4 tint;
out vec4 result;
vec4 fetch(vec2 p) {
 return texelFetch(atlas,clamp(ivec2(floor(p)),ivec2(0),textureSize(atlas,0)-1),0).bgra;
}
vec4 weighted(vec2 p) {
 vec4 s=fetch(p);
 if(mode==1) return vec4(s.rgb*s.a,s.a);
 return s;
}
void main(){
 vec4 s=fetch(uv);
 if(mode==1 || mode==2 || mode==4){
   vec2 p=uv-0.5*stepSize;
   vec2 f=fract(p/stepSize);
   vec4 v=mix(mix(weighted(p),weighted(p+vec2(stepSize.x,0)),f.x),
              mix(weighted(p+vec2(0,stepSize.y)),weighted(p+stepSize),f.x),f.y);
   if(mode==1) s.rgb=s.a>0.0?v.rgb/s.a:vec3(0);
   else if(mode==2) s.a=v.a;
   else s=v;
 }
 result=s*tint;
})";
} // namespace skin::shaders
