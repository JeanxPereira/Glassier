# glassier_strings(<target> <catalog.xcstrings> [NAMESPACE <name>] [LIBRARY]): <name>/Strings.h, the target's name by default, gives the target
# "..."_localized for the catalog's strings. Building <target>Strings adds to the catalog the ones its sources write and it does not have.
# A LIBRARY has words of its own and says nothing of the languages of the program it is in.
function(glassier_strings target catalog)
    cmake_parse_arguments(PARSE_ARGV 2 arg "LIBRARY" "NAMESPACE" "")
    if(NOT arg_NAMESPACE)
        set(arg_NAMESPACE "${target}")
    endif()
    cmake_path(ABSOLUTE_PATH catalog NORMALIZE)
    set(folder "${CMAKE_CURRENT_BINARY_DIR}/Strings/${target}")
    get_target_property(sources ${target} SOURCES)
    list(FILTER sources INCLUDE REGEX "\\.(cpp|h)$")
    get_target_property(from ${target} SOURCE_DIR)
    list(TRANSFORM sources PREPEND "${from}/" REGEX "^[^/:]+(/|$|\\.)")
    add_custom_command(OUTPUT "${folder}/${arg_NAMESPACE}/Strings.h" "${folder}/Strings.cpp"
        COMMAND Glassier::StringsTool Compile "${catalog}" "${arg_NAMESPACE}" "${folder}" $<$<BOOL:${arg_LIBRARY}>:Library>
        DEPENDS Glassier::StringsTool "${catalog}"
        COMMENT "Compiling the strings of ${target}" COMMAND_EXPAND_LISTS VERBATIM)
    target_sources(${target} PRIVATE "${folder}/${arg_NAMESPACE}/Strings.h" "${folder}/Strings.cpp")
    target_include_directories(${target} PRIVATE "${folder}")
    add_custom_target(${target}Strings COMMAND Glassier::StringsTool Add "${catalog}" ${sources} VERBATIM)
endfunction()
