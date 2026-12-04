#pragma once

#include <string_view>

#include "imgui.h"

struct ID3D11Device;

namespace country_flags {

void load(ID3D11Device* device);
void release();
bool find(std::string_view country, ImTextureID& texture, ImVec2& uvMin, ImVec2& uvMax);

}  // namespace country_flags
