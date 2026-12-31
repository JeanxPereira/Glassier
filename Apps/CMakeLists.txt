# What shows the kit: Components, every control in a window, and Starter, the program to start one from, with its check.
add_subdirectory(Components)
add_subdirectory(StarterCheck)
# As the package gives it: it stays in the build tree.
block()
    set(GLASSIER_PROGRAMS_DIR "")
    add_subdirectory(Starter)
endblock()
