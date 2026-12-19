void zMaterialVertex(inout vec3 position,inout vec3 normal,vec2 uv) {
    position.x += sin(uZMTime * 1.8 + uv.x * 2.0) * (1.0-uv.y) * (1.0-uv.y) * .15;
}
void zMaterialSurface(ZMInput inputData,inout ZMSurface surface) {}
