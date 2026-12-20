# Writes a binary file as a C array, so that a program can hold the file.
#
#   cmake -DINPUT=<file> -DOUTPUT=<header> -DNAME=<C name> -P RakitEmbedFile.cmake
#
# The header defines "static const unsigned char NAME[]" and the macro
# "NAME_size", the size in bytes. NAME_size is a constant expression, so a
# static initializer can use it. A "static const size_t" object is not a
# constant expression in C: GCC and Clang accept it in an initializer, but
# MSVC does not (error C2099). The header has a static assertion on
# NAME_size, and a static assertion needs a constant expression. When
# NAME_size is not one, GCC stops, and Clang stops when warnings are errors
# (-Wpedantic gives -Wgnu-folding-constant).
cmake_minimum_required(VERSION 3.28)

file(READ "${INPUT}" bytes HEX)
string(LENGTH "${bytes}" hex_length)
math(EXPR size "${hex_length} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],){16})" "\\1\n    " bytes "${bytes}")
file(WRITE "${OUTPUT}"
    "/* Made by RakitEmbedFile.cmake from ${INPUT}. Do not edit. */\n"
    "#include <stddef.h>\n"
    "static const unsigned char ${NAME}[] = {\n    ${bytes}\n};\n"
    "#define ${NAME}_size ((size_t)${size})\n"
    "_Static_assert(${NAME}_size == sizeof(${NAME}), \"${NAME}_size is not the size of ${NAME}\");\n")
