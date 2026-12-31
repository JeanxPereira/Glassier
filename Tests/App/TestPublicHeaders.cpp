// What a program is written with (its views and their window) names nothing of Vulkan's: only who draws layers of their own includes it.
#include <Glassier/UI.h>
#include <GlassierApp/App.h>
#include <GlassierApp/Application.h>
#include <GlassierApp/ViewWindow.h>

#if defined(VULKAN_H_) || defined(VOLK_H_) || defined(VK_VERSION_1_0)
#error "a header of a program's includes Vulkan's"
#endif
