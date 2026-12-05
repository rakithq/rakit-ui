# Writes a binary file as a C array, so that a program can hold the file.
#
#   cmake -DINPUT=<file> -DOUTPUT=<header> -DNAME=<C name> -P RakitEmbedFile.cmake
#
# The header defines "static const unsigned char NAME[]" and
# "static const size_t NAME_size".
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
    "static const size_t ${NAME}_size = ${size};\n")
