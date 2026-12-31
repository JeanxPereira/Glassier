cmake_minimum_required(VERSION 3.28)
project(Starter LANGUAGES CXX)

find_package(Glassier 0.1 REQUIRED)
glassier_add_program(Starter Main.cpp STRINGS Strings.xcstrings)
