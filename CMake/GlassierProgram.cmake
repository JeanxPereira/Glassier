# glassier_add_program(<target> <source>... [LIBRARIES <library>...] [STRINGS <catalog.xcstrings>]): a program with windows over Glassier, with
# the strings of its catalog ("..."_localized, <target>/Strings.h) and, beside it, what it needs of macOS.
function(glassier_add_program target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "STRINGS" "LIBRARIES")
    add_executable(${target} WIN32 ${arg_UNPARSED_ARGUMENTS})
    target_link_libraries(${target} PRIVATE Glassier::App ${arg_LIBRARIES})
    if(WIN32)
        # A program without a console keeps the portable main.
        target_link_options(${target} PRIVATE LINKER:/ENTRY:mainCRTStartup)
    endif()
    if(arg_STRINGS)
        glassier_strings(${target} "${arg_STRINGS}")
    endif()
    glassier_program(${target})
endfunction()

# glassier_program(<target>): the same for a program added by hand. GLASSIER_PROGRAMS_DIR, when it is set, is where its Release goes.
function(glassier_program target)
    if(GLASSIER_PROGRAMS_DIR)
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY_RELEASE "${GLASSIER_PROGRAMS_DIR}")
    endif()
    glassier_recipe(${target})
endfunction()

# glassier_recipe(<target>): what a program must have of macOS, beside it as <program>.shard, read from the program itself after the link; the
# program fetches it from Apple's server at its first opening. It takes an assets root that has everything (GLASSIER_KIT).
function(glassier_recipe target)
    if(GLASSIER_KIT STREQUAL "none")
        message(STATUS "${target} has no recipe beside it: with no assets root at hand, it opens only where Apple's files already are")
        return()
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND Glassier::ShardTool Recipe "$<TARGET_FILE:${target}>" "${GLASSIER_MAP}" "${GLASSIER_KIT}" "$<TARGET_FILE_DIR:${target}>/$<TARGET_FILE_BASE_NAME:${target}>.shard" VERBATIM)
endfunction()
