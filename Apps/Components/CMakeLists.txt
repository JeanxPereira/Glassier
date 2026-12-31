glassier_add_program(Components Main.cpp Pages.cpp)
glassier_target_warnings(Components)

# What looks at the settings window's surface and at the pages in it, for the bench: it stays in the build tree.
add_executable(SettingsCheck Check.cpp Pages.cpp)
target_link_libraries(SettingsCheck PRIVATE GlassierApp)
glassier_target_warnings(SettingsCheck)
