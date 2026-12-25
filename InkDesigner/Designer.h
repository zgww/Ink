#pragma once

#include "Core/Window.h"
#include <filesystem>

class MenuNative;
using DesignerMenuPresenter = void (*)(MenuNative*, int, int);
Ref<Window> createDesignerWindow(const std::filesystem::path& projectRoot,
                                 DesignerMenuPresenter presentMenu = nullptr);
