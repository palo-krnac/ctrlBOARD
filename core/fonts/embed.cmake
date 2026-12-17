# Writes a font file as a C++ array: cmake -DIN=<file> -DOUT=<file.cpp> -DNAME=<symbol> -P embed.cmake
file(READ "${IN}" hex HEX)
string(LENGTH "${hex}" length)
math(EXPR bytes "${length} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," body "${hex}")
string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n" body "${body}")
file(WRITE "${OUT}" "// Made from ${IN} when building; do not change.\n#include <cstddef>\nnamespace ctrlboard::core::fonts {\nextern const unsigned char ${NAME}[] = {\n${body}\n};\nextern const std::size_t ${NAME}Size = ${bytes};\n}\n")
