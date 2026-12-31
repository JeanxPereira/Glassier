# glassier_wayland(<target> <protocol>...): the protocols' client code, made by wayland-scanner from wayland-protocols' XML (paths under its
# data folder without .xml, or an XML's whole path), in a library of its own. Its headers are <name>-client-protocol.h.
function(glassier_wayland target)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
    pkg_get_variable(protocols wayland-protocols pkgdatadir)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
    set(folder "${CMAKE_CURRENT_BINARY_DIR}/Wayland")
    file(MAKE_DIRECTORY "${folder}")
    set(sources "")
    foreach(protocol IN LISTS ARGN)
        get_filename_component(name "${protocol}" NAME)
        set(xml "${protocols}/${protocol}.xml")
        if(IS_ABSOLUTE "${protocol}")
            get_filename_component(name "${protocol}" NAME_WE)
            set(xml "${protocol}")
        endif()
        add_custom_command(OUTPUT "${folder}/${name}.c" "${folder}/${name}-client-protocol.h"
            COMMAND "${WAYLAND_SCANNER}" private-code "${xml}" "${folder}/${name}.c"
            COMMAND "${WAYLAND_SCANNER}" client-header "${xml}" "${folder}/${name}-client-protocol.h"
            DEPENDS "${xml}" VERBATIM)
        list(APPEND sources "${folder}/${name}.c" "${folder}/${name}-client-protocol.h")
    endforeach()
    add_library(${target} STATIC ${sources})
    target_include_directories(${target} SYSTEM PUBLIC "$<BUILD_INTERFACE:${folder}>")
    target_link_libraries(${target} PUBLIC PkgConfig::WaylandClient)
endfunction()
